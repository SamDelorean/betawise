/* Research-only persistent widget/scanner pre/post observer.
 * Public A-line opcodes only; no native addresses, A5 assumptions or C calls.
 * Nested calls are retained, not suppressed. Bounded trace, no allocator.
 */
.text
.balign 2
.globl observer, observer_state, observer_events
observer:
 lea -4(%sp),%sp
 move.w %sr,-(%sp)
 movem.l %d0-%d3/%a0-%a2,-(%sp)
 lea observer_state(%pc),%a1
 move.l (%a1),30(%sp)
 movea.l 36(%sp),%a0
 moveq #0,%d0
 move.w (%a0),%d0
 cmpi.w #0xa2c0,%d0 /* TextEditorHandleMessage, slot 176 */
 beq.s .Ltarget
 cmpi.w #0xa2d0,%d0
 beq.s .Ltarget
 cmpi.w #0xa2d4,%d0
 bne .Lchain
.Ltarget:
 move.l 4(%a1),%d1
 cmpi.l #16,%d1
 bcc .Loverflow
 move.l 8(%a1),%d2
 cmpi.l #496,%d2 /* reserve room for pending returns */
 bcc .Loverflow
 lsl.l #4,%d1
 lea 32(%a1,%d1.l),%a2
 move.l 40(%sp),(%a2)
 lea observer_events(%pc),%a0
 lsl.l #5,%d2
 adda.l %d2,%a0
 move.l %a0,4(%a2)
 move.l %d0,(%a0)
 clr.l 4(%a0)
 move.l 4(%a1),8(%a0)
 move.l 44(%sp),12(%a0)
 move.l 48(%sp),16(%a0)
 move.l 52(%sp),20(%a0)
 move.l 56(%sp),24(%a0)
 clr.l 28(%a0)
 addq.l #1,4(%a1)
 addq.l #1,8(%a1)
 lea .Lafter(%pc),%a0
 move.l %a0,40(%sp)
 /* Test-only optional nested zero-delete; normally disabled. */
 tst.l 16(%a1)
 beq .Lchain
 cmpi.w #0xa2d4,%d0
 bne .Lchain
 cmpi.l #1,4(%a1)
 bne .Lchain
 movea.l 44(%sp),%a0
 movea.l (%a0),%a2
 cmpi.w #1,(%a2)
 bne .Lchain
 tst.w 74(%a2)
 bne .Lchain
 pea 1.w
 pea 1.w
 pea 1.w
 clr.l -(%sp)
 move.l %a0,-(%sp)
 bsr .Ltest_delete
 lea 20(%sp),%sp
 bra.s .Lchain
.Loverflow:
 addq.l #1,12(%a1)
.Lchain:
 movem.l (%sp)+,%d0-%d3/%a0-%a2
 move.w (%sp)+,%sr
 rts
.Lafter:
 lea -4(%sp),%sp
 move.w %sr,-(%sp)
 movem.l %d0-%d3/%a0-%a2,-(%sp)
 lea observer_state(%pc),%a1
 subq.l #1,4(%a1)
 move.l 4(%a1),%d1
 lsl.l #4,%d1
 lea 32(%a1,%d1.l),%a2
 move.l (%a2),30(%sp)
 movea.l 4(%a2),%a0
 lea observer_events(%pc),%a2
 move.l 8(%a1),%d1
 lsl.l #5,%d1
 adda.l %d1,%a2
 move.l (%a0)+,(%a2)+
 move.l #1,(%a2)+
 addq.l #4,%a0
 moveq #4,%d1
.Lcopy:
 move.l (%a0)+,(%a2)+
 dbra %d1,.Lcopy
 move.l %d0,(%a2)
 addq.l #1,8(%a1)
 movem.l (%sp)+,%d0-%d3/%a0-%a2
 move.w (%sp)+,%sr
 rts
.Ltest_delete:
 .word 0xa2d0
 rts
.balign 4
observer_state:
 /* next handler, depth, event count, overflow, reserved; 16 frames */
 .space 32+16*16
observer_events:
 /* 512 x 32 bytes: opcode, phase, depth, arg1..4, result */
 .space 512*32
.section .note.GNU-stack,"",@progbits
