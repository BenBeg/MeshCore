# MeshCore SenseCAP + Room Server — Codex Handoff

Updated: 2026-12-15 (America/Toronto)
Repository: [BenBeg/MeshCore](https://github.com/BenBeg/MeshCore)
Branch: `feature/sensecap-repeater-room`
PR: [#1 — keep open and draft](https://github.com/BenBeg/MeshCore/pull/1)

> **Resume from this page.** This is the current source of truth for project status and next actions. Older duplicated running notes have been removed; detailed design, test evidence, resource data, and operator procedures remain in the linked documents below. Verify the live branch and Actions status before relying on any recorded head.

## Current checkpoint

- Code head validated by [PR Build Check run #454](https://github.com/BenBeg/MeshCore/actions/runs/49699068810): `df95e54138e9cdad3d9cf09d702ab9f588420dc0`, **21/21 jobs** succeeded.
- Documentation-only cleanup commits follow the validated code head. They trigger the same PR Build Check workflow; always inspect the current branch tip and its latest run on resume. Documentation snapshot `f89693945ea2092416c9860454cb3f976fd16100` passed exact-head [PR Build Check #458](https://github.com/BenBeg/MeshCore/actions/runs/49701475312), **21/21 jobs**. Any subsequent documentation commit triggers another workflow; verify the current branch tip and latest run before continuing.
- Native job passed general tests, crypto/identity-dispatch tests, KISS tests, and the stack-report parser test step.
- CI built the full firmware matrix, both SenseCAP resource audits, vanilla/standard/diagnostic ThinkNode M5 images, and host benchmarks. Run artifacts are listed in the evidence section.
- PR #1 is still open and draft. No merge, hardware flash, or RF test has been performed by Codex.
- The user reports both M5 devices were backed up and flashed with a recent vanilla MeshCore image and booted. The exact image/variant is unconfirmed; BLE discovery has not been confirmed. The observed prior flasher page was the USB companion target, which does not establish a BLE companion installation.
- P1-Pro status is unconfirmed for this session. Do not infer it was flashed or that its backup was verified by Codex. No physical or RF validation is established.
- Local checkout at `C:\Dev\MeshCore` reports branch `feature/sensecap-repeater-room`, but its visible HEAD is stale at `b9b9c874` and `git status` fails with “This operation must be run in a work tree.” Use the GitHub branch as authoritative. Reconcile the local checkout before local builds or edits; do not overwrite local files blindly.

## Mission and operating boundaries

Prepare a reviewable, validated physical-test handoff for a SenseCAP P1-Pro running the upstream MeshCore Repeater application with Room Server integrated as an internal service. Preserve standard MeshCore client compatibility, independent Repeater/Room identities and access control, and existing programmed data.

The user authorized routine engineering, documentation, commits, local/CI tests, resource analysis and benchmarks. Continue autonomously through software work and CI. **Do not flash hardware, transmit RF, perform physical power-interruption tests, merge PR #1, or mark it ready for review without explicit approval.** Do not add Canadian RF-compliance gates. Distinguish CI/static/host evidence from real-device measurements.

## What the current head changed

Commit `df95e541` tightened authenticated remote administration:

- Repeater and Room command dispatch stay isolated; unsupported Room commands fail closed.
- Remote radio-profile and private-key mutations are restricted to the local USB CLI; radio-profile reads remain available remotely.
- Remote packets with a zero timestamp are rejected instead of being treated as local CLI input.
- `room.post` is rejected on the Repeater identity and must use the Room identity.
- Native helper tests and the remote-admin guide cover the new policy.

Earlier current-branch work also redacts credential values in status/getter replies, validates password and boolean tokens, rolls values back when persistence fails, adds remote power-saving get/set, and keeps the upstream serial CLI (no custom USB configuration menu). See [Remote Admin Configuration](docs/REMOTE_ADMIN_CONFIGURATION.md).

## CI evidence and build/resource interpretation

Exact-head run #454: [Actions summary](https://github.com/BenBeg/MeshCore/actions/runs/49699068810).

Run artifacts (GitHub artifact IDs):

| Artifact | ID |
|---|---:|
| Combined SenseCAP Repeater + Room firmware | 16953973412 |
| Stock SenseCAP Repeater firmware | 16954921583 |
| Vanilla ThinkNode M5 companion | 16955281449 |
| Standard ThinkNode M5 companion | 16954047821 |
| Diagnostic ThinkNode M5 companion | 16953048883 |
| Fork resource reports | 16955270725 |
| Stock Repeater resource report | 16955145985 |
| Host benchmarks | 16954650915 |

Recent CI linker figures recorded for this head: combined production image RAM **48,532 / 235,520 B**, Flash **397,032 / 708,608 B**; diagnostic image RAM **49,164 / 235,520 B**, Flash **400,488 / 708,608 B**. These are build/linker reports, not runtime heap/stack headroom. Host benchmarks use simulated/in-memory storage and are not target timing evidence.

Artifact archive digests are not firmware payload SHA-256 values. The payload `BUILD-INFO.txt` values and vanilla-vs-standard M5 firmware hash comparison still need direct inspection and recording. Do not claim the artifacts are identical or ready for installation until that comparison is verified. Use [Three-Device Lab Protocol](docs/THREE_DEVICE_LAB_PROTOCOL.md) and [FORK_IMPROVEMENTS](FORK_IMPROVEMENTS.md) for detailed measurements and methodology.

## Remaining engineering work — do in this order

1. **Reconcile and inspect the exact branch.** Confirm the live head, PR state, workflow configuration and Actions checks before each continuation. Repair/reclone the local checkout safely if local execution is needed; its current Git status is unusable.
2. **Complete the remote-admin audit.** Build a command/settings matrix for Repeater CommonCLI and Room CLI: access role, read/write behavior, validation, persistence, secrets in replies, and whether a setting is safe to expose remotely. Fix only demonstrated gaps. Add focused native coverage for dispatch and role isolation where a pure host-test seam exists. Keep radio profile and identity/key changes local-only.
3. **Document identity and first-boot/upgrade behavior.** Confirm from code and tests how existing/invalid Repeater and Room identities, missing Room identity/settings, password initialization, storage errors, and upgrades behave. Never format or replace programmed data automatically. Make the Room credential-separation step explicit.
4. **Finish deterministic artifact verification.** Inspect exact-head artifact manifests and payload hashes; compare vanilla and standard M5 images. Record source SHA, payload SHA-256, package name, size, and artifact link/retention. An Actions ZIP digest alone is not a firmware hash.
5. **Refresh validation documents and PR description.** Keep the handoff, lab protocol, remote-admin guide, resource/benchmark evidence, and draft PR body consistent with the live exact-head CI and user-reported hardware state.
6. **Run relevant native tests and exact-head CI after software/documentation changes.** Inspect job conclusions, native logs, build/resource reports, benchmarks, and uploaded artifacts. Do not claim local Windows firmware success if the ARM compiler fails to start.
7. **Stop at the physical-test gate.** Give the user the exact verified artifacts/hashes and a staged operator procedure. Physical BLE/app discovery, three-device forwarding, Room behavior, persistence/reboot, solar sleep/wake, runtime heap/stack/queue measurements, and range testing remain operator-run work.

## Physical-test handoff status

The user reports M5 backups completed and both devices booted after flashing a recent vanilla MeshCore image. This is user-reported, not independently inspected. Confirm whether the installed M5 image is the **BLE Companion** target before using app discovery; a USB-only Companion image is not a BLE test control. Record backup paths/hashes privately; never request raw firmware/config backups, private keys, QR secrets, or passwords in chat.

Before proposing a P1 flash, verify its original backup and provide exact-head artifact hashes and recovery steps. Preserve the existing Repeater identity and programmed storage. Use the selected lab profile unchanged: **910.525 MHz, 62.5 kHz, SF7, CR5**. No Codex-initiated flash or RF activity.

See [docs/THREE_DEVICE_LAB_PROTOCOL.md](docs/THREE_DEVICE_LAB_PROTOCOL.md) for setup, capture, phase ordering and scorecard.

## Key project documents

- [Repository operating rules](AGENTS.md)
- [Integration design and technical history](docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md)
- [Remote-admin command guide](docs/REMOTE_ADMIN_CONFIGURATION.md)
- [Three-device operator protocol](docs/THREE_DEVICE_LAB_PROTOCOL.md)
- [Resource audit](docs/RESOURCE_AUDIT.md)
- [Storage failure-injection plan](docs/ROOM_STORAGE_FAILURE_INJECTION.md)
- [Fork improvements and measured development history](FORK_IMPROVEMENTS.md)
- [PR Build Check workflow](.github/workflows/pr-build-check.yml)

## Resume checklist

- [ ] Confirm GitHub branch and PR head still match; check current exact-head Actions status.
- [ ] Resolve local checkout state before building or editing locally.
- [ ] Audit remote command/settings surfaces and close evidenced software/test gaps.
- [ ] Verify artifact payload hashes/manifests and update docs/PR description.
- [ ] Run applicable tests/CI and inspect artifacts on the final documentation/code head.
- [ ] Deliver a concise physical-test package and stop for the user's approval before any hardware/RF action.

