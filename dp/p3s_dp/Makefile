# Build on the container against the booted kernel's output directory:
#   make KDIR=$HOME/s21Ultra/src/wt-extdisp O=$HOME/s21Ultra/build/v103-extdisp-rescue-hs
KDIR ?= ../../src/wt-extdisp
O ?= ../../build/v103-extdisp-rescue-hs

modules:
	$(MAKE) -C $(KDIR) O=$(abspath $(O)) ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=$(CURDIR) modules
