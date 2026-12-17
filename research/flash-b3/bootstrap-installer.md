# SmallROM installation

Dwn4 is the only supported format. File Manager discovers the native hook,
RAM tables, flash geometry and applet bounds before offering setup. A
disconnected vendor segment is never scratch. No SmallROM erase is allowed.
An occupied or incompatible installation fails closed. The [early Neo
layout](mixed-neo.md) preserves the System entry in the final erase sector.

The immutable tail contains a gate, three 380-byte slots on AS3000 or five
372-byte slots on Neo, a trampoline, a 64-byte hardware binding and a
32-byte installation receipt. Counts include the initial version. The receipt
identifies gate ABI 4. Each slot ends in its release and CRC. A matching
release must also match the patched code. Refuse downgrades and exhaustion.

Install and verify the receipt, gate, first slot, trampoline and binding before
programming the original JSR operand. Each later replacement has a dedicated
16-bit PC-relative displacement and activation word. Read back the slot and
displacement before programming the activation word to zero. A nonzero word
skips that replacement. Newest wins. No earlier slot needs rewriting.

Setup warns about permanent changes and loss of power. The provisional
3,700 mV floor and valid ADC samples are admission checks, not proof of
adequate programming voltage. Disable automatic power-off around setup,
restore the previous policy on return and check power again just before
activation. RAM flash calls mask interrupts. A physical switch can still cut
power. The initial vendor operand spans multiple programming units. Loss of
power in that window can prevent boot and require manual service.

See [Dwn4 compaction](compaction-publication.md),
[power behavior](shutdown-and-interrupts.md) and
[installer checks](../../applets/FileManager/tests/installer/README.md).
