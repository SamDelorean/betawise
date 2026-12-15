.section .entry,"ax"
.globl BootstrapEntry
BootstrapEntry:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.w %sr,-(%sp)
    ori.w #0x0700,%sr
    jsr BootstrapCheck
    tst.l %d0
    bne.s Updater
    move.w (%sp)+,%sr
    movem.l (%sp)+,%d0-%d7/%a0-%a6
#ifdef NEO
    jmp 0x46ff98
#else
    jmp 0x4fff98
#endif
Updater:
    move.w (%sp)+,%sr
    movem.l (%sp)+,%d0-%d7/%a0-%a6
Vendor:
#ifdef NEO
    jsr 0x40148e
    jsr 0x401730
#else
    jsr 0x400be0
    jsr 0x402120
#endif
    bra.s Vendor
.section .note.GNU-stack,"",@progbits
