# SPDX-License-Identifier: GPL-2.0
obj-m := passport-usbin.o

ccflags-y += -I$(src)

# Out-of-tree kernel-module build. Usage:
#   make KSRC=/path/to/linux KOUT=/path/to/build-dir
KSRC ?=
KOUT ?= $(KSRC)

all:
	$(MAKE) -C $(KSRC) O=$(KOUT) M=$(CURDIR) ARCH=arm LLVM=1 modules

clean:
	$(MAKE) -C $(KSRC) O=$(KOUT) M=$(CURDIR) ARCH=arm LLVM=1 clean
