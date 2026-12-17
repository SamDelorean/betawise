OBJ = FlashProbe.o Flash.o FlashWorker.o
TARGET = FlashProbe.OS3KApp

include ../../Makefile.common

$(OBJ): Flash.h Makefile

Flash.o: Flash.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -DFILE_MANAGER_FLASH_PROBE -c $< -o $@

FlashWorker.o: FlashWorker.S
	$(CC) -m68000 -c $< -o $@
