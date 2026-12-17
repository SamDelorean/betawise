# FileManager interruption and re-entry

Investigation and implementation, 2026-12-12.

Current upload policy supersedes the earlier staging proposal: a destination is
created/replaced directly, reserved bytes remain outside logical length until
success, and interrupted uploads remain empty files. There is no upload journal.
USB ownership guards remain independent of this basic file contract. Sources are the original ROMs
pinned by [the ABI inventory](../abi-audit/rom-inventory.json), the current
applet sources, and disposable emulator tests. No firmware patch or flash write
is involved.

## Power and startup policy

An On/Off press is not a dependable applet message. The user's AS3000 RAM
experiment was interrupted even at IPL7 and returned in AlphaWord. That test
was not USB-powered; Neo and USB-powered physical behavior remain unqualified.
See [the power-path investigation](../flash-b3/shutdown-and-interrupts.md).
`MSG_KILLFOCUS` is useful for ordinary switching, but cannot be the only cleanup
path. Disabling automatic off does not disable the physical switch.

### Startup selection correction

The startup SmartApplet **is configurable**. The Neo 2 user manual, printed
page 75 (workspace `Ghidra/Alphasmart Neo/User_Guide/neo2usermanual.pdf`), says
select the applet in the Applets screen and press **Ctrl+Applets** to toggle
its startup asterisk. With no selection, power-on opens the Applets list.
The earlier claim that startup always selects A000 was incorrect.

The A000 lookups at AS3000 4C79EC and Neo 41776C are a separate AlphaWord-specific
initialization branch. On Neo, valid retained RAM bypasses that branch at
417454 -> 4178EE. They do not establish the startup-selection policy.

| Reviewed ROM | Startup applet ID word | System setting write | Read |
| --- | --- | --- | --- |
| AS3000 3.01 | 3556 | 4C076C stores the input word | 4C051A |
| Neo 3.15 | 35E6 | 41077C stores the input word | 41050C |

The native setting ID is 400E; the value record has type 8002 and two bytes.
FFFF means no startup applet. Neo's selector 41880A and foreground entry
417914 resolve the stored header ID against installed/enabled applets. A000
is the shipped default, not an immutable target. `AppletSelectContext` is
still unrelated to this preference.

There is no dedicated typed startup setter in the current SDK. More narrowly,
public `AppletSendMessage` rejects **index zero** at Neo 439C74–439C9E, so it
cannot simply dispatch system settings to that index. The new probe confirms
that rejection, separately calls the qualified private system entry 4100A0,
and verifies native settings-write/read for 400E (read request flags 29).
This is private-ROM evidence, not a proposed public SDK contract.

A temporary FileManager startup override is therefore feasible without a ROM
patch. Preserve the old header ID in retained recovery metadata before setting
the override, keep it during the USB session, and restore it on clean exit.
This could reopen FileManager automatically after interruption. That policy is
not implemented by the current recovery changes; startup choice is unchanged.
It would not veto the physical switch or run before OS initialization.

### Restart, focus and timer ordering

The reviewed main startup paths initialize hardware before dispatching focus:

| Phase | AS3000 3.01 | Neo 3.15 |
| --- | --- | --- |
| Main initialization entry | 4C7390 | 417062 (entry stub 410082) |
| Reset/mask interrupt callbacks | 4C73CA -> 4CD010 | 41710C -> 41FFB6 |
| Reinitialize timer service | 4C73D0 -> 4CF55C | 417112 -> 424670 |
| Startup selection / foreground | 4C8824 / 4C7B82 | 41880A / 417914 |

IRQ initialization clears the native callback table, including USB. Timer
initialization clears the active flag, remaining-time word, notification
pointer and callback pointer in each of five 14-byte records. It does not
zero every byte of the record or reset its generation byte. This is a silent reset,
not the separate service-stop routine that delivers FF. Do not retain a timer
handle across restart or expect a missed expiry to be replayed on wake.

The native Neo retained-RAM restart probe starts in applet A with a pending
ten-second timer, enters the real main initialization stub with interrupts
masked, and restarts first into A, then into B. Results in both cases:

- No KILLFOCUS is delivered to A, including later on restart into B.
- Retained applet RAM is preserved; no new INIT is delivered in this path.
- IRQ reset, timer-record clearing and USB-global initialization precede the
  startup applet's SETFOCUS.
- The old timer receives neither expiry 01 nor stopped FF; it remains silent
  after more than its old deadline has elapsed.

Ordinary foreground switching is different: the existing native A/B fixture
observes KILLFOCUS/SETFOCUS and a timer can expire in B after A loses focus.
It inherits the interrupted A5, not its owner's A5. A timer callback must not
perform the synchronous file/USB takeover work from interrupt context.
A flag-only timer can wake a foreground loop while the service remains alive;
it is not a persistent startup hook.

OS USB initialization and actual connection handling are separate phases.
The Neo boot path initializes USB globals before SETFOCUS. The ordinary outer
connection pump, 417D0E, is reached after the focus handler returns (417C7E),
or by explicit event pumping. FileManager's synchronous focus acquisition and
owned loop can therefore preempt that outer keyboard/Manager workflow when
it is the startup applet. It cannot prevent earlier OS register/callback reset,
and must still treat old USB snapshots as stale. Already-running native USB
loops are a separate ownership condition.

A genuinely powered-off CPU cannot execute callbacks. This probe enters the
retained-RAM **main restart path**, not a physical power latch, SmallROM reset,
USB attachment or electrical power-off simulation. The AS3000 paths above are
hash-checked static evidence; native restart execution here is Neo 3.15 only.
USB-powered On/Off behavior and Neo physical switching remain hardware tests.
Idle CPU STOP/sleep is not equivalent to this restart path. The hardware RTC is
also separate from software TimerStart registrations.

Reproduce with disposable RAM/flash, the pinned Neo firmware and local MAME:

```sh
python3 research/syscalls/time/startup-reentry.py
```

The runner verifies original AS3000/Neo instruction anchors and firmware hashes,
uses native keys and private main restart on disposable sessions, records real
compiled message-handler calls, checks timer slots and waits past the old
deadline. MAME runs inside the temporary directory with `-noreadconfig`.
No screen decoding or model inference is used. Results: both restart targets,
private startup-setting read/write and public target-zero rejection pass.

BetaWriter provides a useful pattern: `ProcessMessage` calls `DocumentsStart`
on focus, reconciles on idle/key/character/refresh, and saves/checkpoints plus
`WriterTransferReset` on ordinary focus loss. Its native document is updated
during editing; survival is not based solely on the final KillFocus save.
`FontMenu.c` also deliberately retains state in applet RAM across ordinary
power/focus changes. These patterns do not promise resumable USB transactions
or atomic native allocator operations after arbitrary power loss.

## USB attachment is not ordinary focus loss

The absence of KILLFOCUS when USB is connected is not, by itself, evidence of
filesystem corruption. The native keyboard USB loop keeps the foreground
applet and dispatches transport open/close (`30001`/`3000C`) and transfer/key
messages instead. Direct mode has a separate `400xx` lifecycle, and its selected
handler need not be the foreground applet. See the
[message audit](../syscalls/applet/dispatch-audit.md#transport-pumps-and-payloads)
and [AlphaWord transfer contract](README.md#alphawords-native-send-callback-contract).

Shipped AlphaWord routes USB transport messages through the native editor
transfer state machine. Its close handling is transport-specific. Both audited
KeyWords versions have explicit keyboard-USB open/close handlers. In the image
identified as `45-keywords.os3kapp` by the dispatch census, entry 063E has no
ordinary 1A branch; transport handler 117E recognizes 30001/3000C and resets
transfer/UI state. Do not interpret that UI-state reset as a demonstrated
filesystem flush, or assume every vendor version behaves identically.

A plausible corruption mechanism is external mutation followed by reuse of
stale editor state: System/Manager can replace, retag, renumber or resize files
without calling the foreground editor's mutation routines. Saving old gap
positions/lengths, or dereferencing an old movable-buffer pointer afterward,
can then damage a document or memory. A missing attach/close/reconciliation
path could expose this mechanism, but no vendor corruption reproduction is
established here. Loss of cursor/settings state, malformed document contents
and damaged allocator/file-table metadata are different failures.

BetaWriter explicitly saves/checkpoints on USB attach, checkpoints on detach,
and reconciles before reusing or saving old editor state (`Transfers.c` and
`Documents.c`). That is defensive lifecycle handling, not proof that AlphaWord
or KeyWords contains the suspected bug. An interruption inside the native
allocator is another, independent risk; adding KILLFOCUS would not make native
file operations atomic. The earlier journal proposal addressed publication,
not arbitrary vendor allocator corruption. The current basic contract deliberately
accepts empty files after interruption.

## Vendor interrupted transfers: established and unproven behavior

The vendor has transport error handling; it would be incorrect to say it has
no recovery of any kind. In the reviewed Neo 3.15 System/Manager receiver:

- Eight-byte headers carry a checksum; payload blocks carry sum16.
- The 02 block exchange acknowledges readiness (42), success (43), or checksum
  failure (8E). Receiver 412B20 rewinds its cursor on checksum failure at
  412B9E–412BAA without advancing the accepted-byte count. This supports an
  in-session host resend of the failed block.
- File-write begin is 14/1F and completion is the separate 15/51 exchange.
  Begin obtains the destination backing buffer through FileBindState at
  4124BE and stores its receive cursor at 4124C8. Non-append begin can set the
  current length to zero at 4123C0–4123C8 before any payload is complete.
- Finish 4125B2–4125DE updates logical length using the accepted byte count and
  closes the native cached file. Length/finish handling is not evidence of
  atomic replacement or an ability to restore overwritten old bytes.

The partial-header timeout at 410B84–410B96 is framing recovery, not a durable
file transaction. Receive pointers, counters and checksums are volatile globals
cleared by 412C82/412C8C. That reset routine does not itself roll back or delete
native files. Native flags/saved-length handling and other cleanup paths still
need interruption tests before making an exhaustive claim about partial-file
visibility/deletion on detach or restart. In particular, finding no journal in
these reviewed routines is not proof of absence in every vendor release.
The DEADF00D marker at 0892 gates low-level flash programming helpers; it is
not, by itself, evidence of a RAM-file upload recovery journal.

Legacy AlphaWord/Get Utility uses another protocol: it can clear the current
workspace and appends converted incoming bytes through FileWriteBuffer as they
arrive (helper 96C8). It does not show FileManager's hidden staging/publication
scheme. Keyboard Send/read interruption is different again: the host has an
incomplete output and can retry; it is not an incoming device-file transaction.
See [the command inventories](README.md#file-messages-implemented-by-the-device)
and [AlphaWord direct transfer](alphaword-direct.md#command-inventory).

FileManager now deliberately uses the simpler contract below, rather than the
earlier journal/staging proposal. This is a policy choice, not a demonstrated
repair of a vendor bug. Physical cable-pull/power interruption campaigns against
original vendor transfers have not been run for this comparison. Host application
retry or backup behavior is distinct from device-side rollback.

### Native flag 01 and AlphaWord receive follow-up

Static Neo 3.15 review distinguishes a native document flag from an upload
transaction marker. System receive-begin sets mask 01 at 41257E–412588;
finish 4125B2–4125DE does not clear it. FileClose 43A9A6 merely invalidates the
cached record pointer. FileSetCurrentLength's mirror helper 43C5B2 updates
caller-owned pointer/length/capacity/position mirrors, not this flag.

A concrete consumer is TextEditorInit 427F2E–428052: after TextFormInit finds
form-related content, mask 01 selects how the editor rearranges the buffer
and inserts native markers (A8/9D versus B0/3C/B0). This establishes a document
interpretation/preparation role, not a hidden/incomplete-file contract. The
full semantic name and all consumers remain unresolved; do not rename this
bit to an upload-completion flag.

Original AlphaWord Plus independently sets mask 01 for incoming keyboard text
(file offset 7A44 handler, message 10002), IR receive start (8Bxx handler,
command BC87), and clearing a Get Utility workspace (97EA–98D8). It also clears
it after a successful A006 applet operation in helper 5A26. Thus neither its
set nor clear operation alone establishes transfer completion. Offsets refer
to the original applet identified in
[the direct-transfer evidence](alphaword-direct-evidence.json).

Get Utility command 08 (95B0–9612) appends converted bytes through 96C8 and
FileWriteBuffer, advances the session count, then clears transfer counters on
reaching the declared count. Its reviewed command table has no arbitrary
upload offset or checksum-block query. Incrementally appended native content
is distinct from System/Manager's delayed logical-length update. Do not assume
an unplug leaves identical file contents in these two protocols. Exact native
UI visibility and disconnect/restart cleanup still require runtime tests.

A failed System block can be resent within the current session, but that is
not evidence of reconnect resume. Restarting a non-append transfer from byte
zero follows the inspected begin/finish interface. A checksum-based resume
scheme would require host-side logic and a trustworthy committed offset;
checksums alone do not identify which physically present bytes belong to a
completed transfer. Get Utility append retries also need care to avoid
duplicating an already appended prefix.

### Delayed length versus staging for PTP/MTP

The historical send_file3_to_device.pcapng sequence documented in
[the capture audit](README.md#historical-capture-checks) first sends an empty
normal write plus finish to AlphaWord binding 3, then a 43-byte normal write,
block payload and finish. This is observed clear-then-write, not evidence of a
vendor temporary-file replacement. The capture alone does not identify every
host application/version or its reconnect policy. The available Get Utility
receiver likewise clears on command 04 and appends on command 08; its reviewed
command inventory has no temporary-file replacement command. No separately
identified AlphaGet host binary has been audited.

As a separate, inspectable host implementation, neotools/neotools/file.py
raw_write_file sends begin, sequential blocks and finish. create_file stages
attributes, commits the new native record, then calls raw_write_file.
write_extended_data expects each acknowledgement; the reviewed function has
no reconnect/resume or checksum retry loop. This establishes neotools behavior,
not Manager internals. The vendor device protocol itself provides the delayed
length mechanism irrespective of which host invokes it.

FileManager can reserve native capacity, receive raw bytes with logical length
zero, then publish the length after successful SendObject. Capacity reservation
and the receive cursor must remain valid across native allocator calls: use
bindings/reacquire pointers, not an untracked pointer retained across allocation.
Logical length zero does not hide a record or distinguish an interrupted upload
from a legitimate empty file. A reserved staging identity still allows cleanup
without deleting real empty files. Converted AlphaWord/BetaWriter uploads use
native editor insertion, which maintains native lengths/gaps during conversion;
do not force those lengths to zero underneath the editor. Their staging file
can remain unpublished until conversion and validation complete.

PTP SendObjectInfo/SendObject already separates reservation from data receipt.
The PIMA 15740:2000 specification, clauses 10.4.12–13, retains pending ObjectInfo
after a failed SendObject for at most the session so the initiator can resend;
that does not require retaining partial native content or reconnect resume.
[Specification copy hosted by the USPTO](https://ptacts.uspto.gov/ptacts/public-informations/petitions/1516315/download-documents?artifactId=nOUIu_EuqshngTSjLqqHlDaa5EipPs18x0USP2xSehuFmjsYHrh0LRU).
The base pair creates an object rather than expressing a transactional overwrite
of an existing handle. Host delete-then-send replacement cannot be undone by
staging the subsequent upload alone. FileManager-controlled replacement can
retain the old native file while receiving a stage, then publish after success;
its multi-step rename/delete sequence still needs an interruption policy.

Decision: reuse native allocation and delayed length, accept ordinary empty
files after interruption, and use destructive replacement without a private
marker or journal. Cleanup of abandoned files is a manual user operation.

## Current upload protocol

The user chose the basic Manager-style contract. FileManager deletes a matching
ordinary destination when reception starts, reserves one new allocation and
writes directly into its backing storage. Logical length stays zero until the
whole data phase and text mapping succeed. It clears encoded/editor flag 04 for
plain text. No native editor, hidden stage, journal or last-upload record is used.
Cancelled, malformed and interrupted uploads remain ordinary empty files and
are not distinguished from legitimate empty documents. They retain their
capacity reservation until deletion/replacement; zero visible length does not
imply zero RAM use. A replacement can lose the old contents before allocation or reception succeeds. Power loss inside a
native allocator operation remains outside this guarantee.

UTF-8 mapping, BOM removal, CR/LF normalization and representability validation
remain FileManager responsibilities. AlphaWord/BetaWriter initialize native
editor representation on opening a plain file. The receive path queries unused
capacity and obtains its pointer with all mirror outputs NULL. It leaves no caller-address bindings behind and reacquires
backing pointers for each write rather than retaining them across allocation.

Host tests cover delayed logical length, destructive replacement, interruption
and protected collisions at both packet widths. Native tests use disposable
installed applets and actual ROM file/editor routines. The no-KillFocus probe
retains the empty upload and checks a completed document survives while USB
must re-enumerate and reject its previous session. Neo separately exercises lost
ownership flags, firmware callback takeover, missing snapshot cookies and
foreign ownership refusal. Physical USB power-button tests remain unqualified.

### Native plain-import qualification

A disposable original-ROM editor-initialization test found that a literal A7
(section sign in Windows-1252) is consumed as an internal gap marker, even with
flag 04 initially clear. Quoting it beforehand as B0/A7/B0 did not preserve it
through the plain importer either. FileManager therefore rejects native control
bytes A1–BF except B0 (degree), rather than acknowledging an upload that loses
characters on opening. Accents C0–FF, smart punctuation, euro and degree remain
accepted. The native acceptance source exercises BOM, CR/LF, Markdown, accents,
smart punctuation, euro and degree; it opens the completed plain file with the
actual editable initializer, saves position, explicitly unbinds temporary mirror
addresses, then independently downloads its native converted text. Registers
and scratch RAM are preserved around test-only calls. This is a native service
qualification for both writer identities, not a full UI test of each writer.

### Current validation results, 2026-12-12

PASS: pinned toolchain build; make check-all (firmware-free checks, all applet
builds, canonical Neo suite and AS3000 7/7); host PTP/MTP upload tests at eight
and 64 bytes; all three installed Neo USB cases and all three AS3000 USB cases.
The upload tests include zero logical length after partial/invalid transfers,
replacement without enough RAM for two allocations, preserved replacement tags,
protected collisions, session-handle invalidation, native editable initialization
of completed plain text, and USB ownership recovery without KillFocus. Follow-up
replacement basename/case tests and documentation checks also pass. Generated
captures and debug sessions were disposable. No physical power-button campaign
or full desktop-client interoperability qualification was performed.
