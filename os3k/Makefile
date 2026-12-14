INT = version.h
OBJ = crt0.o os3k.o syscall.o dana.o
TARGET = libos3k.a

include ../Makefile.common

os3k.o: version.h

version.h: versiongen.py
	./versiongen.py > version.h

crt0.o: crt0.S
	$(CC) -c crt0.S -o crt0.o
