# =============================================================================
# cups-zjs —— HP LaserJet 1018/1020/1022（GDI/ZJS 主机型打印机）CUPS 驱动
#
# 为什么需要这个包：
#   LJ1018/1020/1022 是 GDI 机型，只认 HP 私有 ZJS 指令流，且**无闪存**，
#   每次上电都要先把固件（sihp1020.dl）推给它。iOS/Android 的 AirPrint 只发 PDF，
#   所以必须有「PDF → PBM → ZJS」这条链路，本包把三段全带上：
#     mutool   : PDF/PostScript → 位图（灰阶 PGM 或 PBM，mupdf 1.26.3，aarch64-musl 静态）
#     foo2zjs  : PBM → ZJS 指令流（ghostscript 方案的两个 feed 都没有，故不用）
#     pdftozjs : CUPS 过滤器，串起「喂固件 → 光栅化 → 逐页编码」
#
# 两个二进制是交叉编译产物，架构相关（aarch64_cortex-a53 + musl），不要设 PKGARCH:=all。
# 编译参数（必须这么写，否则运行期报 cmsCreateContext failed 或链接 unknown architecture）
# 见本目录 README.md。
# =============================================================================
include $(TOPDIR)/rules.mk

PKG_NAME:=cups-zjs
PKG_VERSION:=1.0.0
PKG_RELEASE:=1
PKG_LICENSE:=GPL-2.0-only MIT
PKG_MAINTAINER:=popozs

include $(INCLUDE_DIR)/package.mk

define Package/cups-zjs
  SECTION:=utils
  CATEGORY:=Utilities
  TITLE:=HP LaserJet 1018/1020/1022 ZJS driver for CUPS (mutool + foo2zjs)
  DEPENDS:=+cups-client +cups-filters +libcups
endef

define Package/cups-zjs/description
  HP LaserJet 1018/1020/1022 (GDI/ZJS) printing support for CUPS.
  Includes mutool (PDF rasterizer), foo2zjs (PBM to ZJS encoder),
  the sihp1020.dl printer firmware and the pdftozjs CUPS filter,
  so that AirPrint clients (iOS/iPadOS/macOS) can print directly.
endef

define Package/cups-zjs/install
	$(INSTALL_DIR) $(1)/usr/local/bin
	$(INSTALL_BIN) ./files/mutool $(1)/usr/local/bin/mutool
	$(INSTALL_BIN) ./files/foo2zjs $(1)/usr/local/bin/foo2zjs
	$(INSTALL_BIN) ./files/urftopbm $(1)/usr/local/bin/urftopbm
	$(INSTALL_BIN) ./files/pgm2pbm $(1)/usr/local/bin/pgm2pbm
	$(INSTALL_DIR) $(1)/usr/local/share/foo2zjs
	$(INSTALL_DATA) ./files/sihp1020.dl $(1)/usr/local/share/foo2zjs/sihp1020.dl
	$(INSTALL_DIR) $(1)/usr/lib/cups/filter
	$(INSTALL_BIN) ./files/pdftozjs $(1)/usr/lib/cups/filter/pdftozjs
	$(INSTALL_DIR) $(1)/usr/share/cups/model
	$(INSTALL_DATA) ./files/hp1020-zjs.ppd $(1)/usr/share/cups/model/hp1020-zjs.ppd
	$(INSTALL_DIR) $(1)/etc/uci-defaults
	$(INSTALL_BIN) ./files/92-cups-zjs $(1)/etc/uci-defaults/92-cups-zjs
endef

$(eval $(call BuildPackage,cups-zjs))
