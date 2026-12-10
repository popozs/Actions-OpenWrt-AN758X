# cups-zjs

HP LaserJet **1018 / 1020 / 1022**（GDI 主机型，HP 私有 ZJS 指令流）的 CUPS 打印支持，
让 iOS / iPadOS / macOS 通过 **AirPrint** 直接打印。

## 装了什么

| 路径 | 内容 |
|---|---|
| `/usr/local/bin/mutool` | mupdf 1.26.3 精简版，PDF/PS → PBM |
| `/usr/local/bin/foo2zjs` | PBM → ZJS 指令流 |
| `/usr/local/bin/urftopbm` | Apple Raster(image/urf) → PBM，42KB，纯 C 无依赖 |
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
