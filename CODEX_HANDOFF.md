# MeshCore SenseCAP + Room Server — Codex Handoff

Updated: 2026-12-15 (America/Toronto)
Repository: [BenBeg/MeshCore](https://github.com/BenBeg/MeshCore)
Branch: `feature/sensecap-repeater-room`
PR: [#1 — keep open and draft](https://github.com/BenBeg/MeshCore/pull/1)

> **Resume from this page.** This is the current source of truth for project status and next actions. Verify the live branch and Actions status before relying on any recorded head.

## Current checkpoint

- Last pushed GitHub head `da1543db060a5caf71136b5682f6383d42544ec2` passed [PR Build Check #459](https://github.com/BenBeg/MeshCore/actions/runs/49702600089) (**21/21 jobs**: 17 firmware targets, native tests, stock & fork resource audits, vanilla ThinkNode M5 companion, and host benchmarks).
- Local checkout at `C:\Dev\MeshCore` was reconciled with `origin/feature/sensecap-repeater-room` (`da1543db`), and a subsequent remote-admin audit + hardening pass has been applied locally:
  - `src/helpers/RemoteAdminCore.h`: added `parseUint32Strict`, `stripCompanionPrefix`, `classifyRoomCliCommand` (`RoomCliCommand`), leading-space skipping and `room.post` word-boundary enforcement in `isLocalConsoleOnlyCommand`.
  - `src/helpers/CommonCLI.cpp`: unified `powersaving [on|off]`, `set repeat on|off`, `set advert.interval`, and `set flood.advert.interval` on strict token/integer validation, `savePrefsNow()`, and in-memory rollback on save failure.
  - `examples/simple_repeater/MyMesh.cpp`: shared `stripCompanionPrefix`, explicit `classifyRoomCliCommand` isolation, strict `setperm` `0–255` parsing, `157`-byte status bound, and equal-timestamp `TXT_TYPE_PLAIN` retry verification via `processRoomPostQueue` so login/CLI timestamps cannot trigger false post ACKs.
  - `test/test_remote_admin_core/test_remote_admin_core.cpp`: expanded to **8/8** passing unit tests.
  - `.github/workflows/pr-build-check.yml`: added `cat .../BUILD-INFO.txt` to artifact packaging steps so payload SHA-256 hashes appear directly in CI job logs.
  - `docs/REMOTE_ADMIN_CONFIGURATION.md`, `docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md`, `docs/THREE_DEVICE_LAB_PROTOCOL.md`, and `FORK_IMPROVEMENTS.md` updated to match source and verified local backup metadata.
- Local tests run after final source edit: `test_remote_admin_core` (**8/8** passed) and `test_stack_usage_report.py` (**2/2** passed). Remaining native suites and the 17-target firmware matrix require pushing to `origin/feature/sensecap-repeater-room` and verifying the resulting `PR Build Check` run (local ARM compiler on Windows fails with DLL relocation; GitHub Actions Linux CI builds the embedded targets).
- Local M5 backup packages exist in `C:\Dev\MeshCoreBackups\M5-A_20261214_230903` (`full-flash.bin` 4,194,304 B, SHA-256 `E67F322D2D288812FE74B4615CF9491AF51E8EF5D7BA2A0A4E571938E8C568F0`) and `C:\Dev\MeshCoreBackups\M5-B_20261214_231609` (`full-flash.bin` 4,194,304 B, SHA-256 `97C2A60E89A4C921495D3133F477B589FCB1D6B7EFCEB564234716ADBDF289CD`); backup YAML/bin contents were not read.
- PR #1 remains open and draft. No device has been flashed by Codex and no RF test has been performed.

## Mission and operating boundaries

Prepare a reviewable, validated physical-test handoff for a SenseCAP P1-Pro running the upstream MeshCore Repeater application with Room Server integrated as an internal service. Preserve standard MeshCore client compatibility, independent Repeater/Room identities and access control, and existing programmed data.

The user authorized routine engineering, documentation, commits, local/CI tests, resource analysis and benchmarks. Continue autonomously through software work and CI. **Do not flash hardware, transmit RF, perform physical power-interruption tests, merge PR #1, or mark it ready for review without explicit approval.** Do not add Canadian RF-compliance gates. Distinguish CI/static/host evidence from real-device measurements.

## CI evidence and build/resource interpretation

Last pushed exact-head run `#459` ([Actions summary](https://github.com/BenBeg/MeshCore/actions/runs/49702600089)) artifacts:

| Artifact | ID |
|---|---:|
| Combined SenseCAP Repeater + Room firmware | 16956565793 |
| Stock SenseCAP Repeater firmware | 16956700603 |
| Vanilla ThinkNode M5 companion | 16955627412 |
| Standard ThinkNode M5 companion | 16955757000 |
| Diagnostic ThinkNode M5 companion | 16955998019 |
| Fork resource reports | 16956730471 |
| Stock Repeater resource report | 16956396251 |
| Host benchmarks | 16955961416 |

Linker figures do not establish runtime heap/stack headroom, and host benchmarks use simulated/in-memory storage. Once the local audit commits are pushed, inspect the new exact-head CI job logs (`BUILD-INFO.txt` payload SHA-256 values) and compare the vanilla vs. standard M5 image hashes before any hardware flash.

## Remaining work — in order

1. **Push local commits and verify exact-head CI.** Confirm all 21 jobs succeed on the new commit, record the exact `BUILD-INFO.txt` payload SHA-256 values from the new run (and verify vanilla vs. standard M5 hash difference), and refresh PR #1's description if needed.
2. **Stop at the physical-test gate.** Confirm with the user whether both ThinkNode M5 units are flashed with `ThinkNode_M5_companion_radio_ble` (BLE companion, not USB-only) and verify the P1-Pro original-firmware recovery backup before any P1-Pro flash.
3. **Operator-run physical lab execution.** Follow [docs/THREE_DEVICE_LAB_PROTOCOL.md](docs/THREE_DEVICE_LAB_PROTOCOL.md) with the fixed preset **910.525 MHz, 62.5 kHz, SF7, CR5**, preserving Repeater identity and storage, and performing the mandatory Room credential-separation step on first combined boot.

## Key project documents

- [Repository operating rules](AGENTS.md)
- [Integration design, first-boot, and upgrade matrix](docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md)
- [Remote-admin command matrix](docs/REMOTE_ADMIN_CONFIGURATION.md)
- [Three-device operator protocol](docs/THREE_DEVICE_LAB_PROTOCOL.md)
- [Resource audit](docs/RESOURCE_AUDIT.md)
- [Storage failure-injection plan](docs/ROOM_STORAGE_FAILURE_INJECTION.md)
- [Fork improvements and measured development history](FORK_IMPROVEMENTS.md)
- [PR Build Check workflow](.github/workflows/pr-build-check.yml)
