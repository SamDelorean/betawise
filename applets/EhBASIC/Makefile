OBJ = build/wrapper.o build/EhBASIC.o
TARGET = build/EhBASIC.OS3KApp

include ../../Makefile.common

build/EhBASIC.o: EhBASIC.inc

LDFLAGS += --undefined=ram_base --defsym EHB_RAM_OFF=ram_base-0x80000000
