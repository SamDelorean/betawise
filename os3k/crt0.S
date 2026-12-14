| SmartApplet entry point and RAM loader for the stock-toolchain ABI.
|
| Follows Kirk Meyer's loader (m68k-elf/tests/crt0.S, betawise commit
| 27f0ef9), completed with the steps that commit lists as missing: copy the
| GOT/.data image from ROM to RAM and clear .bss. System 3 owns A5 and points
| it at the applet's RAM block (header ramUsage) before every message; with
| -msep-data A5 is also the GOT base.
|
| The RAM block is initialized on MSG_INIT, or on any message if it has not
| been initialized for the current A5 (control block 'BWRT' + A5 at its end).
| Then the message goes to BwProcessMessage(message, param, status).

    .equ    MSG_INIT, 0x18
    .equ    CTL_MAGIC, 0x42575254           | 'BWRT'

    .section .text.__os3k_entry,"ax"
    .global __os3k_entry
__os3k_entry:
    cmpi.l  #MSG_INIT, 4(%sp)
    beq.s   .L_init
    move.l  %a5, %d0
    add.l   #__os3k_ram_ctl, %d0
    movea.l %d0, %a0
    cmpi.l  #CTL_MAGIC, (%a0)+
    bne.s   .L_init
    cmpa.l  (%a0), %a5
    beq.s   .L_ready
.L_init:
    move.l  %a6, -(%sp)

    | Copy the RAM image (GOT, relocation list, .data) from ROM to A5.
    lea     (__os3k_ram_image, %pc), %a0
    movea.l %a5, %a1
    move.l  #__os3k_ram_init_size, %d0
    lsr.l   #2, %d0
    bra.s   2f
1:  move.l  (%a0)+, (%a1)+
2:  subq.l  #1, %d0
    bcc.s   1b

    | Clear .bss.
    move.l  #__os3k_bss_size, %d0
    lsr.l   #2, %d0
    bra.s   4f
3:  clr.l   (%a1)+
4:  subq.l  #1, %d0
    bcc.s   3b

    | Begin of Neo loader (Kirk Meyer).
    lea     (__os3k_image_base, %pc), %a6

    move.l  %a5, %a0
.L_got_loop:
    move.l  (%a0), %d0
    beq     .L_got_done
    bsr     .L_do_fixup
    move.l  %d0, (%a0)+
    bne     .L_got_loop
.L_got_done:
    addq    #4, %a0

.L_rela_loop:
    move.l  (%a0)+, %d0
    bsr     .L_do_fixup
    beq     .L_rela_done
    move.l  %d0, %a1
    move.l  (%a1), %d0
    bsr     .L_do_fixup
    move.l  %d0, (%a1)
    bra     .L_rela_loop
.L_rela_done:

    | Mark the block as initialized for this A5.
    move.l  %a5, %d0
    add.l   #__os3k_ram_ctl, %d0
    movea.l %d0, %a0
    move.l  #CTL_MAGIC, (%a0)+
    move.l  %a5, (%a0)

    move.l  (%sp)+, %a6
.L_ready:
    jmp     (BwProcessMessage, %pc)

.L_do_fixup:
    tst.l   %d0
    beq     .L_do_fixup_done
    bmi     .L_do_fixup_ram
    add.l   %a6, %d0
    bra     .L_do_fixup_done
.L_do_fixup_ram:
    bclr.l  #31, %d0
    add.l   %a5, %d0
.L_do_fixup_done:
    rts
