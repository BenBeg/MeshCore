# MeshCore SenseCAP + Room Server — Codex Handoff

Updated: 2026-12-15 (America/Toronto)
Repository: [BenBeg/MeshCore](https://github.com/BenBeg/MeshCore)
Branch: `feature/sensecap-repeater-room`
PR: [#1 — keep open and draft](https://github.com/BenBeg/MeshCore/pull/1)

> **Resume from this page.** This is the current source of truth for project status and next actions. Verify the live branch and Actions status before relying on any recorded head.

## Current checkpoint

- Exact-head [PR Build Check #460](https://github.com/BenBeg/MeshCore/actions/runs/49709057964) passed **21/21 jobs** on code/workflow head `f01eecd1883d122747901595f7f01d4c2e81a2bb` (source commit `94ef6a54`): 17 firmware targets, `Native unit tests`, `Vanilla ThinkNode M5 companion firmware`, `Resource audit — upstream stock SenseCAP Repeater`, and `Resource audit — fork Room-only and combined images`.
- All 8 run `#460` artifacts were downloaded to `C:\Dev\artifacts\ci-49709057964\` and every firmware file's local SHA-256 was verified byte-for-byte against `BUILD-INFO.txt`.
- Local native/Python test counts after final source edit `94ef6a54`: `test_stack_usage_report.py` **2/2**, general `native` suites **150/150** (incl. `test_remote_admin_core` **8/8**; `test_companion_node_prefs` is disabled upstream under `#if 0`), `native_crypto` **16/16**, `native_kiss_modem` **8/8** (**176/176** local cases; CI `Native unit tests` also passed).
- Remote-admin audit + hardening (`94ef6a54` / `f01eecd1`):
  - `src/helpers/RemoteAdminCore.h`: `parseUint32Strict`, `stripCompanionPrefix`, `classifyRoomCliCommand` (`RoomCliCommand`), leading-space skipping and `room.post` word-boundary enforcement in `isLocalConsoleOnlyCommand`.
  - `src/helpers/CommonCLI.cpp`: unified `powersaving [on|off]`, `set repeat on|off`, `set advert.interval`, and `set flood.advert.interval` on strict token/integer validation, `savePrefsNow()`, and in-memory rollback on save failure.
  - `examples/simple_repeater/MyMesh.cpp`: shared `stripCompanionPrefix`, explicit `classifyRoomCliCommand` isolation, strict `setperm` `0–255` parsing, `157`-byte status bound, and equal-timestamp `TXT_TYPE_PLAIN` retry verification via `processRoomPostQueue` so login/CLI timestamps cannot trigger false post ACKs.
  - `.github/workflows/pr-build-check.yml`: added `cat .../BUILD-INFO.txt` to firmware artifact steps so payload SHA-256 hashes appear directly in CI job logs.
  - Updated `docs/REMOTE_ADMIN_CONFIGURATION.md`, `docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md`, `docs/THREE_DEVICE_LAB_PROTOCOL.md`, `docs/RESOURCE_AUDIT.md`, and `FORK_IMPROVEMENTS.md`.
- Local M5 backup packages exist in `C:\Dev\MeshCoreBackups\M5-A_20261214_230903` (`full-flash.bin` 4,194,304 B, SHA-256 `E67F322D2D288812FE74B4615CF9491AF51E8EF5D7BA2A0A4E571938E8C568F0`) and `C:\Dev\MeshCoreBackups\M5-B_20261214_231609` (`full-flash.bin` 4,194,304 B, SHA-256 `97C2A60E89A4C921495D3133F477B589FCB1D6B7EFCEB564234716ADBDF289CD`); backup YAML/bin contents were not read.
- PR #1 remains open and draft (updated with run `#460` verification). No device has been flashed by Codex and no RF test has been performed.

## Mission and operating boundaries

Prepare a reviewable, validated physical-test handoff for a SenseCAP P1-Pro running the upstream MeshCore Repeater application with Room Server integrated as an internal service. Preserve standard MeshCore client compatibility, independent Repeater/Room identities and access control, and existing programmed data.

The user authorized routine engineering, documentation, commits, local/CI tests, resource analysis and benchmarks. Continue autonomously through software work and CI. **Do not flash hardware, transmit RF, perform physical power-interruption tests, merge PR #1, or mark it ready for review without explicit approval.** Do not add Canadian RF-compliance gates. Distinguish CI/static/host evidence from real-device measurements.

## CI evidence, verified payload hashes, and resource interpretation

Exact-head run `#460` ([Actions summary](https://github.com/BenBeg/MeshCore/actions/runs/49709057964)):

| Artifact | ID | Primary Payload | Size (B) | Verified Payload SHA-256 |
|---|---:|---|---:|---|
| `SenseCAP-P1-Pro-combined-repeater-room` | 16959536141 | `firmware.bin` / `firmware.uf2` | 397,816 / 795,648 | `91e45dde541d7ebcc77c49633845b0d7180d7a62564e2ecdf2735633eaead1c4` / `92e0f3ccf89e7ffc594a2564a3e811e3aaca991a9f2d7ee56c4dc23681c33be9` |
| `SenseCAP-P1-Pro-vanilla-repeater` (upstream `75b04ef0`) | 16959002389 | `firmware.bin` / `firmware.uf2` | 365,396 / 731,136 | `3c92d957dc3c71cbab6561d8d3c82c20a9efa54d6a9f5b0fd49c4e4c092c4168` / `ac04138a5fb2433947055f3ecce16250a499d58470d6bc4677dc0fe3e73158e3` |
| `ThinkNode-M5-vanilla-companion` (upstream `75b04ef0`) | 16958382846 | `firmware-merged.bin` | 1,299,216 | `22bab0b29fc54ed22c914add32c7e7e840ec7b5e92855b06d68e1dfb73e2531c` |
| `ThinkNode-M5-standard-companion` | 16957299902 | `firmware-merged.bin` | 1,301,008 | `e737c35b97673650b42952d5276f17992e704f37fca2f166ca4ae9778812e006` |
| `ThinkNode-M5-diagnostic-companion` | 16958991009 | `firmware-merged.bin` | 1,310,640 | `46f2f662f19b84ca291ecd9a3639c179e3167f5c52b76960fc37e8c3be9173ab` |
| `sensecap-fork-resource-reports` | 16957904371 | ELF/BIN/MAP/`.su` reports | — | — |
| `sensecap-stock-repeater-resource-report` | 16959271539 | ELF/BIN/MAP reports | — | — |
| `MeshCore-host-benchmarks` | 16957763589 | `meshcore-host-benchmarks.txt` | — | — |

- **Vanilla vs. Standard M5 comparison:** `ThinkNode-M5-standard-companion` (1,301,008 B) is **not identical** to `ThinkNode-M5-vanilla-companion` (1,299,216 B, +1,792 B) because the fork modifies shared `Mesh` sources. Keep both M5 units on `ThinkNode-M5-vanilla-companion` (`ThinkNode_M5_companion_radio_ble`) across baseline and combined acceptance phases.
- **Combined SenseCAP linker sections (`#460`):** `.text` 395,944 B, `.data` 1,864 B, `.bss` 46,668 B (`.data+.bss` **48,532 / 235,520 B**), linker `.heap` reserve **186,988 B**, BIN **397,816 / 708,608 B**. Diagnostic (`SenseCap_Solar_repeater_resource_audit`): BIN **401,256 B**, `.bss` **47,300 B**, `.heap` **186,356 B**. Linker figures do not establish runtime heap/stack headroom, and host benchmarks (`meshcore-host-benchmarks.txt`) use simulated/in-memory storage.

## Remaining work — physical-test gate only

1. **Confirm M5 variant & P1-Pro backup:** Confirm with the user whether both ThinkNode M5 units are flashed with `ThinkNode_M5_companion_radio_ble` (BLE companion, PIN `123456`, not USB-only) and verify the P1-Pro original-firmware recovery backup before any P1-Pro flash.
2. **Operator-run physical lab execution:** Follow [docs/THREE_DEVICE_LAB_PROTOCOL.md](docs/THREE_DEVICE_LAB_PROTOCOL.md) using the staged `#460` packages in `C:\Dev\artifacts\ci-49709057964\` and fixed preset **910.525 MHz, 62.5 kHz, SF7, CR5**, preserving Repeater identity/storage and performing the mandatory Room credential-separation step on first combined boot.

## Key project documents

- [Repository operating rules](AGENTS.md)
- [Integration design, first-boot, and upgrade matrix](docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md)
- [Remote-admin command matrix](docs/REMOTE_ADMIN_CONFIGURATION.md)
- [Three-device operator protocol](docs/THREE_DEVICE_LAB_PROTOCOL.md)
- [Resource audit](docs/RESOURCE_AUDIT.md)
- [Storage failure-injection plan](docs/ROOM_STORAGE_FAILURE_INJECTION.md)
- [Fork improvements and measured development history](FORK_IMPROVEMENTS.md)
- [PR Build Check workflow](.github/workflows/pr-build-check.yml)
