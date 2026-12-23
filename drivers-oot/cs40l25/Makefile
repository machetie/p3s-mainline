# SPDX-License-Identifier: GPL-2.0
# make KDIR=<merged6 source> O=<merged6 build dir>
KDIR ?= $(HOME)/s21Ultra/src/wt-merged6
O ?= $(HOME)/s21Ultra/build/v103-merged6-hs

all clean:
	$(MAKE) -C $(KDIR) O=$(O) ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=$(CURDIR) $(if $(filter clean,$@),clean,modules)
