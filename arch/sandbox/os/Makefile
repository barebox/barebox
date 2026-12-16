# SPDX-License-Identifier: GPL-2.0-only

machine-y := sandbox

machdirs := $(patsubst %,arch/sandbox/mach-%/,$(machine-y))

LINUXINCLUDE :=

KBUILD_CPPFLAGS = $(patsubst %,-I$(srctree)/%include,$(machdirs)) \
		  -I$(srctree)/arch/sandbox/include

KBUILD_CPPFLAGS += -D_FILE_OFFSET_BITS=64 -include $(objtree)/include/generated/autoconf.h

KBUILD_CFLAGS := -Wall $(DEBUG_CFLAGS)

# The flags above replace those from scripts/Makefile.warn, -Werror included
ifneq ($(findstring e, $(KBUILD_EXTRA_WARN))$(CONFIG_WERROR),)
KBUILD_CFLAGS += -Werror
endif

NOSTDINC_FLAGS :=

ifeq ($(CONFIG_SANDBOX_LINUX_I386),y)
KBUILD_CFLAGS += -m32
endif

pbl-y = common.o setjmp.o
pbl-$(CONFIG_DRIVER_NET_TAP) += tap.o
pbl-$(CONFIG_MALLOC_LIBC) += libc_malloc.o
pbl-$(CONFIG_ARCH_HAS_STACK_DUMP) += unwind.o

CFLAGS_sdl.pbl.o = $(shell $(CROSS_PKG_CONFIG) sdl2 --cflags)
pbl-$(CONFIG_SDL) += sdl.o

CFLAGS_ftdi.pbl.o = $(shell $(CROSS_PKG_CONFIG) libftdi1 --cflags)
pbl-$(CONFIG_GPIO_LIBFTDI1) += ftdi.o
