OBJ = build/FileManager.o build/Flash.o build/FlashWorker.o \
      build/FlashEngine.o \
      build/Usb.o build/UsbNeo.o build/UsbUpload.o build/Mtp.o build/UsbFiles.o build/UsbText.o
TARGET = build/FileManager.OS3KApp

include ../../Makefile.common

$(OBJ): Flash.h Makefile
build/FileManager.o: Usb.h
build/Usb.o build/UsbNeo.o build/UsbUpload.o build/Mtp.o build/UsbFiles.o build/UsbText.o: Usb.h UsbNeo.h UsbUpload.h Mtp.h UsbFiles.h UsbText.h

build/FlashWorker.o: FlashWorker.S
	$(CC) -m68000 -c $< -o $@

build/FlashBlob.h: build-flash-worker.py FlashEngineWorker.c FlashEngine.h $(OS3K_COMPILER_STAMP)
	python3 build-flash-worker.py build

build/FlashEngine.o: FlashEngine.c FlashEngine.h build/FlashBlob.h
build/FlashEngine.o: CFLAGS += -Ibuild
