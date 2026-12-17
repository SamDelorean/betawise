/* Alternative implementation of downward-audit.c for the 68000.
 * Same entry, checked binding and worker ABI. All local references are
 * PC-relative. A5 is never an address base. All flash reads are bounded.
 * The shared entry saves every register and masks interrupts before calling.
 * A0/A1 and D0..D2 are volatile. CRC preserves A1. No flash commands here.
 */
#if defined(NEO) == defined(AS)
#error Select one bus family
#endif
#ifdef NEO
#define LIMIT 0x800000
#define RAM 0x7e000
#else
#define LIMIT 0x500000
#define RAM 0x3e000
#endif
.text
#ifdef HOST_TEST
/* QEMU maps a private array in place of physical flash. Restore the
 * caller's nonvolatile registers and return the selected record for tests. */
.globl grid
grid:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    movea.l 48(%sp),%a3
    movea.l 52(%sp),%a2
#ifdef DWN4_AUTO
    lea InstalledBounds,%a1
    bsr.w check
#else
#ifdef NEO
    move.l #0x390000,%d7
#else
    move.l #0xb8000,%d7
#endif
    bsr.w load
#endif
    movea.l 56(%sp),%a0
    move.l %a4,(%a0)
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
#else
.globl RecoveryBootstrapCheck
RecoveryBootstrapCheck:
    lea InstalledBounds(%pc),%a1
#endif
#if defined(DWN4_AUTO) || !defined(HOST_TEST)
check:
    /* if (crc32(bounds, 8) != bounds->checksum) return FAILED; */
    movea.l %a1,%a0
    moveq #8,%d1
    bsr.w crc
    cmp.l 8(%a1),%d0
    bne.s badBounds

    /* D7 = end - first. A 128-byte aligned, nonempty interval has
     * room for a complete 80-byte record at its last scan position. */
    move.l (%a1),%d0
    move.l 4(%a1),%d7
    cmpi.l #0x408000,%d0
    blo.s badBounds
    cmpi.l #LIMIT,%d7
    bhi.s badBounds
    sub.l %d0,%d7
    bls.s badBounds
#ifndef HOST_TEST
    movea.l %d0,%a3
    lea RAM,%a2
#endif
    or.l %d7,%d0
    andi.w #127,%d0
    bne.s badBounds
#ifdef HOST_TEST
    bra.s load
#else
    bsr.s load
    /* Idle and error pass through to the shared entry. Only READY
     * calls the verified RAM image as worker(record, &InstalledBounds). */
    tst.l %d0
    ble.s returnStatus
    pea InstalledBounds(%pc)
    move.l %a4,-(%sp)
    jsr RAM
    addq.l #8,%sp
returnStatus:
    rts
#endif
badBounds:
    moveq #-1,%d0
    rts
#endif

/* A3 flash, A2 next RAM byte, A4 selected record or NULL, D7 span.
 * Return FAILED=-1, IDLE=0 or READY=1. No dependency on initial RAM. */
load:
    suba.l %a4,%a4
    moveq #0,%d4
scan:
    /* for (offset = 0; offset < span; offset += 128)
     *     if (tag && committed && crc32(record,74)==checksum) ... */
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

    /* A descriptor can name four legal sites. DBEQ exits on equality,
     * otherwise decrements the counter. DBcc preserves the CMP flags. */
    lea 56(%a1),%a0
    moveq #3,%d1
site:
    cmp.l (%a0)+,%d4
    dbeq %d1,site
    bne.s next
    move.l %a4,%d0
    beq.s select
    /* if (found && memcmp(found, candidate, 74)) return FAILED;
     * CMPM advances both pointers. Rewind A1 after exactly 37 words. */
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
    cmp.l %d7,%d4
    blo.s scan
    move.l %a4,%d0
    beq.s done

    /* D5 remaining bytes in the worker area. A6 points at one of
     * two 18-byte parts. D6 is the zero-extended part length. */
    lea 20(%a4),%a6
    move.w #7168,%d5
part:
    moveq #0,%d6
    move.w 16(%a6),%d6
    beq.s empty
    btst #0,%d6
    bne.s fail
    sub.w %d6,%d5
    bcs.s fail
    /* if (length > span || offset > span-length) return FAILED;
     * Explicit borrow check is required even for a valid tiny span. */
    move.l %d7,%d4
    sub.l %d6,%d4
    bcs.s fail
    moveq #0,%d3
source:
    move.l (%a6,%d3.w),%d0
    cmp.l %d4,%d0
    bhi.s fail
    /* Retry the same destination from each source in order. Byte
     * transfers permit odd source addresses. Length is already nonzero. */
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
    cmp.l 12(%a6),%d0
    beq.s verified
    addq.w #4,%d3
    cmpi.w #12,%d3
    blo.s source
fail:
    moveq #-1,%d0
    rts
verified:
    /* The CRC routine leaves A1 at the byte after the verified copy.
     * Stop at record.site (offset 56), immediately past the second part. */
    movea.l %a1,%a2
    lea 18(%a6),%a6
    lea 56(%a4),%a0
    cmpa.l %a0,%a6
    blo.s part
    bra.s ready
empty:
    /* Only the second part may be empty. The first consumes RAM. */
    cmpi.w #7168,%d5
    beq.s fail
ready:
    moveq #1,%d0
done:
    rts

/* Reflected CRC-32/ISO-HDLC. A0 input, D1.w length in 1..7168.
 * D0 starts at ~0, consumes the low byte first and returns ~crc.
 * LSR puts the outgoing low bit in carry. XOR only on carry set. */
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
