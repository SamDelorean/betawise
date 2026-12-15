# Bootstrap installer prototype tests

See [installer qualification](../../../../research/flash-b3/bootstrap-installer.md)
for commands, prerequisites, layout and limitations. `check-catalog.py` and
`check-discovery.py` are firmware-free; `check-discovery.py --roms` checks the
three hash-qualified originals. `run.py` executes installer/reopen/warm boot and
partial-publication/refusal cases on disposable AS3000 and Neo NOR.

These tests never open physical USB devices or program real flash. Activation
cuts differ from archive recovery: an intermediate hook operand may require
manual vendor service. The existing recovery vendor suite checks that separate
path; do not label it automatic installer recovery.
