-- SPDX-License-Identifier: GPL-2.0-only
-- hqos 兼容垫片（shim）
-- 目的：让 luci-app-hqos 在缺少厂商 BSP PPE 驱动的板子（如 AN7581 跑 ponwrt）
--       上也能正常启动，不再因为后端探测/前置条件失败而报错退出。
-- 做三件事：
--   1) 选中的后端 probe 不出来（BSP 驱动缺失、选了 airoha-ppe/mtk-ppe/qca-ppe 但硬件不在）
--      → 自动降级到 CPU 后端并记日志，不再抛 "Kernel/platform does not support..."；
--   2) CPU 后端启动前置条件是「不能有硬件 flowtable 卸载」
--      → 自动把 uci firewall 的 flow_offloading_hw 关掉（保留软件 Flow 加速）并 reload 防火墙，
--      关掉 hqos 时再把原值恢复，避免用户手工去防火墙页来回改；
--   3) 所有自动动作写 /var/log/hqos-shim.log，出问题一眼能看到。
local fs = require 'nixio.fs'
local uci = require 'uci'

local M = {}
local LOG = '/var/log/hqos-shim.log'
local MARK = '/var/run/hqos-shim.hwoff'   -- 记录被垫片接管过的 firewall defaults 段名

local function log(fmt, ...)
 local ok, line = pcall(string.format, fmt, ...)
 if not ok then return end
 local f = io.open(LOG, 'a+')
 if f then
  f:write(os.date('%Y-%m-%d %H:%M:%S') .. ' ' .. line .. '\n')
  f:close()
 end
end
M.log = log

-- 规则集里是否还有带 offload 标志的 flowtable（硬件卸载活着）
local function offload_alive()
 local p = io.popen('nft -j list ruleset 2>/dev/null', 'r')
 if not p then return false end
 local text = p:read('*a') or ''
 p:close()
 return text:find('%[%s*"offload"') ~= nil or text:find('"offload"', 1, true) ~= nil
end

-- 关闭 firewall 的硬件 Flow 加速（flow_offloading_hw），软件 Flow 加速保持不动
local function drop_hw_offload()
 local cursor = uci.cursor()
 local sections, touched = {}, false
 cursor:foreach('firewall', 'defaults', function(s)
  -- 只接管显式打开的硬件加速；nil 是默认值，别硬写 0，否则关闭 hqos 时会被改成 1
  if cursor:get('firewall', s['.name'], 'flow_offloading_hw') == '1' then
   cursor:set('firewall', s['.name'], 'flow_offloading_hw', '0')
   sections[#sections + 1] = s['.name']
   touched = true
  end
 end)
 if not touched then return false end
 if not cursor:commit('firewall') then
  log('commit firewall 失败，硬件加速无法自动关闭')
  return false
 end
 assert(fs.writefile(MARK, table.concat(sections, '\n') .. '\n'), 'Cannot record hw offload sections')
 os.execute('/etc/init.d/firewall reload >/dev/null 2>&1')
 return true
end

-- 恢复垫片接管过的硬件加速开关
local function restore_hw_offload()
 local text = fs.readfile(MARK) or ''
 if text == '' then return false end
 local cursor = uci.cursor()
 local restored = false
 for section in text:gmatch('[^\n]+') do
  if cursor:get('firewall', section, 'flow_offloading_hw') == '0' then
   cursor:set('firewall', section, 'flow_offloading_hw', '1')
   restored = true
  end
 end
 if restored and cursor:commit('firewall') then
  os.execute('/etc/init.d/firewall reload >/dev/null 2>&1')
  log('已恢复硬件 Flow 加速（hqos 关闭）')
 end
 fs.unlink(MARK)
 return restored
end

local function wait_offload_gone(tries)
 for _ = 1, (tries or 8) do
  if not offload_alive() then return true end
  os.execute('sleep 1')
 end
 return not offload_alive()
end

-- 让 CPU 后端满足启动条件；返回 true 表示可用
local function satisfy_cpu(backend)
 if backend.ready() then return true end
 -- 第一次就失败：把硬件 flowtable 卸载关掉再试（软件 Flow 加速保持开启）
 local dropped = drop_hw_offload()
 if dropped then
  log('CPU 后端需要关闭硬件 flowtable 卸载，已自动关闭 flow_offloading_hw（软件 Flow 加速保留）')
  if wait_offload_gone() and backend.ready() then return true end
 end
 -- uci 里已经是 0、但规则集里还有 offload（用户自己写了规则）时，只能如实报告
 return backend.ready()
end

-- 主入口：保证 backend 可用可启；始终返回后端对象
-- select_cpu: 由调用方提供，返回 CPU 后端对象（避免本模块与各后端循环引用）
function M.ensure(cursor, backend, select_cpu)
 local cap = backend.probe()
 if not cap then
  log('后端 %s 探测不到（本机没有对应 PPE 驱动或硬件不在），自动降级到 CPU 后端', backend.name)
  backend = select_cpu()
  if not backend.probe() then
   log('CPU 后端也不可用（缺 tc/ip），QoS 引擎无法启动')
   return backend
  end
 end
 if backend.ready() then
  if fs.access(MARK) then restore_hw_offload() end
  return backend
 end
 if backend.name ~= 'cpu' then
  log('%s 后端硬件队列未就绪（initialized/npu_ready 不满足），自动降级到 CPU 后端', backend.name)
  backend = select_cpu()
 end
 if not satisfy_cpu(backend) then
  log('CPU 后端起不来：硬件 flowtable 仍在使用或 tc 不可用')
 end
 return backend
end

-- hqos 被关闭时调用：把垫片改过的硬件加速还回去
function M.release(cursor)
 return restore_hw_offload()
end

return M
