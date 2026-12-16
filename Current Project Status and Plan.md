# MeshCore SenseCAP + Room Server — Current Project Status and Plan

Updated: 2026-12-16 (America/Toronto)
Repository: [BenBeg/MeshCore](https://github.com/BenBeg/MeshCore)
Branch: `main` (merged from `feature/sensecap-repeater-room`)
PR: [#1 — merged into `BenBeg/MeshCore:main`](https://github.com/BenBeg/MeshCore/pull/1) (`be4a7047a9b25f961a6066e09f916c1d88e5ecae`)

> **Resume from this page.** This is the current source of truth for project status and next actions. Verify the live branch and Actions status before relying on any recorded head.

## Current checkpoint

- **PR #1 merged into `BenBeg/MeshCore:main`:** Merge commit `be4a7047a9b25f961a6066e09f916c1d88e5ecae` completed after resolving the `.github/workflows/pr-build-check.yml` conflict with `origin/main` (`7097cdb9`). [PR Build Check #473](https://github.com/BenBeg/MeshCore/actions/runs/49736061545) passed on `main`.
- **Test audit verified:** All active tests in [PR Build Check #470](https://github.com/BenBeg/MeshCore/actions/runs/49734170062) (`0ec24f66`) are genuine and passing (`test_stack_usage_report.py` **2/2**, `native` **150/150**, `native_crypto` **16/16**, `native_kiss_modem` **8/8**; only upstream `test_companion_node_prefs` is `#if 0` disabled upstream).
- **One-shot all-device firmware builds dispatched on `main` (for extended testing):**
  - [Build Repeater Firmwares #2](https://github.com/BenBeg/MeshCore/actions/runs/49736066671)
  - [Build Companion Firmwares #2](https://github.com/BenBeg/MeshCore/actions/runs/49736069698)
  - [Build Room Server Firmwares #2](https://github.com/BenBeg/MeshCore/actions/runs/49736072052)
- **Physical three-device lab validation passed** on SenseCAP P1-Pro (`BP1` / `BP1 Room`, Repeater identity `016154DF714F5C915BE947FBE3C679473E28CD78A4D9115AC80FA678CF2101D4`) paired with two ThinkNode M5 units running unmodified `ThinkNode_M5_companion_radio_ble` and the official MeshCore Android app on **910.525 MHz, 62.5 kHz, SF7, CR5**.
- **Latest flashed & lab-verified firmware:** [PR Build Check #469](https://github.com/BenBeg/MeshCore/actions/runs/49731877097) passed **21/21 jobs** on commit `06029b88360003094b5ad09f08074ef4c4758e5f` (artifacts downloaded to `C:\Dev\artifacts\ci-49731877097\`).
- **Key fixes validated during physical lab testing:**
  - `c37a0d27`: Added local-USB-only `room.format confirm` to initialize `RoomExtraFS` (`0xD4000–0xED000`) on devices previously running Meshtastic/stock Repeater while preserving `InternalFS` (`_main.id`, `/prefs.json`, `/s_contacts`).
  - `9bc7f1d5`: Fixed `roomStorageWindowOpen` RX check (`_radio->isInRecvMode() && !_radio->isReceiving()`) so queued Room posts commit cleanly (`room_ok:1 room_fail:0 storage_fail:0`) and documented the `room.format confirm` upgrade step.
  - `aba106c9` / `eaa56357` / `72ec4d3d`: Aligned Room CLI responses (`OK`), read-only queries, Room adverts, `time` / `clock sync`, `set lat` / `set lon`, `RepeaterOnly` (`Error: please set on Repeater`), and `LocalOnly` (`Error: command is available only through local USB serial`) with the official Android app UI.
  - `0bb13c2b`: Added independent `room_name[32]` to `RoomServerPrefs` and Repeater-side `"Error : Please set on the Room Server"` guardrails for `allow.read.only` and remote `room.post`.
  - `7da846ea`: Added `/clock_floor` monotonic RTC persistence across `reboot` (cleared by `clkreboot`), verified on `COM14` (`05:47 - 16/12/2026 UTC` preserved across `reboot`).
  - `06029b88`: Decoupled Room `advert.interval` (`adv_int`) and `flood.advert.interval` (`flood_adv_int`) into `RoomServerPrefs` with dedicated `updateRoomAdvertTimer()` / `updateRoomFloodAdvertTimer()` schedules.
- **Post-test device state:** Repeater (`BP1`) defaults restored over USB (`COM14`: `set advert.interval 0`, `set flood.advert.interval 47`).

## Mission and operating boundaries

Prepare a reviewable, validated handoff for a SenseCAP P1-Pro running the upstream MeshCore Repeater application with Room Server integrated as an internal service. Preserve standard MeshCore client compatibility, independent Repeater/Room identities and access control, and existing programmed data.

The user authorized routine engineering, documentation, commits, local/CI tests, resource analysis and benchmarks. **Do not flash hardware, transmit RF, perform physical power-interruption tests, merge PR #1, or mark it ready for review without explicit approval.** Do not add Canadian RF-compliance gates. Distinguish CI/static/host evidence from real-device measurements.

## Verified payload hashes (CI #469)

Run `#469` ([Actions summary](https://github.com/BenBeg/MeshCore/actions/runs/49731877097)), commit `06029b88360003094b5ad09f08074ef4c4758e5f`, 21/21 jobs passed:

- `SenseCAP-P1-Pro-combined-repeater-room` (`C:\Dev\artifacts\ci-49731877097\SenseCAP-P1-Pro-combined-repeater-room\`):
  - `firmware.bin`: `b2df23610f2a932a4ad580882ef6216111f64db866e26979ba4f1e443fdc94ef`
  - `firmware.elf`: `afd0a21613686b5a05a1be892abe507822c93c1c3bd445262f0630d55f49590b`
  - `firmware.zip`: `05c335f5857973127d6f69cb7414296700a3bac149faaebcd0d3b0dd75ab6ac7`
  - `firmware.uf2`: `665d5e82f46a39fee1a8e6abdcb817dd0ed5e5c380c89985250f379bb5b5854a`

## Observed physical lab results

1. **Identity & upgrade preservation:** Repeater public key `016154DF714F5C915BE947FBE3C679473E28CD78A4D9115AC80FA678CF2101D4`, `name = BP1`, and radio preset `910.5250244,62.5,7,5` preserved across all flashes; `room.format confirm` + `reboot` enabled `RoomExtraFS` without touching `InternalFS`.
2. **Interoperability & forwarding:** Both ThinkNode M5 BLE Companions discovered `BP1` and `BP1 Room`; 1-hop Repeater forwarding between both M5 devices succeeded; Room posts from both M5 devices and `room.post` were stored and delivered.
3. **Room Server (`BP1 Room`) remote admin & CLI:** Independent `set name` / `get name`, `get guest.password` / `set guest.password`, `get allow.read.only` / `set allow.read.only`, `setperm`, `time` / `clock sync`, `set lat` / `set lon`, `advert` / `advert.zerohop`, `set advert.interval` / `set flood.advert.interval`, `room.post`, `ver`, `reboot`, and Repeater-only guardrails (`Error: please set on Repeater`) all verified.
4. **Repeater (`BP1`) remote admin & guardrails:** `ver`, `get role`, `get public.key`, independent `set name`, `clock` persistence across `reboot`, `get radio` / `get tx`, independent `advert.interval` / `flood.advert.interval`, `get repeat` / `set repeat`, `setperm`, `neighbors`, `clear stats`, `reboot`, and Room-exclusive guardrails (`Error : Please set on the Room Server` on `allow.read.only` and remote `room.post`) all verified.
   - *Note on Room Server Status UI:* `RX: ???` in the official Android app occurs because `RoomServerStats` ends with `n_posted` / `n_post_push` rather than `total_rx_air_time_secs` (unlike `RepeaterStats`).

## Plan / next actions

1. **Phase 2 (current branch `feature/all-devices-repeater-room`, PR #2):**
   - Generalize combined Repeater + Room Server support in `examples/simple_repeater` across all supported MCU families (`nRF52840` via `SafeRoomExtraFS`, and `ESP32` / `RP2040` / `STM32` via non-colliding `/room_*` storage on the board filesystem).
   - Enable the combined Repeater + Room service across all compatible `_repeater` targets in `platformio.ini` / `variants/*/platformio.ini`.
   - Verify all native/Python unit tests and full CI cross-platform builds (`Build Repeater Firmwares`), then publish a release once all builds and tests pass.
2. Collect firmware artifacts from the `main` baseline runs (`Build Repeater Firmwares #2`, `Build Companion Firmwares #2`, `Build Room Server Firmwares #2`) for community reference.

## Key project documents

- [Repository operating rules](AGENTS.md)
- [Integration design, first-boot, and upgrade matrix](docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md)
- [Remote-admin command matrix](docs/REMOTE_ADMIN_CONFIGURATION.md)
- [Three-device operator protocol](docs/THREE_DEVICE_LAB_PROTOCOL.md)
- [Resource audit](docs/RESOURCE_AUDIT.md)
- [Storage failure-injection plan](docs/ROOM_STORAGE_FAILURE_INJECTION.md)
- [Fork improvements and measured development history](FORK_IMPROVEMENTS.md)
- [PR Build Check workflow](.github/workflows/pr-build-check.yml)
