# Direct applet installation

Initial contract: opt in with A inside FileManager's USB screen, confirm the
restart/direct-flash notice and complete recovery setup if needed. This adds a
flat Applets storage beside RAM and public archives. Reads expose live native
images; writes accept one `.OS3KApp` per restart. System firmware and F1xx
private/archive IDs are excluded. Individual applet deletion is initially
unsupported. The name starts with the native ID so desktop replacement behavior
does not require deleting a protected installed object before an upgrade.

Incoming bytes stream directly to the qualified blank native tail. Only the
136-byte prefix and transport chunk are buffered. Header admission checks image
size/alignment, live flags, ID, callback/resource bounds, header version, applet
slots and additional A5 RAM. The initial writer accepts SDK-style images without
ROM-requested initial files (`fileCount` and `fileUsage` zero); custom applet INIT
code remains responsible for its own file allocations, as under Manager.

Signature bytes stay erased until File Manager verifies the uploaded bytes
and footer. Partial bodies are invisible to the native scanner. Compaction
can reclaim an interrupted upload when its size and extent are unambiguous.
An invalid or incomplete length can require manual cleanup.

The existing File Manager publishes one [Dwn4 descriptor](compaction-publication.md)
in its own erased reservation. The install bit selects activation with the
original physical order retained. Hash the expected native image including
the new signature and the replaced applet's cleared live bit. Freeze mutations
while the responder drains the success response. On restart, the verified
RAM worker completes those one-way writes and checks the resulting CRC
before retiring the descriptor through scratch. No activation log is kept.

The worker preserves folder order by native ID, updates the parallel RAM
tables and heap limit, invalidates bindings and requests global applet INIT.
File Manager snapshots current lengths before publication. Consent covers
loss of undo even on a later failure. The user's startup preference survives.
Open File Manager and opt into applet mode again after a restart. Self-upgrades
must advertise FMI4. This marker does not authenticate code.

See [acceptance tests](../../applets/FileManager/tests/applet-install/README.md).
