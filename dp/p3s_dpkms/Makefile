# Build on the container against the booted kernel's output directory:
#   make KDIR=$HOME/s21Ultra/src/wt-extdisp O=$HOME/s21Ultra/build/v103-extdisp-wd-hs
KDIR ?= ../../src/wt-extdisp
O ?= ../../build/v103-extdisp-wd-hs

# build ../p3s_dp first: its exports are used here
modules:
	$(MAKE) -C $(KDIR) O=$(abspath $(O)) ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=$(CURDIR) W=1 \
		KBUILD_EXTRA_SYMBOLS=$(abspath $(CURDIR)/../p3s_dp/Module.symvers) modules
