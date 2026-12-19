# SPDX-License-Identifier: GPL-2.0

obj-$(CONFIG_SELFTEST) += core.o
obj-$(CONFIG_SELFTEST_BASE64) += base64.o
obj-$(CONFIG_SELFTEST_RANGE) += range.o
obj-$(CONFIG_SELFTEST_MALLOC) += malloc.o
obj-$(CONFIG_SELFTEST_CLEANUP) += cleanup.o
obj-$(CONFIG_SELFTEST_TALLOC) += talloc.o
obj-$(CONFIG_SELFTEST_DEVRES) += devres.o
obj-$(CONFIG_SELFTEST_PRINTF) += printf.o
CFLAGS_printf.o += -Wno-format-security -Wno-format
obj-$(CONFIG_SELFTEST_PROGRESS_NOTIFIER) += progress-notifier.o
obj-$(CONFIG_SELFTEST_PINCTRL) += pinctrl.o pinctrl.dtb.o
CFLAGS_pinctrl.o += -I$(srctree)/drivers/pinctrl
obj-$(CONFIG_SELFTEST_OF_MANIPULATION) += of_manipulation.o of_manipulation.dtb.o
obj-$(CONFIG_SELFTEST_OF_OVERLAY) += of_overlay.o
# Enforce generation of __symbols__ table for overlay tests
DTC_FLAGS_of_overlay_with_symbols := -@
obj-$(CONFIG_SELFTEST_OF_OVERLAY) += of_overlay_with_symbols.dtb.o of_overlay_with_symbols.dtbo.o
obj-$(CONFIG_SELFTEST_OF_OVERLAY) += of_overlay.dtbo.o of_overlay_missing_target.dtbo.o
obj-$(CONFIG_SELFTEST_OPTEE) += optee.o
obj-$(CONFIG_SELFTEST_ENVIRONMENT_VARIABLES) += envvar.o
obj-$(CONFIG_SELFTEST_FS_RAMFS) += ramfs.o
obj-$(CONFIG_SELFTEST_DIRFD) += dirfd.o
obj-$(CONFIG_SELFTEST_GLOB) += glob.o
obj-$(CONFIG_SELFTEST_JSON) += json.o
obj-$(CONFIG_SELFTEST_JWT) += jwt.o
obj-$(CONFIG_TEST_KEY_RSA4096) += snakeoil_rsa4096.pem.o
obj-$(CONFIG_SELFTEST_DIGEST) += digest.o
obj-$(CONFIG_SELFTEST_MMU) += mmu.o
obj-$(CONFIG_SELFTEST_STRING) += string.o
obj-$(CONFIG_SELFTEST_ETHADDR) += ethaddr.o
obj-$(CONFIG_SELFTEST_SETJMP) += setjmp.o
obj-$(CONFIG_SELFTEST_REGULATOR) += regulator.o test_regulator.dtbo.o
obj-$(CONFIG_SELFTEST_RESOURCE) += resource.o
obj-$(CONFIG_SELFTEST_TEST_COMMAND) += test_command.o
obj-$(CONFIG_SELFTEST_IDR) += idr.o
obj-$(CONFIG_SELFTEST_TLV) += tlv.o tlv.dtb.o
obj-$(CONFIG_SELFTEST_DM) += dm.o
obj-$(CONFIG_SELFTEST_BLSPEC) += blspec.o
bbenv-$(CONFIG_SELFTEST_BLSPEC) += defaultenv-blspec-test
obj-$(CONFIG_SELFTEST_LVM) += lvm.o
CFLAGS_lvm.o += -I$(srctree)/drivers/block/dm/lvm
obj-$(CONFIG_SELFTEST_UBI) += ubi.o
CFLAGS_ubi.o += -I$(srctree)/drivers/mtd/ubi

ifdef REGENERATE_KEYTOC

$(src)/snakeoil_rsa4096.pem.c_shipped: $(srctree)/crypto/snakeoil-4096-development.pem FORCE
	$(call cmd,public_keys,symbol=__key_snakeoil_rsa4096:$<,-s)

endif

clean-files := *.dtb *.dtb.S .*.dtc .*.pre .*.dts *.dtb.z
clean-files += *.dtbo *.dtbo.S .*.dtso
clean-files += *.pem.c
