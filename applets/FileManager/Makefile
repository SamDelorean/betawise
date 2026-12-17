# Keep objects, generated flash code and compiler stamps separate per family.
ifeq ($(PLATFORM),)
include ../../Makefile.common
.PHONY: as3000 neo
all: as3000 neo
as3000 neo:
	+$(MAKE) PLATFORM=$@ all
else
ifeq ($(PLATFORM),as3000)
OUT := build/as3000
HW := 1
SUFFIX := -AS3000
else ifeq ($(PLATFORM),neo)
OUT := build/neo
HW := 2
SUFFIX := -Neo
else
$(error Unknown File Manager platform $(PLATFORM))
endif
OS3K_MODE_DIR := $(OUT)
CPPFLAGS += -DFM_HARDWARE=$(HW)

OBJ = $(OUT)/FileManager.o $(OUT)/Space.o $(OUT)/AppletWalk.o $(OUT)/Flash.o $(OUT)/FlashWorker.o \
      $(OUT)/ArchiveRecord.o $(OUT)/ArchiveCodec.o $(OUT)/ArchiveInflate.o $(OUT)/ArchiveStore.o $(OUT)/ArchiveFiles.o $(OUT)/ArchiveService.o $(OUT)/AppletInstall.o $(OUT)/ArchiveUsb.o $(OUT)/ArchiveUI.o $(OUT)/DwnPrefix.o $(OUT)/Compaction.o \
      $(OUT)/FlashEngine.o $(OUT)/FlashCatalog.o $(OUT)/FirmwareDiscovery.o $(OUT)/BootstrapInstall.o \
      $(OUT)/UsbLayout.o $(OUT)/Usb.o $(OUT)/UsbNeo.o $(OUT)/UsbUpload.o $(OUT)/Mtp.o $(OUT)/UsbFiles.o $(OUT)/UsbText.o
TARGET = $(OUT)/FileManager$(SUFFIX).OS3KApp

include ../../Makefile.common

$(OUT)/%.o: %.c $(OS3K_GENERATED_HEADERS) $(OS3K_COMPILER_STAMP)
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OS3K_DEPFLAGS) -c $< -o $@

$(OBJ): Flash.h Makefile
$(OUT)/FileManager.o $(OUT)/Space.o: Usb.h Space.h UsbFiles.h UsbLayout.h
$(OUT)/Space.o $(OUT)/AppletWalk.o: AppletWalk.h
$(OUT)/UsbLayout.o $(OUT)/Usb.o $(OUT)/UsbNeo.o $(OUT)/UsbUpload.o $(OUT)/Mtp.o $(OUT)/UsbFiles.o $(OUT)/UsbText.o: UsbLayout.h AppletWalk.h Usb.h UsbNeo.h UsbUpload.h Mtp.h UsbFiles.h UsbText.h

$(OUT)/UsbNeo.o: Usb1161.h

$(OUT)/FlashWorker.o: FlashWorker.S
	@mkdir -p $(@D)
	$(CC) -m68000 -c $< -o $@

$(OUT)/FlashBlob.h: build-flash-worker.py FlashEngineWorker.c Platform.h FlashEngine.h $(OS3K_COMPILER_STAMP)
	python3 build-flash-worker.py $(OUT) --hardware $(HW)

$(OUT)/FlashEngine.o: FlashEngine.c FlashEngine.h $(OUT)/FlashBlob.h
$(OUT)/FlashEngine.o: CFLAGS += -I$(OUT)

DWN = ../../research/flash-b3
$(OUT)/BootstrapBlob.h $(OUT)/DwnPrefix.bin &: build-dwn4.py DwnWorker.c Dwn4.h FlashEngineWorker.c Platform.h FlashEngine.h $(wildcard $(DWN)/downward-*.S $(DWN)/downward-*.c) $(OS3K_COMPILER_STAMP)
	python3 build-dwn4.py $(OUT) --hardware $(HW)

$(OUT)/DwnPrefix.o: DwnPrefix.S $(OUT)/DwnPrefix.bin
	$(CC) -Wa,-I$(OUT) -m68000 -c $< -o $@

$(OUT)/BootstrapInstall.o: BootstrapInstall.c BootstrapInstall.h $(OUT)/BootstrapBlob.h
$(OUT)/BootstrapInstall.o: CFLAGS += -I$(OUT)
$(OUT)/FlashCatalog.o: FlashCatalog.h FlashEngine.h
$(OUT)/FirmwareDiscovery.o: FirmwareDiscovery.h BootstrapInstall.h AppletWalk.h

$(OUT)/ArchiveRecord.o: ArchiveRecord.h UsbFiles.h
$(OUT)/ArchiveStore.o: ArchiveStore.h ArchiveRecord.h AppletWalk.h FlashEngine.h UsbFiles.h
$(OUT)/ArchiveFiles.o: ArchiveFiles.h ArchiveStore.h UsbFiles.h UsbText.h
$(OUT)/ArchiveService.o: UsbLayout.h ArchiveService.h BootstrapInstall.h FlashCatalog.h UsbFiles.h

$(OUT)/ArchiveUI.o: ArchiveUI.h ArchiveService.h ArchiveFiles.h

$(OUT)/ArchiveCodec.o $(OUT)/ArchiveInflate.o: ArchiveCodec.h ArchiveRecord.h UsbFiles.h
$(OUT)/ArchiveCodec.o $(OUT)/ArchiveInflate.o: CFLAGS += -fstack-usage
$(OUT)/ArchiveRecord.o $(OUT)/ArchiveStore.o $(OUT)/ArchiveFiles.o: ArchiveCodec.h

$(OUT)/Compaction.o: Compaction.h Dwn4.h ArchiveFiles.h ArchiveCodec.h

$(OUT)/ArchiveUsb.o: AppletInstall.h ArchiveUsb.h ArchiveService.h ArchiveRecord.h AppletWalk.h
$(OUT)/Mtp.o: ArchiveUsb.h

$(OUT)/AppletInstall.o: AppletInstall.h Compaction.h Dwn4.h UsbFiles.h

$(OUT)/Mtp.o $(OUT)/FileManager.o: AppletInstall.h

endif
