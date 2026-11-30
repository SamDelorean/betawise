/* Research-only transparent OS3K A-line observer. No ROM/table addresses.
 * Relocatable within RAM. The harness installs/restores architectural vector 10.
 * OS3K's six-byte-frame removal + ordinary RTS ABI is qualified by the probe.
 * Does not record undo, alter API arguments, or enable native editor tools. */
.text
.balign 2
.globl observer, observer_state
observer:
 lea -4(%sp),%sp
 move.w %sr,-(%sp)
 movem.l %d0-%d1/%a0-%a1,-(%sp)
 lea observer_state(%pc),%a1
 move.l (%a1),18(%sp)
 movea.l 24(%sp),%a0
 move.w (%a0),%d0
 cmpi.w #0xa2d0,%d0
 beq.s .Ltarget
 cmpi.w #0xa2d4,%d0
 bne.s .Lchain
.Ltarget:
 tst.l 12(%a1)
 bne.s .Lnested
 addq.l #1,4(%a1)
 move.l #1,12(%a1)
 move.l 28(%sp),16(%a1)
 move.l 32(%sp),20(%a1)
 lea .Lafter(%pc),%a0
 move.l %a0,28(%sp)
 /* Exercise recursion suppression with a zero-byte delete through the same
  * public scanner ABI. The unhooked comparison checks this is observational. */
 tst.l 28(%a1)
 beq.s .Lchain
 movea.l 20(%a1),%a0
 movea.l (%a0),%a0
 cmpi.w #1,(%a0) /* Only inject on the fixture's valid file. */
 bne.s .Lchain
 tst.w 74(%a0)
 bne.s .Lchain
 movea.l 20(%a1),%a0
 pea 1.w
 pea 1.w
 pea 1.w
 clr.l -(%sp)
 move.l %a0,-(%sp)
 bsr.s .Lzero_delete
 lea 20(%sp),%sp
 bra.s .Lchain
.Lnested:
 addq.l #1,24(%a1)
.Lchain:
 movem.l (%sp)+,%d0-%d1/%a0-%a1
 move.w (%sp)+,%sr
 rts
.Lafter:
 lea -4(%sp),%sp
 move.w %sr,-(%sp)
 movem.l %d0-%d1/%a0-%a1,-(%sp)
 lea observer_state(%pc),%a1
 move.l 16(%a1),18(%sp)
 move.l %d0,32(%a1)
 addq.l #1,8(%a1)
 clr.l 12(%a1)
 movem.l (%sp)+,%d0-%d1/%a0-%a1
 move.w (%sp)+,%sr
 rts
.Lzero_delete:
 .word 0xa2d0
 rts
.balign 4
observer_state:
 /* old vector, entries, returns, active, saved return, scan pointer,
  * suppressed nested entries, inject-nested flag, last result */
 .space 36
.section .note.GNU-stack,"",@progbits
