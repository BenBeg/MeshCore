# Fork Improvements

This fork adds a SenseCAP Solar–focused combined Repeater + Room Server implementation while retaining MeshCore's original Repeater as the primary application. The Room Server is a service inside that application—not a second Mesh engine—and shares the radio, dispatcher, packet pool and transmit queue.

## Implemented

- **Dual local identities:** preserves the existing Repeater identity and stores a separate Room identity; receive dispatch tries matching identities and uses packet authentication to select the correct service.
- **Identity-aware packet handling:** adds explicit-identity packet creation, path returns and receive hooks while keeping existing APIs Repeater-compatible.
- **Standard discovery:** advertises both Repeater and Room roles with their respective identities and supports Room discovery responses.
- **Independent access control:** gives Room its own ACL and storage path, separate from the original Repeater contacts.
- **Recoverable Room ACL storage:** adds versioned, checksummed, two-slot persistence with wrap-safe generation selection, verified writes, legacy migration and retry after failed saves. Recovery retries the older validated slot if the preferred slot fails its second read, stages without a large embedded-stack allocation, and rechecks payload checksum, trailing bytes and encoded route length before publishing contacts.
- **Persistent Room posts:** adds a bounded two-slot LittleFS journal with record integrity checks, recovery of valid records after a damaged tail, verified compaction, and read-back verification of each newly appended record before the server acknowledges the post. Journal loading prefers the newest valid generation and falls back if its second-pass load fails. An I/O read failure with a full appended record remaining now rejects that slot instead of being mistaken for a damaged tail. If both journal slots are unreadable but either file exists, startup preserves both files and disables Room rather than creating an empty replacement. SafeRoomExtraFS refuses CustomLFS's default erase-on-any-mount-failure behavior: only a fully blank first-use partition is formatted; nonblank mount failures preserve data and disable Room while keeping Repeater available.
- **Shared, prioritized radio scheduling:** routes Room traffic through the existing Repeater dispatcher and queue at lower priority, with bounded enqueue/pool use so Room traffic cannot displace essential Repeater work.
- **Synchronization recovery:** persists Room sync progress and learned peer routes (including route invalidation after flood logins), normalizes route-buffer tails before comparison, and retries failed ACL writes.
- **Solar power behavior:** schedules Room work around the Repeater's sleep path so future timers do not continuously prevent sleep.
- **Receive and storage hardening:** validates local identity keypairs, reserves safe receive-buffer terminator space, validates decrypted and persisted encoded path lengths, sanitizes malformed legacy routes for rediscovery, rejects undersized ACK/data headers, and tests encoded path-length boundaries. SafeRoomExtraFS refuses destructive auto-format on nonblank mount failure; new identities are read-back verified and unreadable existing keys are preserved; IdentityStore existence checks now honor the configured directory; atomic ACL clear commits an empty generation before retiring the prior slot; Room journal and ACL generation ordering and Room post-sequence recovery use wrap-safe uint32 arithmetic, including journals whose first retained sequence is already above 0x7FFFFFFF.
- **SenseCAP build configuration:** adds the dedicated ExtraFS partition for Room data while retaining the original InternalFS for Repeater settings and identities, plus the North American MeshCore radio preset.
- **CI maintenance:** adjusts PlatformIO build configuration, runs reproducible firmware matrices, and cancels superseded PR build/test runs so obsolete commits do not consume CI capacity.

## Development log — change-size snapshot (2026-11-27)

This snapshot records where the fork's accumulated changes have gone, measured against upstream `main` at base commit `75b04ef06def54b348400cb1b138afb6749ffd4f`, through fork commit `a8a62950049d790c4c3e4056ac36015863c5c362`.

| Area | Files changed | Lines added | Lines removed | What the work went into |
|---|---:|---:|---:|---|
| Repeater/Room integration and shared firmware source (`examples/`, `src/`, `variants/`) | 15 | 1,875 | 136 | Room service integration, shared identity-aware packet handling, ACL and journal persistence/recovery, radio scheduling, receive validation, sleep coordination, and SenseCAP build configuration |
| Documentation | 5 | 602 | 0 | Integration design, implementation log, storage failure-injection plan, and the three-device hardware lab protocol |
| Automated native tests | 4 | 530 | 0 | Atomic ACL recovery, packet path-length validation, Room journal recovery, and Room sequence rollover |
| CI workflows | 2 | 19 | 23 | Build/test workflow maintenance and cancellation of superseded runs |
| **Total** | **26** | **3,026** | **159** | **2,867 net lines added** |

The line counts are GitHub's per-file comparison totals; they are a measure of source change, not compiled firmware size. The largest production-file additions are `examples/simple_repeater/MyMesh.cpp` (+875), `src/helpers/ClientACL.cpp` (+313), `src/helpers/RoomJournalCore.h` (+223), and `examples/simple_repeater/main.cpp` (+102).

**Interpretation:** the bulk of production work is in integrating the Room service and hardening its persistence while retaining the existing Repeater. A substantial additional portion is test coverage and documentation; those files do not become part of the deployed firmware image. The current source-change total alone cannot establish flash usage or RAM headroom. The next engineering checkpoint is to record actual linked image size, static RAM, runtime heap/stack high-water marks, and packet/TX queue peaks for the combined SenseCAP build before treating resource fit as proven.

This snapshot should be refreshed as the implementation changes materially, with the comparison base and head commit recorded each time so the totals remain reproducible.


## Development log — resource-audit tooling (2026-11-27)

**Change:** added reproducible resource-audit build jobs to the existing `.github/workflows/pr-build-check.yml` (commit `10d4642ac53c45f71a95e7ed5b47610ea3d3eaf5`). A standalone workflow draft was removed so the audit runs under the already-established PR workflow.

The audit is designed to build three comparable SenseCAP images and preserve their build outputs:

1. **Upstream stock Repeater:** checked out at baseline commit `75b04ef06def54b348400cb1b138afb6749ffd4f`, before the fork's combined integration.
2. **Fork Room-only:** `SenseCap_Solar_room_server` from the pull-request revision.
3. **Fork combined Repeater + Room:** `SenseCap_Solar_repeater` from the pull-request revision.

For each target, the workflow captures PlatformIO's build report, ELF section sizes from `arm-none-eabi-size -A`, and available ELF/BIN/HEX/MAP outputs as GitHub Actions artifacts. This gives us a reproducible first comparison of flash and static section usage. It does not measure runtime heap fragmentation, stack high-water marks, packet-pool peaks, radio load, or power consumption; those remain separate runtime/hardware measurements.

**Important comparison detail:** upstream `main` still defines `SenseCap_Solar_repeater` as the stock Repeater. The fork repurposes that environment for the combined image and adds the ExtraFS linker layout. Therefore, the baseline must be built from the pinned upstream revision, while Room-only and combined images are built from the fork revision.

**First source-level RAM finding:** the combined `MyMesh` instance adds a second 32-client ACL, a fixed 32-entry Room post cache, a second 32-entry peer-index array, and increases the packet pool from 32 to 36 objects. The precise byte cost remains pending target ELF and runtime measurements; the formulas and evidence are recorded in [the resource audit](./docs/RESOURCE_AUDIT.md).

**Status at this log entry:** PR workflow updated; no audit run or build-size result is yet available in the retrieved CI records. Do not infer a pass from the workflow change existing. The first successful run and its artifacts will be reviewed and summarized here.

Full measurement protocol and result tables: [docs/RESOURCE_AUDIT.md](./docs/RESOURCE_AUDIT.md).

## Development log — target-specific resource instrumentation (2026-11-27)

**Changes committed:** `3dd56a8c` adds opt-in serial footprint diagnostics to `examples/simple_repeater/main.cpp`; `a3b3359c` adds the bench-only `SenseCap_Solar_repeater_resource_audit` PlatformIO environment; `23b44fd0` adds that instrumented image to the PR resource-audit build; `4b10fef5`, `45df8642`, `d699ab53` and `b1400233` document the measurement procedure, linker memory regions and four-image result table.

**What the diagnostics measure:** target-compiler `sizeof` values for `MyMesh`, `ClientInfo`, `ClientACL`, `RoomPostInfo`, `mesh::Packet` and `StaticPoolPacketManager`; the Room post cache; one ACL client array; all 36 packet objects; and the backing arrays for the three packet queues. The diagnostic is guarded by `RESOURCE_AUDIT` and does not add serial output to the production image.

**Important linker finding:** the ExtraFS linker script reserves an application FLASH region of 708,608 bytes and an application RAM region of 237,568 bytes. The latter is the usable RAM region defined for the application by this linker script, not the nRF52840's full 256 KB physical SRAM. This distinction is now recorded in `docs/RESOURCE_AUDIT.md`.

**CI observation:** a prior native run on commit `df6f04f9` passed 80/80 tests. A later run on `bcbd534a` reported 80 successes and one test compile failure (`test_atomic_slot_recovery` included `unity.h`, which is unavailable in the GoogleTest native harness). The current branch version of that test includes `gtest/gtest.h`, but this correction and the new resource-audit targets still require a fresh run. The latest retrieved Actions list did not contain a run for the current branch head; no build sizes or object-size figures are claimed yet.

**Next gate:** trigger the PR Build Check workflow on the current branch, inspect all four resource images and the serial diagnostics, then add measured flash/static RAM values to `docs/RESOURCE_AUDIT.md`. Runtime free heap, stack high-water marks, packet-pool peaks and three-device load tests remain separate work.

## Development log — compiler stack-frame reporting (2026-11-27)

**Changes:** `c15cb877` enables GCC `-fstack-usage` in the instrumented SenseCAP build; `cf4ce147` archives the generated `.su` reports with the resource-audit artifacts; `0061534d` documents how to interpret them.

This adds a static stack-frame view to the audit without changing the production firmware target. The `.su` files can identify functions with unusually large frames and guide targeted runtime testing. They do not establish worst-case call-chain depth, interrupt nesting or actual stack high-water marks. Runtime validation remains mandatory.

## Verification status

- **Passed:** native unit tests 80/80 and all 16 firmware targets on code commit `524fce7c21009c3e4f029f5d08a10a187cab0816`. [Native run](https://github.com/BenBeg/MeshCore/actions/runs/46082374667) · [Firmware matrix](https://github.com/BenBeg/MeshCore/actions/runs/46082374675).
- **Passed:** all 16 firmware targets on `bcbd534a3021bfa4bed72495aff8ea7c637c62de`, including SenseCAP Solar Repeater and ThinkNode M5 BLE companion. The native test run on that commit had 80 successful tests but the new ACL recovery test did not compile because it used Unity headers instead of the repository's GoogleTest harness.
- **Corrected, pending CI:** ACL recovery tests were converted to GoogleTest in `9fe734a4`. Subsequent commits `229bc2bd`, `391c0f76`, `5c99278d`, `2a1c1e43`, `26487871`, `4f941ba9`, `947418e1`, `fdaa249c`, and `bb6d2967` fix identity-path detection and harden ACL/journal recovery (stack use, second-pass integrity checks, portable generation ordering, journal fallback and fail-closed handling of existing unreadable journals). The lab protocol was updated in `003df990` to include a sacrificial-storage validation case. The current branch head has not yet received a fresh CI run, so these latest changes are not claimed as verified.
- **Resource audit tooling added, results pending:** the new SenseCAP Resource Audit workflow builds upstream stock Repeater, fork Room-only and fork combined images, then captures linker section sizes and build artifacts. No successful run has yet been observed; flash/RAM measurements remain unverified.
- **Still required:** production-integrated ACL filesystem load/migration/reboot tests; identity and ExtraFS failure injection; sacrificial-device power-loss testing; real-device sleep, storage and radio tests; official-client interoperability.
- **Not done:** no device has been flashed and the pull request has not been merged.

## Storage failure-injection plan

[ROOM_STORAGE_FAILURE_INJECTION.md](./docs/ROOM_STORAGE_FAILURE_INJECTION.md) defines the deterministic host-test and sacrificial-device matrix. The current host harness already covers Room journal scan/append/compaction behavior, ACL inactive-slot write ordering, ACL clear ordering, and the shared ACL slot-selection/fallback policy. The ACL recovery helper tests are not yet a substitute for testing the complete production filesystem load/migration path or reboot recovery. Identity/ExtraFS fault injection and physical power-loss tests remain outstanding.

## Hardware validation protocol

[THREE_DEVICE_LAB_PROTOCOL.md](./docs/THREE_DEVICE_LAB_PROTOCOL.md) defines the three-device stock-versus-combined lab using the SenseCAP P1-Pro and two unmodified MeshCore ThinkNode M5 clients. It includes device roles, bench setup, serial/app evidence capture, expected behavior, relay negative control, reboot/persistence tests and a pass/fail scorecard.

See [the integration design and verification notes](./docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md) for architecture and remaining checks, and [the Three-Device Lab Protocol](./docs/THREE_DEVICE_LAB_PROTOCOL.md) for the practical hardware validation plan.


## Development log — CI rerun diagnosis (2026-11-28)

**Observed:** the manually requested rerun was a retry of the previously failed **Run Unit Tests** workflow run `46083362430`, attempt 2. It tested the older PR merge revision `bcbd534a3021bfa4bed72495aff8ea7c637c62de`, not the current branch head `dfb95eb35583ce2210b91cc1da5930a36cfd3e18`.

**Result:** 80 of 81 native test cases succeeded. The sole build error was `test/test_atomic_slot_recovery/test_atomic_slot_recovery.cpp:1:10: fatal error: unity.h: No such file or directory`. This is the known old-revision harness mismatch, not a new runtime test assertion failure. The current branch version of that exact file begins with `#include <gtest/gtest.h>` (blob `797dba2b`), so the correction is present in the branch but was not exercised by this rerun.

**Build workflow:** the PR Build Check for the same older revision completed successfully, including all 16 firmware matrix targets. That run did not contain the newly added resource-audit jobs and produced no resource artifacts. It therefore does not provide flash, static RAM or stack-frame measurements.

**Next verification action:** start a new `PR Build Check` and `Run Unit Tests` workflow run from branch `feature/sensecap-repeater-room` (rather than using **Re-run failed jobs** on the older run). The resource audit is still pending. No firmware resource-fit claim is made from these results.


## Development log — packet-manager heap accounting (2026-11-28)

**Source audit:** inspected `src/helpers/StaticPoolPacketManager.cpp` and `.h` against the new target-size diagnostics. `StaticPoolPacketManager` constructs three `PacketQueue` objects; each queue dynamically allocates a packet-pointer array, priority array and schedule array sized to the pool. The manager also allocates every `mesh::Packet` object individually. At pool size 36, the diagnostic's separate packet-object and three-queue-array formulas correctly account for requested payload bytes, but `sizeof(StaticPoolPacketManager)` alone is only the manager/queue-object size and excludes those heap allocations.

**Documentation update:** `docs/RESOURCE_AUDIT.md` now explicitly distinguishes linker-visible static RAM from packet-pool heap payload and notes allocator metadata, alignment and fragmentation as additional costs. This is source-level accounting only; target compiler output and runtime free-heap measurements are still required for actual resource acceptance.


## Development log — CI resource-audit and native-runner corrections (2026-11-28)

**Observed on commit `e9e0a989f663f79f8970eb9377131d306c9f7ed1`:** the SenseCAP production combined image and Room-only image compiled, and all 16 firmware matrix targets passed. The native suite executed 88 test cases: 87 passed; `test_atomic_slot_recovery` failed at link time because its GoogleTest source had no `main()` entry point. The source was corrected to use the same explicit GoogleTest runner pattern as the other native test targets.

**Resource-audit findings:** the upstream stock Repeater built successfully and PlatformIO reported 34,876 bytes RAM and 365,396 bytes flash against that baseline's 235,520-byte RAM and 811,008-byte flash limits. These are PlatformIO's environment-specific usage figures, not yet a normalized apples-to-apples comparison with the fork's ExtraFS linker layout. The stock report collection then failed because the workflow assumed `arm-none-eabi-readelf` was beside `arm-none-eabi-size`. The report step now treats readelf as optional while retaining the required `arm-none-eabi-size` section reports and binary/ELF capture.

The fork's Room-only image built, and the combined production image built with PlatformIO reporting 47,564 bytes RAM and 384,696 bytes flash against its 235,520-byte RAM and 708,608-byte flash limits. The diagnostic build failed before compilation because its PlatformIO environment did not explicitly extend the `env:SenseCap_Solar_repeater` environment. Its inheritance reference has been corrected. The figures above are preliminary build summaries; the resource audit remains incomplete until the instrumented image and artifact collection succeed.

**Next verification:** rerun native tests and PR Build Check on the corrected branch head, confirm all four images and artifacts, then record ELF sections and stack-usage data in `docs/RESOURCE_AUDIT.md`. No hardware has been flashed and PR #1 remains draft.


## Development log — resource artifact collector correction (2026-11-28)

**Observed on PR Build Check run `46100040146`, branch head `be73fcd40dd53d8c15248c2fc9604bd1a48140a3`:** all 16 firmware matrix targets passed, including the SenseCAP Solar Repeater and ThinkNode M5 BLE target. The stock Repeater, Room-only, combined production, and instrumented diagnostic images all compiled. Both resource-audit jobs then failed in the capture step because the script required a `.bin` file that PlatformIO did not emit in these environments (it emitted ELF/HEX/ZIP outputs).

**Correction:** the capture steps now use the target toolchain's `arm-none-eabi-objcopy` to generate a raw binary from each ELF when a pre-existing `.bin` is absent. The collector still requires the ELF and `arm-none-eabi-size`, and preserves the ELF, section report, generated binary, HEX/MAP and available `.su` files. This changes CI artifact collection only; it does not alter firmware source or production build flags.

**Verification status:** pending a fresh PR Build Check after this workflow correction. The prior run's successful firmware compilation remains valid, but no resource artifact is claimed until both upload jobs complete and the artifacts are inspected.


## Development log — first successful resource audit (2026-11-28)

**Verified:** PR Build Check run [46100886098](https://github.com/BenBeg/MeshCore/actions/runs/46100886098) completed successfully on branch head `92b52fd0fb597390c9e667f47032721f0892e835`. Native unit tests also passed in run [46100886090](https://github.com/BenBeg/MeshCore/actions/runs/46100886090). All 16 firmware matrix targets passed, both resource-audit jobs passed, and both artifact archives were uploaded and inspected.

**Measured production image comparison:**

| Metric | Upstream stock Repeater | Fork combined Repeater + Room |
|---|---:|---:|
| Firmware BIN | 365,396 B | 384,696 B |
| `.text` + `.ARM.exidx` | 363,536 B | 382,832 B |
| `.data` | 1,860 B | 1,864 B |
| `.bss` | 33,016 B | 45,700 B |
| `.data` + `.bss` | 34,876 B | 47,564 B |
| Linker `.heap` reservation | 200,644 B | 187,956 B |

The combined image is 19,300 bytes larger in BIN form (+5.28%). Its linked RAM use (`.data` + `.bss`) is 12,688 bytes higher. The linker correspondingly reduces the reserved heap by 12,688 bytes; the total application RAM region accounting remains 235,520 bytes. The fork's application flash region is 708,608 bytes, leaving 323,912 bytes of BIN-based headroom for the combined production image. Stock and fork linker flash regions differ, so their percentages must not be compared using a shared denominator.

The Room-only image is 359,540 B BIN; the combined diagnostic image is 385,528 B BIN. The diagnostic artifact includes compiler `.su` reports. The largest individual reported static stack frame is 2,352 bytes in `ge_double_scalarmult_vartime`; this is not a complete call-chain or runtime high-water measurement. The target `sizeof` serial diagnostic is compiled into the diagnostic image, but still needs to be captured on hardware.

**Engineering interpretation:** firmware size is within the linker region with substantial flash headroom. RAM is the more important remaining risk: the combined integration consumes an additional 12.7 KB of statically allocated RAM and reduces the linker's heap reservation by the same amount. We cannot call the device resource-safe until actual free-heap/largest-block, stack high-water, packet-pool/TX queue peaks and forwarding latency are measured under concurrent Repeater + Room load.

**Next actions:** add or confirm low-overhead runtime heap/stack/queue instrumentation; inspect target-specific stack-frame hotspots and call paths; then perform the documented three-device bench protocol. No hardware has been flashed. PR #1 remains open and draft; no merge was performed.


## Development log — diagnostic runtime packet/queue high-water counters (2026-11-28)

Added opt-in runtime telemetry to the resource-audit build only. `StaticPoolPacketManager` now records peak checked-out packet count, peak outbound queue depth and peak delayed inbound queue depth when `RESOURCE_AUDIT` is defined. The SenseCAP diagnostic firmware prints a `RESOURCE_RUNTIME` sample after 10 seconds and every 60 seconds thereafter, including current free packet count and current outbound queue depth. These diagnostic-only fields and branches are not compiled into production firmware.

**Scope limitation:** this is packet-pool/queue pressure telemetry, not a heap monitor. It does not report allocator free bytes, largest free block, heap fragmentation, stack high-water or worst-case call-chain stack. Those APIs have not yet been added because the exact nRF52 framework allocator and stack boundaries must be confirmed first. No runtime measurement exists until the diagnostic image is flashed and exercised on the target.

**Verification:** pending CI for the instrumentation commits. Next: confirm diagnostic and production targets compile, then inspect the pinned nRF52 framework/toolchain for a safe allocator/stack measurement method before expanding instrumentation. Hardware remains unflashed; PR remains draft.


## Development log — nRF52 loop-task stack high-water diagnostic (2026-11-28)

Inspected the exact pinned Adafruit nRF52 core revision used by this PlatformIO environment (`d541301665b40959682252911e57b11df3ee651a`). Its Arduino `loop()` runs in a FreeRTOS task created with a 1,024-word stack, and the core enables `INCLUDE_uxTaskGetStackHighWaterMark`. The audit diagnostic now reports `uxTaskGetStackHighWaterMark(NULL) × sizeof(StackType_t)` as minimum-ever free bytes for the calling loop task. This is a true task stack high-water measurement for the loop task, not a complete system-wide stack measurement; the BLE callback task and interrupt stack are separate and remain outside this sample.

The same source inspection found the selected FreeRTOS memory manager is `heap_3`, which delegates allocation to newlib malloc. Although FreeRTOS `portable.h` declares `xPortGetFreeHeapSize()` and `xPortGetMinimumEverFreeHeapSize()`, `heap_3.c` does not implement those functions. The diagnostic will not call these unavailable APIs. Reliable free-heap/largest-block measurement remains open and needs a compatible newlib allocator-statistics method or explicit allocation accounting.

**Verification:** latest diagnostic/stack instrumentation commit is pending CI. No device has been flashed; no runtime sample has yet been captured.


## Development log — aggregate newlib heap telemetry (2026-11-28)

The pinned nRF52 core source confirms `heap_3.c` wraps allocation through `__real_malloc`/`__real_free`, and task creation uses the same allocator for task control blocks and task stacks. The resource-audit sample now attempts to report newlib `mallinfo()` aggregate arena, allocated and free byte totals. These are not largest-contiguous-block measurements and do not prove a future allocation of a given size will succeed; fragmentation remains a limitation. The unimplemented FreeRTOS `xPortGetFreeHeapSize()` declarations remain unused.

**Verification:** compile/link validation is pending CI for the latest commit; runtime plausibility still requires a serial capture on the P1-Pro. If the toolchain does not expose the expected `mallinfo` fields, remove or adapt this diagnostic rather than weakening the production build. No hardware has been flashed.


## Development log — diagnostic artifact inspection and runtime telemetry CI verification (2026-11-28)

**Verified on branch head `5f202e9a65733157014da08eedcb86660f7b0edf`:** Native unit tests run [46101835967](https://github.com/BenBeg/MeshCore/actions/runs/46101835967) and PR Build Check run [46101835937](https://github.com/BenBeg/MeshCore/actions/runs/46101835937) both completed successfully. All 16 firmware matrix targets, upstream stock resource audit, fork Room-only/combined resource audit and instrumented diagnostic build passed. Both resource artifact archives were uploaded; the fork artifact was downloaded and inspected.

**Latest instrumented combined image:** 386,408-byte BIN; `.text` + `.ARM.exidx` 384,544 B; `.data` 1,864 B; `.bss` 45,740 B; linker `.heap` reservation 187,916 B. Compared with production, diagnostic-only state adds 40 B of `.bss` and 1,712 B to the BIN. The total linker RAM region accounting remains 235,520 B. The expected `RESOURCE_RUNTIME`, loop-task stack and heap-stat strings are present in the diagnostic ELF, confirming the telemetry is linked. The `.su` archive confirms a 48-byte frame for `MyMesh::printResourceRuntimeStats()`, a 192-byte frame for `loop()`, and the largest individual frame of 2,352 B in `ge_double_scalarmult_vartime`.

**Interpretation and limits:** the CI result verifies compile/link integration, not runtime truth of `mallinfo()` values or whole-device memory safety. `mallinfo()` reports aggregate allocator totals, not the largest contiguous free block; the loop-task high-water mark excludes the BLE callback and interrupt stacks. Individual `.su` frames do not establish maximum call-chain depth. Packet/queue counters are diagnostic-only and cumulative since boot. The next evidence gate is a controlled P1-Pro serial capture and three-device bench run after separate explicit user authorization. Do not flash or transmit without that authorization.


## Development log — allocator snapshot protection and Room scheduling review (2026-11-30)

The pinned nRF52 framework revision `d541301665b40959682252911e57b11df3ee651a` was inspected directly. Its `heap_3.c` routes runtime `malloc`/`free` through `pvPortMalloc`/`vPortFree`, which suspend FreeRTOS task scheduling around the underlying newlib allocator call. The resource-audit `mallinfo()` snapshot now uses the same scheduler-suspension boundary, then resumes scheduling before serial output. This prevents another task from modifying allocator metadata during the aggregate snapshot, assuming allocator use remains task-context (not ISR-context). The snapshot still reports aggregate arena/used/free values, not largest contiguous free block. The pinned config has `configUSE_NEWLIB_REENTRANT=0`; per-task newlib reentrancy is not enabled.

The dispatcher call path was traced: `Dispatcher::loop()` checks delayed inbound packets, receives/parses packets, calls `processRecvPacket()`, and invokes the application callback synchronously before returning to transmit scheduling. The combined Room post callback can call `roomStorePost()`, which performs append, flush/close and read-back verification inline; if the journal is full or marked for compaction, `compactRoomPosts()` also writes and verifies a new journal generation inline. Consequently, lower Room TX priority does not bound Room filesystem CPU/blocking time and does not by itself guarantee Repeater forwarding latency under storage activity.

A deferred Room-post work queue is a plausible mitigation, but it must preserve the important durability contract: a post must not be ACKed until its journal append has been verified. The current receive callback's packet/data lifetime and the standard client's retry semantics must be accounted for before deferring the operation. No speculative queue was added in this pass. Next: inspect packet retention/ACK retry behavior and journal timing, then choose between a bounded copied-post queue with deferred durable commit or an explicitly measured synchronous write budget.

The packet-manager queues and diagnostic high-water counters are plain, unsynchronized structures. In the traced radio path they are accessed synchronously from the dispatcher/main loop, not from a dedicated radio worker; do not treat this as proof that every future caller is single-threaded. The heap snapshot is now protected against task preemption, but the packet queue is intentionally not given a lock absent evidence of concurrent access.

The lab protocol uses the selected North American preset (910.525 MHz, SF7, 62.5 kHz bandwidth, CR5) consistently. Hardware flashing and RF tests remain separate actions requiring explicit authorization.

**CI:** the documentation-only branch head before this code adjustment, `a89e4d765684e57e3811f2e880ad4120c819fea8`, passed PR Build Check run [46198047692](https://github.com/BenBeg/MeshCore/actions/runs/46198047692) and native unit tests run [46198047705](https://github.com/BenBeg/MeshCore/actions/runs/46198047705). The allocator snapshot change has not yet been built; fresh CI is required.

## 2026-12-01 — Room receive-path ACK/retry and deferred-storage design review

- Traced the integrated Room post receive path through `Mesh::onRecvPacket()`, `MyMesh::onPeerDataRecvForIdentity()`, `onRoomPeerDataRecv()`, `roomAddPost()`, and the shared journal append/verify transaction.
- Confirmed the durability invariant: a plain Room post is ACKed only after `roomStorePost()` has successfully appended and read-back-verified its journal record. A failed append/compaction returns before advancing the client's `last_timestamp` or sending an ACK, so a later client retry can be accepted.
- Confirmed retry idempotency after commit: equal timestamps are treated as retries, do not append a second post, and can receive the matching ACK. The ACK hash includes the message header/attempt bits and text, so retries with changed attempt bits require an ACK for that specific attempt.
- Confirmed the generic chat sender's transport contract: `BaseChatMesh::sendMessage()` records an ACK timeout; `BaseChatMesh::loop()` invokes the application `onSendTimeout()` callback when it expires. Retry policy is owned by the concrete client application, not by `BaseChatMesh` itself.
- Confirmed packet lifetime: decrypted Room payload bytes are held in a local `data[MAX_PACKET_PAYLOAD + 1]` buffer in `Mesh::onRecvPacket()`. The callback is synchronous, and the buffer is invalid after that processing path returns. Any deferred work must copy the message text and all required metadata; retaining `data`, `secret`, or the received `Packet*` is unsafe.
- Confirmed receive scheduling: `Dispatcher::loop()` processes at most one delayed inbound packet and one newly received radio packet per invocation, then calls `checkSend()`. `MyMesh::loop()` calls `mesh::Mesh::loop()` first and `roomLoop()` immediately afterward. This provides a natural point to drain a small copied Room work queue after the dispatcher has had its forwarding/TX scheduling opportunity.
- Design direction for the next implementation step: use a small fixed-capacity queue of copied Room post work items; do not ACK at enqueue time; process queued items from `roomLoop()`; update `last_timestamp` and generate the attempt-specific ACK only after journal commit/read-back succeeds. On queue saturation or storage failure, drop without ACK so the normal client retry path can recover. Duplicate queued attempts must not create duplicate durable posts; the existing timestamp/idempotency rule remains authoritative.
- Important limitation: this moves synchronous journal/compaction work out of the receive callback and lets the dispatcher enqueue/consider Repeater forwarding first, but it does not make filesystem operations non-blocking or guarantee zero RX latency during a write/compaction. Measure actual write/compaction duration and forwarding under load before claiming starvation is solved.
- No firmware code changed in this investigation step. No hardware flashing or RF transmission performed.

## 2026-12-01 — Bounded Room post queue and Repeater-first scheduling

- Added `src/helpers/RoomPostQueueCore.h`: fixed-capacity queue that copies author key, timestamp, text, and attempt-specific ACK hash; duplicate retries for the same author/timestamp coalesce and update the ACK hash; conflicting content and capacity overflow are rejected.
- Added a two-entry queue to the combined Repeater/Room `MyMesh`. Standard non-guest `TXT_TYPE_PLAIN` Room posts are copied during the receive callback; the temporary decrypted receive buffer and Packet pointer are never retained.
- Deferred one journal transaction per main-loop pass. The queue drains only when the radio is back in RX mode and both the outbound queue and delayed inbound queue are empty. Added `PacketManager::getInboundTotal()` with a default implementation and a `StaticPoolPacketManager` override to expose delayed RX backlog.
- The client's replay timestamp is advanced only after `roomAddPost()` completes the journal append/read-back verification. The attempt-specific ACK is sent afterward. Queue saturation, stale/revoked clients, and storage failure produce no ACK; the client sees a timeout and may need to retry manually. The companion firmware's `onSendTimeout()` override is currently empty, so automatic retry is **not guaranteed**.
- Scope limitation: this defers standard plain Room posts. The admin CLI `room.post` command path still calls the journal synchronously; this remains a separate blocking path to address if remote CLI posting is in scope.
- Added `test/test_room_post_queue/test_room_post_queue.cpp` with seven tests covering copied FIFO entries, retry coalescing/latest ACK hash, conflicting content, capacity overflow, recovery after a slot frees, 10,000 simulated arrivals, and repeated retry coalescing.
- **Native CI:** latest test run on code commit `fd4735b84cea9e98c299cc91be0619c781a0eda4`, run [46551599702](https://github.com/BenBeg/MeshCore/actions/runs/46551599702), passed **100/100** test cases; the new queue suite passed 7/7, including both load tests.
- **Firmware CI:** full PR build/resource matrix for this code head is still queued behind an older Actions run; no firmware build or new resource figures are claimed yet.
- No hardware flashing or RF tests performed. Actual forwarding latency during flash writes/compaction still requires the three-device lab test.


## 2026-12-01 — USB-C diagnostics foundation

- Added src/helpers/DiagnosticCore.h: allocation-free fixed-size diagnostic events, a bounded live FIFO, a separate circular history buffer, verbosity/subsystem filtering, and saturating counters. Queue overflow drops the incoming event rather than blocking or overwriting older live events.
- Added native tests for FIFO ordering, overflow behavior, ring wrap, verbosity/subsystem filtering, circular history retention, and saturating counters.
- Integrated first diagnostic event sources into the combined firmware: radio RX/TX/TX-failure metadata, Room post queue rejection, and Room journal commit success/failure. Events carry timestamps and numeric metadata only; packet contents, credentials, keys and decrypted messages are not logged.
- Added local-serial-only commands: diag on, diag off, diag level 0..4, diag filter <system|radio|repeater|room|storage|access|queue|power|all>, diag status, diag history, and diag clear. Live serial output is drained from the main loop with a bounded one-event-per-loop write and an available-output-buffer check.
- Not yet complete: full interactive configuration menu; configuration export/import and transactional restore; independent Room credentials and persistent Room enable preference; expanded event coverage for access decisions, queue/dispatcher timing, memory/power telemetry; comprehensive self-test; RF-free diagnostic fault simulator; and end-to-end USB terminal validation. These remain planned implementation work, not delivered features.
- Verification correction: the first diagnostic native CI run exposed a missing GoogleTest main() in the new test source (100 other cases passed). The test runner was added in commit 071dbab9; a fresh CI run against the final integrated diagnostics commit is required. Earlier successful CI on 0cd0a621 predates the diagnostic additions.
- No hardware flashing, RF transmission, or PR merge performed. PR #1 remains draft.


## 2026-12-01 — USB serial diagnostic access boundary and operator guide

- Moved the diag command handler out of the generic MeshCore command dispatcher into an explicit USB-serial-only method. The physical USB serial loop invokes it before the ordinary CLI; Ethernet and mesh-admin command paths do not invoke it. This closes the earlier ambiguity where sender_timestamp==0 was shared by USB serial and Ethernet CLI.
- Added an operator-facing USB-C setup and current-command guide to docs/USB_SERIAL_MANAGEMENT.md: data-cable requirement, serial-port discovery hints for Windows/macOS/Linux, 115200 8N1, CR/CRLF, local-echo setting, available diag commands, level/filter meanings, a suggested lab session, output-drop caveat and explicit notice that the numbered config menu is still pending.
- No configuration menu or hardware validation is claimed complete. No flash or RF transmission performed.


## 2026-12-01 — USB configuration persistence review

- Inspected the actual `NodePrefs`, `CommonCLI`, and Repeater startup/serial-dispatch paths before implementing menu writes.
- Confirmed the existing `NodePrefs` model and `CommonCLI` serializer should remain the source of truth; avoid a parallel configuration model.
- Identified a critical persistence hazard: the current NRF52/STM32 preference writer removes `/prefs.json` before opening its replacement. The higher-level save callback also ignores the writer's boolean result and clears the dirty state. This is not safe enough for a new guided configuration menu.
- Set the implementation gate in `docs/USB_SERIAL_MANAGEMENT.md`: alternate-slot persistence, full reopen/readback validation, preservation of the last known-good settings, and fault-injection tests before exposing editable settings. This gate was subsequently satisfied by the two-slot implementation recorded below.
- The Room service's current enable state is derived from successful distinct Room filesystem initialization; it is not yet an independent persisted user preference. Do not present it as a configurable toggle until boot/recovery semantics are designed and tested.
- CI on commit `707a3c1217c7ae180540c2665b169063dcea0fa2`: native unit-test workflow passed. The full PR firmware/resource matrix was still running at the time of inspection; SenseCAP target was in progress. No new resource figures claimed.
- No hardware flashing, RF transmission, or PR merge performed. PR #1 remains draft.


## Development log — preference dirty-state preservation (2026-12-01)

**Change:** the Repeater and standalone Room Server save callbacks now report whether the filesystem writer succeeded. `CommonCLI` clears the in-memory preference dirty flag only after a successful save; a failed save leaves the configuration marked dirty so the failure cannot be silently treated as persisted.

**Scope at that point:** this was a correctness fix to the save-result contract, before the transactional two-slot implementation was added. The then-current single-file `/prefs.json` writer still had platform-specific remove/overwrite behavior. A two-slot experiment was added afterward and then removed on 2026-12-01; the current implementation is again the simple single-file path described in `docs/PREFS_PERSISTENCE.md`.

**Verification:** source-level change; native tests and the firmware matrix are required on the resulting commit. No hardware writes or RF tests were performed.


## Development log — first complete SenseCAP resource comparison (2026-12-01)

The PR Build Check for `5224f878bc6eb626d753f77bf9c14f3d3fde51c0` completed successfully (run [46560236588](https://github.com/BenBeg/MeshCore/actions/runs/46560236588)). All 16 firmware matrix targets and both resource-audit jobs passed. The production comparison is recorded in [docs/RESOURCE_AUDIT.md](./docs/RESOURCE_AUDIT.md).

The combined SenseCAP image is 387,688 bytes versus 365,396 bytes for the pinned upstream stock Repeater (+22,292 bytes, +6.10%). Static data+BSS increases by 13,664 bytes and linker-reserved heap decreases by the same amount, to 186,980 bytes. The configured application FLASH region leaves 320,920 bytes of BIN-based headroom. These are linker/build figures only; runtime heap fragmentation, stack high-water, concurrent queue pressure, forwarding latency and sleep/power behavior remain unmeasured.

**Serializer source clarification:** the combined Repeater's actual `NodePrefs` type is declared in `src/helpers/CommonCLI.h` and is used by `examples/simple_repeater/MyMesh.h`. `examples/companion_radio/NodePrefs.h` is a separate Companion application type and is not the Repeater preferences object. Persistence work must target the CommonCLI/Repeater `NodePrefs` path, preserving its existing serializer and CLI compatibility.


## 2026-12-01 — Transaction-safe Repeater NodePrefs slots (subsequently removed)

- Added the versioned `NodePrefsSlotHeader` envelope and native validation/generation tests. The format preserves the existing JSON serializer payload and caps it at 4096 bytes.
- Integrated two-slot save/load into the shared `CommonCLI` persistence path used by the Repeater. Saves remove/write only the inactive slot, detect short serializer writes, finalize the header after payload close, then reopen, verify exact size/checksums and parse into a temporary `NodePrefs` before changing active-slot metadata.
- Boot validates both slots, selects the newest generation with wrap-safe ordering, and falls back to the other valid slot if the preferred slot fails on its second read. Invalid slot files are preserved; if both are invalid, the loader does not fall back to legacy data or auto-format.
- Added staged value-copy support so nested serializer pointers remain bound to the live `NodePrefs`; complete string buffers are initialized before parsing.
- Legacy `/prefs.json` and `/com_prefs` are retained until a replacement slot passes readback. The binary migration reads every field exactly into a staged object, rejects any short read, terminates fixed-width strings and sanitizes values before publishing.
- Added native fault-injection tests for failure at inactive-slot removal, payload write, header finalization and readback; transaction sequencing is shared with production code.
- Documentation: [PREFS_PERSISTENCE.md](./docs/PREFS_PERSISTENCE.md), [USB_SERIAL_MANAGEMENT.md](./docs/USB_SERIAL_MANAGEMENT.md), and this log. Stale Canadian RF-compliance gates were removed; selected preset remains 910.525 MHz / SF7 / 62.5 kHz / CR5.
- **Native CI:** run [46564176254](https://github.com/BenBeg/MeshCore/actions/runs/46564176254) passed **113/113** tests on commit `80b4006192d9bf64427f95aae4ba6d5fb1ed17da`; all seven `NodePrefsSlotCore` tests passed.
- **Firmware CI:** PR Build Check run [46564176205](https://github.com/BenBeg/MeshCore/actions/runs/46564176205) passed all 16 firmware targets plus stock, Room-only, combined production and instrumented resource audits. Both resource artifacts were uploaded and inspected.
- Latest combined SenseCAP image: BIN 391,656 bytes; `.text` 389,792; `.data` 1,864; `.bss` 46,692; linker `.heap` 186,964. Versus stock, BIN is +26,260 bytes (+7.19%), static data+BSS +13,680 bytes, and linker heap reserve −13,680 bytes. Runtime resource qualification remains pending device measurements.
- Hardware flashing, RF transmission/testing, PR merge and marking the PR ready remain out of scope without separate authorization.


## 2026-12-01 — Repeater preference boot validation follow-up

- Boot scans both bounded slot headers first, selects by wrap-safe generation, and performs one complete parser/checksum pass on the preferred slot. The full read must match the scanned header; a failed preferred read falls back to the other header-valid slot without publishing partial values.
- The payload checksum is computed over the exact bytes consumed by the serializer parser, avoiding a separate checksum pass followed by an unchecked parse pass.
- A production-shared exact-read helper handles short positive filesystem reads and rejects truncation. Legacy binary migration remains staged, checks the complete 295-byte layout and terminates fixed-width strings before exposing them to C-string operations.
- Failed first-time legacy migrations attempt to remove the uncommitted first-slot artifact, retain the original legacy source and keep the live preferences dirty for a later retry.
- Native tests cover header selection/fallback, short-read handling at every truncation boundary, and inactive-slot payload/header byte-boundary fault injection.
- Removed the remaining Canadian RF-compliance gate from the SenseCAP integration guide. The selected North American preset remains 910.525 MHz / SF7 / 62.5 kHz / CR5.
- **Native CI:** [run 46565648265](https://github.com/BenBeg/MeshCore/actions/runs/46565648265) passed **116/116** tests, including all ten NodePrefs slot-core tests, on commit `244988322e1ed0d81cd023d58c6b38989f1d421a`.
- **Firmware/resource CI:** [run 46565648231](https://github.com/BenBeg/MeshCore/actions/runs/46565648231) passed **18/18 jobs** on the same commit: all 16 firmware matrix targets and both resource-audit jobs. The combined SenseCAP image is 392,536 bytes, with 316,072 bytes of configured flash headroom; static data+BSS is 48,556 bytes and the linker heap reserve is 186,964 bytes. See [RESOURCE_AUDIT.md](./docs/RESOURCE_AUDIT.md).
- Hardware flashing, RF transmission/testing, PR merge and marking the PR ready remain out of scope without separate authorization.


## 2026-12-01 — Earlier exact-head verification (0df2631; superseded)

- Rechecked the branch ref and PR #1: exact head is `0df2631b0bcf0f5aff8b08e71908e9b4697ab969`; PR remains open and draft. The head commit only reconciles the resource-audit summary table with the just-built production artifact.
- Requested historical run [46561164059](https://github.com/BenBeg/MeshCore/actions/runs/46561164059) completed successfully (18/18 jobs) on `107c781291c9e5f72e4e217cfd6d27cdb35266c8`; it is superseded by the exact-head verification below.
- **Native tests:** [run 46566858119](https://github.com/BenBeg/MeshCore/actions/runs/46566858119) passed **116/116** test cases on the exact current head, including all ten `NodePrefsSlotCore` tests. Elapsed workflow time was approximately **54 seconds**.
- **Firmware matrix/resource audit:** [run 46566858097](https://github.com/BenBeg/MeshCore/actions/runs/46566858097) passed **18/18 jobs** on the exact current head: all 16 firmware matrix targets plus the upstream-stock and fork Room-only/combined resource-audit jobs. Elapsed workflow time was approximately **3m54s**.
- Downloaded and inspected both resource-report artifacts from that exact-head run. Stock SenseCAP Repeater BIN: **365,396 bytes**. Combined Repeater + Room production BIN: **392,536 bytes** (**+27,140 bytes / +7.43%**). Combined static data+BSS: **48,556 bytes**; linker heap reserve: **186,964 bytes**; configured application flash headroom: **316,072 bytes**. The diagnostic image is **394,248 bytes** with **314,360 bytes** of BIN-based headroom. Detailed ELF and per-function stack estimates are in [RESOURCE_AUDIT.md](./docs/RESOURCE_AUDIT.md).
- The exact-head run had no failed jobs. Rapidly superseded earlier attempts were cancelled; they do not represent failures on the current commit.
- A repository-wide documentation scan found no remaining Canadian/ISED RF-compliance gate. The selected North American profile remains **910.525 MHz / SF7 / 62.5 kHz / CR5**.
- No device was flashed, no RF transmission/testing was performed, and PR #1 was not merged or marked ready for review.


## 2026-12-01 — USB management navigation first increment

- Added a fixed-size, non-blocking USB menu state machine with explicit enter, page navigation, back/help/exit and save actions.
- Integrated the menu only in the physical USB serial line-dispatch path. Ethernet and mesh-admin CLI paths cannot invoke it. Existing diagnostic commands pass through while the menu is open; exiting restores the existing CLI.
- Added read-only pages for system, Repeater radio/forwarding, Room journal, ACL counts, filesystem state, power-saving state, diagnostic commands, backup/restore status and save.
- Page 9 saves the current NodePrefs through the normal single-file `/prefs.json` path and reports the save callback result.
- **Menu resource cost:** SenseCAP combined production BIN increased by 1,936 bytes versus the preceding persistence-only build; `.bss` is unchanged. The USB menu handler stack frame is 56 bytes in the target compiler `.su` report.
- Added native parser/navigation tests. This increment intentionally does not expose configuration edits, Room credential changes, secret export/import, destructive actions or reboot controls; those require staged validation and separate tests.
- Documented USB connection, 115200 8N1, menu navigation, page semantics and current limitations in [USB_SERIAL_MANAGEMENT.md](./docs/USB_SERIAL_MANAGEMENT.md).
- **Verification:** native run [46568515364](https://github.com/BenBeg/MeshCore/actions/runs/46568515364) passed 123/123; PR Build Check run [46568515346](https://github.com/BenBeg/MeshCore/actions/runs/46568515346) passed all 16 firmware targets and both resource-audit jobs.
- Hardware flashing, RF testing, PR merge and marking the PR ready remain out of scope.


## 2026-12-01 — Legacy migration and USB save-path hardening

- Source review found that the unchanged `ConfigSerializer::loadSerial` returns success when EOF occurs before the first token. An empty or whitespace-only legacy `/prefs.json` left by an interrupted old single-file write could otherwise be mistaken for valid defaults and migrated.
- Added a production-shared JSON-root preflight for both slot payloads and legacy JSON. It accepts JSON whitespace, requires the first non-whitespace byte to be `{`, rewinds before the normal parser/hash pass, and caps legacy JSON at the 4096-byte slot limit. The existing serializer schema and parser remain unchanged.
- Added native coverage for leading whitespace, a nonzero offset, empty input, whitespace-only input and non-object roots.
- Inspected the exact pinned SenseCAP nRF52 Adafruit LittleFS source at framework commit `d541301665b40959682252911e57b11df3ee651a`: `FILE_O_WRITE` maps to `LFS_O_RDWR | LFS_O_CREAT` without truncation; explicit `seek(0)` rewrites the header in place. Full post-close readback remains necessary because `flush()` and `close()` expose no status.
- Routed the USB menu's explicit save action through a new public `CommonCLI::savePrefsNow()` wrapper, preserving the same advert-interval normalization and dirty-state handling as ordinary CLI saves.
- Hardware flashing, RF testing, PR merge and marking the PR ready remain out of scope.

## 2026-12-01 — Exact-head verification after migration and USB save-path hardening

- Rechecked PR #1 and branch `feature/sensecap-repeater-room`: current head is `3fe0ed8b732afbe8060b865171736ac200d8f595`; PR remains **open and draft**.
- The requested historical run [46561164059](https://github.com/BenBeg/MeshCore/actions/runs/46561164059) passed 18/18, but its resource artifacts are tied to older revision `107c781291c9e5f72e4e217cfd6d27cdb35266c8`. It is superseded by the current-head results below.
- **Native tests:** [run 46569900893](https://github.com/BenBeg/MeshCore/actions/runs/46569900893) passed **124/124** test cases. All **11** NodePrefs slot-core cases passed, including JSON-root preflight, exact-read truncation, byte-boundary payload/header fault injection and newest-slot fallback. Native job wall time was approximately **1m19s**.
- **Firmware matrix/resource audit:** [run 46569900920](https://github.com/BenBeg/MeshCore/actions/runs/46569900920) passed **18/18 jobs** on the exact source revision: all 16 firmware targets plus both stock/fork resource-audit jobs. Matrix/resource job wall time was approximately **4m15s**.
- Downloaded and inspected both exact-head resource archives. Stock SenseCAP Repeater BIN: **365,396 bytes**. Combined Repeater + Room production BIN: **394,744 bytes** (**+29,348 bytes / +8.03%**). Combined static data+BSS: **48,556 bytes**; linker heap reserve: **186,964 bytes**; configured application flash headroom: **313,864 bytes**. Room-only BIN: **364,644 bytes**; combined diagnostic BIN: **396,456 bytes**. See [RESOURCE_AUDIT.md](./docs/RESOURCE_AUDIT.md).
- The diagnostic `.su` report shows a largest individual frame of **2,352 bytes** in `ge_double_scalarmult_vartime`; `CommonCLI::loadPrefs` and `readPrefsSlot` each report **768 bytes**. These are per-function compiler estimates, not runtime stack high-water or complete call-chain measurements.
- A current-branch documentation scan found no remaining Canadian/ISED RF-compliance gate. The selected North American preset remains **910.525 MHz / SF7 / 62.5 kHz / CR5**.
- No firmware was flashed, no RF transmission/testing was performed, and PR #1 was not merged or marked ready for review.

## 2026-12-01 — Revert Repeater NodePrefs to simple persistence

- Removed the experimental two-slot `/prefs.0` and `/prefs.1` Repeater preference store, its versioned headers, generation/checksum logic, readback transaction, fallback loader and dedicated native fault-injection helper/tests.
- Restored the established CommonCLI `/prefs.json` serializer path: `NodePrefs::saveSerial()` writes the existing JSON schema, and `NodePrefs::loadSerial()` reads it without changing the phone protocol or CLI format.
- Retained the existing hardened legacy `/com_prefs` reader and its staged validation/sanitization for migration. Legacy data is retained after the JSON save.
- Kept ordinary save failure reporting and dirty-state behavior: a failed filesystem open or serializer save does not clear the dirty flag. No power-loss durability guarantee is claimed.
- Updated the USB management save action and documentation to describe the simple save path. `docs/PREFS_PERSISTENCE.md` now explicitly distinguishes Repeater preferences from Room journal/ACL persistence, which retain their separate integrity mechanisms.
- Decision rationale: Repeater preferences change infrequently and are recoverable by reflashing/reconfiguring; transactional recovery was not worth its extra code and resource cost.
- No physical testing, hardware flashing, RF transmission/testing, PR merge or ready-for-review transition is included.


## 2026-12-01 — Repeater scheduling and Room storage isolation

- Raised `ROOM_TX_PRIORITY` from 4 to `0xFE`. The shared `PacketQueue` selects the smallest numeric priority first; Repeater flood-forwarding priority increases with path depth, so the former value could outrank long-path Repeater forwarding. A native test now verifies direct and maximum-depth Repeater packets precede Room packets.
- Deferred Room ACL saves to a storage window where the radio is in RX mode and both inbound/outbound packet queues are empty. At most one durable Room operation is performed per idle loop pass.
- Moved both remote-admin and local USB `room.post` commands into the bounded Room post queue. Journal append/compaction no longer runs synchronously in those command callbacks. Failed posts remain queued for a five-second retry; contacts persistence waits until no post work is pending.
- Added native tests for queue priority ordering, local-versus-client Room post identity, idle RX storage-window gating and contacts-save scheduling.
- Source audit follow-up: Room anonymous login still references Repeater `_prefs.password`, `_prefs.guest_password` and `_prefs.allow_read_only`. Separate Room authentication settings remain required before claiming full credential isolation.
- The last completed preference-simplification baseline was `7ec429474abc31eb551666aab023c796bba1552c`: 113/113 native tests and 18/18 firmware/resource jobs passed. The additional scheduling/storage changes are at `17a1bb4c4d2adc9c2b32b3b14379ff935448981d`; current-head CI runs 46575915360 (native) and 46575915300 (firmware/resource matrix) were pending when this note was written.

## 2026-12-01 — Repeater-first Room TX and idle-window storage

- Reserved Room TX priority `0xFE`; the PacketQueue selects lower numeric values first, while Repeater forwarding priorities can reach 63. Room ACKs, adverts and post-sync traffic therefore remain behind every Repeater forwarding/control packet. Native priority tests cover direct Repeater traffic, maximum-depth forwarding and scheduled Room packets.
- Added a fixed-capacity two-entry Room post work queue. Receive callbacks copy author, timestamp, bounded text, path-hash size and attempt-specific ACK hash; temporary packet/decryption buffers are never retained.
- The dispatcher runs before `roomLoop()`. Journal append/compaction runs only while the radio is receiving and both inbound/outbound packet queues are empty. At most one durable Room operation is performed per idle loop pass; Room ACL saves are postponed while a post is pending or another storage operation ran.
- Client posts are ACKed only after journal append/read-back verification and replay-state advancement. Queue saturation or storage failure withholds the ACK; storage failures retain the queued work and retry after five seconds. Duplicate retries coalesce by author/timestamp/content and update the attempt-specific ACK hash.
- Local `room.post <message>` commands use the same deferred queue and return `Queued`, which means accepted into RAM, not yet durable. The operator guide and integration guide now document this distinction and the idle-window behavior.
- Native coverage was added for queue copying/order, retry coalescing, saturation/retry, local/client separation, strict Room TX priority and idle-only storage scheduling.
- Current exact-head workflows are running for the documentation-updated branch revision; no successful result is claimed until both workflows finish on that exact SHA.
- No hardware flashing, physical power-interruption test, RF transmission/testing, PR merge or ready-for-review transition was performed.


## 2026-12-08 — Exact-head firmware/resource verification and native-test CI follow-up

- **Verified source revision:** c0895018c87f07cc741905fbf3ae1ed3bf3d2742 (PR #1, still open and draft at the time of this update).
- **Firmware/resource CI:** [PR Build Check run 47976194622](https://github.com/BenBeg/MeshCore/actions/runs/47976194622) completed successfully: **18/18 jobs passed**, comprising all 16 firmware targets plus both resource-audit jobs (stock baseline and fork images).
- Downloaded and inspected both resource artifacts from that exact run. Stock SenseCAP Repeater BIN: **365,396 bytes**. Combined Repeater + Room production BIN: **403,240 bytes** (**+37,844 bytes / +10.36%**). Room-only BIN: **360,948 bytes**. Combined static data+BSS: **48,796 bytes**; linker heap reserve: **186,724 bytes**. The combined production build reports 403,240 bytes of flash used from the 708,608-byte application region and 48,796 bytes RAM used from 235,520 bytes; the corresponding linker headroom is 305,368 bytes flash and 186,724 bytes heap reserve.
- The instrumented resource-audit build reports a largest individual compiler stack frame of **2,352 bytes** in existing ge_double_scalarmult_vartime; the USB menu command handler is **640 bytes**. These are per-function static frames, not a worst-case call chain or runtime stack high-water measurement. The runner did not provide arm-none-eabi-readelf, so ELF program headers were not captured.
- **CI gap identified and addressed:** the PR Build Check workflow previously built the firmware matrix but did not execute native tests. Added a native-tests job to run both pio test -e native and pio test -e native_kiss_modem. This workflow-only change is commit c0895018c87f07cc741905fbf3ae1ed3bf3d2742; a new run on this exact commit is still required before claiming the native suite passes. The GitHub connector did not expose a workflow-dispatch action, and no run for this new commit was present when checked.
- Resource values are linker/build measurements only. Runtime heap fragmentation, actual task stack high-water, BLE callback stack, packet/queue peaks, radio load, forwarding latency, sleep behavior and power consumption remain unmeasured. No hardware was flashed, no RF test was performed, and PR #1 was not merged or marked ready.


## 2026-12-08 — Exact-head native and firmware/resource CI verification

- **Verified source revision:** `69a0dd9523c27a2d39d8b64810a68b3c156ad110` (PR #1, still open and draft).
- **PR Build Check run #242:** [run 47977429552](https://github.com/BenBeg/MeshCore/actions/runs/47977429552) completed with **19/19 jobs successful** on the exact branch head above.
- The 19 jobs comprise **16/16 firmware matrix targets**, the **Native unit tests** job (both `pio test -e native` and `pio test -e native_kiss_modem` steps succeeded), and both resource-audit jobs (upstream stock SenseCAP baseline and fork Room-only/combined/instrumented images).
- Both resource artifacts were uploaded successfully: `sensecap-stock-repeater-resource-report` and `sensecap-fork-resource-reports`. Their artifact records identify the same exact branch SHA. The build-size measurements recorded above remain the latest inspected numeric measurements; run #242 confirms the audit builds and artifact capture pass again on `69a0dd9`.
- This closes the earlier native-test CI gap: native tests are now part of the PR Build Check itself, and have passed on the current branch head. Do not confuse this CI result with hardware/runtime validation.
- Runtime heap fragmentation, task/BLE stack high-water, packet/queue peaks, radio forwarding latency, sleep behavior and power consumption remain unmeasured. No hardware was flashed and no RF test was performed. PR #1 remains draft and unmerged.


## 2026-12-08 — Resource optimization phase started

- Established the exact pre-optimization SenseCAP baseline from PR Build Check run 47977429552 on SHA `69a0dd9523c27a2d39d8b64810a68b3c156ad110`: combined production ELF `.text` 401,368 B, `.data` 1,864 B, `.bss` 46,932 B and linker `.heap` reserve 186,724 B. Native CI on that baseline passed 126/126 native and 8/8 KISS modem tests.
- Source audit identified two peer-index arrays storing only ACL indexes. Changed both from 32-bit `int` to `uint8_t`, guarded by `static_assert(MAX_CLIENTS <= 255)`. With default `MAX_CLIENTS=32`, expected static RAM reduction is 192 B. This is a calculated expectation, not yet a measured saving.
- Added the optimization baseline, candidate ranking and acceptance criteria to `docs/RESOURCE_AUDIT.md`. Next candidates are the Room post cache, separate Room ACL capacity/layout, packet-pool sizing (only after peak-occupancy evidence), and USB/menu state.
- Latest branch/PR head is `733953664a080b26bce20e7aa6d233829f02deec`. GitHub currently reports no check runs for this SHA; the byte-sized index change is therefore **not yet CI-verified**. Do not claim it builds or that the 192 B saving is confirmed until a fresh exact-head run and resource report complete.
- No protocol, ACL capacity, persistence format, Room history limit, packet pool size, hardware, or RF behavior was intentionally changed. PR #1 remains draft.



## 2026-12-08 — Resource optimization results and exact-head verification

- **Exact branch head:** `7ab3c5d18f3b80d270f24daae52cb363a242666a`.
- **CI:** [PR Build Check run 47988905928](https://github.com/BenBeg/MeshCore/actions/runs/47988905928) passed **19/19 jobs**: 16 firmware targets, both resource-audit jobs and native tests. Native suite: **129/129**; KISS modem suite: **8/8**.
- Downloaded and inspected the resource artifacts. Combined production BIN: **403,368 B**; ELF `.text`: **401,504 B**; `.data`: **1,864 B**; `.bss`: **46,740 B**; linker `.heap`: **186,916 B**. Combined diagnostic BIN: **405,656 B**, with `.bss` 46,796 B and linker `.heap` 186,860 B. Room-only BIN: **360,948 B**. Stock Repeater BIN: **365,396 B**.
- Combined production image is **37,972 B (+10.39%)** above stock; static data+BSS is **48,604 B**, **13,728 B** above stock. BIN-based headroom in the 708,608-byte application region is **305,240 B**. Linker heap reserve is not runtime free-heap evidence.
- Compiler `.su` frames: `roomStorePost()` **24 B**, `processRoomPostQueue()` **80 B**, `handleRoomCommand()` **112 B**, `onRoomPeerDataRecv()` **272 B**. The source-level direct-record rewrite was rejected after it increased `roomStorePost()` to 368–408 B; restoring compiler-friendly `RoomPostInfo` staging returned it to 24 B. Chunked journal readback verification remains enabled.
- Resource optimization decision: retain the shared `ClientInfo` / `ClientACL` implementation for both identities; do not specialize ACL storage. Keep the separate 32-byte peer-index arrays and the 36-packet pool; neither offers a justified low-risk saving without additional coupling or occupancy evidence. Keep the in-memory 32-post Room cache rather than adding synchronous journal reads to the Repeater loop.
- No hardware flashing, RF testing, PR merge or ready-for-review transition occurred. Runtime heap/stack high-water, forwarding latency, RF behavior and sleep/power measurements remain unverified.


## Development log — USB menu simplification

The USB menu no longer advertises an unimplemented backup/restore page. The former page 9 save action is now page 8, keeping navigation contiguous and removing a misleading status-only placeholder. The duplicate `edit ...` command parser was also removed in favor of the numbered setting prompts. This preserves the useful management workflow while reducing duplicate parsing logic; no Room service, Repeater protocol or radio behavior changed. CI validation is pending for the resulting branch head.


## 2026-12-08 — Exact-head CI and resource audit verification (f246b91)

- **Verified branch head:** `f246b9126c4c36ea00aa207ba67d43fc038b2c84`. The latest change removes six lines of an obsolete USB-menu parser test that still referenced the removed `usbConfigStageEdit()` function; no firmware behavior changed.
- **PR Build Check:** [run 47998317932](https://github.com/BenBeg/MeshCore/actions/runs/47998317932) completed successfully in approximately **4m23s**, with **19/19 jobs passed**: 16 firmware targets, both stock/fork resource-audit jobs, and Native unit tests. Native suite: **127/127**; KISS suite: **8/8**.
- Downloaded and inspected both resource artifacts from this exact run. Stock SenseCAP Repeater BIN: **365,396 B**. Combined production BIN: **402,296 B** (**+36,900 B / +10.10%**). Room-only BIN: **360,884 B**. Combined diagnostic BIN: **404,584 B**.
- Combined production ELF sections: `.text` **400,424 B**, `.data` **1,864 B**, `.bss` **46,740 B**, linker `.heap` reserve **186,916 B**. Stock comparison: `.text` **363,528 B**, `.data` **1,860 B**, `.bss` **33,016 B**, linker `.heap` reserve **200,644 B**. Combined static `.data + .bss` is **48,604 B**, an increase of **13,728 B**; linker heap reserve is **3,728 B lower** than stock.
- Diagnostic build adds **2,288 B** to production BIN and **56 B** to `.bss`. The runner lacked `arm-none-eabi-readelf`, so program-header/load-segment reporting was unavailable.
- These are build/linker measurements, not runtime free-heap, fragmentation, stack high-water, queue-peak, BLE callback stack, forwarding-latency, RF, sleep-current or power measurements. No hardware was flashed and no RF test was performed. PR #1 remains open, draft and unmerged.
- **Remaining source-level test gap:** identity-aware receive tries each matching local identity and accepts the one whose MAC authenticates; Room and Repeater peer-index maps are separate. Automated native coverage for truncated destination-hash collisions across both identities remains desirable. The source path was reviewed, but that collision case is not described as end-to-end tested.


## 2026-12-08 — Documentation revision CI verification (62c9a5d)

- **Exact source revision:** `62c9a5d34a667bbef1badc23ac9f55017559e777`. This commit updated only project verification/resource documentation; no firmware source changed relative to `f246b91`.
- **PR Build Check:** [run 47999329566](https://github.com/BenBeg/MeshCore/actions/runs/47999329566) completed successfully in approximately **4m33s**, with **19/19 jobs passed**: all 16 firmware targets, both resource-audit jobs, and native tests. Native suite: **127/127**; KISS modem suite: **8/8**.
- Both exact-head resource artifacts were downloaded and inspected: `sensecap-stock-repeater-resource-report` (artifact **16140812421**) and `sensecap-fork-resource-reports` (artifact **16139544135**). Measurements are unchanged from the immediately preceding source revision: stock BIN **365,396 B**; combined production BIN **402,296 B** (+36,900 B / +10.10%); Room-only BIN **360,884 B**; combined diagnostic BIN **404,584 B**. Combined production `.data + .bss` is **48,604 B**; linker `.heap` reserve **186,916 B**.
- The diagnostic image and all builds pass CI. Runtime heap/stack high-water, queue peaks under RF load, actual forwarding latency, physical interoperability, sleep current and power remain unmeasured. No hardware was flashed and no RF test was performed.
- Automated identity-selection tests for truncated destination-hash collisions remain a known gap. Source inspection shows identity-specific ACL lookup followed by MAC authentication and one-service dispatch, but this case is not yet covered by a dedicated native integration test.


## 2026-12-08 — Identity dispatch collision coverage

- Extracted the allocation-free `findAuthenticatedIdentity()` selector into `src/helpers/IdentityDispatchCore.h` and used it in both encrypted peer datagram and anonymous-login dispatch. The production authenticator remains `Utils::MACThenDecrypt`; destination-hash matches alone never select a service.
- Added `test_identity_dispatch_core` native coverage for a one-byte destination-hash collision where the first candidate fails authentication and the second succeeds, exactly-one dispatch, null/mismatched candidates, stop-after-first-success and all-candidates-fail behavior.
- The native test exercises the production selection helper with a simulated authenticator. It does not replace cryptographic MAC testing or full Mesh packet integration. Physical stock-client interoperability remains outstanding.


## 2026-12-08 — Authenticated identity dispatch test and exact-head CI (b5e2953)

- **Exact source revision:** `b5e2953ffe8cdb44228a099d3312243c59f557a1`. The allocation-free `findAuthenticatedIdentity()` selector is used by both encrypted peer datagram and anonymous-login receive paths. It checks each destination-hash candidate and accepts only the first one whose authenticator succeeds.
- **PR Build Check:** [run 48000955809](https://github.com/BenBeg/MeshCore/actions/runs/48000955809) passed **19/19 jobs** in approximately **4m23s**: all 16 firmware targets, both resource-audit jobs, native tests and KISS modem tests. Native suite: **131/131**; KISS suite: **8/8**.
- Four new native `IdentityDispatch` cases cover a one-byte destination-hash collision resolved by authentication fallback, exactly-one dispatch, null/mismatched candidates, stop-after-first-success and all-candidates-fail behavior. These test the production selector with a simulated authenticator; full cryptographic packet integration and physical interoperability remain outstanding.
- Exact-head artifacts downloaded and inspected: stock report **16141541012**, fork report **16141781012**. Stock BIN **365,396 B**; combined production BIN **402,360 B** (**+36,964 B / +10.12%**); Room-only BIN **360,948 B**; combined diagnostic BIN **404,648 B**.
- Combined production ELF: `.text` **400,488 B**, `.data` **1,864 B**, `.bss` **46,740 B**, linker `.heap` reservation **186,916 B**. Static `.data + .bss` is **48,604 B**, +**13,728 B** versus stock. Linker heap reservation is 3,728 B lower than stock; this is not runtime free-heap evidence. The selector adds **64 B** to the production BIN versus the previous audit and does not increase `.data` or `.bss`.
- Runtime heap/stack high-water, queue peaks under sustained RF load, forwarding latency, physical interoperability, sleep-current and power remain unmeasured. No hardware was flashed and no RF test was performed.


## 2026-12-08 — real MeshCore crypto in identity-dispatch native tests

- Extended `test_identity_dispatch_core` to use the production `Utils::encryptThenMAC()` and `Utils::MACThenDecrypt()` implementations rather than only a simulated authentication callback.
- A new truncated-destination-hash collision test encrypts with the second candidate's shared secret, verifies that the first candidate fails the real MAC check, and confirms that the second candidate alone receives the plaintext.
- A second test corrupts the transmitted MAC and verifies that the selector rejects the packet without dispatching it.
- Added the upstream Crypto library dependency to the native test environment so the same production AES/HMAC implementation is linked on the host. This tests the real MeshCore crypto primitive plus the production candidate-selection helper; it is not yet a full `Mesh::onRecvPacket()` integration test, nor a test of the platform-specific nRF CC310 hardware-crypto backend.
- CI validation pending on this commit. No hardware or RF activity.


## 2026-12-08 — Stock encrypted-packet authentication limits

- Source constants: `CIPHER_MAC_SIZE = 2`, `CIPHER_KEY_SIZE = 16`, `CIPHER_BLOCK_SIZE = 16` and `PUB_KEY_SIZE = 32`.
- `Utils::encryptThenMAC()` computes HMAC-SHA256 over the AES ciphertext using the 32-byte shared secret, then places only the first two bytes of the digest on the wire. `Utils::MACThenDecrypt()` recomputes the tag, compares those two bytes, and decrypts only on a match.
- A random incorrect key has a 1/65,536 chance of matching a 16-bit tag per independent attempt. This is a protocol limitation, not a weakness in SHA-256 itself. The likely motivation is LoRa packet/airtime efficiency, but the original rationale is not documented in the inspected source.
- Keep the stock packet format unchanged for compatibility. Any longer tag requires an explicit versioned/negotiated protocol design; do not silently alter the two-byte field.
- Native crypto tests must compile `Utils.cpp` against the real AES/SHA library. The generic native mocks are intentionally non-cryptographic, so `MESHCORE_USE_REAL_CRYPTO` now selects the actual library only for this translation unit and the dedicated crypto test's SHA vector.


## 2026-12-09 — production peer-candidate authentication coverage

- Extracted `findAuthenticatedPeer()` as a small allocation-free helper and wired the real `Mesh::onRecvPacket()` peer loop through it. The callback preserves the production rule that a failed MAC advances to the next source-hash candidate, while an authenticated packet claims the candidate even if its payload is malformed.
- Added native tests using the production AES/HMAC implementation for a source-hash collision where the first peer key fails and the second authenticates, and for an authenticated malformed PATH payload that must stop candidate fallback. The tampered-MAC rejection test now also exercises the peer selector used by production.
- The focused helper-level receive tests and full production `Mesh::onRecvPacket()` receive-path integration tests passed in [CI run 48232394477](https://github.com/BenBeg/MeshCore/actions/runs/48232394477), including real peer source-hash collision fallback, anonymous ECDH destination-hash collision, and authenticated malformed PATH suppression. Valid and tampered advertisement signatures also passed their production receive-path tests in [CI run 48232867361](https://github.com/BenBeg/MeshCore/actions/runs/48232867361). Physical interoperability remains outstanding.

- Native build note: the Crypto package also compiles its RNG translation unit; the host Arduino mock now provides a deterministic `micros()` implementation so this unused RNG component can compile without introducing a fake crypto primitive. This affects tests only, not firmware.


## 2026-12-09 — isolate production-crypto native tests

- Split the real AES/HMAC/Ed25519/ECDH identity-dispatch suite into a dedicated PlatformIO `native_crypto` environment. The ordinary `native` suites keep their lightweight mocks and no longer compile the full Crypto library repeatedly.
- Verified by [PR Build Check run 48232867361](https://github.com/BenBeg/MeshCore/actions/runs/48232867361): ordinary native **127/127**, real-crypto identity dispatch **16/16**, KISS **8/8**, and all 16 firmware targets plus both resource audits passed (**19/19 jobs**). The mock-based `test_mesh_tables` suite passes again.
- The split removes repeated Crypto-library compilation from unrelated test executables. Wall-clock timings varied materially between runner instances, so the stable optimization is reduced redundant dependency work rather than a guaranteed elapsed-time saving.
- The change affects test configuration only; production firmware behavior and wire format are unchanged.


## 2026-12-09 — exact-head resource audit and peer-selector cost

- **Source revision:** `811e4008d3f8a39023bae4a025e2b26767f3a661`; **CI:** [run 48232867361](https://github.com/BenBeg/MeshCore/actions/runs/48232867361), **19/19 jobs passed**. All 16 firmware targets and both resource audits passed. Native results: ordinary tests **127/127**, real-crypto identity tests **16/16**, KISS **8/8**.
- Exact-head resource artifacts: stock **16251175875**, fork **16251516151**. Stock BIN **365,396 B**; Room-only **361,028 B**; combined production **402,440 B**; diagnostic **404,712 B**.
- Combined production is **37,044 B (+10.14%)** above stock. Static `.data + .bss` is **48,604 B**, +**13,728 B** versus stock. Linker `.heap` reserve is **186,916 B**, **13,728 B** below stock's 200,644 B; this is not runtime free-heap evidence.
- The peer-candidate selector adds **80 B** to the combined production BIN relative to the previous exact-head audit and does not change production static RAM. Runtime heap/stack, RF forwarding latency, physical interoperability and power remain unmeasured.


- Native test harness adjustment: added the no-argument `Stream::println()` operation to the host Stream mock because production `Identity.cpp` references it in `printTo()`. This is a test-interface completion only; no production behavior changes.
- The ECDH collision test passed in the native crypto step of [CI run 48230702036](https://github.com/BenBeg/MeshCore/actions/runs/48230702036): deterministic Ed25519 keypairs with the same destination-hash byte derived distinct shared secrets, and only the correct identity authenticated the anonymous request.


## 2026-12-09 — cross-implementation Ed25519 signature test

- Added a native crypto test that signs with production `LocalIdentity::sign()` and verifies with production `Identity::verify()`, then rejects both a modified message and a modified signature. This checks interoperability between the repository's Ed25519 signing implementation and the Crypto-library verification implementation used by the identity class.
- Verified in [CI run 48231201720](https://github.com/BenBeg/MeshCore/actions/runs/48231201720): valid signatures pass; modified messages and modified signatures are rejected. No firmware protocol or production behavior changes.


## 2026-12-09 — production Mesh receive-path integration tests

- Added a native test harness around the real `Mesh::onRecvPacket()` and `Dispatcher` implementations, with minimal radio, packet-manager, clock and MeshTables fakes.
- Added end-to-end receive-path tests for encrypted peer source-hash collision fallback, anonymous ECDH destination-hash collision, and authenticated malformed PATH suppression. These tests exercise production packet parsing/dispatch, actual AES/HMAC/ECDH, identity selection, and the do-not-retransmit decision rather than calling only the selector helpers.
- Verified in [CI run 48232394477](https://github.com/BenBeg/MeshCore/actions/runs/48232394477): all three production receive-path integration tests passed within the **14/14** real-crypto native suite. Test-only harness; no production protocol or RF behavior changes.

- The first production receive-harness compile caught a const-correctness mismatch in the test recorder; `selected_identity` now stores a `const LocalIdentity*`, matching the production callback signatures. No production source changes.


## 2026-12-09 — production advertisement-signature receive tests

- Added full `Mesh::onRecvPacket()` advertisement tests using the real Ed25519 signing and verification implementations. A valid signed advertisement must reach `onAdvertRecv`; a tampered signature must not dispatch or forward.
- Verified in [CI run 48232867361](https://github.com/BenBeg/MeshCore/actions/runs/48232867361): valid signed advertisements reached `onAdvertRecv`; tampered signatures were rejected without dispatch or forwarding. Test-only integration coverage; no advertisement format or production protocol changes.


## 2026-12-09 — resource attribution review

- Exact ELF comparison: `the_mesh` grows from **12,128 B** in stock to **25,384 B** combined (**+13,256 B**); new `CustomFS` and `RoomExtraFS` globals are **236 B** each. The 32-entry Room post cache is **6,272 B** by record layout; the separate 32-client Room ACL is the other major RAM cost. Diagnostics queue/history structures account for roughly **0.55 KB**.
- The linker `.bss + .heap` reservation is **233,660 B** stock versus **233,656 B** combined. The extra static state therefore comes out of the linker heap reservation; runtime free heap remains unmeasured.
- Symbol comparison found **40 new symbols of at least 128 B**, totaling **28,998 B**. The largest are the USB menu (**4,696 B**), Room peer receive handler (**2,352 B**), atomic ACL load (**2,288 B**), integer prefs parser (**1,864 B**), Room command handler (**1,728 B**) and journal verification (**1,468 B**).
- Static per-function stack frames top out at **640 B** for the USB menu, **600 B** for login handling, **592 B** for ACL save, **528 B** for ACL load and **520 B** for `Mesh::onRecvPacket()`. These are not nested stack high-water measurements. The production SenseCAP ELF uses CryptoCell `CRYS_ECEDW_Verify`; the larger software Ed25519 verification path is not linked into that image.
- No safe high-value RAM reduction was identified without changing the accepted 32-post cache, independent ACL capacity, or diagnostic behavior. Retain these; use hardware profiling before trading away functionality.


## 2026-12-09 — exact-head resource audit and receive-path validation

- Branch head `63c262962aeb0d98f622c3c2891157d40cb833ea`; [CI run 48233751092](https://github.com/BenBeg/MeshCore/actions/runs/48233751092) passed **19/19 jobs**: 16 firmware targets, both stock/fork resource audits and native tests. Native tests: **131/131**; KISS modem: **8/8**.
- Downloaded and inspected exact-head artifacts **16251096813** (stock) and **16251631440** (fork). Stock BIN: **365,396 B**; Room-only: **361,028 B**; combined production: **402,440 B**; combined diagnostic: **404,712 B**.
- Combined production is **37,044 B (+10.14%)** above stock. Static `.data + .bss` is **48,604 B**, +**13,728 B**. Linker heap reserve is **186,916 B** versus **200,644 B** stock; this is linker accounting, not measured free heap. Combined BIN flash headroom in the configured 708,608-byte application region is **306,168 B**.
- Current compiler stack reports include `CommonCLI::loadPrefs` 712 B, USB menu 640 B, ACL save 592 B, ACL load 528 B, `Mesh::onRecvPacket` 520 B, Room receive 272 B, queue processing 80 B and post storage 24 B. These are per-function estimates, not runtime stack high-water or nested call-chain measurements.
- Real MeshCore MAC/encryption and Ed25519 signing/verification are covered in native tests. No hardware flash, RF test, physical interoperability test or runtime heap/stack/queue/latency/power measurement has been performed.
- Resource review still finds no low-risk steady-state RAM cut worth taking without reducing the accepted 32-post cache, independent ACL capacity or packet-pool margin. Continue with source-level correctness and static analysis; reserve runtime acceptance for the authorized hardware lab phase.


## 2026-12-09 — three-device validation plan (baseline-first)

**Scope correction:** the previously proposed follow-up optimization/reassessment phase is removed. Do not start another resource-optimization pass or change accepted capacities merely to reduce the binary/RAM figures. Preserve the current implementation and move toward controlled validation.

### Mandatory vanilla baseline before testing the fork

Use the actual three-device lab set: one SenseCAP P1-Pro and two ThinkNode M5 units. Before flashing any fork firmware, record the exact vanilla MeshCore firmware version/commit and build identity on all three devices. Preserve the existing P1-Pro original-firmware backup.

1. Flash/install the matching unmodified vanilla MeshCore firmware on all three devices. Record board revision, firmware version, radio configuration, device role, power source, antenna and physical placement.
2. Apply the agreed lab radio preset identically wherever supported: **910.525 MHz, SF7, 62.5 kHz bandwidth, CR5**. Record any stock-firmware limitation rather than silently changing settings.
3. Run a repeatable standard traffic script and save the **raw, unedited vanilla serial/USB logs from all three devices**. Include timestamps and label each file by device, role, firmware build and scenario. Do not rely on screenshots or manually summarized logs.
4. Exercise the same scenarios intended for the fork: startup/advertisement, node discovery, direct messages, room messages and acknowledgements, multi-hop/forwarding where topology permits, peer loss/recovery, and sustained traffic. Keep device placement, antennas, power, traffic sequence and test duration fixed; record environmental differences.
5. Archive baseline logs and a concise run sheet before changing any device to the fork. Verify the baseline files are readable and complete.

### Fork comparison run

Only after the vanilla baseline is captured, install the developed firmware on the devices and repeat the exact same scenario sequence and configuration. Capture the same raw logs and metadata. Keep a clear vanilla-versus-fork separation; never overwrite baseline files.

### Comparison outputs

Produce a side-by-side comparison from the raw logs covering:
- successful delivery and acknowledgement rates by message type;
- latency and retry/forwarding behavior where timestamps and logs support measurement;
- discovery/advertisement and peer-state behavior;
- Room message persistence/retrieval and behavior across reboot, where applicable;
- errors, dropped/duplicate messages, unexpected resets and log gaps;
- any differences in log format or observability, clearly separated from actual protocol behavior.

Record test limitations and any metric that cannot be measured reliably. Do not claim equivalence or improvement from non-equivalent runs. This is a planned lab procedure, not evidence that hardware testing has already occurred.

**Gate:** no fork firmware flashing is to begin until the vanilla three-device baseline logs and run sheet have been captured and retained.


## Windows lab log capture utility

Added `tools/MeshCoreLabCapture/`, a small .NET 8 Windows Forms serial-capture application, plus `.github/workflows/meshcore-lab-capture.yml` to publish a self-contained Windows x64 artifact.

The operator selects COM port, device, validation phase and scenario; the utility captures at 115200 8-N-1 and exports a ZIP containing:
- exact raw serial bytes (`serial.raw.bin`);
- a readable rendering with host receive-chunk timestamps (`serial.timestamped.txt`);
- a JSON manifest with device/phase/scenario, port settings, optional firmware identifier, radio-profile reminder and notes;
- SHA-256 checksums.

This is a passive serial listener, not a flasher or test controller. It does not send serial commands or RF transmissions, and it cannot obtain packet-level diagnostics that the firmware does not emit. The ThinkNode M5 client logs may therefore remain limited; app screenshots/evidence remain part of the lab protocol. Raw bytes are authoritative; text timestamps are chunk-arrival timestamps, not exact event timestamps. Do not share private credentials, QR secrets, keys or unredacted contact databases.

Windows build passed in Actions run [#48717836134](https://github.com/BenBeg/MeshCore/actions/runs/48717836134). The current utility source is unchanged from that successful build; the scenario selector covers the quantified three-device protocol. No hardware has been flashed or tested by adding this utility.


## 2026-12-09 — opt-in ThinkNode M5 serial diagnostics

- Added `ThinkNode_M5_companion_radio_ble_debug` as a separate PlatformIO environment inheriting the standard M5 BLE companion target.
- The diagnostic target enables `MESH_DEBUG=1`, `MESH_PACKET_LOGGING=1` and `BLE_DEBUG_LOGGING=1`, undefines the inherited `DISABLE_DIAGNOSTIC_OUTPUT`, and overrides the board's USB CDC-on-boot default so `Serial` output is available over native USB-C.
- The standard `ThinkNode_M5_companion_radio_ble` environment is unchanged and remains the clean vanilla interoperability/acceptance firmware. The diagnostic image is supplemental, may perturb timing due to logging, and must not be substituted silently into clean acceptance results.
- Added the diagnostic target to the full CI matrix and configured CI to publish the merged firmware image and ELF as `ThinkNode-M5-diagnostic-companion` with build metadata and SHA-256.
- Updated the three-device protocol and Windows capture instructions to use this image only for separately labelled M5 debugging runs. No device has been flashed and no hardware output has yet been verified.


## 2026-12-11 — ACL recovery hardening, fault injection and host benchmark

- Extracted the ACL payload checksum/record validation loop into production-shared `atomicSlotReadPayload()`. Both the initial slot validation and second-pass ACL load now use the same helper and checksum implementation.
- Added fault tests for each record read boundary, malformed records, checksum mismatch, valid payloads and invalid helper arguments. The production caller clears staged ACL state when a second-pass read fails before attempting the alternate validated slot.
- Hardened legacy ACL migration: the file must contain an integral number of 136-byte records and fit the 32-contact capacity. The legacy loader must recover exactly the expected record count before an atomic slot may be committed. Truncated, oversized, unreadable or partially recovered legacy files remain in place; stale in-memory ACL contents are cleared on reload/failure. If the first atomic migration write fails, production attempts to remove its partial slot so the intact legacy ACL can be retried on reboot. If that cleanup also fails, the invalid slot remains fail-closed and the legacy source is retained for manual recovery.
- Added host-side benchmarks for the ACL two-pass payload path at 0, 1, 16 and 32 contacts (5,000 iterations per scenario), plus Room journal scans at 0, 8 and 32 retained posts (1,000 iterations per scenario) and 1,000 verified append transactions. CI reports `[ACL_HOST_BENCH]` and `[ROOM_HOST_BENCH]` timings. These are host-only comparative timings against in-memory payloads/fake storage, not nRF52 flash, runtime, RF or power benchmarks.
- CI for the exact current branch head is queued; compile/test results and benchmark values are pending. No hardware has been flashed and no RF tests have been run.


## 2026-12-12 — ACL whole-file validation, stack reduction and lab firmware packaging

- Factored the production ACL slot reader into shared `atomicSlotReadValidatedFile()`: it validates the complete header, version, generation metadata, count, header hash, every record, payload hash and exact EOF. The production loader uses this same helper.
- Added fake-file fault tests for short header reads, short payload reads at each record boundary, bad magic/version/count/header hash, invalid records, payload checksum mismatch and trailing bytes. The verified header is not published on failure. Existing fallback tests cover retrying the other validated generation.
- Reset ACL active-slot/generation metadata before each load so a corrupt or missing on-disk state cannot inherit stale slot metadata from an earlier in-memory load.
- Reworked the ACL host benchmark to measure the full production-shared whole-file reader (including header and EOF checks) at 0, 1, 16 and 32 contacts. CI writes the results to the `MeshCore-host-benchmarks` artifact rather than relying on runner console output. Room scan/append timings are written to the same artifact.
- Reduced stack use in `roomStorePost()` by removing a duplicate `RoomPostInfo` local and committing to the ring only after the journal append verifies. Reduced the USB menu apply rollback snapshot from a full `NodePrefs` copy to the compact five-field menu model; preserved exact node-name bytes and restored the previous dirty state on failed persistence.
- The resource audit now publishes the top 40 project-owned compiler stack-frame estimates. These are static per-function frame estimates, not runtime stack high-water measurements.
- CI now packages separate vanilla and combined SenseCAP P1-Pro firmware as nRF52 OTA ZIP and UF2, plus vanilla and branch-standard ThinkNode M5 merged images. The M5 diagnostic image remains separate. Every flash artifact carries the source commit and SHA-256 manifest.
- The quantified three-device scenario matrix and Windows M5 backup procedure are documented in `docs/THREE_DEVICE_LAB_PROTOCOL.md`. Exact-head CI run #404 and documentation-only reproducibility run #405 both passed. No hardware has been flashed; no RF or physical power-interruption tests have been run.


## 2026-12-12 — Exact-head CI passed; artifact and M5 comparison

- Corrected the embedded-build namespace issue in `src/helpers/ClientACL.cpp` (commit `cde1a5ed1293e936b4094ccf2f91948f0cc231e1`).
- Exact-head GitHub Actions run [#49037370416](https://github.com/BenBeg/MeshCore/actions/runs/49037370416) completed successfully. All jobs passed: **177/177 native test cases** (153 general native, 16 real-crypto identity-dispatch, 8 KISS modem), full firmware matrix, both SenseCAP resource builds, M5 standard/diagnostic builds and artifact packaging.
- Verified combined P1-Pro production BIN: 401,960 bytes; SHA-256 `f145f002479bcd59167f09f2f621d5732652f5df1a7dc87e28d945e9b48b72b4`. The package contains BIN, ELF, OTA ZIP and UF2. Stock P1-Pro BIN: 365,396 bytes; SHA-256 `e3b629d270dc0eeb3467b514b9fddc2b9d6a517b5fa42017b33d48e9dafe22f2`.
- M5 vanilla merged image: 1,299,216 bytes, SHA-256 `a4bffd614d0c6d1119b531104e9a6df9f3ad99c9a741f6e130c7cbe22f47ebfc`. Branch-standard M5 image: 1,301,008 bytes, SHA-256 `89a9ffc65bbf7478aad931f08837ce9003cea99791cd61eb74c4e3f8aabed701`. Binary difference is real; symbol comparison confirms the branch image contains the new identity-aware Mesh APIs and priority-send functions. Therefore the primary interoperability acceptance run will use the exact same vanilla M5 image in both stock and combined P1-Pro phases. This tests the requirement that unmodified clients work; branch-standard M5 remains an optional separate diagnostic/comparison target, not a prerequisite.
- Host-only benchmarks: Room scan 1.01/14.82/56.75 µs at 0/8/32 retained posts; verified append 4.09 µs; ACL full-file validation 0.12/0.65/9.00/17.93 µs at 0/1/16/32 contacts. These use host execution and fake/in-memory storage, not nRF52 flash timing.
- An initial shell-based stack-report correction was malformed and was reverted. The final `tools/stack_usage_report.py` parser sorts the numeric tab-delimited frame field and includes project-owned `src/` helpers plus the Repeater application. Its two Python tests passed in exact-head CI run #404.
- No hardware has been flashed and no RF, physical power-loss or outdoor solar test has been performed. PR #1 remains draft/open; no merge or ready-for-review action has occurred.


## 2026-12-13 — Full resource instrumentation and deterministic artifacts

- Exact-head commit `1ce24baf2bf29e0617d7a0c3c1cc5bd4217a59c7` passed GitHub Actions [run #404](https://github.com/BenBeg/MeshCore/actions/runs/49047422669): **21/21 jobs**, 177/177 native test cases (153 general, 16 real-crypto identity-dispatch, 8 KISS modem), and both Python stack-report parser tests.
- The compiler stack report is now correctly sorted and includes project-owned `src/` and `examples/simple_repeater/` functions. Largest frames: `CommonCLI::loadPrefs` 712 B; `ClientACL::saveAtomic` 592 B; `ClientACL::loadAtomic` 528 B; `Mesh::onRecvPacket` 520 B; `setup` 448 B; `compactRoomPosts` and `saveRoomSettings` 440 B each. These are individual compiler frame estimates, not call-chain or runtime high-water values.
- The diagnostic P1 image now samples FreeRTOS high-water marks for loop, BLE, deferred callback and SOC tasks through `uxTaskGetSystemState`. The exact pinned framework allocates 4,096 B to loop, 5,120 B to BLE, 3,072 B to Callback and 800 B to SOC. The linked `BLESecurity::_eventHandler` has a 1,000 B static frame. Runtime task headroom remains unmeasured until the diagnostic image is run on hardware.
- Combined P1 production BIN: 401,960 B, SHA-256 `9b818a2bdff4f5fde1db35706ed338e7b3c97fa258adab85a3e4913597cf72ec`; stock P1 BIN: 365,396 B, SHA-256 `3c92d957dc3c71cbab6561d8d3c82c20a9efa54d6a9f5b0fd49c4e4c092c4168`; Room-only BIN: 361,028 B, SHA-256 `5b57d41461e89876e91f8e9bfb6042638de13db2693b2e9914a8552e7ea5279f`.
- M5 vanilla merged BIN: 1,299,216 B, SHA-256 `22bab0b29fc54ed22c914add32c7e7e840ec7b5e92855b06d68e1dfb73e2531c`; branch-standard: 1,301,008 B, SHA-256 `69c5c88c08d544a2ead8e1a0a1ce820961612478f5523367267082de7cea44ae`; diagnostic: 1,310,640 B, SHA-256 `2cb13d8a42217404ab6c237ca2467c1903d93517f460351dc49832506d50b7c8`. The primary acceptance test keeps the vanilla M5 image unchanged across both P1 phases.
- Added `SOURCE_DATE_EPOCH` derived from the latest firmware-source commit and full-history checkout. This removes build wall-clock time from compiler date/time macros; the next documentation-only CI run will verify binary hash stability.
- Host benchmark sample: Room scans 1.014/6.080/21.820 µs at 0/8/32 posts; verified append 2.718 µs; ACL validation 0.08/0.30/1.66/5.78 µs at 0/1/16/32 contacts. Host/fake-storage only.
- No device has been flashed; no RF or physical test has been performed. PR #1 remains draft/open and unmerged.


## 2026-12-13 — Reproducibility confirmed

- Documentation-only run [#405](https://github.com/BenBeg/MeshCore/actions/runs/49047989299) passed all 21 jobs and reproduced the exact firmware BIN payload hashes from run #404 across stock P1-Pro, combined P1-Pro, Room-only, resource-audit, vanilla M5, branch-standard M5 and diagnostic M5. The combined UF2 payload hash also matched. This empirically confirms the `SOURCE_DATE_EPOCH`/full-history workflow change; build metadata still identifies each run's distinct source commit.
- All automated gates remain green: 177/177 native cases plus the two stack-report parser tests. Physical RF, storage/reboot behavior, solar sleep/wake, runtime task-stack high-water and field-range tests remain unperformed.


## 2026-12-14 — exact-head CI, Windows verification and lab handoff refresh

- Branch head `2ee651bb96a83047bb865236dcb7c5cb380eecf9` passed PR Build Check [run #415](https://github.com/BenBeg/MeshCore/actions/runs/49207920909), all **21/21 jobs**: 17 firmware matrix targets, native tests, stock and fork resource reports, and vanilla M5. Native results were 153 general tests, 16 real-crypto identity-dispatch tests and 8 KISS tests; both Python stack-report parser tests passed.
- Exact-head production resources: stock P1-Pro BIN 365,396 B (SHA-256 `3c92d957dc3c71cbab6561d8d3c82c20a9efa54d6a9f5b0fd49c4e4c092c4168`); combined Repeater + Room BIN 401,960 B (SHA-256 `9b818a2bdff4f5fde1db35706ed338e7b3c97fa258adab85a3e4913597cf72ec`), +36,564 B (+10.01%); Room-only BIN 361,028 B. Combined `.text` 400,088 B, `.data` 1,864 B, `.bss` 46,740 B and linker `.heap` reservation 186,916 B. Linker heap reserve is not runtime free heap.
- Exact-head merged M5 images: vanilla 1,299,216 B, SHA-256 `22bab0b29fc54ed22c914add32c7e7e840ec7b5e92855b06d68e1dfb73e2531c`; branch-standard 1,301,008 B, SHA-256 `69c5c88c08d544a2ead8e1a0a1ce820961612478f5523367267082de7cea44ae`. They differ, but this alone does not establish a fork-specific client requirement. Use the same vanilla image across both primary acceptance phases.
- Host/fake-storage benchmarks: Room scan 0/8/32 posts = 0.824/6.390/21.633 µs; verified append = 2.773 µs; ACL validation 0/1/16/32 contacts = 0.113/0.290/2.824/5.635 µs/pass. These are not embedded flash, RF, or runtime-latency measurements.
- After moving the workspace to `C:\Dev`, PlatformIO native tests passed: 153 general, 16 real-crypto and 8 KISS cases; Python parser tests passed 2/2. The test mock now selects the production SHA256 header for either native-crypto macro. This small tracked fix still requires commit/push and exact-head CI validation.
- Local Windows ARM compilation remains blocked because `arm-none-eabi-g++.exe` exits with “Illegal System DLL Relocation”; the exact-head GitHub Linux firmware matrix succeeded. The fault is specific to the installed Windows compiler process and is not evidence of a target source failure.
- A fresh local Windows capture application was published successfully from the current source and packaged at `C:\Dev\artifacts\MeshCoreLabCapture-win-x64-current.zip`. ZIP SHA-256 `755F8CC22D95A21556B25C136EFDD57F4405C75B1383BAC2C66C9B30B8D8C175`; executable SHA-256 `FF2AC22A32ACFF3549BA45AAB6DAB52F286F8287958D314C0BEF992619945A59`. `tools/MeshCoreLabCapture/README.md` now links directly to the GitHub Actions workflow and gives artifact download steps.
- No hardware has been flashed; no RF or physical test has been performed. PR #1 remains open/draft. Do not merge or mark ready without explicit approval.


## 2026-12-14 — firmware/test head CI and Windows utility artifact

- Published test fix and documentation at remote branch head `7b26badd39fbff70f9d9b306463032090b90439f`. Exact-head PR Build Check [run #417](https://github.com/BenBeg/MeshCore/actions/runs/49220410947) passed **21/21 jobs**. Native logs show 153 general + 16 real-crypto + 8 KISS cases passed; both stack-report parser tests passed.
- Run #417 confirmed production BIN sizes: stock P1 365,396 B; Room-only P1 361,028 B; combined P1 401,960 B. Combined `.text` 400,088 B, `.data` 1,864 B, `.bss` 46,740 B, linker `.heap` reserve 186,916 B. The separately instrumented audit image is 405,416 B with `.bss` 47,372 B and linker `.heap` reserve 186,284 B. Neither heap figure is runtime free heap.
- Run #417 artifacts are listed in the protocol with their archive SHA-256 digests. Firmware source was unchanged from the preceding exact-head audit, so the measured payload sizes and previously recorded payload hashes are unchanged; the run's archive digests differ because build metadata names the new source revision.
- Windows capture workflow [run #6](https://github.com/BenBeg/MeshCore/actions/runs/49220410964) passed. The `MeshCoreLabCapture-win-x64` artifact (ID 16721125149) has archive SHA-256 `dd6d731698719909ab815b2199af6a77ddc1ac08c2a959341c026a7963a528b9` and expires 2027-01-13. The tool README contains the workflow download steps.
- The local Windows ARM compiler remains unusable on this host (“Illegal System DLL Relocation”); Linux CI built the exact head. No hardware or RF testing has occurred. PR #1 remains open and draft.


## 2026-12-14 — final documentation-head CI

- Final exact-head PR Build Check [run #418](https://github.com/BenBeg/MeshCore/actions/runs/49221702268) passed on `0f4c36611fb3ee526ad992405ae9cb94893f775d`, all **21/21 jobs**. The commit changes only the handoff/readiness documentation; the firmware/test source was already validated by run #417.
- Run #418 logs confirm 153 general native, 16 real-crypto, 8 KISS and 2 Python parser tests passed. Resource logs reproduce stock 365,396 B, Room-only 361,028 B, production combined 401,960 B, and diagnostic audit 405,416 B with the sections recorded above. Exact artifact archive digests are listed in `docs/THREE_DEVICE_LAB_PROTOCOL.md`.
- The PR description was refreshed with this exact-head verification and remains open/draft. No flash, RF test, merge or ready-for-review transition occurred.


## 2026-12-15 — Remove custom USB configuration menu; remote-admin-first direction

- Removed `MyMesh::handleUsbMenuCommand()`, its menu state/config staging declarations, `UsbMenuCore.h`, and the dedicated USB menu unit test.
- Restored the physical serial dispatch to the standard upstream MeshCore CLI, with the existing USB-only diagnostic handler retained as a separate path. No custom `menu` command or staged Repeater/Room settings editor remains.
- Removed the obsolete USB configuration operator guide and clarified the remote-admin specification: remote Repeater and Room administration through the official apps is the intended configuration interface. The USB serial port remains useful for the standard CLI and diagnostics.
- Updated `CODEX_HANDOFF.md` to prevent the removed menu from being reintroduced as a requirement.
- No radio profile, Repeater/Room protocol, identity, storage format, or physical-device state was changed. No device was flashed and no RF test was run.
- Next: finish auditing the authenticated Repeater and Room remote command surfaces, expose the remaining safe settings through their existing CLI handlers, add role-isolation tests, and validate with CI before producing another firmware artifact.


## 2026-12-15 — Isolate Room remote administration

- Audited the authenticated Room CLI path and found an unsafe fallback: unknown Room commands were passed to the Repeater-bound CommonCLI instance. This could let a Room-admin session address Repeater preferences through the wrong identity context.
- Removed that fallback. Room-admin commands now remain within the explicit Room command surface; unsupported commands return `Unknown Room command`.
- Added `status` / `get status`, reporting Room service/settings readiness, whether admin and guest passwords are configured, and read-only guest mode. It never returns password values.
- Updated the remote-admin guide to document the isolation and correct the remaining power-saving gap. Remote power-saving get/set is still not implemented; the existing local CLI toggle is not equivalent to authenticated remote get/set.
- Exact-head CI for this change is pending; no build or runtime validation is claimed yet. No device was flashed and no RF test was run.


## 2026-12-15 — Extend authenticated remote-admin surface

- Added Repeater `get powersaving` and `set powersaving on|off` to CommonCLI. The setter accepts exact tokens only, persists through the existing NodePrefs callback, and restores the previous in-memory value if persistence fails.
- Changed Repeater `get guest.password` to report only `configured` / `not set`; credential values are no longer returned in CLI replies.
- Documented the new commands and credential-redaction behavior in `docs/REMOTE_ADMIN_CONFIGURATION.md`.
- Exact-head firmware/native CI is still required. No physical device operation or RF test has occurred.


## 2026-12-15 — Harden Repeater credential operations

- Repeater administrator password changes now validate 1–15 printable non-space ASCII characters, persist through the existing callback, roll back on save failure, and return only a status message. The old behavior echoed the new password; that leak is removed.
- Repeater guest-password updates now use the same validation and rollback behavior. The getter reports configured-state only.
- Repeater `set allow.read.only on|off` now validates exact tokens and restores the prior value if persistence fails.
- Remote radio-profile reads/writes remain intentionally unavailable; the fixed lab profile is not remotely mutable.
- CI for the final combined source/documentation head is pending. No physical device or RF test has occurred.


## 2026-12-15 — Remote-admin helper tests

- Added `src/helpers/RemoteAdminCore.h` with exact `on|off` parsing, printable non-space password validation and credential configured-state formatting.
- CommonCLI now uses the tested helpers for power-saving and read-only guest mode parsing, password validation and guest-password redaction.
- Added native GoogleTest coverage for exact token parsing, password bounds/character rules and non-disclosing credential state.
- Tests cover the shared helper layer; full Room handler identity isolation and save-failure rollback still require CI/code-path validation and the later device lab.


## 2026-12-15 — Remote-admin matrix audit, dispatch hardening, and first-boot docs

- Completed the full Repeater (`CommonCLI` + `CommonRadioPrefs` + `MyMesh`) and Room (`handleRoomCommand` + `onRoomPeerDataRecv`) remote-admin command/settings matrix in `docs/REMOTE_ADMIN_CONFIGURATION.md`.
- Hardened `CommonCLI`: `powersaving [on|off]`, `set repeat on|off`, `set advert.interval`, and `set flood.advert.interval` now enforce exact `on`/`off` or strict unsigned integer validation (`parseUint32Strict`), persist via `savePrefsNow()`, and restore prior in-memory values if saving fails.
- Hardened `RemoteAdminCore.h` and `MyMesh.cpp`: `isLocalConsoleOnlyCommand` skips leading spaces and enforces a word boundary on `room.post`; `stripCompanionPrefix` handles optional `XX|` prefixes consistently across Repeater and Room CLI handlers; `classifyRoomCliCommand` isolates Room commands so Repeater/unsupported commands fail closed as `Unknown Room command`; `handleRoomCommand` enforces strict `0–255` `setperm` parsing and `157`-byte status bounds; `onRoomPeerDataRecv` + `processRoomPostQueue` route equal-timestamp `TXT_TYPE_PLAIN` retries through retained-journal matching so a timestamp previously used by login/CLI cannot trigger a false ACK without a committed post.
- Expanded `test_remote_admin_core` to 8 passing unit tests covering strict integer parsing, companion-prefix reflection, `room.post` word boundary, leading-space guard handling, and Room command isolation.
- Documented source-verified first-boot, upgrade, fail-closed storage recovery, and mandatory Room credential separation in `docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md`, and added `BUILD-INFO.txt` stdout echo to `.github/workflows/pr-build-check.yml`.
- Fresh exact-head CI is required after pushing these changes. No hardware has been flashed and no RF test has occurred.
