CC ?= gcc
TOOLCHAIN = ../../build/v103-rescue/toolchain/arm-gnu-toolchain-14.2.rel1-x86_64-aarch64-none-linux-gnu
CROSS_COMPILE ?= $(TOOLCHAIN)/bin/aarch64-none-linux-gnu-
CFLAGS = -O2 -Wall -Wextra
OUT = build
SRC = p3s-splash.c logo_path.h

all: $(OUT)/p3s-splash-host aarch64

logo_path.h: gen_logo.py
	python3 gen_logo.py > $@.tmp && mv $@.tmp $@

$(OUT):
	mkdir -p $@

$(OUT)/p3s-splash-host: $(SRC) | $(OUT)
	$(CC) $(CFLAGS) -o $@ p3s-splash.c -lm

$(OUT)/p3s-splash-stub: $(SRC) stub_hw.h | $(OUT)
	$(CC) $(CFLAGS) -DSPLASH_STUB -o $@ p3s-splash.c -lm

$(OUT)/test_unit: test_unit.c $(SRC) | $(OUT)
	$(CC) $(CFLAGS) -Wno-unused-function -o $@ test_unit.c -lm

# static arm64 binary, with the toolchain of packaging/make-initramfs.md
aarch64: $(OUT)/p3s-splash

$(OUT)/p3s-splash: $(SRC) | $(OUT)
	$(CROSS_COMPILE)gcc $(CFLAGS) -static -s -o $@ p3s-splash.c -lm

test: $(OUT)/test_unit $(OUT)/p3s-splash-stub $(OUT)/p3s-splash-host
	$(OUT)/test_unit
	python3 test_splash.py

previews: $(OUT)/p3s-splash-host
	./make_previews.sh

clean:
	rm -rf $(OUT)

.PHONY: all aarch64 test previews clean
