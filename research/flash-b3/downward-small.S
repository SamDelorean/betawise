/* Dwn4 research prototype, 68000. Only the wrapper differs in QEMU.
   Scan and load never issue flash commands. The RAM worker owns recovery.
   All offsets are relative to the first applet. END includes scratch. */
#ifdef NEO
#define BASE 0x470000
#define END 0x390000
#define TOP 0x80000
#else
#define BASE 0x408000
#define END 0xb8000
#define TOP 0x40000
#endif
.section .entry,"ax"
#ifdef HOST_TEST
/* C test ABI: grid(flash, ram, &record) */
.globl grid
grid:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    movea.l 48(%sp),%a3
    movea.l 52(%sp),%a2
    bsr.w load
    movea.l 56(%sp),%a0
    move.l %a4,(%a0)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
#else
.globl RecoveryBootstrapEntry
RecoveryBootstrapEntry:
    movem.l %d0-%d7/%a0-%a6,-(%sp)
    move.w %sr,-(%sp)
    ori.w #0x0700,%sr
    /* Saved frame and deepest loader calls must stay above the worker. */
    cmpa.l #TOP-1024+8,%sp
    blo.s RecoveryBootstrapFailed
    cmpa.l #TOP-62,%sp
    bhi.s RecoveryBootstrapFailed
    lea BASE,%a3
    lea TOP-8192,%a2
    bsr.s load
    tst.l %d0
    bmi.s RecoveryBootstrapFailed
    beq.s resume
    move.l %a4,-(%sp)
    jsr TOP-8192
    addq.l #4,%sp
    tst.l %d0
    bne.s RecoveryBootstrapFailed
resume:
    move.w (%sp)+,%sr
    movem.l (%sp)+,%d0-%d7/%a0-%a6
    .word 0x4ef9
.globl OriginalTarget
OriginalTarget:
    .long 0xffffffff
.globl RecoveryBootstrapFailed
RecoveryBootstrapFailed:
    bra.s RecoveryBootstrapFailed
#endif

/* A3 = flash base, A2 = RAM output. Return D0 = -1/0/1 for failure,
   idle, or verified worker. A4 = selected record (zero if idle). */
load:
    suba.l %a4,%a4
    moveq #0,%d4
scan:
    lea (%a3,%d4.l),%a1
    cmpi.l #0x44776e34,(%a1)
    bne.s next
#ifdef NEO
    tst.w 78(%a1)
#else
    cmpi.w #255,78(%a1)
#endif
    bne.s next
    movea.l %a1,%a0
    moveq #74,%d1
    bsr.w crc
    cmp.l 74(%a1),%d0
    bne.s next
    lea 56(%a1),%a0
    moveq #3,%d1
site:
    cmp.l (%a0)+,%d4
    dbeq %d1,site
    bne.s next
    move.l %a4,%d0
    beq.s select
    /* Both checksums passed. Still require identical bodies. */
    movea.l %a4,%a0
    moveq #36,%d1
same:
    cmpm.w (%a0)+,(%a1)+
    dbne %d1,same
    bne.s fail
    lea -74(%a1),%a1
select:
    movea.l %a1,%a4
next:
    addi.l #128,%d4
    cmpi.l #END,%d4
    blo.s scan
    move.l %a4,%d0
    beq.s done

    /* Up to two parts, each with three alternative sources. */
    lea 20(%a4),%a5
    move.w #7168,%d5
    moveq #1,%d7
part:
    moveq #0,%d6
    move.w 16(%a5),%d6
    beq.s empty
    btst #0,%d6
    bne.s fail
    sub.w %d6,%d5
    bcs.s fail
    move.l #END,%d4
    sub.l %d6,%d4
    movea.l %a5,%a6
    moveq #2,%d3
source:
    move.l (%a6)+,%d0
    cmp.l %d4,%d0
    bhi.s fail
    lea (%a3,%d0.l),%a0
    movea.l %a2,%a1
    move.w %d6,%d1
    subq.w #1,%d1
copy:
    move.b (%a0)+,(%a1)+
    dbra %d1,copy
    movea.l %a2,%a0
    move.w %d6,%d1
    bsr.s crc
    cmp.l 12(%a5),%d0
    beq.s verified
    dbra %d3,source
fail:
    moveq #-1,%d0
    rts
verified:
    movea.l %a1,%a2
    lea 18(%a5),%a5
    dbra %d7,part
    bra.s ready
empty:
    tst.w %d7
    bne.s fail
ready:
    moveq #1,%d0
done:
    rts

/* CRC32, nonempty A0[0..D1.w). Clobbers A0, D0, D1, D2 only. */
crc:
    moveq #-1,%d0
    subq.w #1,%d1
octet:
    move.b (%a0)+,%d2
    eor.b %d2,%d0
    moveq #7,%d2
bit:
    lsr.l #1,%d0
    bcc.s skip
    eori.l #0xedb88320,%d0
skip:
    dbra %d2,bit
    dbra %d1,octet
    not.l %d0
    rts
.section .note.GNU-stack,"",@progbits
