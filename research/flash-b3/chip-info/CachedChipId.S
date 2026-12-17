/* Neo 2013 System 3.15 only: read the ID word cached by its boot query.
 * No flash command, ROM call, interrupt change or memory write.
 * D0 is zero-extended; the normal 68000 MOVE condition codes are clobbered.
 */
.section .text.CachedChipId,"ax",@progbits
.global CachedChipId
CachedChipId:
    moveq #0,%d0
    move.w 0x09b0.w,%d0
    rts
.section .note.GNU-stack,"",@progbits
