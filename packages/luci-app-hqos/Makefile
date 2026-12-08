include $(TOPDIR)/rules.mk

PKG_NAME:=luci-app-hqos
PKG_VERSION:=1
PKG_RELEASE:=10
PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=lean <chenlin@fnnas.com>

LUCI_TITLE:=Per-client QoS
LUCI_DEPENDS:=+luci-base +lua +libuci-lua +liblua +luci-lib-nixio +nftables-json +kmod-nft-connlimit +tc-full +ip-full +kmod-ifb +kmod-sched-core +kmod-sched-flower +kmod-sched-connmark +conntrack
LUCI_PKGARCH:=all

SCAN_DEPS = $(TOPDIR)/package/kernel/linux/modules/netdevices.mk $(TOPDIR)/package/qca $(TOPDIR)/package/qca/qca-nss-ppe-12 $(TOPDIR)/package/qca/qca-nss-ppe-12/Makefile $(TOPDIR)/package/qca/qca-nss-ecm-12 $(TOPDIR)/package/qca/qca-nss-ecm-12/Makefile

ifneq ($(shell grep -q '^define KernelPackage/airoha-an7581-ppe$$' $(TOPDIR)/package/kernel/linux/modules/netdevices.mk && echo y),)
LUCI_DEPENDS+=+TARGET_airoha_an7581:kmod-airoha-an7581-ppe
endif

ifneq ($(wildcard $(TOPDIR)/package/qca/qca-nss-ppe-12/Makefile),)
LUCI_DEPENDS+=+TARGET_qualcommax_ipq53xx:kmod-qca-nss-ppe-qdisc-12
endif

ifneq ($(wildcard $(TOPDIR)/package/qca/qca-nss-ecm-12/Makefile),)
LUCI_DEPENDS+=+TARGET_qualcommax_ipq53xx:kmod-qca-nss-ecm-12
LUCI_DEPENDS+=+(TARGET_qualcommax_ipq50xx||TARGET_qualcommax_ipq60xx||TARGET_qualcommax_ipq807x):kmod-qca-nss-ecm-12
endif

define Package/luci-app-hqos/conffiles
/etc/config/hqos
endef

# 显式安装：本包只有 htdocs/ 与 root/（无 luasrc/ucode/src），这里复刻 luci.mk 的
# htdocs->www、root 覆盖层拷贝，并在镜像组装阶段（IPKG_INSTROOT）就把四个脚本补成 755。
# 原因：rpcd 只认 /usr/libexec/rpcd 下可执行的对象；若源码是 644，cp -pR 会原样保留，
# 前端就报 -32000 Object not found。postinst 在镜像构建期不跑，必须在 install 段补位。
define Package/luci-app-hqos/install
	$(INSTALL_DIR) $(1)/www
	cp -pR $(PKG_BUILD_DIR)/htdocs/* $(1)/www/
	$(INSTALL_DIR) $(1)/
	cp -pR $(PKG_BUILD_DIR)/root/* $(1)/
	chmod 755 $(1)/usr/libexec/rpcd/hqos \
	          $(1)/usr/sbin/hqos \
	          $(1)/etc/init.d/hqos \
	          $(1)/etc/hotplug.d/iface/95-hqos
endef

# 真机重装时再补一次权限、启用自启并重载 rpcd 注册 ubus 对象 hqos。
define Package/luci-app-hqos/postinst
#!/bin/sh
[ -n "$${IPKG_INSTROOT}" ] || {
	chmod 755 /usr/libexec/rpcd/hqos /usr/sbin/hqos /etc/init.d/hqos /etc/hotplug.d/iface/95-hqos
	/etc/init.d/hqos enable >/dev/null 2>&1
	/etc/init.d/rpcd restart >/dev/null 2>&1 || /etc/init.d/rpcd reload >/dev/null 2>&1 || true
}
exit 0
endef

define Package/luci-app-hqos/prerm
#!/bin/sh
[ -n "$${IPKG_INSTROOT}" ] || {
	/etc/init.d/hqos stop >/dev/null 2>&1
	/etc/init.d/hqos disable >/dev/null 2>&1
}
exit 0
endef

include $(TOPDIR)/feeds/luci/luci.mk

# call BuildPackage - OpenWrt buildroot signature
