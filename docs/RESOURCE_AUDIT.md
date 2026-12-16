# SenseCAP Firmware Resource Audit

## Purpose

Establish whether the combined SenseCAP Solar Repeater + Room Server image fits the nRF52840 target with defensible flash, RAM, stack and runtime headroom. A successful compile alone is not a resource-safety result.

## Build comparison

The GitHub Actions workflow `.github/workflows/pr-build-check.yml` (resource-audit jobs) builds three images:

| Image | Source revision | Purpose |
|---|---|---|
| Stock SenseCAP Repeater | Pinned upstream baseline `75b04ef06def54b348400cb1b138afb6749ffd4f` | Reference cost of the original Repeater |
| SenseCAP Room Server | Current fork PR revision | Reference cost of the standalone Room application |
| Combined Repeater + Room | Current fork PR revision | Actual production target image under evaluation |
| Instrumented combined image | Current fork PR revision, `RESOURCE_AUDIT=1` | Prints target-compiler object sizes at boot; diagnostic only, not the production image |

The upstream baseline is intentionally pinned so results remain reproducible. If the project rebases or changes its baseline, update this document and the workflow together.

## Target memory regions

The nRF52840 has 256 KB physical RAM and 1 MB internal flash. The actual ExtraFS linker script, `boards/nrf52840_s140_v7_extrafs.ld`, defines an application FLASH region at origin `0x27000` with length `0xAD000` (708,608 bytes), and an application RAM region at origin `0x20006000` with length `0x3A000` (237,568 bytes). The lower RAM range is reserved outside this application region for the SoftDevice/system configuration. The PlatformIO upload ceiling matches the FLASH region. It is a limit, not a measurement of the linked image or remaining headroom. External QSPI flash is persistent storage and does not add working RAM.

## Build-time measurements

For every image, retain the exact source SHA, PlatformIO build log, ELF, available BIN/HEX/MAP files, and ELF section report.

Record:

| Metric | Stock Repeater | Room-only | Combined production | Combined diagnostic |
|---|---:|---:|---:|---:|
| Build result | PASS | PASS | PASS | PASS |
| Firmware BIN bytes | 365,396 | 361,108 | 391,160 | 392,856 |
| ELF `.text` + `.ARM.exidx` | 363,536 | 359,264 | 389,296 | 390,992 |
| `.data` | 1,860 | 1,844 | 1,864 | 1,864 |
| `.bss` | 33,016 | 36,752 | 46,676 | 46,716 |
| Linker `.heap` reservation | 200,644 | 196,924 | 186,980 | 186,940 |
| `.data` + `.bss` (PlatformIO RAM use) | 34,876 | 38,596 | 48,540 | 48,580 |
| Total `.data` + `.bss` + `.heap` region | 235,520 | 235,520 | 235,520 | 235,520 |
| Flash ceiling | 811,008 | 708,608 | 708,608 | 708,608 |
| BIN-based flash headroom | 445,612 | 347,500 | 317,448 | 315,752 |
| Target `sizeof` inventory | — | — | — | Built; serial capture pending |

**Artifact source:** PR Build Check run [46575116994](https://github.com/BenBeg/MeshCore/actions/runs/46575116994), exact source revision `7ec429474abc31eb551666aab023c796bba1552c`. All 16 firmware targets and both stock/fork resource-audit jobs passed (18/18 jobs); both resource report archives were downloaded and inspected. Native tests passed 113/113 in run [46575116997](https://github.com/BenBeg/MeshCore/actions/runs/46575116997). The stock report is from the pinned upstream baseline; the other images are from the fork. The runner did not have `arm-none-eabi-readelf` on PATH, so the archived reports contain `arm-none-eabi-size` ELF section data and raw BINs but no program-header/load-segment report. BIN-based headroom is linker-region length minus BIN size and remains a first estimate, not a substitute for checking bootloader reservations or deployment packaging.

**Interpretation:** the combined production image is 25,764 bytes (7.05%) larger than the stock Repeater BIN. Its linked `.data` + `.bss` rises by 13,664 bytes, from 34,876 to 48,540 bytes. The linker correspondingly reserves 13,664 fewer bytes for `.heap`, leaving the total RAM region allocation unchanged at 235,520 bytes. This does **not** prove runtime heap sufficiency: it means the integration consumes more of the RAM region that the linker previously made available as heap. Combined BIN flash headroom is 317,448 bytes (about 44.8% of the fork's 708,608-byte application region).

The simple NodePrefs save/load restoration reduced the combined production BIN by 3,584 bytes versus the preceding two-slot build (394,744 to 391,160 bytes). Static `.data` + `.bss` decreased by 16 bytes and linker heap reserve increased by 16 bytes; the main saving is flash/code size, not RAM.

The stock and fork flash ceilings differ because their linker layouts differ; compare absolute bytes and the actual image-specific region, not percentages against a shared assumed ceiling. The generated raw BIN is useful for image size/headroom, but ELF section and linker data remain authoritative for understanding RAM.

**Current-head qualification:** the subsequent Room TX-priority and idle-only storage changes are on a newer branch head. Current-head CI/resource audit is pending and must supersede these figures when it completes.
## Source-level RAM inventory (preliminary, not a measurement)

A first source inspection identifies the main fixed-memory costs that the ELF report must confirm:

- **Second Room ACL:** `MyMesh` owns both the original `ClientACL acl` and a separate `ClientACL room_acl`. Each ACL contains `ClientInfo clients[MAX_CLIENTS]`; the default `MAX_CLIENTS` is 32. The additional fixed storage is therefore `32 × sizeof(ClientInfo)`, before the Room ACL's own runtime allocations.
- **Room post cache:** `MyMesh` contains `RoomPostInfo room_posts[ROOM_MAX_UNSYNCED_POSTS]`; the default is 32. Each entry contains an author identity, two 32-bit values plus a 32-bit timestamp, and a 152-byte text array. The exact footprint is `32 × sizeof(RoomPostInfo)`; compiler padding and the exact identity layout must be taken from the target ELF.
- **Second peer-index array:** the Room service adds `room_matching_peer_indexes[MAX_CLIENTS]` alongside the existing Repeater matching array. Both arrays use `uint8_t` indexes (with a compile-time `MAX_CLIENTS <= 255` guard), so the additional Room array costs 32 bytes at the default 32-client capacity, not 128 bytes. The two arrays together occupy 64 bytes; using 32-bit indexes for both would have occupied 256 bytes.
- **Packet pool increase:** when `ROOM_EXTRA_FS` is enabled, the Repeater's `StaticPoolPacketManager` is constructed with 36 packets instead of 32. Each packet has fixed path and payload arrays (`MAX_PATH_SIZE=64`, `MAX_PACKET_PAYLOAD=184`). The four additional packet objects plus their three queue-table entries increase dynamic pool/queue memory; exact target `sizeof(mesh::Packet)`, allocator overhead and total heap impact still need build/runtime confirmation.

These observations show why the resource audit must not look only at firmware flash size. The Room service adds meaningful fixed RAM and heap pressure even though it shares the Repeater's radio and packet manager. Do not treat the formulas above as final byte counts; use the target compiler's ELF section report and runtime measurements for acceptance.

### Packet-manager allocation detail (source-verified)

`StaticPoolPacketManager` does not embed its packet objects or queue tables inside the manager object. Its constructor creates `pool_size` individual `mesh::Packet` objects with `new`, and each of its three `PacketQueue` instances allocates three parallel arrays with `new`: packet pointers, 8-bit priorities and 32-bit scheduled times. With the combined target's pool size of 36, the payload bytes requested by these allocations are therefore:

- Packet objects: `36 × sizeof(mesh::Packet)`.
- Queue arrays: `3 queues × 36 entries × (sizeof(mesh::Packet*) + sizeof(uint8_t) + sizeof(uint32_t))`.

Consequently, `sizeof(StaticPoolPacketManager)` reports only the manager and queue-object members; it does **not** include these heap allocations. The diagnostic prints both heap payload formulas separately. Allocator metadata, alignment overhead, fragmentation and other dynamic allocations remain additional costs. This distinction is important when reconciling ELF `.bss` with runtime free-heap measurements.


## Opt-in target-compiler object-size diagnostics

A bench-only PlatformIO environment named `SenseCap_Solar_repeater_resource_audit` enables `RESOURCE_AUDIT=1`. On boot it prints target-compiler `sizeof` values for `MyMesh`, `ClientInfo`, `ClientACL`, `RoomPostInfo`, `mesh::Packet` and `StaticPoolPacketManager`, plus the Room post cache, one ACL client array, all 36 packet objects and the three packet-queue backing arrays.

These are compiler-derived object sizes, not estimates. They exclude allocator metadata, heap fragmentation and stack use. The diagnostic build is not the production firmware. At 115200 baud, capture the complete boot output beginning with `=== SENSECAP RESOURCE AUDIT: COMPILE-TIME FOOTPRINT ===` and record the exact firmware SHA and build artifact. This is a static inventory, not a free-heap measurement. The diagnostic target also compiles with GCC `-fstack-usage`; the workflow archives the generated `.su` files so we can rank individual function stack-frame estimates. These per-function figures are not a complete worst-case call-chain or interrupt-stack measurement and must be validated against runtime stack use.

## Runtime measurements

Build-time section sizes do not reveal heap fragmentation, worst-case stack use, or queue pressure. These require runtime instrumentation and hardware tests.

Capture the following on the SenseCAP P1-Pro:

- Minimum free heap and largest allocatable block, if the selected allocator exposes both reliably.
- Main-loop/task stack high-water mark, plus any separate task/callback stack that can execute Room code.
- Peak packet-pool occupancy and TX queue occupancy.
- Maximum simultaneous Room records/buffers and temporary storage buffers.
- Repeater forwarding latency and packet loss while Room posts/synchronization are active.
- Wake frequency, time spent awake/asleep, and current consumption in idle and loaded states.
- Behavior during journal compaction, ACL save/recovery, ExtraFS mount failure, and repeated reboot/power interruption.

Do not add allocator-specific or RTOS-specific APIs until the actual nRF52 runtime and allocator used by this firmware have been confirmed from the pinned framework/toolchain. Instrumentation must be low-overhead and disabled or bounded in production builds.

## Three-device runtime scenarios

Use the existing [Three-Device Lab Protocol](./THREE_DEVICE_LAB_PROTOCOL.md). Keep both ThinkNode M5 clients on identical unmodified official Companion firmware throughout baseline and combined phases.

| Scenario | Repeater requirement | Room requirement | Evidence |
|---|---|---|---|
| Idle / sleep | Remains available and enters expected sleep state | No unnecessary wakeups | Serial timestamps and current draw |
| Repeater forwarding only | Baseline throughput/latency | Room inactive | Client observations and logs |
| Room discovery/login | Forwarding remains responsive | Discovery and authentication succeed | Serial logs and app captures |
| Room post + sync | No starvation of essential forwarding | Post persisted and synchronized | Client captures, journal state |
| Concurrent load | No unexplained forwarding regression | Room work remains bounded | Queue/heap/stack peaks |
| Storage recovery | Repeater remains operational | Valid data recovered or Room fails closed | Fault-injection logs |
| Reboot / wake | Repeater identity and forwarding recover | Room identity, ACL and journal recover | Before/after logs |

Record every case as **PASS**, **FAIL**, **NOT TESTED**, or **INCONCLUSIVE**. A client-visible success alone is not proof that a record was durably committed; correlate it with server logs and post-reboot state where practical.

## Acceptance gates

Do not claim resource suitability until all of the following are satisfied:

1. All three comparison builds complete and their exact artifacts are retained.
2. Combined image fits the actual linker/upload region with an explicit flash reserve.
3. Static RAM and measured worst-case runtime heap/stack leave explicit reserves.
4. Packet pool and TX queue remain bounded during concurrent Repeater and Room activity.
5. Essential Repeater forwarding remains responsive under Room load and storage recovery.
6. Sleep/wake behavior remains compatible with the solar power objective.
7. Results are repeated after material changes to the integration, packet scheduling, storage, or framework.

The team must choose numerical reserve thresholds after seeing the first build and runtime measurements; do not invent a threshold before the baseline is known.

## Current status

- Exact current firmware source revision: `3fe0ed8b732afbe8060b865171736ac200d8f595`.
- Native unit tests: [run 46569900893](https://github.com/BenBeg/MeshCore/actions/runs/46569900893) passed **124/124 test cases**. The dedicated NodePrefs slot suite passed **11/11**; native job wall time was approximately **1m19s**.
- Full firmware matrix/resource audit: [run 46569900920](https://github.com/BenBeg/MeshCore/actions/runs/46569900920) passed **18/18 jobs** in approximately **4m15s**: all 16 firmware targets plus both stock/fork resource-audit jobs.
- Both current-head resource archives were downloaded and inspected. Combined production BIN: **394,744 bytes**; `.data` + `.bss`: **48,556 bytes**; linker `.heap`: **186,964 bytes**; configured application flash headroom: **313,864 bytes**. The diagnostic BIN is **396,456 bytes**.
- The diagnostic `.su` files show a largest individual frame of **2,352 bytes** in `ge_double_scalarmult_vartime`; `CommonCLI::loadPrefs` and the full slot reader each have **768-byte** individual frames. These are per-function static estimates, not a call-chain or runtime stack high-water measurement.
- Runtime heap fragmentation, actual stack high-water, BLE callback stack, forwarding latency, sleep current and mixed-load queue behavior remain unmeasured pending authorized target testing.
- Hardware has not been flashed and no RF transmission/testing has been performed.

## Runtime diagnostic implementation notes

The diagnostic build tracks packet-manager high-water values in StaticPoolPacketManager only when RESOURCE_AUDIT is defined. It reports:
- current unused packet count;
- peak number of packets checked out of the pool since boot;
- current and peak outbound queue depth;
- peak delayed inbound queue depth.

The diagnostic serial sample is emitted at 115200 baud every 60 seconds, starting after 10 seconds. These counters add a small amount of diagnostic-only state and branch work; they are absent from the production build. Peak values are cumulative since boot and reset only on reboot. They expose packet-pool pressure and queue pressure, but do not measure allocator fragmentation, free heap, largest allocatable block, call-chain stack high-water or interrupt stack use. Do not infer those values from packet counts.

The loop-task stack high-water value is reported in bytes (FreeRTOS stack words multiplied by sizeof(StackType_t)). It is the minimum free stack observed since task creation, and is therefore more useful than a one-time stack-pointer snapshot. The BLE callback task has a separate stack and must be measured separately before a whole-device stack reserve can be claimed.


The heap fields are aggregate newlib allocator statistics. `heap_free_total_bytes` must not be presented as the largest available allocation. A fragmented heap can have substantial total free bytes but no sufficiently large contiguous block for a particular request. The allocator's current arena size is not the full theoretical RAM headroom up to the linker heap limit.


## Latest diagnostic artifact verification (2026-11-28)

The updated diagnostic artifact from PR Build Check run [46101835937](https://github.com/BenBeg/MeshCore/actions/runs/46101835937), branch SHA `5f202e9a65733157014da08eedcb86660f7b0edf`, was downloaded and inspected. Its measured values are: BIN 386,408 bytes; `.text` + `.ARM.exidx` 384,544 bytes; `.data` 1,864 bytes; `.bss` 45,740 bytes; linker `.heap` 187,916 bytes. The `.data` + `.bss` total is 47,604 bytes, 40 bytes above the production image. The diagnostic BIN is 1,712 bytes above production. The application RAM accounting remains exactly 235,520 bytes (`.data` + `.bss` + `.heap`); the linker reserve falls by 40 bytes for the diagnostic-only state. BIN-based flash headroom is 322,200 bytes.

The archived target-compiler `.su` files were rechecked: the largest individual frame remains 2,352 bytes in `ge_double_scalarmult_vartime`. The `MyMesh::printResourceRuntimeStats()` frame is 48 bytes; `loop()` is 192 bytes. These are individual static frames only and cannot be summed or treated as the maximum call-chain depth. The diagnostic ELF contains the expected `RESOURCE_RUNTIME`, loop-stack and heap-stat labels, confirming the relevant telemetry is linked into the artifact.

Both latest workflows completed successfully: native unit tests run `46101835967` and PR Build Check run `46101835937`. All 16 firmware matrix targets and all resource-audit jobs passed. Runtime heap/stack/queue readings, allocator fragmentation, BLE callback stack, RF performance, sleep current and forwarding latency remain unmeasured until authorized bench testing. No hardware has been flashed and no RF test has been performed.


## Allocator snapshot synchronization (2026-11-30)

The exact pinned framework source uses `heap_3` and routes task-context allocation through `pvPortMalloc`/`vPortFree`, which suspend FreeRTOS scheduling around the underlying newlib `malloc`/`free` operations. The diagnostic now suspends task scheduling for the `mallinfo()` call as well, then resumes scheduling before serial output. This prevents another task from entering the wrapped allocator while its aggregate counters are sampled, provided allocator use is not occurring from an ISR. The framework config sets `configUSE_NEWLIB_REENTRANT=0`; do not assume separate per-task newlib state.

This does **not** turn `mallinfo()` into a largest-free-block measurement. It remains aggregate allocator accounting, and it does not establish that any particular future allocation will succeed. The runtime target capture is still required.

The packet queues and diagnostic peak counters are not mutex-protected. The inspected Dispatcher path processes receive callbacks and queue operations synchronously in the Arduino loop task. This supports the current single-loop access model for that path, but any future task/ISR caller must be reviewed before reusing these structures concurrently.


## Previous production build comparison (2026-12-01; superseded by 3fe0ed8)

**Source revision:** `a191905bd2c74cdc0a07910a0b4e0cf1b43e0b6a`  
**CI:** [PR Build Check run 46568515346](https://github.com/BenBeg/MeshCore/actions/runs/46568515346) — completed successfully. All 16 firmware matrix targets and both resource-audit jobs passed. Native unit tests run [46568515364](https://github.com/BenBeg/MeshCore/actions/runs/46568515364) passed 123/123.

| SenseCAP image | BIN bytes | ELF text | data | bss | linker .heap |
|---|---:|---:|---:|---:|---:|
| Upstream stock Repeater | 365,396 | 363,536 | 1,860 | 33,016 | 200,644 |
| Fork Room-only | 364,356 | 362,512 | 1,844 | 36,760 | 196,916 |
| Fork combined Repeater + Room | 394,472 | 392,608 | 1,864 | 46,692 | 186,964 |
| Combined diagnostic audit image | 396,184 | 394,320 | 1,864 | 46,732 | 186,924 |

**Combined-image delta versus upstream stock:**
- Firmware BIN: +29,076 bytes (+7.96%).
- ELF text: +29,072 bytes.
- Static data + BSS: +13,680 bytes (34,876 → 48,556 bytes).
- Linker-reserved heap: −13,680 bytes (200,644 → 186,964 bytes).

The SenseCAP application FLASH region is 708,608 bytes, giving 314,136 bytes of BIN-based headroom for the combined production image. The diagnostic image leaves 312,424 bytes. The application RAM accounting remains 235,520 bytes (.data + .bss + .heap); the combined image shifts 13,680 bytes from the linker heap reserve into static data/BSS. The menu navigation increment adds 1,936 bytes to the combined production BIN relative to the prior 392,536-byte build, with no additional `.bss` growth. The diagnostic-only state adds 40 bytes of `.bss` and reduces linker heap by 40 bytes.

The archived target-compiler `.su` files report a largest individual frame of 2,352 bytes in `ge_double_scalarmult_vartime`; the new USB menu handler itself uses a 56-byte stack frame. This is not a worst-case call-chain or runtime stack high-water measurement. Runtime heap/stack safety, fragmentation tolerance, BLE callback stack reserve, radio forwarding latency, sleep behavior and power consumption remain unmeasured. Runtime serial captures and the three-device lab protocol remain necessary before declaring the target resource-qualified. Hardware was not flashed and no RF test was performed.

## Latest production build comparison (2026-12-01)

**Exact source revision:** `3fe0ed8b732afbe8060b865171736ac200d8f595`  
**CI:** [PR Build Check run 46569900920](https://github.com/BenBeg/MeshCore/actions/runs/46569900920) — **18/18 jobs succeeded** (16 firmware targets plus two resource-audit jobs), approximately **4m15s**. Native tests: [run 46569900893](https://github.com/BenBeg/MeshCore/actions/runs/46569900893) — **124/124 passed**, approximately **1m19s**.

| SenseCAP image | BIN bytes | `.text` + `.ARM.exidx` | `.data` | `.bss` | linker `.heap` |
|---|---:|---:|---:|---:|---:|
| Upstream stock Repeater | 365,396 | 363,536 | 1,860 | 33,016 | 200,644 |
| Fork Room-only | 364,644 | 362,800 | 1,844 | 36,760 | 196,916 |
| Fork combined Repeater + Room | 394,744 | 392,880 | 1,864 | 46,692 | 186,964 |
| Combined diagnostic audit image | 396,456 | 394,592 | 1,864 | 46,732 | 186,924 |

**Combined-image delta versus upstream stock:**
- Firmware BIN: **+29,348 bytes (+8.03%)**.
- `.text` + `.ARM.exidx`: **+29,344 bytes**.
- Static data + BSS: **+13,680 bytes** (34,876 → 48,556 bytes).
- Linker-reserved heap: **−13,680 bytes** (200,644 → 186,964 bytes).

The SenseCAP application FLASH region is 708,608 bytes, giving **313,864 bytes** of BIN-based headroom for the combined production image. The diagnostic image leaves **312,152 bytes**. Application RAM accounting remains 235,520 bytes (`.data` + `.bss` + `.heap`); the combined image shifts 13,680 bytes from linker heap reserve into static data/BSS. The diagnostic-only state adds 40 bytes of `.bss` and reduces linker heap by 40 bytes.

The archived target-compiler `.su` files report a largest individual frame of **2,352 bytes** in `ge_double_scalarmult_vartime`. The NodePrefs persistence path reports **768-byte** frames for both `CommonCLI::loadPrefs` and `readPrefsSlot`; `CommonCLI::savePrefs` is 248 bytes. These are individual frames only and cannot be treated as a complete worst-case call-chain or runtime stack high-water measurement. Runtime heap/stack safety, fragmentation tolerance, BLE callback stack reserve, radio forwarding latency, sleep behavior and power consumption remain unmeasured. The resource audit captured ELF sections and BIN artifacts, but no ELF program-header report because `arm-none-eabi-readelf` was not available on the runner PATH. Hardware was not flashed and no RF test was performed.

## Latest production build comparison (2026-12-08)

**Exact source revision:** c0895018c87f07cc741905fbf3ae1ed3bf3d2742  
**CI:** [PR Build Check run 47976194622](https://github.com/BenBeg/MeshCore/actions/runs/47976194622) — **18/18 jobs succeeded**, including all 16 firmware targets and both resource-audit jobs.

| SenseCAP image | BIN bytes | .text | .data | .bss | linker .heap |
|---|---:|---:|---:|---:|---:|
| Upstream stock Repeater | 365,396 | 363,528 | 1,860 | 33,016 | 200,644 |
| Fork Room-only | 360,948 | 359,096 | 1,844 | 36,752 | 196,924 |
| Fork combined Repeater + Room | 403,240 | 401,368 | 1,864 | 46,932 | 186,724 |
| Combined diagnostic audit image | 404,952 | 403,080 | 1,864 | 46,972 | 186,684 |

**Combined-image delta versus upstream stock:**
- Firmware BIN: **+37,844 bytes (+10.36%)**.
- .text: **+37,840 bytes**.
- Static data + BSS: **+13,920 bytes** (34,876 → 48,796 bytes).
- Linker-reserved heap: **−13,920 bytes** (200,644 → 186,724 bytes).

The fork SenseCAP application FLASH region is **708,608 bytes**, leaving **305,368 bytes** of BIN-based headroom for the combined production image. Application RAM accounting remains **235,520 bytes** (.data + .bss + .heap); the combined image shifts 13,920 bytes from linker heap reserve into static data/BSS. PlatformIO reports **48,796 bytes RAM used (20.7%)** and **403,240 bytes flash used (56.9%)** for the combined production image. The stock baseline uses a different linker FLASH region (811,008 bytes), so compare absolute BIN bytes and each image's own configured headroom rather than comparing the percentages alone.

The archived instrumented .su files report a largest individual frame of **2,352 bytes** in ge_double_scalarmult_vartime; MyMesh::handleUsbMenuCommand is **640 bytes**, MyMesh::saveRoomSettings is **440 bytes**, and MyMesh::verifyRoomPostFile is **432 bytes**. These are individual compiler-reported frames only; they do not establish worst-case call-chain depth or runtime stack high-water. The runner did not have arm-none-eabi-readelf available, so ELF program headers were not captured. Runtime heap fragmentation, task/BLE stack high-water, packet/queue peaks, radio forwarding latency, sleep behavior and power consumption remain unmeasured. No hardware was flashed and no RF test was performed.


## 2026-12-08 — Firmware resource optimization phase (initial source audit)

### Exact baseline

The latest completed full resource build is PR Build Check run [47977429552](https://github.com/BenBeg/MeshCore/actions/runs/47977429552), on exact source SHA `69a0dd9523c27a2d39d8b64810a68b3c156ad110`. All 19 jobs passed. The combined production SenseCAP image reported ELF `.text` 401,368 bytes, `.data` 1,864 bytes, `.bss` 46,932 bytes and linker `.heap` reservation 186,724 bytes. The diagnostic image reported `.text` 403,080, `.data` 1,864, `.bss` 46,972 and `.heap` 186,684 bytes. The fork Room-only image reported `.text` 359,096, `.data` 1,844, `.bss` 36,752 and `.heap` 196,924 bytes. These are exact linker/ELF section measurements from the run log; they are not runtime free-heap measurements.

### First optimization: peer-index tables

Source inspection found two fixed lookup arrays in `MyMesh`: `matching_peer_indexes[MAX_CLIENTS]` and `room_matching_peer_indexes[MAX_CLIENTS]`. They store only indexes into ACL arrays. With the default `MAX_CLIENTS=32`, every stored value is in the range 0–31, so a 32-bit `int` is unnecessary. Changed both arrays to `uint8_t` and added a compile-time guard requiring `MAX_CLIENTS <= 255`.

- Expected static RAM reduction on the SenseCAP target: **192 bytes** (2 arrays × 32 entries × 3 bytes saved per entry).
- No protocol, persistence, queueing, ACL capacity, or peer ordering behavior is intentionally changed.
- This is a source-derived expected saving, **not yet a measured result**. The change must pass the native suite and full firmware matrix, and the next exact-head resource report must confirm the `.bss` delta. If compiler layout or another change obscures the delta, compare target `sizeof(MyMesh)` and map/section outputs before claiming the saving.

### Ranked candidates for further review

1. **Room post cache (`room_posts[32]`)** — likely a substantial fixed-RAM cost because each cached entry retains author, timestamps, sequence and a maximum-length text buffer. Do not reduce the 32-post history or text limit without proving client sync semantics and persistence compatibility. Investigate whether the cache representation can be compacted without unaligned accesses or duplicate state.
2. **Separate Room ACL (`room_acl`)** — required for credential/identity isolation, but duplicates a fixed `ClientInfo[MAX_CLIENTS]` array. Explore a capacity-specific ACL template or a smaller Room-only capacity only if it can be done without changing the public MeshCore behavior or unexpectedly reducing supported clients. No global `MAX_CLIENTS` reduction.
3. **Packet pool (36 versus 32)** — four additional packets support combined traffic. Do not lower the pool based only on average load; use observed peak occupancy and forwarding/Room concurrency data first.
4. **USB diagnostics/menu and staged configuration state** — inspect flash and fixed-RAM costs, while preserving the requested simple on-device menu and visible password entry.
5. **Flash-only candidates** — inspect duplicate helpers, format strings and unused feature paths in the SenseCAP target build. Preserve debug capability and stock client compatibility.

### Optimization acceptance

Every candidate must have a baseline and post-change comparison on the same target/toolchain. Record `.text`, `.data`, `.bss`, linker heap reserve, BIN size and target object sizes where available. Run native tests and all firmware builds. Reject changes that trade away Room durability, Repeater forwarding priority, stock-client compatibility, debuggability needed for lab work, or maintainability for trivial savings. Runtime heap/stack and packet-pool limits still require authorized physical testing; compile-time savings alone do not qualify runtime safety.


## CI launch and exact-head verification

For this integration branch, a pull-request `synchronize` event runs the complete 16-target firmware matrix plus both resource-audit jobs, even while PR #1 remains a draft. The workflow's pull-request path filters include `docs/**`, so a documentation-only commit on this branch can be used to request a fresh exact-head validation without changing firmware behavior. Native unit tests run in the same workflow.

For a manual run outside a PR update, use GitHub Actions `workflow_dispatch` with `full_matrix=true`. After either trigger, verify the run's tested head SHA matches the PR head before treating its results as current. Do not flash hardware, transmit RF, or merge the PR as part of CI verification.

## 2026-12-08 — Room post commit stack optimization candidate

- Refactored `MyMesh::roomStorePost()` to build the journal record directly from the caller's text and, only after verified durable append, copy the record's bounded text into the retained Room post cache.
- Removed the additional local `RoomPostInfo` object and the later redundant text staging buffer. The journal record already owns the bounded text bytes, so the extra copy was unnecessary.
- The source-level reduction in simultaneous local storage is approximately one `RoomPostInfo` object (expected 196 bytes on the target layout) compared with the original implementation. The intermediate text staging buffer was also eliminated; the final implementation does not allocate a second 152-byte text array.
- This is a stack-footprint optimization only; it does not reduce static `.bss`, change the Room post cache capacity, alter journal format, or change ACK/durability ordering. The cache slot is still updated only after the journal append is verified.
- Exact-head compiler `.su` output and the full native + firmware/resource matrix are required to measure the actual frame change and validate all target builds. No hardware flashing or RF testing.

## 2026-12-08 — Room post cache optimization: responsiveness gate

### Current scheduler finding

The proposed journal-backed, metadata-only post cache is **not approved for implementation under the current cooperative scheduler**.

The source call path is:

1. `MyMesh::loop()` calls `mesh::Mesh::loop()` first, then calls `roomLoop()`.
2. `mesh::Mesh::loop()` delegates to `Dispatcher::loop()`.
3. `Dispatcher::loop()` polls the radio, drains one eligible inbound packet, checks receive state, and schedules outbound traffic.
4. `roomLoop()` then performs Room work synchronously on the same main-loop thread.

The existing `roomStorageWindowOpen()` check requires RX mode and empty inbound/outbound queues before Room storage work begins. This is useful scheduling discipline, but it is only a point-in-time check: a packet can arrive after the check, while a filesystem operation is running. A synchronous journal read, write, or compaction therefore delays the next call to `Dispatcher::loop()` and can delay radio polling/packet processing.

The current Room post queue correctly avoids filesystem writes inside the synchronous packet receive callback. It does not make the later storage operation non-blocking.

### Why a lazy journal-backed cache is rejected for now

Replacing 32 full post entries with metadata and journal offsets would save several KB of fixed RAM, but it would introduce journal reads into Room operations that currently use in-memory text:

- Sending a retained post to a Room client.
- Comparing a new/retried post against retained content to enforce timestamp/content replay rules.
- Rebuilding or compacting the journal from retained history.

Even if each read were limited to one record per loop pass, it would still be synchronous work on the same thread that must call the Repeater Dispatcher again. A full duplicate scan could require multiple record reads. The current code does not provide an independent storage worker, asynchronous filesystem API, or demonstrated concurrency-safe access model that would isolate those reads from radio scheduling.

**Decision:** keep the existing in-memory Room post cache. Do not add journal-backed reads to the live Room loop merely to reduce static RAM.

### Re-entry criteria for a future design

Revisit this optimization only if one of these architectures is proven on the SenseCAP target:

- A dedicated storage worker can perform bounded journal operations independently of the Dispatcher, with a documented thread-safe filesystem/flash access model and bounded queueing; or
- A storage design can supply all Room post text without synchronous journal access in the Dispatcher/Room main-loop thread.

Any future implementation must preserve the 32-post history, 151-byte text limit, author/sequence/timestamp/origin metadata, duplicate/replay checks, v1 journal migration, valid-tail recovery, two-slot compaction semantics, and durable-write-before-ACK ordering.

Acceptance must include measured worst-case Dispatcher loop gaps and packet-forwarding latency under concurrent Room history, post commits, and compaction, plus native fault-injection and the full firmware/resource matrix. Build-time success alone is not proof of responsiveness. No RF or hardware testing is authorized by this documentation change.

### Next resource-optimization direction

Continue only with low-risk candidates that do not introduce filesystem reads into the Repeater scheduling path. The upstream integration audit found no meaningful low-risk fixed-memory duplication left to remove. In particular, do not specialize the Room ACL or change the shared `ClientInfo` representation: both Repeater and Room ACLs must continue using the same structure and implementation. Keep the two 32-byte peer-index arrays separate; merging them saves too little to justify coupling their lifetimes. Packet-pool sizing requires measured peak occupancy and is not to be reduced speculatively.

### Bench-only responsiveness instrumentation

The SenseCAP `RESOURCE_AUDIT` build now reports three additional lifetime maxima:

- `dispatcher_gap_max_us`: maximum elapsed time between successive entries to the Repeater Dispatcher from the cooperative main loop. This includes Room work and the rest of the main-loop interval, so it directly exposes how long radio polling can be delayed between dispatcher passes.
- `room_loop_max_us`: maximum total duration of one `roomLoop()` pass.
- `room_storage_max_us`: maximum duration of one deferred Room post-queue/storage operation or Room ACL save. Post-queue timing includes journal append and any compaction invoked by that operation.

These counters are compiled only for `RESOURCE_AUDIT && NRF52_PLATFORM`; they add no production-build instrumentation. They are software timing observations, not proof of RF packet loss or forwarding latency. A controlled hardware test would still be required to correlate dispatcher gaps with actual packet reception/forwarding under traffic, and requires separate authorization.

For any future storage-backed cache experiment, capture these metrics with an idle baseline, sustained Repeater traffic, Room history pushes, post commits, and compaction. Compare maxima and distributions across identical test conditions. Do not accept a cache change if it materially increases dispatcher gaps or degrades packet forwarding.

### Optimization priority clarification — 2026-12-08

Do not pursue the temporary `RegionMap temp_map` duplication as a RAM optimization target. It is used only during administrator-driven region configuration/loading, not steady-state Repeater operation. Its temporary memory cost is acceptable and is not a normal-use resource bottleneck.

Prioritize measurable savings in steady-state operation: fixed RAM, stack, flash, and recurring CPU cost. Configuration-only savings are low priority unless they also improve normal runtime behavior or resolve a demonstrated failure.


## 2026-12-08 — Exact-head resource audit and measured stack optimization

**Source revision:** `7ab3c5d18f3b80d270f24daae52cb363a242666a`  
**CI:** [PR Build Check run 47988905928](https://github.com/BenBeg/MeshCore/actions/runs/47988905928) — **19/19 jobs passed**, including all 16 firmware targets, both resource-audit jobs, and native tests. Native tests passed **129/129**; KISS modem tests passed **8/8**.

Both resource archives were downloaded and inspected. Exact-head measurements:

| SenseCAP image | BIN bytes | ELF `.text` | `.data` | `.bss` | linker `.heap` |
|---|---:|---:|---:|---:|---:|
| Upstream stock Repeater | 365,396 | 363,536 | 1,860 | 33,016 | 200,644 |
| Fork Room-only | 360,948 | 359,096 | 1,844 | 36,752 | 196,924 |
| Fork combined Repeater + Room | 403,368 | 401,504 | 1,864 | 46,740 | 186,916 |
| Combined diagnostic audit image | 405,656 | 403,792 | 1,864 | 46,796 | 186,860 |

The combined production image is **37,972 bytes (+10.39%)** larger than stock. Its static `.data` + `.bss` is **48,604 bytes**, an increase of **13,728 bytes** over stock. The configured 708,608-byte application flash region leaves **305,240 bytes** of BIN-based headroom. The linker heap reserve is **186,916 bytes**. The room-only image's `.data` + `.bss` is 38,596 bytes. These are build/linker measurements; the heap figure is a linker reservation, not measured free heap or proof of allocation success.

### Compiler stack-frame verification

The target compiler `.su` artifact reports:

| Function | Individual frame |
|---|---:|
| `MyMesh::roomStorePost()` | **24 B** |
| `MyMesh::processRoomPostQueue()` | **80 B** |
| `MyMesh::handleRoomCommand()` | **112 B** |
| `MyMesh::onRoomPeerDataRecv()` | **272 B** |

The earlier direct-record refactor of `roomStorePost()` increased its measured frame to 368–408 bytes despite a smaller-looking source-level staging path. It was therefore rejected and the compiler-friendlier `RoomPostInfo post = {}` staging implementation was restored. The restored implementation measures **24 B**, matching the earlier baseline. This is a concrete example of why compiler artifacts, not source-level object counting, decide whether a stack optimization is accepted.

The chunked 32-byte journal readback verifier remains in place: after restoring the staging implementation, `roomStorePost()` returned to 24 B, while the queue-processing frame remains 80 B. The diagnostic BIN is 2,288 bytes larger than production and its `.bss` is 56 bytes larger; diagnostic-only state is excluded from production.

Per-function `.su` figures are individual static frame estimates, not complete call-chain or runtime stack high-water measurements. Runtime heap fragmentation, BLE callback stack, forwarding latency, queue peaks under real RF load, sleep current and power consumption remain unmeasured. No hardware was flashed and no RF testing was performed.


## Exact-head resource audit — 2026-12-08 (f246b91)

The latest exact-head artifacts are from [PR Build Check run 47998317932](https://github.com/BenBeg/MeshCore/actions/runs/47998317932), commit `f246b9126c4c36ea00aa207ba67d43fc038b2c84`. Both resource-audit jobs and all 16 firmware matrix targets passed; native tests passed 127/127 and KISS modem tests 8/8.

| SenseCAP image | BIN | `.text` | `.data` | `.bss` | Linker `.heap` reserve |
|---|---:|---:|---:|---:|---:|
| Stock Repeater | 365,396 B | 363,528 B | 1,860 B | 33,016 B | 200,644 B |
| Combined production | 402,296 B | 400,424 B | 1,864 B | 46,740 B | 186,916 B |
| Combined diagnostic | 404,584 B | 402,712 B | 1,864 B | 46,796 B | 186,860 B |
| Room-only | 360,884 B | 359,032 B | 1,844 B | 36,752 B | 196,924 B |

Combined production is **36,900 B (+10.10%)** larger than stock. Its static `.data + .bss` is **48,604 B**, an increase of **13,728 B**. Linker heap reservation is **13,728 B smaller** than stock; this is not runtime free-heap evidence. Diagnostic image adds 2,288 B of BIN and 56 B of BSS over production. The runner lacked `arm-none-eabi-readelf`, so load-segment reporting was unavailable. Runtime heap/stack, queue peaks, dispatcher delay under traffic, RF behavior and power remain unmeasured; no hardware or RF testing was performed.


## Documentation revision CI verification — 2026-12-08 (62c9a5d)

[PR Build Check run 47999329566](https://github.com/BenBeg/MeshCore/actions/runs/47999329566) passed **19/19 jobs** on exact source revision `62c9a5d34a667bbef1badc23ac9f55017559e777`: 16 firmware targets, both resource-audit jobs, native tests (127/127) and KISS modem tests (8/8). Exact-head artifacts **16140812421** (stock) and **16139544135** (fork) were downloaded and inspected. They reproduce the prior measurements exactly: stock BIN 365,396 B; combined production BIN 402,296 B; combined diagnostic BIN 404,584 B; Room-only BIN 360,884 B. No firmware-source changes were included in this documentation-only revision. Runtime resource and RF measurements remain outstanding.


## Exact-head resource audit — 2026-12-08 (b5e2953)

[PR Build Check run 48000955809](https://github.com/BenBeg/MeshCore/actions/runs/48000955809) passed **19/19 jobs** on source revision `b5e2953ffe8cdb44228a099d3312243c59f557a1`. Exact-head artifacts: stock report **16141541012**, fork report **16141781012**.

| SenseCAP image | BIN | `.text` | `.data` | `.bss` | Linker `.heap` reserve |
|---|---:|---:|---:|---:|---:|
| Stock Repeater | 365,396 B | 363,528 B | 1,860 B | 33,016 B | 200,644 B |
| Combined production | 402,360 B | 400,488 B | 1,864 B | 46,740 B | 186,916 B |
| Combined diagnostic | 404,648 B | 402,776 B | 1,864 B | 46,796 B | 186,860 B |
| Room-only | 360,948 B | 359,096 B | 1,844 B | 36,752 B | 196,924 B |

Combined production is **36,964 B (+10.12%)** larger than stock. Static `.data + .bss` is **48,604 B**, +**13,728 B**. The linker heap reservation is 13,728 B lower than stock; it is not a runtime free-heap measurement. The identity selector adds 64 B to production BIN and does not change production `.data` or `.bss`. Runtime heap/stack, queue peaks, forwarding latency, RF behavior and power remain unmeasured.


## Exact-head resource audit — 2026-12-09 (811e400)

**CI:** [PR Build Check run 48232867361](https://github.com/BenBeg/MeshCore/actions/runs/48232867361) passed **19/19 jobs** on exact source revision `811e4008d3f8a39023bae4a025e2b26767f3a661`: all 16 firmware targets, both resource-audit jobs, ordinary native tests (**127/127**), dedicated real-crypto receive/identity tests (**16/16**) and KISS modem tests (**8/8**).

Exact-head artifacts: stock report **16251175875**, fork report **16251516151**.

| SenseCAP image | BIN | ELF `.text` | `.data` | `.bss` | Linker `.heap` reserve |
|---|---:|---:|---:|---:|---:|
| Upstream stock Repeater | **365,396 B** | 363,528 B | 1,860 B | 33,016 B | 200,644 B |
| Fork Room-only | **361,028 B** | 359,176 B | 1,844 B | 36,752 B | 196,924 B |
| Fork combined production | **402,440 B** | 400,568 B | 1,864 B | 46,740 B | 186,916 B |
| Combined diagnostic audit image | **404,712 B** | 402,840 B | 1,864 B | 46,796 B | 186,860 B |

The combined production image is **37,044 B (+10.14%)** larger than stock. Its static `.data + .bss` is **48,604 B**, an increase of **13,728 B** over stock's 34,876 B. The linker heap reservation is **13,728 B lower** than stock (200,644 → 186,916 B); this is a linker accounting result, not measured runtime free heap. The configured 708,608-byte application flash region leaves **306,168 B** of BIN-based headroom for combined production and **303,896 B** for the diagnostic image.

The linker `.bss + .heap` total is **233,660 B** for stock and **233,656 B** for combined production (4 B lower). The fork's additional static state therefore consumes approximately the same amount from the heap reservation; it does not establish actual runtime free-heap behavior.

The peer-candidate selector adds **80 B** to the combined production BIN relative to the previous exact-head audit and does not change production static RAM. The diagnostic image adds **2,272 B** of BIN and **56 B** of `.bss` over production. Runtime heap/stack high-water, queue peaks under RF load, dispatcher delay, actual forwarding latency, physical interoperability and power remain unmeasured. No hardware was flashed and no RF test was performed.

## Resource attribution — exact ELF comparison

The linked `the_mesh` object grows from **12,128 B** in stock to **25,384 B** in the combined firmware (**+13,256 B**). Two additional global filesystem objects, `CustomFS` and `RoomExtraFS`, are **236 B each**. The largest intentional Room RAM consumers are the independent 32-client ACL table and the 32-entry Room post cache. The post cache is **6,272 B** from 32 records of 196 B each; diagnostics queue/history structures account for roughly **0.55 KB**, with the remaining increase in pending-post, identity, preference, and service state.

An ELF symbol comparison found **40 new symbols of at least 128 B**, totaling **28,998 B**; the largest additions include:

| Symbol | Size |
|---|---:|
| `MyMesh::handleUsbMenuCommand` | 4,696 B |
| `MyMesh::onRoomPeerDataRecv` | 2,352 B |
| `ClientACL::loadAtomic` | 2,288 B |
| `CommonCLI::loadPrefsInt` | 1,864 B |
| `MyMesh::handleRoomCommand` | 1,728 B |
| `MyMesh::verifyRoomPostFile` | 1,468 B |
| `MyMesh::processRoomPostQueue` | 1,368 B |
| `MyMesh::compactRoomPosts` | 1,272 B |
| `ClientACL::saveAtomic` | 1,080 B |

The resource-audit compiler's static per-function stack reports show the largest relevant frames at **640 B** (`handleUsbMenuCommand`), **600 B** (`handleLoginReq`), **592 B** (`ClientACL::saveAtomic`), **528 B** (`ClientACL::loadAtomic`), **520 B** (`Mesh::onRecvPacket`), **440 B** (`saveRoomSettings` / `compactRoomPosts`), **432 B** (`verifyRoomPostFile`) and **424 B** (`handleRequest`). These are individual static frames, not a worst-case nested stack measurement.

The SenseCAP build links the CryptoCell `CRYS_ECEDW_Verify` path for Ed25519 verification. The software verification implementation's larger stack helpers are not linked into this production image. Local Ed25519 signing and ECDH remain in use. No safe high-value RAM reduction was identified without changing the accepted 32-post cache, independent ACL capacity, or diagnostic behavior; retain these until hardware profiling demonstrates a real constraint.


## Exact-head resource audit — 2026-12-09 (63c2629)

**CI:** [PR Build Check run 48233751092](https://github.com/BenBeg/MeshCore/actions/runs/48233751092) passed **19/19 jobs** on branch head `63c262962aeb0d98f622c3c2891157d40cb833ea`: all 16 firmware targets, both resource-audit jobs, and native tests. Native tests passed **131/131**; KISS modem tests passed **8/8**.

Exact-head artifacts: stock report **16251096813**, fork report **16251631440**. Both archives were downloaded and inspected.

| SenseCAP image | BIN | ELF `.text` | `.data` | `.bss` | Linker `.heap` reserve |
|---|---:|---:|---:|---:|---:|
| Upstream stock Repeater | **365,396 B** | 363,536 B | 1,860 B | 33,016 B | 200,644 B |
| Fork Room-only | **361,028 B** | 359,176 B | 1,844 B | 36,752 B | 196,924 B |
| Fork combined production | **402,440 B** | 400,568 B | 1,864 B | 46,740 B | 186,916 B |
| Combined diagnostic audit image | **404,712 B** | 402,840 B | 1,864 B | 46,796 B | 186,860 B |

The combined production image is **37,044 B (+10.14%)** larger than stock. Static `.data + .bss` is **48,604 B**, an increase of **13,728 B** over stock's 34,876 B. The configured 708,608-byte application FLASH region leaves **306,168 B** of BIN-based headroom for combined production and **303,896 B** for the diagnostic image. The combined `.bss + .heap` reservation is **233,656 B**, four bytes below stock's 233,660 B; the 13,728-byte increase in static data is therefore reflected almost one-for-one in the smaller linker heap reservation. This is not runtime free-heap evidence.

The diagnostic image adds **2,272 B** of BIN and **56 B** of `.bss` over production. The runner still lacks `arm-none-eabi-readelf`, so ELF load-segment reporting is unavailable; the section report and raw BIN are retained in the artifacts.

The current compiler `.su` files show several large individual frames, including **712 B** for `CommonCLI::loadPrefs`, **640 B** for `MyMesh::handleUsbMenuCommand`, **592 B** for `ClientACL::saveAtomic`, **528 B** for `ClientACL::loadAtomic`, **520 B** for `Mesh::onRecvPacket`, **440 B** for `MyMesh::compactRoomPosts` and `MyMesh::saveRoomSettings`, **272 B** for `MyMesh::onRoomPeerDataRecv`, **80 B** for `MyMesh::processRoomPostQueue`, and **24 B** for `MyMesh::roomStorePost`. These are individual static frame estimates, not nested call-chain or runtime stack high-water measurements. Some large frames are setup/configuration or operator-menu paths rather than steady-state radio work.

The dedicated receive-path tests now exercise real MeshCore MAC/encryption behavior and Ed25519 signing/verification in the native harness. The production SenseCAP ELF uses the CryptoCell Ed25519 verification path; native cryptographic coverage does not replace target-side cryptographic or physical interoperability testing.

No new safe, high-value steady-state RAM reduction was identified. Keep the independent Room ACL, 32-post cache, separate peer-index arrays and 36-packet pool unchanged until runtime profiling demonstrates a real bottleneck. Runtime heap fragmentation, task/callback stack high-water, queue peaks, dispatcher delay under traffic, actual RF forwarding latency, sleep current and power consumption remain unmeasured. No hardware was flashed and no RF test was performed.


## Exact-head resource and stack audit — run #404 (2026-12-13)

Source commit: `1ce24baf2bf29e0617d7a0c3c1cc5bd4217a59c7`. [GitHub Actions run #404](https://github.com/BenBeg/MeshCore/actions/runs/49047422669) passed all 21 jobs, including 177/177 native cases and two Python stack-report parser tests. Full diagnostic/resource artifact: [sensecap-fork-resource-reports](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16647654548).

### Production firmware size and RAM sections

| Image | BIN | `.text` | `.data` | `.bss` | reserved `.heap` |
|---|---:|---:|---:|---:|---:|
| Stock P1-Pro Repeater | 365,396 B | 363,528 B | 1,860 B | 33,016 B | 200,644 B |
| Combined Repeater + Room | 401,960 B | 400,088 B | 1,864 B | 46,740 B | 186,916 B |
| Room-only | 361,028 B | — | — | — | — |
| Combined resource-audit diagnostic | 405,416 B | 403,544 B | 1,864 B | 47,372 B | 186,284 B |

Combined versus stock adds 36,564 B to the BIN (+10.01%). `.bss` rises by 13,724 B while reserved `.heap` falls by 13,728 B; `.bss + .heap` remains effectively constant (233,656 B versus 233,660 B). The diagnostic image adds another 632 B of `.bss` and reserves 632 B less heap than the production combined image because it includes runtime instrumentation and the fixed task-status array. Do not use the diagnostic image's heap reserve as the production baseline.

Production image hashes:
- Stock P1-Pro BIN: `3c92d957dc3c71cbab6561d8d3c82c20a9efa54d6a9f5b0fd49c4e4c092c4168`.
- Combined Repeater + Room BIN: `9b818a2bdff4f5fde1db35706ed338e7b3c97fa258adab85a3e4913597cf72ec`.
- Room-only BIN: `5b57d41461e89876e91f8e9bfb6042638de13db2693b2e9914a8552e7ea5279f`.
- Resource-audit diagnostic BIN: `a6b688ecd31da17aebf06f331bf233857d80003347063fe914ec0c2e16f66691`.

### Correctly sorted project-owned static stack frames

The new `tools/stack_usage_report.py` reads GCC `.su` records using the actual tab delimiters, sorts by numeric frame size and includes both `src/` and `examples/simple_repeater/`. Its parser tests passed in run #404. Largest reported frames:

| Function | Static frame |
|---|---:|
| `CommonCLI::loadPrefs` | 712 B |
| `ClientACL::saveAtomic` | 592 B |
| `ClientACL::loadAtomic` | 528 B |
| `Mesh::onRecvPacket` | 520 B |
| `setup` | 448 B |
| `compactRoomPosts` | 440 B |
| `saveRoomSettings` | 440 B |
| `verifyRoomPostFile` | 432 B |
| `handleRequest` | 424 B |
| Room peer lambda | 416 B |

These are per-function compiler estimates. They are not call-chain sums, not runtime high-water marks and not evidence of stack exhaustion. The resource-audit ELF also links Bluefruit's `BLESecurity::_eventHandler` with a 1,000 B static frame (`BLESecurity::begin` is 904 B). This external-library frame is excluded from the project-owned top-40 report.

### Runtime task-stack instrumentation

The resource-audit image now calls `uxTaskGetSystemState` and reports minimum-ever free stack bytes for the loop, BLE, deferred callback and SOC tasks. It prints `task_count` and `task_status_count` so an undersized task-status array is detectable. The pinned Adafruit nRF52 framework configures the task stacks as follows: loop 4,096 B; BLE 5,120 B; Callback 3,072 B; SOC 800 B. These are configured capacities, not measured free space. Runtime high-water values will only exist after the diagnostic image is physically exercised; no hardware run has occurred.

### Host benchmark snapshot

The run #404 host artifact reports Room journal scans at 1.014 µs (0 retained posts), 6.080 µs (8), and 21.820 µs (32); verified append at 2.718 µs; ACL whole-file validation at 0.08/0.30/1.66/5.78 µs for 0/1/16/32 contacts. These are single-run host/fake-storage measurements. They are useful for gross regression checks, not target flash timing or RF latency.

### Deterministic build timestamps

CI fetches full source history and sets `SOURCE_DATE_EPOCH` from the latest firmware-source commit, preventing wall-clock `__DATE__`/`__TIME__` strings from changing firmware hashes on documentation-only commits. This was empirically confirmed by documentation-only run [#405](https://github.com/BenBeg/MeshCore/actions/runs/49047989299): stock P1-Pro, combined P1-Pro, Room-only, resource-audit, vanilla M5, branch-standard M5 and diagnostic M5 BIN payload hashes matched run #404 exactly; the combined UF2 hash also matched. Build metadata can still differ because it records the documentation commit SHA.

No P1-Pro or M5 hardware has been flashed. No RF, power, thermal, field-range or runtime stack/heap test has been performed.


## Exact-head resource and stack audit — run #460 (2026-12-16)

Source commit: `f01eecd1883d122747901595f7f01d4c2e81a2bb` (source code `94ef6a54`). [PR Build Check #460](https://github.com/BenBeg/MeshCore/actions/runs/49709057964) passed **21/21 jobs**. Downloaded and verified artifacts: [sensecap-fork-resource-reports](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16957904371), [sensecap-stock-repeater-resource-report](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16959271539), and [MeshCore-host-benchmarks](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16957763589).

| Image | BIN | `.text` + `.ARM.exidx` | `.data` | `.bss` | reserved `.heap` |
|---|---:|---:|---:|---:|---:|
| Stock P1-Pro Repeater (`75b04ef0`) | 365,396 B | 363,536 B | 1,860 B | 33,016 B | 200,644 B |
| Room-only (`SenseCap_Solar_room_server`) | 362,868 B | 361,024 B | 1,844 B | 36,752 B | 196,924 B |
| Combined Repeater + Room (`SenseCap_Solar_repeater`) | 397,816 B | 395,952 B | 1,864 B | 46,668 B | 186,988 B |
| Combined resource-audit diagnostic | 401,256 B | 399,392 B | 1,864 B | 47,300 B | 186,356 B |

- Combined production adds **32,420 B** BIN (+8.87%) and **13,656 B** static `.data + .bss` (`48,532` vs. `34,876 B`), leaving **310,792 B** BIN headroom against the `708,608 B` application flash region.
- Top project-owned static `.su` frames (`project-stack-usage-top.txt`): `CommonCLI::loadPrefs` (712 B), `ClientACL::saveAtomic` (592 B), `ClientACL::loadAtomic` (528 B), `Mesh::onRecvPacket` (520 B), `setup` (448 B), `MyMesh::compactRoomPosts` (440 B), `MyMesh::saveRoomSettings` (440 B), `MyMesh::verifyRoomPostFile` (432 B), `MyMesh::handleRequest` (424 B), Room peer lambda (416 B).
- Host benchmarks (`meshcore-host-benchmarks.txt`, fake in-memory storage): Room journal scans `0.885542 / 10.9918 / 41.2253 µs` (0 / 8 / 32 posts, 1,000 iterations), verified append `3.16492 µs` (1,000 records), ACL validation `0.104123 / 0.57117 / 7.46741 / 13.7801 µs` single-pass (`0.208245 / 1.14234 / 14.9348 / 27.5602 µs` two-pass) at 0 / 1 / 16 / 32 contacts (5,000 iterations). Runtime heap fragmentation, task stack high-water, queue peaks, RF latency, and sleep current remain unmeasured pending authorized physical bench testing.
