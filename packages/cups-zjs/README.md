# cups-zjs

HP LaserJet **1018 / 1020 / 1022**（GDI 主机型，HP 私有 ZJS 指令流）的 CUPS 打印支持，
让 iOS / iPadOS / macOS 通过 **AirPrint** 直接打印。

## 装了什么

| 路径 | 内容 |
|---|---|
| `/usr/local/bin/mutool` | mupdf 1.26.3 精简版，PDF/PS → 灰阶 PGM / 位图 |
| `/usr/local/bin/foo2zjs` | PBM → ZJS 指令流 |
| `/usr/local/bin/urftopbm` | Apple Raster(image/urf) → PBM，42KB，纯 C 无依赖 |
| `/usr/local/bin/pgm2pbm` | 8 位 PGM → 1 位 PBM，FS 抖动 / 硬阈值两档，42KB，纯 C |
| `/usr/local/share/foo2zjs/sihp1020.dl` | 打印机固件（每次作业前重推，机器无闪存） |
| `/usr/lib/cups/filter/pdftozjs` | CUPS 过滤器：喂固件 → 光栅化 600dpi → 逐页编码 |
| `/usr/share/cups/model/hp1020-zjs.ppd` | 队列 PPD，`*cupsFilter` 指向 pdftozjs |
| `/etc/uci-defaults/92-cups-zjs` | 首启部署：cupsd.conf、建队列、AirPrint 广播、启服务 |

首启后会建两个队列：`HP1020-AirPrint`（PPD，给 iOS/macOS）与 `HP1020`（raw，给 Windows）。

## 依赖

`cups` `cups-client` `cups-filters` `avahi-nodbus-daemon`（都用 ImmortalWrt packages feed 里的）。

## 二进制怎么来的（要重编时照抄）

工具链：`https://musl.cc/aarch64-linux-musl-cross.tgz`

**foo2zjs**（`https://github.com/koenkooi/foo2zjs.git`）：

```sh
make CC=aarch64-linux-musl-gcc CFLAGS="-O2 -Wall -static" foo2zjs
```

**mutool**（mupdf 1.26.3）：

```sh
# 1. 先打补丁：source/helpers/pkcs7/pkcs7-openssl.c 第 28 行
#    #ifndef HAVE_LIBCRYPTO  ->  #if 1
# 2. 再编
make -j6 build=release HAVE_X11=no HAVE_GLUT=no HAVE_CURL=no \
  HAVE_LIBCRYPTO= LIBCRYPTO_CFLAGS= LIBCRYPTO_LIBS= \
  CC=aarch64-linux-musl-gcc CXX=aarch64-linux-musl-g++ \
  LD=aarch64-linux-musl-ld AR=aarch64-linux-musl-ar \
  XCFLAGS="-O2 -DFZ_ENABLE_ICC=0 -DTOFU_CJK -DTOFU_NOTO -DTOFU_SIL" tools
```

四个参数一个都不能少，原因：

- `LD=`/`AR=` 不显式给，字体 `.o` 会用宿主 x86-64 的 `ld -r -b binary` 生成，链接报 unknown architecture；
- `-DFZ_ENABLE_ICC=0` 不给，运行期报 `cmsCreateContext failed`，任何 PDF 都渲染不出来（这就是"能被发现却打不出来"的真凶）；
- `-DTOFU_CJK -DTOFU_NOTO -DTOFU_SIL` 裁掉内置字体：40MB → **7.3MB**，中文 PDF 照常（PDF 内嵌字体）；
- `HAVE_LIBCRYPTO=` 三个置空，否则会去链宿主 libcrypto 并失败。

产物只需 `libc.so`，`ldd` 干净。验证：`mutool version` 输出 `1.26.3`。

## 再编 urftopbm（只有一个 .c，无依赖）

```sh
aarch64-linux-musl-gcc -O2 -static -s -o urftopbm urftopbm.c
```

## 换机型 / 换打印机

- HP 1018/1022：PPD 与参数不变，只把固件换成对应的 `sihp1018.dl` / `sihp1022.dl`；
- HP 1000/1005：`pdftozjs` 里 `foo2zjs` 参数 `-z1` 改 `-z0`；
- 分辨率：`pdftozjs` 的 `RES=600` / `GEO=4960x7016`。1200dpi 是 `RES=1200` / `GEO=9920x14033`，
  单页数据量 ×4，路由器吃力，不建议。

## AirPrint 广播的三条硬规矩（少了 iOS 就是"找不到打印机"）

Apple 设备**不会**发现所有 `_ipp._tcp`，只发现声明了 URF 能力的那一批。所以 TXT 记录里：

```
pdl=application/pdf,image/urf,image/jpeg     # 必须含 image/urf
URF=W8,SRGB24,CP1,RS300-600,DM1            # 少了这一键，iOS 列表直接空
UUID=<RFC4122>                               # 多 AP/Mesh 下防重复实例
```

`_universal._sub._ipp._tcp` 这个 subtype 也必须挂上。首启脚本已经全写好了。

反过来，一旦广播里出现 URF，iOS 就可能改发 `image/urf` 光栅而不是 PDF，所以
`pdftozjs` 必须能解 URF —— 这就是 `urftopbm` 的作用（OpenWrt 的 cups-filters
不带 `urftopdf`，`rastertopdf` 也不认 URF）。

URF 解码依据（反向工程，与 qpdf 版 urftopdf 一致）：

```
文件头 "UNIRAST\0" + u32be 页数
每页 32 字节头：bpp(1) colorspace(1) duplex(1) quality(1) u32 u32 width u32 height u32 dpi u32 u32
行编码：[line_repeat-1][packbits 组...]
   code 0..127 : 下一像素重复 code+1 次
   code -1..-127: 逐字拷贝 -code+1 个像素
   code -128   : 本行剩余填白
```

`urftopbm` 输出 PBM(P4)，非 600dpi 的输入按整数倍最近邻放大到 600dpi，
保证物理尺寸不变；`pdftozjs` 再从每页 PBM 头读几何尺寸传给 `foo2zjs -g`，
所以 A4/Letter 都能自适应。

## 已知坑

- 反过来也别**擅自删 `URF=`**：删了 iOS 直接看不到打印机（踩过，就是“手机提示找不到隔空打印机”）。
  正确做法是留着 URF，同时保证 `pdftozjs` 能解 `image/urf` —— `urftopbm` 就是干这个的。
- `adminurl` 别用 avahi 的 `%h` 通配，主机名解析不稳会变成 `xxx (none-2)`；直接写内网 IP（脚本按 `uci get network.lan.ipaddr` 生成）。
- CUPS 必须以 `User root` 跑，非 root 打不开 `/dev/usb/lp0`。
- 别把大二进制放 `/tmp` 再 `apk add`：tmpfs 上堆几十 MB 会把内存不足的机型搞重启（实测踩过）。

## iOS 能发现、能提交，但"没有权限 / 打不出来"的两级排查（实测记录）

### 第一级：403 —— 白名单只写了 IPv4

日志特征（`LogLevel debug` 下 `error_log`）：

```
[Client 26] Accepted from [v1.2409:8a4c:...:682c]:49611 (IPv6)
[Client 26] POST /printers/HP1020-AirPrint HTTP/1.1
[Client 26] No authentication data provided.
[Client 26] cupsdSendHeader: code=403
```

iPhone 优先用 **IPv6** 连 cupsd，而 `<Location />` 里只列了 `192.168/16`、`10/8`、`172.16/12`，
IPv6 客户端一律不匹配 → 403 → iOS 中文提示“没有权限使用此打印机”。
这种 403 **不会**进 `access_log`（只在 `error_log` 里），容易误判成“手机根本没连”。

修法：`<Location />` 与 `<Policy default>` 的 `<Limit All>` 都用 `Order deny,allow` + `Allow all`，
管理员操作（`CUPS-Add-Modify-Printer` 等）单独保留 `Require user @SYSTEM`。

### 第二级：作业进队列但 `foo2zjs` 失败 —— 照片被按 72dpi 放大

日志特征：

```
pdftozjs: foo2zjs 失败 page=1 geo=5200x18000
```

手机打印**照片**发的是 `image/jpeg`（文件头 `ff d8 ff e0 … JFIF`），不是 URF。
mupdf 把位图当 72dpi 页面，直接用 `-r 600` 渲染会把 1440×2566 的照片放大成 12000×21383，
远超 A4@600dpi 的 4960×7016，`foo2zjs` 直接罢工；作业失败后 usb 后端还会吊死，把后面所有作业堵住。

修法：两段式渲染（`pdftozjs` 现在的做法）

```
mutool draw -r 72  →  量出页面像素 W×H
FIT = round(72 × min(5100/W, 7016/H))，封顶 600
mutool draw -r $FIT →  正式渲染
```

- A4 的 PDF：595×842pt → 算出正好 **600dpi**，与原行为完全一致；
- 手机照片：1440×2566 → 算出 **196dpi** → 3920×6986，正好装进 A4。

### 判断输入类型的坑

`pdftozjs` 原先用 `hexdump` 取魔数，但 **CUPS 给过滤器的 PATH 很窄**，`hexdump` 解析不到，
魔数取空 → JPEG 被当成文档走 600dpi 分支 → 内存爆掉 `mutool rc=1`。
现在只用 `head -c 8 | /bin/grep -qa '^UNIRAST'` 判断 URF，其余一律走上面的两段式。

### 设备层：LJ1020 被中断的作业噎住后必须断电

作业中途失败/被 `kill -9` 几次之后，后端会一直：

```
[Job 13] libusb_get_device_list=5
[Job 13] STATE: +connecting-to-device
[Job 13] Waiting for printer to become available.
```

`lsusb` 仍能看到 `03f0:2b17`，但数据通道打不开。以下三种软复位**都无效**（已试）：

- `echo 3-1 > /sys/bus/usb/drivers/usb/unbind` 再 `bind`
- `echo 0 > .../3-1/bConfigurationValue` 再写 `1`
- `authorized` 置 0 再置 1

唯一有效的是**给打印机断电重启**（或拔掉打印机侧 USB 线 5 秒再插回）。
重启后设备号会从 `Bus 003 Device 002` 变成 `003`，`lpstat` 立刻恢复正常。

## 验证手段（不依赖任何 Apple 设备）

用裸 IPP 报文从 PC 打服务端，**关键是 8 字节头之后必须补 `0x01` operation-attributes-tag**，
漏了 CUPS 一律回 `0x0400 client-error-bad-request`（会误判成“缺 attributes-charset”）：

```
POST /printers/HP1020-AirPrint HTTP/1.1
Content-Type: application/ipp
字节流：01 01 <op:2> 00 00 00 01 | 01 | 47 "attributes-charset" "utf-8" |
        48 "attributes-natural-language" "en" | 45 "printer-uri" <ipp://ip:631/printers/HP1020-AirPrint> | 03
```

`Get-Printer-Attributes`(0x000B) 与匿名 `Create-Job`(0x0005) 都应返回 `0x0000`。
IPv4 与 IPv6 两个地址都要各测一次（只测 IPv4 会漏掉上面那个 403）。

## 纸张列表（iOS 打印对话框里能选什么，只由 PPD 决定）

iOS 的纸张下拉完全来自 CUPS 的 `media-supported`，而它由 PPD 的 `*PageSize` 决定。
原 PPD 只有 A4/Letter/Legal，所以手机上就**看不到 A5**（用户实际遇到的）。

现在 PPD 里加了 A5，`Get-Printer-Attributes` 返回：

```
media-supported = iso_a4_210x297mm, iso_a5_148x210mm, na_letter_8.5x11in, na_legal_8.5x14in
```

A5 = 148×210mm = 419.53×595.28pt，600dpi 下是 **3496×4960** 像素。

`pdftozjs` 也改成**跟着所选纸张排版**：从 `$5` 里解析 `media=`/`PageSize=`，
按 A5/A4/Letter/Legal 各自的版心做适配渲染：

| 纸张 | 600dpi 版心 |
|---|---|
| A5 | 3496 × 4960 |
| A4 | 4960 × 7016 |
| Letter | 5100 × 6600 |
| Legal | 5100 × 8400 |

实测 `lp -o media=A5 test-cn.pdf`：

```
pdftozjs: 纸张 A5 版心 3496x4960
pdftozjs: 页面 595x842pt/px → 按 423dpi 渲染   # A4 内容缩到 A5
pdftozjs: 完成：2 页
page_log: ... test-cn.pdf A5
```

以后要加别的尺寸（A6、B5、信封），只改 PPD 的 `*PageSize` / `*PageRegion` /
`*ImageableArea` / `*PaperDimension` 四处，再到 `pdftozjs` 的 `case` 里补一行版心即可。

## 灰度档：`ColorModel` = Gray / LineArt

机器只有 1 位点阵能力，中间调怎么压掉决定了观感。PPD 里开了两档：

| ColorModel | 做法 | 适合 |
|---|---|---|
| `Gray`（默认） | mutool 出 8 位灰阶 → `pgm2pbm -d fs` Floyd–Steinberg 误差扩散 | 照片、渐变、有灰底的名片/票据 |
| `LineArt` | mutool 出 8 位灰阶 → `pgm2pbm -d th -t 128` 硬阈值 | 纯文字、表格、线条图，无抖动噪点、笔画最锐 |

```
lp -d HP1020-AirPrint file.pdf                    # Gray
lp -d HP1020-AirPrint -o ColorModel=LineArt a.pdf  # 纯黑白
```

实现要点（改之前先看）：

1. `pdftozjs` 只从 `$5` 里 `*ColorModel=LineArt*` 判断档位，其它一律当 Gray。
2. 渲染改成**逐页**：`mutool draw -F pgm -o - file N | pgm2pbm -d $DMODE > pN.pbm`。
   不一次性出全部页，是因为 A4@600dpi 的灰阶图 **35MB/页**，堆在 tmpfs 上会把小内存机型吃掉；
   管道直出连临时文件都省了。
3. 探针仍用 `-F pbm -r 72`（只量尺寸，越快越好），页数取 `probe*.pbm` 的个数。
4. URF 那条路（iOS 文档）不动：URF 自带位深，`urftopbm` 已经出 1 位图，再抖动只会脏。
5. `-o -` 是 mupdf 写标准输出的写法，`mudraw.c` 里 `output[0]=='-'` 走 `fz_stdout`。

注意：iOS 打印对话框**不显示**这个选项——它只对声明了彩色的设备显示颜色/质量控件，
而 LJ1020 是单色机，CUPS 报 `print-color-mode-supported = monochrome`。
这档位在 CUPS Web UI（打印机 → 设置默认选项）、macOS 的打印面板、以及 `lp -o` 上都可用。
