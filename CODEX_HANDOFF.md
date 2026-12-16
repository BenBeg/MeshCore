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
- Keep the upstream USB serial CLI; do not maintain a custom USB configuration menu. Remote administration through the official MeshCore apps is the configuration target; no phone-app rewrite.
- Adjustable local advertisement interval down to 60 minutes for lab.
- Live debug mode.
- No custom USB menu. Use the existing MeshCore remote-admin command pattern for configuration.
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

- Local repo: `C:\Dev\MeshCore`, branch `feature/sensecap-repeater-room`. The working tree's tracked tree matches remote head `0f4c36611fb3ee526ad992405ae9cb94893f775d`; the local commit identifier differs because the shell could not resolve GitHub and the connected GitHub API was used to publish the changes. The branch ref on GitHub is authoritative.
- Exact-head GitHub push run [#418](https://github.com/BenBeg/MeshCore/actions/runs/49221702268) passed on `0f4c36611fb3ee526ad992405ae9cb94893f775d`: **21/21 jobs**, including 17 firmware targets, both resource audits, vanilla M5 and native tests. The PR remains open and draft.
- Native results in the exact-head job log: 153 general tests + 16 real-crypto identity-dispatch tests + 8 KISS tests = **177 passed**; the two Python stack-report parser tests passed. The `SHA256.h` test fix now selects production SHA256 for both `MESHCORE_USE_REAL_CRYPTO` and `MESHCORE_NATIVE_REAL_CRYPTO`.
- Exact-head resource values, image sizes, M5 hashes and host benchmark measurements are recorded in `docs/THREE_DEVICE_LAB_PROTOCOL.md` and `FORK_IMPROVEMENTS.md`. Host benchmarks use fake/in-memory storage; static `.heap` is a linker reservation. Neither is runtime device evidence.
- Windows capture workflow [run #6](https://github.com/BenBeg/MeshCore/actions/runs/49220410964) passed on the same head and published artifact **16721125149**, SHA-256 `dd6d731698719909ab815b2199af6a77ddc1ac08c2a959341c026a7963a528b9`, retained until 2027-01-13. README now links the workflow and describes download/extract/run steps.
- A local Windows utility package is at `C:\Dev\artifacts\MeshCoreLabCapture-win-x64-current.zip` (ZIP SHA-256 `755F8CC22D95A21556B25C136EFDD57F4405C75B1383BAC2C66C9B30B8D8C175`; executable SHA-256 `FF2AC22A32ACFF3549BA45AAB6DAB52F286F8287958D314C0BEF992619945A59`). It is a self-contained .NET 8 WinForms x64 application.
- The local ARM compiler still exits at startup with “Illegal System DLL Relocation”; the exact-head Linux CI matrix succeeds. Do not report the local Windows firmware build as successful.
- The PR description now reflects the current verification while preserving draft/open. No software changes remain; only operator-run physical lab work remains after the user backs up both M5 devices and confirms recovery images.
- Stop after CI/artifact validation and the physical-test handoff. Hardware backups and all physical, storage/reboot, RF, solar, runtime resource and range tests remain operator tasks. Do not flash, transmit, merge, or mark PR #1 ready without explicit user approval.

## Codex operating instructions
- Start by reading this file, FORK_IMPROVEMENTS.md, docs/THREE_DEVICE_LAB_PROTOCOL.md, workflow YAML, branch status and recent commits.
- Git working tree and CI are source of truth; this handoff may lag repository state.
- Preserve constraints; avoid architectural rewrites without evidence.
- Make small reviewable commits on feature/sensecap-repeater-room; never work directly on default branch.
- After changes, run narrow tests, full native suite and applicable firmware matrix.
- Report exact commit SHAs, CI run IDs, artifact links, hashes and limitations.


## Configuration interface direction (2026-12-15)

The custom USB configuration menu has been removed. USB serial configuration now uses the upstream MeshCore CLI behavior; USB-only diagnostics remain separate. Do not reintroduce a local configuration menu. The next configuration work should extend the existing authenticated Repeater and Room remote-admin command paths for use through the official MeshCore apps.


## Remote-admin implementation update — 2026-12-15

- Branch head before current changes was `11972fe8ae81ec7dc8099d584a1cf32178c92f78`; exact-head PR Build Check run #430 (ID 49475030589) was queued/in progress when inspected.
- Audited `MyMesh::handleRoomCommand`: it previously fell through to `_cli.handleCommand`, whose CommonCLI instance is bound to Repeater `NodePrefs`, Repeater ACL and Repeater identity. This was an identity/role isolation defect.
- Commit `f465fa4616937b3289cd8f0030f6525dcc630288` removes that fallback, returns `Unknown Room command` for unsupported Room commands, and adds a secret-redacting `status` / `get status` response.
- Commit `082fe5bc291cb05d0668fbeabdd8595b165ea9ab` updates the remote-admin guide. Remote power-saving read/write via authenticated `get`/`set` remains unimplemented and must not be described as available.
- CI for the new exact head must pass before firmware artifacts can be considered. Continue with explicit command-surface tests and remaining safe Repeater settings; do not flash, transmit RF, merge, or mark PR ready.


## Remote-admin continuation — 2026-12-15 (latest)

- Room admin CLI no longer falls through to the Repeater-bound CommonCLI. Unknown Room commands fail closed. `status` / `get status` reports Room service/settings readiness, credential configured-state and read-only guest mode without secrets.
- Repeater CommonCLI now supports authenticated `get powersaving` and `set powersaving on|off`. Setter validates exact tokens and rolls back the in-memory value if the existing preference save callback fails.
- Repeater `get guest.password` now returns only configured-state, never the password.
- These are source changes, not yet validated. Check the exact latest branch head's PR Build Check; earlier intermediate runs may be cancelled and older passing runs do not validate this head.
- Add native tests for remote command validation, credential redaction and Room/Reapter role isolation before treating the interface as complete. Confirm official app command routing and real remote command behavior during the operator lab, after the vanilla baseline gate. Do not flash or transmit RF without explicit user approval.


## Remote-admin security update — 2026-12-15

- Repeater administrator password setter no longer echoes the new password. It validates 1–15 printable non-space ASCII characters, saves via the normal callback, rolls back on save failure, and returns only status text.
- Repeater guest password setter has matching validation and rollback; getter reports configured-state only.
- Repeater read-only guest setting validates exact `on` / `off` tokens and rolls back on save failure.
- Remote power-saving get/set is now in CommonCLI with exact token validation and save rollback.
- Remote radio-profile mutation remains disabled; fixed profile is 910.525 MHz / SF7 / 62.5 kHz / CR5.
- Final exact-head CI is pending; do not flash until it passes and artifact/checksum validation is complete.


## Remote-admin helper test update — 2026-12-15

- Added `src/helpers/RemoteAdminCore.h`: exact `on|off` parser, printable non-space password validator and credential configured-state helper.
- Added native tests in `test/test_remote_admin_core/` for exact tokens, password boundaries/characters and non-disclosing credential status.
- CommonCLI uses these helpers for power-saving/read-only settings and credential validation/redaction.
- These tests do not substitute for end-to-end Room/Reapter role-isolation tests or physical remote-admin confirmation. Await exact-head CI before claiming software validation.

## Latest handoff — 2026-12-15 (Android ChatGPT ↔ Codex continuity)

### User's latest configuration-interface decision

The user explicitly chose to remove the developed USB terminal configuration functionality and return USB configuration to upstream/vanilla MeshCore behavior. Do not restore or extend the custom USB terminal/menu configuration path. Keep USB serial behavior aligned with upstream; USB diagnostics/capture are separate and may remain.

The intended configuration experience is now:

- Official MeshCore app on the user's phone
- BLE connection from the phone to a ThinkNode M5 running the standard MeshCore companion firmware
- Authenticated MeshCore remote-admin commands carried over LoRa to the SenseCAP P1-Pro
- Both Repeater and Room services configurable through their own independent remote-admin command surfaces
- Expose the supported configuration options from the new combined firmware through this existing app/remote-admin route; do not require a custom phone app or a USB terminal session

Keep the Repeater and Room namespaces strictly separated. A Room command must never fall through to the Repeater-bound CommonCLI/NodePrefs/ACL/identity. Keep credentials and identity material out of command replies and logs. Remote radio-profile changes remain disabled; preserve 910.525 MHz / SF7 / 62.5 kHz / CR5.

### Provisioning both identities — required design/test item

The user asked how both identities will be configured after flashing. Treat this as an explicit commissioning requirement, not as permission to reset or regenerate either identity.

Before presenting the firmware as ready to flash, document and validate a safe first-boot/setup sequence that lets the operator establish or confirm:
- the Repeater identity, preserving the existing stock Repeater identity during an upgrade;
- the separate Room identity and its own credentials/settings;
- independent Repeater and Room administrator access through the official MeshCore app's supported remote-admin path.

Do not assume the official app can directly create/configure both identities until the exact app workflow and command routing are verified. Do not silently replace an existing identity, erase/format storage, or reset/rekey either service. If first-time Room identity provisioning requires a one-time local step, make that explicit and minimize it; the user's direction is to avoid a custom USB configuration interface.

### Latest verified repository/CI checkpoint

- PR #1 remains open, draft, and unmerged. Keep it that way.
- Latest source-code head verified from GitHub before this handoff-only documentation update: `adea9b753e5dbe6b8f816d263dc8cf6aadff0a54`.
- This handoff update is commit `d3897d49c582f1af998fe895cd78b32a656f3d5d`; it is now the PR head. It changes only `CODEX_HANDOFF.md`. Check whether its documentation-triggered CI run has completed before making any claim about the current PR head's checks.
- Latest commit: **Fix validated password copy lengths**. In `src/helpers/CommonCLI.cpp`, administrator and guest password copies now use the validated string length (`strlen(value)`) rather than the parser's `len` value. This is a narrow safety fix.
- Exact-head GitHub Actions push run [#451](https://github.com/BenBeg/MeshCore/actions/runs/49542179769) completed successfully: **21/21 jobs passed**, including native unit tests, both resource-audit jobs, vanilla M5 companion build, standard and diagnostic M5 builds, combined and stock SenseCAP builds, and the firmware target matrix.
- Run #451 published current-head artifacts: [combined P1-Pro Repeater + Room](https://github.com/BenBeg/MeshCore/actions/runs/49542179769/artifacts/16880009695), [vanilla stock P1-Pro Repeater](https://github.com/BenBeg/MeshCore/actions/runs/49542179769/artifacts/16879804396), [vanilla M5 companion](https://github.com/BenBeg/MeshCore/actions/runs/49542179769/artifacts/16881075787), [standard M5 companion](https://github.com/BenBeg/MeshCore/actions/runs/49542179769/artifacts/16880677520), [diagnostic M5 companion](https://github.com/BenBeg/MeshCore/actions/runs/49542179769/artifacts/16881180725), [fork resource reports](https://github.com/BenBeg/MeshCore/actions/runs/49542179769/artifacts/16879599936), and [host benchmarks](https://github.com/BenBeg/MeshCore/actions/runs/49542179769/artifacts/16881115361). Artifact ZIP digests are recorded by GitHub; do not mistake ZIP digests for firmware payload SHA-256 values. Extract each package's BUILD-INFO/checksum manifest before naming a binary as a flash candidate.
- The only source difference between the previously recorded 075ca4c head and adea9b7 is the two validated password-copy length fixes in CommonCLI.cpp.
- This CI result validates compilation and the automated test jobs for adea9b7. It does **not** validate official-app command navigation, BLE-to-LoRa remote administration, independent setup of both identities, persistence on the actual P1-Pro, or any RF behavior.

### Next software work — continue autonomously

1. Audit the actual remote-admin command surface against every user-configurable Repeater and Room setting in the combined firmware. Build a clear matrix: setting, owning service/identity, read command, write command, validation, persistence behavior, and official-app accessibility.
2. Add the missing safe commands through the existing MeshCore remote-admin pattern. Preserve upstream USB CLI behavior; do not add a parallel USB configuration menu.
3. Complete and test Room/Repeater command isolation, including attempts to invoke commands from the wrong service/admin identity.
4. Define the two-identity first-boot and upgrade flow. Preserve the existing Repeater identity; provision Room identity independently without overwriting valid existing Room state.
5. Add native tests for command parsing, authorization/role separation, credential redaction, persistence failure/rollback, and setup-state transitions.
6. Update the remote-admin guide and this lab protocol so the operator can configure and verify both services using the official app via an M5.
7. Re-run exact-head CI and inspect the new combined P1-Pro and vanilla M5 artifact manifests/checksums. Older successful runs do not validate later commits.

### Physical-test and change-control boundaries remain unchanged

No device has been flashed and no RF/physical test has been performed. Both M5 Meshtastic backups are still required; the P1-Pro original backup exists and must be verified. Do not flash, transmit RF, erase/format storage, reset/rekey identities, interrupt power, merge PR #1, or mark it ready for review without explicit user approval. Routine code, tests, documentation and CI work remain authorized.
