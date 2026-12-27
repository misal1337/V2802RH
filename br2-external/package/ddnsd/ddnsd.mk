# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 misal1337
#
# ddnsd, built from the ddnsd/ directory of this repository.
#
# ddnsd runs as the account ddns (post-build.sh writes it), without a power of
# root's: onu-config starts it, once a name is set up. ubusd's access list
# lets it hand its certificate over and nothing else.

DDNSD_VERSION = local
DDNSD_SITE = $(BR2_EXTERNAL_OPEN_DFP_34X_2C_PATH)/../ddnsd
DDNSD_SITE_METHOD = local
DDNSD_LICENSE = GPL-2.0-only, MIT (BearSSL)
DDNSD_LICENSE_FILES = LICENSES/preferred/GPL-2.0-only.txt third_party/bearssl/LICENSE.txt
DDNSD_POST_RSYNC_HOOKS += OPEN_DFP_34X_2C_COPY_LICENSES

define DDNSD_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CC="$(TARGET_CC)" \
		CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
endef

define DDNSD_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/build/ddnsd $(TARGET_DIR)/usr/sbin/ddnsd
	$(INSTALL) -D -m 0644 $(@D)/acl/ddns.json $(TARGET_DIR)/usr/share/acl.d/ddns.json
endef

$(eval $(generic-package))
