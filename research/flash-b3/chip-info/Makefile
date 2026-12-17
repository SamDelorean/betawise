.DEFAULT_GOAL := all
ROOT := ../../..
include $(ROOT)/toolchain/config.mk
all: build/CachedChipId.bin
build/CachedChipId.o: CachedChipId.S
	mkdir -p build
	$(CROSS_COMPILE)gcc -m68000 -c $< -o $@
build/CachedChipId.bin: build/CachedChipId.o
	$(CROSS_COMPILE)objcopy -O binary -j .text.CachedChipId $< $@
clean:
	rm -rf build
.PHONY: all clean
