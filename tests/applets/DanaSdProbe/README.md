# DanaSdProbe — OS3K Dana SD services

Regression probe for the OS3K Dana hardware services declared in
`os3k/dana.h` (see [`docs/dana-sd-services.md`](../../../docs/dana-sd-services.md)).
It is not a System 3 ABI probe: these services exist only on OS3K Dana.

Trigger: `Ctrl+Cmd+D`.

## Expected observations

| Machine | Home screen | After `Ctrl+Cmd+D` |
| --- | --- | --- |
| OS3K Dana, card with files | `OS3K Dana detected` | `API v1  mount=0`; entry counts of the root and of `backup`; first root file with size; `read=8` and its first bytes |
| OS3K Dana, no card | `OS3K Dana detected` | `API v1  mount=-5` |
| AS3000 / NEO / NEO2 | `Not OS3K Dana` | `Not OS3K Dana`, `trap #8 not called`, `DanaSdMount() = -1` |

The NEO row is the hardware-guard regression: the applet must never execute
`trap #8` on a machine without the OS3K Dana signature.

Record which rows were actually run (emulator or hardware); a specification is
not a result.

Build from this directory with `make`.
