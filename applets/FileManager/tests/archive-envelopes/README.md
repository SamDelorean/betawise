# Archive envelopes and scanner gate (prototype)

Run from `betawise/`:

```sh
python3 applets/FileManager/tests/archive-envelopes/run.py
```

Requires the existing pinned AS3000 3.01 / Neo 3.15 firmware inputs, the local
MAME build and `m68k-linux-gnu-*`. `--model` and repeated `--case` select cases.
No physical device is opened and no installable production applet is emitted.

See [findings and limitations](../../../../research/flash-b3/archive-envelopes-and-scanner-gate.md).
The RAM worker only repairs an otherwise empty gate-footer sector. It is not
a compactor, journal implementation, archive UI, or hardware-qualified recovery
routine. Do not reuse its destructive erase assumptions on an actual archive.
