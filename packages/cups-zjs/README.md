# cups-zjs

HP LaserJet **1018 / 1020 / 1022**（GDI 主机型，HP 私有 ZJS 指令流）的 CUPS 打印支持，
让 iOS / iPadOS / macOS 通过 **AirPrint** 直接打印。

## 装了什么

| 路径 | 内容 |
|---|---|
| `/usr/local/bin/mutool` | mupdf 1.26.3 精简版，PDF/PS → PBM |
| `/usr/local/bin/foo2zjs` | PBM → ZJS 指令流 |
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

## 换机型 / 换打印机

- HP 1018/1022：PPD 与参数不变，只把固件换成对应的 `sihp1018.dl` / `sihp1022.dl`；
- HP 1000/1005：`pdftozjs` 里 `foo2zjs` 参数 `-z1` 改 `-z0`；
- 分辨率：`pdftozjs` 的 `RES=600` / `GEO=4960x7016`。1200dpi 是 `RES=1200` / `GEO=9920x14033`，
  单页数据量 ×4，路由器吃力，不建议。

## 已知坑

- AirPrint 广播里**绝不能写 `URF=`**：写了 iOS 会改发 URF 光栅，`pdftozjs` 处理不了，表现为"能发现、发过去卡住"。
- `adminurl` 别用 avahi 的 `%h` 通配，主机名解析不稳会变成 `xxx (none-2)`；直接写内网 IP（脚本按 `uci get network.lan.ipaddr` 生成）。
- CUPS 必须以 `User root` 跑，非 root 打不开 `/dev/usb/lp0`。
- 别把大二进制放 `/tmp` 再 `apk add`：tmpfs 上堆几十 MB 会把内存不足的机型搞重启（实测踩过）。
