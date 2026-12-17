/* Research gate. The immutable part creates the same 62-byte frame as
 * downward-entry.S. Every replacement starts at the stack checks and
 * owns the rest of the entry, including the restore and vendor jump.
 * D0 and flags are saved before the first test. No data base or calls.
 *
 * Each 12-byte test is independent. Read the aligned activation word
 * with PC-relative MOVE (sets Z). Skip both the branch and its data if
 * any bit is still set. Otherwise branch relative to the extension word.
 * Install and verify the image and extension before clearing activation.
 * Newest first. If none is active, fall through directly into V1. */
.section .entry,"ax"
.globl Gate
Gate:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.w %sr,-(%sp)
    ori.w #0x0700,%sr
#ifdef NEO
    .rept 4
#else
    .rept 2
#endif
    move.w 1f(%pc),%d0
    bne.s 2f
    .word 0x6000,0xffff
1:  .word 0xffff
2:
    .endr
.section .note.GNU-stack,"",@progbits
