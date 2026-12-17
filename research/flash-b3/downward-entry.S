/* Dwn4 disposable boot fixture. The family build also carries the checked
   scan range. Neither build pins a File Manager version. */
.section .entry,"ax"
.globl RecoveryBootstrapEntry
RecoveryBootstrapEntry:
#ifndef SHARED_FRAME
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.w %sr,-(%sp)
    ori.w #0x0700,%sr
#endif
#ifdef AUDIT
/* Require the saved frame to lie in the top 256 bytes, leaving at least
   768 bytes of the reserved stack below it. Native supervisor SP assumed. */
#ifdef NEO
#define TOP 0x80000
#else
#define TOP 0x40000
#endif
    cmpa.l #TOP-256,%sp
    blo.s RecoveryBootstrapFailed
    cmpa.l #TOP-62,%sp
    bhi.s RecoveryBootstrapFailed
#endif
    bsr.w RecoveryBootstrapCheck
    tst.l %d0
    bne.s RecoveryBootstrapFailed
    move.w (%sp)+,%sr
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    .word 0x4ef9
.globl OriginalTarget
OriginalTarget:
    .long 0xffffffff
.globl RecoveryBootstrapFailed
RecoveryBootstrapFailed:
    bra.s RecoveryBootstrapFailed
#ifdef DWN4_AUTO
/* Filled and read back before hook publication. Relative to this image. */
.globl InstalledBounds
InstalledBounds:
    .long 0xffffffff,0xffffffff,0xffffffff
#endif
.section .note.GNU-stack,"",@progbits
