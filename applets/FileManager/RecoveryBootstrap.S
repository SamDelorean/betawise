.section .entry,"ax"
.globl RecoveryBootstrapEntry
RecoveryBootstrapEntry:
    subq.l #4,%sp
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.w %sr,-(%sp)
    ori.w #0x0700,%sr
    lea RecoveryBootstrapConfiguration(%pc),%a0
    move.l %a0,-(%sp)
    bsr.w RecoveryBootstrapCheck
    addq.l #4,%sp
    tst.l %d0
    bne.s RecoveryBootstrapFailed
    lea RecoveryBootstrapConfiguration(%pc),%a0
    move.l 8(%a0),62(%sp)
    move.w (%sp)+,%sr
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    rts
.globl RecoveryBootstrapFailed
RecoveryBootstrapFailed:
    bra.s RecoveryBootstrapFailed
.section .bootstrap.config,"a"
.globl RecoveryBootstrapConfiguration
RecoveryBootstrapConfiguration:
    .long 0x464d4230,0
    .rept 9
    .long 0xffffffff
    .endr
.section .note.GNU-stack,"",@progbits
