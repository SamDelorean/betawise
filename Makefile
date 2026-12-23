SUBDIRS = os3k fonts applets
# The repository-wide cleaner covers applets, tests and research together.
CLEAN_SUBDIRS =

include Makefile.common

fonts applets: os3k
applets: fonts
applets: private export BETAWISE_FONTS_READY := 1

.PHONY: clean-research
clean-research:
	+$(MAKE) -C tests clean-research

.PHONY: submodules toolchain check
# OS3K uses only direct dependencies; upstream port SDKs are unnecessary.
submodules:
	git -c submodule.recurse=false submodule update --init

toolchain:
	./toolchain/build.sh all

# Shared local/GitHub CI entry point; toolchain and submodules are prerequisites.
check: os3k
	CROSS_COMPILE="$(CROSS_COMPILE)" python3 tests/console/check-link.py
	bash tests/console/check.sh
	python3 tests/toolchain/check.py --prefix "$(CROSS_COMPILE)"
	python3 tests/toolchain/syscall-abi.py --prefix "$(CROSS_COMPILE)"
	python3 tests/toolchain/audit_runtime.py --prefix "$(CROSS_COMPILE)"
	$(MAKE) -C tests/qemu check
	python3 -m unittest discover -s tests/cleanup -p 'test_*.py'
	python3 tests/test-archived-sources.py
	python3 tests/check-doc-links.py
	python3 tests/check-applet-ids.py
	python3 tests/check-fortify.py
	python3 -m unittest discover -s tests/fonts -p 'test_*.py'
	python3 -m unittest discover -s tests/mame/asneo -p 'test_*.py'
	python3 tests/ui/check-small-list.py
	python3 tests/ui/check-styled-text.py
	python3 tests/dana/check-screen.py
	python3 applets/FileManager/tests/flash-engine/check.py
	python3 applets/FileManager/tests/recovery/check.py
	python3 research/flash-b3/check-downward-pic.py
	python3 research/flash-b3/check-downward-crc.py
	python3 research/flash-b3/check-downward-bounds.py
	python3 applets/FileManager/tests/recovery/check-cuts.py
	python3 applets/FileManager/tests/installer/check-discovery.py
	python3 applets/FileManager/tests/archive/check.py
	python3 applets/FileManager/tests/check-space.py
	python3 applets/FileManager/tests/check-applet-walk.py
	python3 applets/FileManager/tests/check-usb.py
	FILE_MANAGER_PACKET_SIZE=64 python3 applets/FileManager/tests/check-usb.py
	+$(MAKE) all
	python3 research/flash-b3/size-dwn4.py
	CROSS_COMPILE="$(CROSS_COMPILE)" python3 tests/fonts/check_minimal_fonts.py
	python3 tests/toolchain/check-images.py
	+$(MAKE) -C applets/Fizmo check

# Private-ROM integration is separate from firmware-free GitHub CI.
.PHONY: check-emu check-all
check-emu:
	python3 tests/check-emulators.py $(EMU_ARGS)
	python3 applets/FileManager/tests/installer/vendor.py
	python3 applets/FileManager/tests/installer/check-discovery.py --roms
	python3 applets/FileManager/tests/installer/check-neo-boot.py

check-all: check
	+$(MAKE) check-emu

.PHONY: clean-generated
clean: clean-generated
clean-generated:
	python3 tests/clean.py

.PHONY: optimize-size
optimize-size: all
	python3 research/optimize-size.py $(SIZE_ARGS)
