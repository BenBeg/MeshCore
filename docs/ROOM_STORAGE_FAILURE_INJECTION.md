# Room Storage Failure-Injection Plan

Status: native tests exercise production-shared Room journal scanning/append/compaction, ACL inactive-slot write ordering, ACL clear ordering, ACL slot-selection/recovery policy, the fail-closed legacy-migration gate and migration transaction, erased-region scanning, and identity save/read-back verification. The production ClientACL migration path now calls the shared migration transaction; fake-storage tests cover load failure, truncated/oversized legacy files, successful commit, cleanup failure, and failed initial writes. A failed initial migration attempts to remove its partial first slot so the intact legacy source can be retried; if cleanup itself fails, the source remains and the invalid slot deliberately blocks automatic fallback. Production Repeater and Room identity provisioning use the shared save/read-back verification helper. This still does not execute the complete production ClientACL filesystem load/slot-selection path or the concrete IdentityStore/ExtraFS adapters. Full ACL reboot/load integration and physical power-loss tests remain outstanding. The native test source uses the repository's GoogleTest harness. No hardware fault injection has been performed.

## Scope

Exercise the dedicated SenseCAP ExtraFS Room data area without touching the Repeater's InternalFS. Use a sacrificial device or a reproducible flash-image backup/restore process. Never inject power loss into the only copy of valuable Room data.

Test the two-slot Room post journal (`/room_posts.a`, `/room_posts.b`), the two-slot Room ACL store, identity-file preservation, and SafeRoomExtraFS mount behavior.

## Required instrumentation

For automated tests, add compile-time-only fault hooks around the Room filesystem operations. Hooks must be disabled in production builds and must not change normal timing or persistence semantics when disabled.

Each hook should support:
- fail before an operation;
- simulate a short write after N bytes;
- fail a read or seek;
- simulate reset immediately after an operation;
- record operation name, path, byte count and return value.

A host-side fake filesystem is preferred for deterministic tests. Hardware power-cut tests should follow only after the host fault matrix passes.

## Journal test matrix

| ID | Injection point | Expected recovery after restart |
|---|---|---|
| J01 | Before creating inactive compaction slot | Previous active journal remains authoritative |
| J02 | During header write | Incomplete target rejected; old slot remains usable |
| J03 | During base-record copy | Target rejected; old slot remains usable |
| J04 | During header rewrite at offset zero | Target checksum/header rejected; old slot remains usable |
| J05 | After target flush/close, before read-back | On reboot, select target only if its complete header/base records verify |
| J06 | After read-back verification, before RAM active-slot switch | Both slots may be valid; select newer generation |
| J07 | After active-slot switch, before deleting old slot | Select newer valid generation |
| J08 | During/after old-slot deletion | New active journal remains usable |
| J09 | Short append write | Do not ACK; recover valid prefix and compact damaged tail |
| J10 | Full append write, then read-back failure | Do not ACK; preserve previous valid records and compact before next append |
| J11 | Corrupt final appended record checksum | Recover preceding valid records; mark journal for compaction |
| J12 | Truncate final appended record at every byte boundary | Recover preceding valid records; do not expose partial record |
| J13 | Corrupt one base record or base checksum | Reject that slot and fall back to the other valid slot |
| J14 | Both journal slots invalid or unreadable but at least one file exists | Preserve both files and disable Room; do not initialize an empty journal. Repeater remains operational |
| J18 | Read failure while a full appended record remains in the file | Reject that slot and try the other validated generation; do not truncate the journal to a shorter prefix |
| J19 | Both journal files absent on first-use ExtraFS | Initialize an empty journal; if initialization fails, disable Room and keep Repeater operational |
| J15 | Fill journal to compaction threshold / filesystem full | Refuse new post without ACK; existing journal remains readable |
| J16 | Generation rollover from 0xFFFFFFFF to 0 | Select generation 0 as newer than 0xFFFFFFFF |
| J17 | Post sequence rollover from 0xFFFFFFFF to 0, including a journal whose first retained record is above 0x7FFFFFFF | Recover the latest sequence using wrap-safe serial arithmetic and initialize from the first retained record; next post must not reuse a sequence |

## ACL and identity matrix

| ID | Injection point | Expected recovery |
|---|---|---|
| A01 | Interrupt inactive ACL slot write | Previous valid ACL slot remains active |
| A02 | Corrupt newest ACL slot checksum | Fall back to previous valid slot |
| A03 | Interrupt empty-generation ACL clear | Never resurrect revoked contacts from an older slot once the empty generation was committed. Native tests cover transaction ordering and cleanup failures; actual reboot/slot-selection recovery remains outstanding |
| A04 | Fail ACL read-back | Do not report save success; retry according to service policy |
| A05 | Fail inactive-slot remove/open, header/record write, flush, close or verification read during save | Keep active slot/generation unchanged; report save failure |
| I01 | Existing identity file unreadable/corrupt | Preserve file; do not silently generate a replacement identity |
| I02 | First-time identity write interrupted | Do not activate identity unless write/read-back verification succeeds |
| I03 | Existing valid identity | Reboot retains exactly the same public identity |

## SafeRoomExtraFS mount matrix

| ID | Partition state | Expected behavior |
|---|---|---|
| F01 | Entire region erased (0xFF) | First-use format and mount permitted |
| F02 | Valid filesystem | Mount without formatting |
| F03 | Nonblank region with invalid filesystem metadata | Do not format; disable Room and keep Repeater running |
| F04 | Read failure during blank-region scan | Do not format; disable Room and keep Repeater running |
| F05 | Power interruption during first-use format | On next boot, do not assume blank; preserve nonblank region and fail closed |

## Evidence to capture

For every test, retain:
1. firmware commit SHA and build artifact;
2. test ID and exact injected operation/byte offset;
3. serial log from boot through recovery;
4. journal/ACL slot filenames, sizes and checksums before and after;
5. whether a client received a Room post ACK;
6. whether previously committed posts/contacts remain available;
7. whether ordinary Repeater discovery and forwarding still work.

A test passes only when observed behavior matches the expected recovery and the Repeater remains operational. A client-visible ACK for a post that is missing after restart is an automatic failure.

## Execution order

1. Complete production-integrated ACL slot load/fallback tests, including concrete filesystem read errors and reboot/slot-selection recovery. The legacy migration transaction is now shared with production and fault-tested using fake storage.
2. Extend native coverage around identity persistence and ExtraFS mount decisions; the shared identity verification and erased-region scan primitives are now covered, while concrete filesystem adapter integration remains outstanding.
3. Run every automated J/A/I/F case under native CI; include short writes at each byte boundary for fixed-size journal/ACL records and headers.
4. Add randomized reset/failure sequences and run them repeatedly.
5. Validate the same high-value checkpoints on a sacrificial SenseCAP with a controlled power switch.
6. Only after those pass, perform the three-device interoperability protocol.

## Current known limitations

- The current production code has read-back verification for new appended records and for compacted journal base records.
- The repository now shares journal append, compaction, slot verification, journal generation selection/fallback policy, ACL inactive-slot write and ACL clear ordering transaction code between firmware and host tests. The fake filesystem injects operation failures and short writes. The journal scanner now treats an appended-record read error as a slot failure rather than a damaged tail; startup preserves existing invalid/unreadable journal files and disables Room instead of creating an empty replacement. ACL load/migration, full reboot recovery, identity, ExtraFS and hardware power-loss fault matrices remain outstanding.
- The CI green status verifies compilation and existing unit tests; it does not validate the failure matrix.
- Power-loss atomicity, flash-controller behavior, and LittleFS behavior under real supply collapse remain unverified.


## ACL slot-load fault coverage and host benchmark

The production ACL slot reader now uses the shared `atomicSlotReadPayload()` routine for both the initial validation pass and the second-pass load. Native fault tests cover short/read failures at every record boundary, invalid records, payload checksum mismatch, zero/invalid scratch parameters, and valid complete payloads. The caller discards all staged ACL entries when either pass fails, then attempts the other validated generation.

Legacy migration now checks the legacy file's exact record alignment and capacity before invoking the legacy loader. It migrates only when every expected record was recovered; a truncated, unreadable, or oversized legacy file is retained rather than silently migrating a partial contact list.

The native ACL benchmark processes the maximum 32-contact payload, 136 bytes per contact, for 5,000 iterations of the production two-pass validation/load sequence. CI prints `[ACL_HOST_BENCH]` with host microseconds per pass and per two-pass load. This isolates checksum/validation/copy overhead on the CI host; it is not a flash-filesystem benchmark and must not be interpreted as nRF52 timing, RF throughput, or runtime heap/stack evidence.

Remaining hardware-only measurements: real LittleFS/ExtraFS read/write behavior, flash wear/power-loss behavior, runtime stack and heap high-water, three-device RF delivery/ACK/latency, peer-loss recovery, Room persistence over actual reboot, and power consumption. These require the physical lab gate and are not simulated by host CI.


The native Room journal benchmark also measures validated scans at 0, 8 and 32 retained posts (1,000 scans per scenario) and 1,000 verified append transactions. CI prints `[ROOM_HOST_BENCH]` for host microseconds per scan/append and verifies the final 1,000-record journal. These numbers measure the shared journal algorithm against an in-memory fake filesystem; they are comparative host baselines only, not flash latency, flash wear, or nRF52 runtime measurements.
