# Private FileManager flash engine acceptance

The worker is copied into a stack buffer. Its build rejects external helpers,
absolute code relocations and writable globals. Geometry and explicit ownership
are caller-supplied capabilities; erased bytes do not establish ownership.
There is no installer, automatic device selection or physical-device write in
these tests. The older FileManager flash interface remains inert.

Run `python3 check.py` here for host tests of command sequences and sector geometry. They cover
Intel and AMD command sets with byte, word and paired-byte buses; odd source and
destination addresses; unchanged data; forbidden 0-to-1 writes; delayed ready,
terminal errors, stuck busy, array-mode restoration, SR and CSA restoration;
asymmetric bottom/top boot maps, including the old 96 KiB Micron sector; and
ownership/overflow rejection. A soft polling budget reports lateness only after
completion. A stuck device must remain in RAM, with interrupts masked.

Run `python3 run.py` for native MAME acceptance using the pinned private AS3000
and Neo 3.15 packages listed in [NativeFixture.py](NativeFixture.py). Build MAME in the
workspace first. Each model boots its actual firmware with two marker applets
and a removed envelope, then executes a disposable RAM driver against the native
NOR model. Tests verify device IDs, odd 257-byte programming, unchanged retry,
whole-request bit preflight, source/range/sector rejection, sector erase, and
SR/CSA restoration. Taps assert RAM execution, masked interrupts and permitted
command addresses. The entire resulting flash image must equal its initial
image. No screenshots or existing sessions are used. All outputs are temporary.

The native profiles are Micron MT28F008B3 (x8, 128 KiB main sectors) and ST
M29W320EB (x16, 64 KiB main sectors). Host coverage does not prove electrical
behavior, brownout behavior, or other physical chip revisions. Interruption and
transaction recovery are the next layer's responsibility.
