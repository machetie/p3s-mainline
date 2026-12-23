# Build on the container against the booted kernel's output directory.
KDIR ?= ../../src/wt-merged6
O ?= ../../build/v103-merged6-hs

modules:
	$(MAKE) -C $(KDIR) O=$(abspath $(O)) ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=$(CURDIR) W=1 modules
