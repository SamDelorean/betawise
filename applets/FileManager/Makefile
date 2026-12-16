OBJ = build/FileManager.o build/Space.o build/AppletWalk.o build/Flash.o build/FlashWorker.o \
      build/ArchiveRecord.o build/ArchiveCodec.o build/ArchiveStore.o build/ArchiveFiles.o build/ArchiveService.o build/AppletInstall.o build/ArchiveUsb.o build/ArchiveUI.o build/ArchiveJournal.o build/ArchiveReceipt.o build/Recovery.o build/Compaction.o \
      build/FlashEngine.o build/FlashCatalog.o build/FirmwareDiscovery.o build/BootstrapInstall.o \
      build/UsbLayout.o build/Usb.o build/UsbNeo.o build/UsbUpload.o build/Mtp.o build/UsbFiles.o build/UsbText.o
TARGET = build/FileManager.OS3KApp

include ../../Makefile.common

$(OBJ): Flash.h Makefile
build/FileManager.o build/Space.o: Usb.h Space.h UsbFiles.h UsbLayout.h
build/Space.o build/AppletWalk.o: AppletWalk.h
build/UsbLayout.o build/Usb.o build/UsbNeo.o build/UsbUpload.o build/Mtp.o build/UsbFiles.o build/UsbText.o: UsbLayout.h AppletWalk.h Usb.h UsbNeo.h UsbUpload.h Mtp.h UsbFiles.h UsbText.h

build/UsbNeo.o: Usb1161.h

build/FlashWorker.o: FlashWorker.S
	$(CC) -m68000 -c $< -o $@

build/FlashBlob.h: build-flash-worker.py FlashEngineWorker.c FlashEngine.h $(OS3K_COMPILER_STAMP)
	python3 build-flash-worker.py build

build/FlashEngine.o: FlashEngine.c FlashEngine.h build/FlashBlob.h
build/FlashEngine.o: CFLAGS += -Ibuild

build/BootstrapBlob.h: build-bootstrap.py RecoveryBootstrap.c RecoveryBootstrap.S RecoveryBootstrap.h Recovery.c Recovery.h $(OS3K_COMPILER_STAMP)
	python3 build-bootstrap.py build

build/BootstrapInstall.o: BootstrapInstall.c BootstrapInstall.h build/BootstrapBlob.h
build/BootstrapInstall.o: CFLAGS += -Ibuild
build/FlashCatalog.o: FlashCatalog.h FlashEngine.h
build/FirmwareDiscovery.o: FirmwareDiscovery.h BootstrapInstall.h AppletWalk.h

build/ArchiveRecord.o: ArchiveRecord.h UsbFiles.h
build/ArchiveStore.o: ArchiveStore.h ArchiveRecord.h AppletWalk.h FlashEngine.h UsbFiles.h
build/ArchiveFiles.o: ArchiveFiles.h ArchiveStore.h UsbFiles.h
build/ArchiveService.o: UsbLayout.h ArchiveService.h BootstrapInstall.h FlashCatalog.h UsbFiles.h

build/ArchiveUI.o: ArchiveUI.h ArchiveService.h ArchiveFiles.h

build/ArchiveCodec.o: ArchiveCodec.h ArchiveRecord.h UsbFiles.h
build/ArchiveCodec.o: CFLAGS += -fstack-usage
build/ArchiveRecord.o build/ArchiveStore.o build/ArchiveFiles.o: ArchiveCodec.h

build/RecoveryBlob.h: build-recovery.py build-flash-worker.py Recovery.c Recovery.h RecoveryDisplay.c RecoveryDisplay.h FlashEngine.c FlashEngineWorker.c FlashEngine.h $(OS3K_COMPILER_STAMP)
	python3 build-recovery.py build/recovery
	cp build/recovery/RecoveryBlob.h $@

build/ArchiveJournal.o: ArchiveJournal.h ArchiveReceipt.h Recovery.h build/RecoveryBlob.h
build/ArchiveJournal.o: CFLAGS += -Ibuild
build/ArchiveReceipt.o: ArchiveReceipt.h ArchiveRecord.h UsbFiles.h
build/Recovery.o: Recovery.h RecoveryDisplay.h
build/Recovery.o: CFLAGS += -DRECOVERY_VALIDATION_ONLY
build/ArchiveService.o: ArchiveJournal.h

build/Compaction.o: Compaction.h ArchiveJournal.h ArchiveFiles.h ArchiveCodec.h

build/ArchiveUsb.o: ArchiveUsb.h ArchiveService.h ArchiveRecord.h AppletWalk.h
build/Mtp.o: ArchiveUsb.h

build/AppletInstall.o: AppletInstall.h Compaction.h ArchiveJournal.h UsbFiles.h

build/Mtp.o build/FileManager.o: AppletInstall.h
