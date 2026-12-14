# Codex Handoff — MeshCore SenseCAP P1-Pro + Room Server

Updated: 2026-12-14
Repository: BenBeg/MeshCore
Working branch: feature/sensecap-repeater-room
PR #1: keep open and draft; do not merge or mark ready without explicit user approval.

## Mission
Continue this fork to a fully validated physical-test handoff. Target: SenseCAP P1-Pro running the official MeshCore Repeater implementation with Room Server integrated as a service in the same Repeater application—not two independent engines. Standalone/no Internet, standard MeshCore client/protocol compatibility.

The user authorized autonomous routine code, tests, CI, benchmarks, documentation and ordinary fixes. Do not stop at status narration. Continue until only physical tests requiring the user's action remain.

## Hard boundaries
- Routine engineering and CI reruns are authorized.
- Do NOT flash devices, perform RF tests, merge PR, or mark PR ready without explicit user approval.
- No physical power-interruption/sacrificial-device tests; user rejected these.
- Skip Canadian RF-compliance research/gates; user explicitly asked.
- State uncertainty; distinguish measured values from estimates.
- Prefer Windows-compatible workflows.
- Do not ask approval for routine changes. Ask only for major scope/risk changes or actions above.

## Hardware and operating context
- SenseCAP P1-Pro currently Meshtastic; original firmware backup exists.
- Two ThinkNode M5 devices currently Meshtastic 2.7+; back up Meshtastic firmware/configuration before conversion.
- P1-Pro is repeater/Room Server; M5s are BLE companion clients.
- Standalone operation, no Internet.
- Keep M5s stock/standard MeshCore clients unless test evidence proves a fork-specific client is required.
- Wooded, hilly hunting terrain; physical deployment comes after firmware validation.

## Radio preset
User-selected lab preset:
- 910.525 MHz
- SF7
- 62.5 kHz bandwidth
- CR5
Do not change without evidence and consultation.

## Architecture and requirements
- Upstream Repeater implementation is the foundation.
- Room Server integrated as a service inside Repeater application.
- Preserve standard MeshCore phone/client compatibility.
- Separate Room identity/storage/ACL from Repeater identity/ACL.
- Room filesystem uses ROOM_EXTRA_FS.
- Blank-only mount/format guard; never silently replace an invalid existing identity or format programmed storage.
- USB-C on-device configuration menu; no phone-app rewrite.
- Adjustable local advertisement interval down to 60 minutes for lab.
- Live debug mode.
- Simple menu flow; avoid requiring users to type 'edit'.
- Password characters visible while typing.
- Keep implementation simple. User rejected unnecessary transactional/two-slot NodePrefs complexity; do not reintroduce it.
- No destructive power-loss testing.

## Latest known Git state
Latest known commit: cde1a5ed1293e936b4094ccf2f91948f0cc231e1
Message: Fix ClientACL namespace scope for embedded builds
Fix: closed anonymous namespace in src/helpers/ClientACL.cpp before ClientACL member definitions. This addressed compiler errors saying member definitions were not in their enclosing namespace.

Before this fix, CI run #48923789621 failed on current-branch firmware builds. Native tests passed; vanilla M5 companion and stock P1-Pro builds/packages passed. Current fork firmware builds (Room-only and combined) failed due to the namespace error.

At last check, a new CI run for cde1a5e had NOT yet been confirmed. FIRST ACTION: query Actions for this exact commit and branch. Do not assume a run exists or passed.

## Completed work to verify against repository
### ACL persistence
- Shared atomic-slot helpers and legacy migration safeguards.
- Legacy migration only if neither slot validates and neither slot exists; existing corrupt slot blocks stale legacy fallback (fail closed).
- Legacy data retained until atomic slot write verifies; cleanup best-effort.
- Whole-file validator checks exact header, magic/version/count/header hash, fixed-size records and validity, payload hash and exact EOF. Header published only after full success.
- ClientACL.cpp uses production shared validator.
- Tests cover valid file, short header, bad magic/version/count/hash, short reads, invalid records, checksum mismatch, trailing bytes, failed writes, commits, cleanup failure, empty/failed legacy load and fallback to alternate valid generation.
- loadAtomic resets slot/generation metadata before scanning.

### Room FS and identity
- RoomFsMountCore.h helpers for erased-region scan, first-boot-only provisioning, save/reload/compare before publishing identity.
- main.cpp protects programmed regions and existing identities from silent format/replacement.
- Repeater identity save failure halts safely; Room identity failure leaves Repeater-only operation.
- Tests cover partial final chunk, read failure, invalid args, first-boot provisioning, successful save/readback, failure and mismatch.

### Stack/resource work
- Earlier static stack report showed MyMesh::handleUsbMenuCommand 640 B; Room store lambda ~600 B; compactRoomPosts 440 B; saveRoomSettings 440 B; verifyRoomPostFile 432 B; handleRequest 424 B. Recheck latest compiler report.
- roomStorePost avoids duplicate RoomPostInfo local, persists journal record before ring commit, zeroes post text before copy.
- USB menu rollback snapshots compact UsbRepeaterConfig, not full NodePrefs; preserves fixed-size node-name bytes and dirty state on persistence failure.
- Static compiler frame estimates are NOT runtime stack high-water.
- Runtime heap fragmentation, stack high-water, queue peaks, dispatcher delay, RF latency and power/current remain unmeasured.

### Host benchmarks
- Room journal benchmark: 0, 8, 32 retained posts; 1,000 scans per scenario; 1,000 verified append transactions; fake in-memory FS only.
- ACL benchmark times production-shared whole-file validation; 0, 1, 16, 32 contacts; 5,000 iterations/scenario, two passes.
- Workflow emits [ACL_HOST_BENCH] and [ROOM_HOST_BENCH] and uploads MeshCore-host-benchmarks.
- Host-only, not nRF52 timing/RF performance.

### Firmware and workflow artifacts
Inspect .github/workflows/pr-build-check.yml and verify:
1. Pinned upstream vanilla ThinkNode M5 companion baseline (ThinkNode_M5_companion_radio_ble; pinned upstream commit 75b04ef...).
2. Current-branch standard M5 companion.
3. Diagnostic M5 companion.
4. Stock SenseCAP P1-Pro Repeater firmware package.
5. Combined SenseCAP P1-Pro Repeater + Room Server package.
6. Resource reports and host benchmark output.
- P1 artifacts intended to include .bin, .elf, OTA .zip, .uf2 and SHA-256/build metadata.
- M5 ESP32-S3 clean-install artifact is merged .bin.
- Firmware artifacts should include BUILD-INFO.txt with source commit and SHA-256.
- Compare vanilla and standard M5 hashes. If identical, clearly state M5 clients need no fork-specific firmware.
- Prior resource audit from older commit only: stock P1 BIN 365,396 bytes; combined BIN 402,568 bytes (+37,172 / +10.17%); .text +37,168 bytes; actual .bss +13,724 bytes while linker heap reserve decreased by 13,728 bytes; .bss + .heap essentially unchanged. Do not present these as latest figures. Prior audit was run #48718135139.

### Windows serial capture utility
- tools/MeshCoreLabCapture/: .NET 8 WinForms, single-file Windows x64.
- Passive serial listener, 115200 8-N-1; supports P1-Pro/M5, phase and scenario selection.
- Captures raw binary, timestamped UTF-8 text, manifest, SHA-256 and ZIP.
- Host timestamps are receive-chunk arrival times, not exact device event times.
- Default output: Documents\MeshCoreLabCaptures\<timestamp>_<device>_<phase>_<scenario>.zip
- Does not flash, send serial commands, configure radio or transmit RF.
- Never log passwords, private keys, QR secrets or unredacted contact data.
- Previously built in CI #48717836134; source last known unchanged since commit 43377... Rebuild at current head and verify artifact.

## Physical test protocol — not yet authorized/started
Read docs/THREE_DEVICE_LAB_PROTOCOL.md and update it to match implementation/artifacts.
- Back up both M5 Meshtastic firmware/configuration; P1 original backup already exists.
- Vanilla MeshCore baseline first; record firmware hashes and radio settings.
- D1=P1-Pro repeater; D2/D3=M5 BLE companion clients.
- Test startup/discovery; 100-message forwarding each direction plus direct-path negative control; Room login/sync; concurrent Repeater+Room; peer loss/recovery; reboot/persistence; resource/idle; repeated captures.
- No power interruption test.
- Then install combined P1-Pro firmware without erasing/formatting persistent storage; preserve Repeater identity.
- Keep M5 client firmware identical across phases where possible.
- M5 preset command: set radio 910.525,62.5,7,5 ; reboot if needed; verify with get radio. Verify P1 compiled preset/configuration through available CLI.
- Never ask user to flash until exact-head CI, packages and checksums are validated and docs are ready.
- Codex must not flash or transmit RF without explicit approval.

## Required next work
The list below was completed for the prior head; the current continuation supersedes it.

## Current continuation — 2026-12-14

- Local repo: `C:\Dev\MeshCore`, branch `feature/sensecap-repeater-room`, head `2ee651bb96a83047bb865236dcb7c5cb380eecf9`.
- Exact-head GitHub push run [#415](https://github.com/BenBeg/MeshCore/actions/runs/49207920909) completed successfully with 21/21 jobs. The PR remains open and draft.
- A Windows native-crypto mock-selection correction is present but not yet committed: `test/mocks/SHA256.h` recognizes both `MESHCORE_USE_REAL_CRYPTO` and `MESHCORE_NATIVE_REAL_CRYPTO`. The native (153), real-crypto (16), KISS (8) tests and two Python parser tests passed locally after the workspace move. This correction still needs exact-head CI validation.
- The local ARM compiler fails at startup on this Windows host with “Illegal System DLL Relocation”. The exact-head GitHub Linux build matrix passed; do not report the local ARM build as successful.
- Run #415 measurements and artifacts are recorded in `docs/THREE_DEVICE_LAB_PROTOCOL.md` and `FORK_IMPROVEMENTS.md`. The vanilla and branch-standard M5 binaries differ (1,299,216 B vs 1,301,008 B); hash/size difference alone is not proof a fork-specific client is required. Keep the same vanilla image across the primary baseline and combined-firmware phases unless physical evidence establishes otherwise.
- A rebuilt local Windows utility package is available at `C:\Dev\artifacts\MeshCoreLabCapture-win-x64-current.zip` (ZIP SHA-256 `755F8CC22D95A21556B25C136EFDD57F4405C75B1383BAC2C66C9B30B8D8C175`; executable SHA-256 `FF2AC22A32ACFF3549BA45AAB6DAB52F286F8287958D314C0BEF992619945A59`). It is self-contained .NET 8 WinForms x64. The updated README now links to the Actions workflow and explains the download steps.
- Next: run the focused/full native suites and parser tests on the final working tree, remove generated untracked build folders, commit and push the source/doc change, inspect every exact-head CI job and artifact (including the Windows capture-tool workflow), and update this handoff with the resulting commit/run IDs. If CI reveals failures, fix and repeat.
- Stop after CI/artifact validation and a complete physical-test handoff. Hardware backups and all physical, storage/reboot, RF, solar, runtime resource and range tests remain operator tasks. Do not flash, transmit, merge, or mark PR #1 ready without explicit user approval.

## Codex operating instructions
- Start by reading this file, FORK_IMPROVEMENTS.md, docs/THREE_DEVICE_LAB_PROTOCOL.md, workflow YAML, branch status and recent commits.
- Git working tree and CI are source of truth; this handoff may lag repository state.
- Preserve constraints; avoid architectural rewrites without evidence.
- Make small reviewable commits on feature/sensecap-repeater-room; never work directly on default branch.
- After changes, run narrow tests, full native suite and applicable firmware matrix.
- Report exact commit SHAs, CI run IDs, artifact links, hashes and limitations.

