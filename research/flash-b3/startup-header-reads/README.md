# Retained-RAM startup header reads

## Question and correction

Does native warm startup consult applet headers before the chosen startup
applet receives control, even when the initialization markers remain valid?
Could an early recovery stage repair the cached FileManager pointer and choose
it as the startup applet instead of requiring a full scan?

**Yes to both in the controlled retained-RAM fixtures.** The previous blanket
warning was too restrictive. Header reads occur, but repairing/pruning the
cached directory can route startup around other images. This is not a proof
of recovery with invalid/lost RAM or a production FileManager relocation.

## Native cases

`run.py` boots unmodified AS3000 3.01 and Neo 3.15 firmware with two tiny live
callback applets separated by a removed extent. It waits for valid markers,
zero initialization-progress state and the native idle loop. It then sets the
selected startup ID and enters the actual native warm-start stub with masked
interrupts. Cached-startup cases preserve both markers. Reinitialization cases
invalidate only the applet-init marker, preserving the full-init marker.

Each platform selects either the first or second applet, with these variants:

1. Leave the native directory intact.
2. Retarget the chosen applet's **existing directory index** to a valid duplicate
   header/code image preinstalled outside the discovered chain, and zero all
   other ordinary directory pointers. Preserve System and the target's original
   A5/context arrays. This is controlled RAM catalog repair, not an actual
   interrupted flash movement. There is no NOR modification during the test.
3. Retarget only the selected entry, leaving other entries present.
4. Keep those other entries but supply erased-header reads through a scoped
   fixture tap. This tests startup routing around a simulated erased header;
   it is not a physical erase/interruption test.
5. Keep a complete valid directory, poison both 256-byte A5 allocations, then
   request applet reinitialization and verify their addresses and contents.
6. For the second selected index only, deliberately supply the selected ID in
   the earlier applet's header. This expected-negative case must select the
   wrong first applet, demonstrating the ambiguity of leaving torn headers.

The callback records the actual delivered message. Program-space taps observe
header and directory reads until `SETFOCUS`. Reads made by the Lua host observer
are explicitly excluded. All generated firmware/RAM and logs are disposable.

## Observations

**22/22 checks passed (2026-12-14):** 20 intended launches and two deliberately
induced wrong-target collisions. Every cached-startup case delivered `SETFOCUS`
(`19` hex) without `INIT` (`18` hex), preserving both markers. Four reinit cases
delivered INIT to both ordinary applets before focus. No warm case executed the
full scanner. The scanner observer uses its executed cookie-initialization
store, with the initial cold scan as a positive control. Merely trapping its
first opcode address gives a false positive on Neo from prefetch beyond the
preceding function's return; it is not an execution proof.

| Observed phase | AS3000 | Neo 3.15 |
| --- | --- | --- |
| Warm entry | `4C007A` | `410082` |
| Startup directory/ID selection read sites | `4C8842`, `4C884C` | `41882A`, `418834` |
| Selected callback-offset read site | `4C7C64` | `417AA4` |
| Full-init marker, preserved `0D89` | `3566` | `35F6` |
| Applet-init marker, preserved `2675` | `3568` | `35F8` |
| Startup ID word | `3556` | `35E6` |

With an intact directory, startup reads the selected header's ID (`14`), name
(`18` onward), version (`3C–3E`) and callback offset (`84–87`). When the selected
applet is second, it first reads the preceding live header's ID too. Thus valid
magic does **not** mean that all ROM header reads are bypassed. However, there
is no complete signature/size/footer walk in this warm path.

With catalog repair/pruning, both first- and second-index cases read **only
the relocated selected header**, not the original selected header or the
other ordinary applet header. The directory has a gap when the second index
is selected; that gap does not prevent finding and launching it.

Leaving other entries present also launches the intended relocated applet,
including with the other header supplied as erased bytes. **Pruning is not
an absolute startup requirement.** However, when the earlier header is given
the same ID as the intended recovery applet, the earlier entry wins. Temporary
catalog suppression avoids relying on untrusted IDs. It is not the ordinary
disable mask or a permanent flash removal flag, and requires no change to
other applets' A5 allocations or file ownership.

The duplicate-ID case was deliberately injected by the test, not observed in
vendor firmware or normal installs. It is a boundary case, not an arbitrary-code
execution threat model. Compaction can naturally leave two physical copies of
one applet, but retargeting its existing catalog entry does not itself create
two catalog entries. With a coherent unique-ID catalog, suppression is optional;
do not describe the artificial collision as proof that ordinary startup requires
disabling every other applet.

The reinit cases preserve both A5 bases. The native initialization path clears
the poisoned allocations before calling INIT. The tiny callbacks then rebuild
a saved pointer from their executing PC; the selected applet's pointer changes
to its relocated ROM address. Both end markers are valid and a file-arena RAM
canary survives. This checks normal INIT-based rebuilding, not merely manually
zeroing memory and hoping stale pointers disappear. It is not a full SDK CRT
or populated-file regression.
The cached-startup cases also assert that, without INIT, the saved ROM pointer
still points at the old image even though the callback executes at the new one.

## Implication and remaining qualification

A bootstrap can potentially preserve normal OS initialization/services while
temporarily exposing only a validated recovery applet through the retained
catalog. Flash-first placement is not established as mandatory for this case.
The bootstrap must validate the marker state, selected image and retained
context; remember/restore the startup preference and catalog; and rebuild the
ordinary directory only once the flash chain is coherent.

A small boot handoff can therefore validate retained RAM and the recovery
image, patch its existing catalog entry, temporarily set its startup ID, and
optionally suppress other catalog pointers. Store the previous startup ID and
transaction phase durably before starting compaction; bootstrap need not write
that journal itself. The recovery entry must avoid stale A5/global ROM pointers
before normal reinitialization, for example via an early applet-local dispatcher
ahead of ordinary C code. More precisely, **A5 and its allocation remain valid**
in this retained-RAM case; ROM addresses stored inside that allocation can be
stale. Stable RAM-only fields are not inherently unusable. Merely retaining the
same A5 base does not repair ROM-valued fields.

After flash repair, restore the **complete coherent catalog** and prior startup
preference, then invalidate applet-init and reset init-progress before warm
startup. Keep the full-init marker valid. Do not request global INIT while the
catalog is temporarily pruned: native initialization can treat missing entries
as removals and also recalculates A5 from the visible set. The new reinit tests
intentionally restore/keep all valid live entries before triggering INIT.

If live applets, their order, RAM requests and reserved-memory policy are all
unchanged, compaction need not move A5 bases. Changed RAM requests or a changed
live set can change them. Normal CRT INIT must still reconstruct initialized
data/relocations and reset stale state. Quiesce/save persistent applet state
before invalidating globals. Only the private applet-init/progress markers are
changed; invalidating full-init would clear the file arena.

This supports investigating the user's proposed approach rather than rejecting
it on startup-order grounds. It does not yet establish:

* Behavior after SmallROM/power-reset paths, lost RAM or invalid markers. This
  fixture enters the native main warm stub directly, as the prior restart probe.
* Preservation of populated file tables, settings or arbitrary A5 data. The
  callbacks use controlled 256-byte A5 allocations and no file services.
* Safe relocation of a real initialized FileManager. Retained RAM can contain
  absolute pointers into its old ROM image; CRT relocation fixups do not rerun
  when `INIT` is skipped. A dedicated early entry or pointer repair may still
  be required even when catalog routing works.
* Recovery during actual sector erasure, invalid headers or compaction; the
  alternate header/code copy is valid before both startups.
* Startup-service behavior with every vendor applet/library or hidden callback.
  The header-read conclusion is scoped to the traced fixtures.

## Reproduce

From `betawise/`, using the existing private ROM inputs and MAME build:

```sh
python3 research/flash-b3/startup-header-reads/run.py
```

`--model as3000` or `--model neo` selects eleven checks. The reused envelope fixture
checks pinned ROM hashes, stages private NOR/RAM, sets `-noreadconfig` and runs
MAME from its disposable directory. The driver checks unchanged NOR and emits
deduplicated PC/address/mask observations. No screenshot assertions or model
inference are used. Python compilation and `git diff --check` passed; no full
precommit checks or commit were requested/performed.
