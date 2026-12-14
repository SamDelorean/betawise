/*
 * ld does not garbage collect sections with binary output format.
 * As a workaround, generate an ELF file to `objcopy` to binary.
 *
 * Memory model (Kirk Meyer's stock-toolchain ABI, betawise commit 27f0ef9,
 * m68k-elf/tests): code and constants run from ROM (the applet image, linked
 * at 0); the GOT, the relocation list, .data and .bss live in the RAM block
 * that System 3 allocates from the header's ramUsage and installs in A5
 * (linked at 0x80000000). Compiled with -msep-data, A5 is the GOT base.
 * The initial image of the RAM sections is stored in ROM after the code;
 * crt0.S copies it to A5, clears .bss and applies the fixups.
 */
OUTPUT_FORMAT(elf32-m68k)

SECTIONS
{
    . = 0x0;
    __os3k_image_base = .;
    .text : {
        KEEP(*(os3k_header))
        KEEP(*(.text.__os3k_entry))
        KEEP(*(.text.BwProcessMessage))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    }
    __os3k_ram_image = .;

    . = 0x80000000;
    .got : AT(__os3k_ram_image) {
        *(.got)
        LONG(0)
    }
    .data.reloc : AT(__os3k_ram_image + SIZEOF(.got)) {
        . += __reloc_size__;
        LONG(0)
    }
    .data : AT(__os3k_ram_image + SIZEOF(.got) + SIZEOF(.data.reloc)) {
        *(.data*)
        . = ALIGN(4);
    }
    /* Reserved GOT header words the linker always creates; unused (static). */
    .got.plt : AT(__os3k_ram_image + SIZEOF(.got) + SIZEOF(.data.reloc) + SIZEOF(.data)) {
        *(.got.plt)
    }
    __os3k_ram_init_size = . - 0x80000000;
    .bss (NOLOAD) : {
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
    }
    __os3k_bss_size = SIZEOF(.bss);
    /* 8-byte control block at the end of the RAM block: 'BWRT', A5. */
    __os3k_ram_ctl = . - 0x80000000;
    __os3k_ram_size = __os3k_ram_ctl + 8;
    .footer . : AT(__os3k_ram_image + __os3k_ram_init_size) {
        KEEP(*(os3k_footer))
    }
    __os3k_rom_size = __os3k_ram_image + __os3k_ram_init_size + 4;

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
