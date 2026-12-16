# MeshCore SenseCAP + Room Server — Current Project Status and Plan

Updated: 2026-12-16 (America/Toronto)
Repository: [BenBeg/MeshCore](https://github.com/BenBeg/MeshCore)
Branch: `main` (synced with upstream `v1.19.0` / `0ec90837`; [PR #4](https://github.com/BenBeg/MeshCore/pull/4) merged)
PR #1: [merged into `BenBeg/MeshCore:main`](https://github.com/BenBeg/MeshCore/pull/1) (`be4a7047a9b25f961a6066e09f916c1d88e5ecae`)
PR #2: [merged into `BenBeg/MeshCore:main`](https://github.com/BenBeg/MeshCore/pull/2) (`432d3605c3609e3c7244e72ca35faafdeb17202f`)
PR #3: [merged into `BenBeg/MeshCore:main`](https://github.com/BenBeg/MeshCore/pull/3) (`d71e1763481a2d6af6bb23000044dec204cb1cf5`)
PR #4: [merged into `BenBeg/MeshCore:main`](https://github.com/BenBeg/MeshCore/pull/4) (`48689609f2ba9faf4b469d3f1f9c427acdc4ac76`)

> **Resume from this page.** This is the current source of truth for project status and next actions. Verify the live branch and Actions status before relying on any recorded head.

## Current checkpoint

- **Multi-device `v1.19.0` Release Published (`main`, merge `48689609`):**
  - Tag `repeater-v1.19.0-room-all-devices` built cleanly in [Build Repeater Firmwares #10](https://github.com/BenBeg/MeshCore/actions/runs/49845060171) (**109/109 jobs passed, `0` failed**, including `create-release`) and is published at [All Repeater Devices - Combined Repeater + Room Server v1.19.0](https://github.com/BenBeg/MeshCore/releases/tag/repeater-v1.19.0-room-all-devices) with **207 firmware assets** and full install/usage instructions for community testers.
  - Post-merge `main` workflows passed: [PR Build Check #502](https://github.com/BenBeg/MeshCore/actions/runs/49844965309), [Run Unit Tests #262](https://github.com/BenBeg/MeshCore/actions/runs/49844965399), and [Build and deploy Docs site #10](https://github.com/BenBeg/MeshCore/actions/runs/49844965221).
- **Upstream Sync & Room Hardening (`PR #4`, commits `4d524792` .. `083db6e1`):**
  - Merged `meshcore-dev/MeshCore:main` (`0ec90837`, `v1.19.0` + post-`v1.19.0` upstream commits; 690 commits ahead of old merge base `75b04ef0`) into the fork cleanly while preserving all combined Repeater + Room Server features, cross-platform storage hardening, pure helpers, and expanded unit tests.
  - Propagated `-D ROOM_EXTRA_FS=1` across all newly added upstream `_repeater` targets (`12` additional repeater environments across `9` variant files), while keeping `wio-e5-mini_repeater`, `LilyGo_T3_STM32_repeater`, and `LilyGo_T3_STM32_repeater_ina219` repeater-only due to `224–256 KiB` flash constraints (documented in `README.md` and `docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md`, with Room Server state/handlers cleanly gated under `#if defined(ROOM_EXTRA_FS)`).
  - Hardened Room-path security (`083db6e1`): added `client->shared_login` skip in `ClientACL::saveAtomic`, added `_room_reply_echo` (`ReplyEchoGuard`) + `isValidUtf8TextAndPadding` + separate `last_req_timestamp` tracking in `MyMesh::onRoomPeerDataRecv`, kept Room read-only guests RAM-only via `shared_login`, and added `ReplyEchoGuard` tests in `test/test_room_auth_core/test_room_auth_core.cpp`.
  - **[PR Build Check #500](https://github.com/BenBeg/MeshCore/actions/runs/49842386918) (`full_matrix=true`, commit `083db6e1`):** **26/26 jobs passed (`0` failed)**, including `LilyGo_T3_STM32_repeater`, `LilyGo_T3_STM32_repeater_ina219`, `wio-e5-mini_repeater`, `SenseCap_Solar_repeater`, resource audits, and `Native unit tests` (`test_stack_usage_report.py` **2/2**, `pio test -e native` **164/164**, `pio test -e native_crypto` **16/16**, `pio test -e native_kiss_modem` **43/43**).
  - **[PR Build Check #501](https://github.com/BenBeg/MeshCore/actions/runs/49842414621):** **5/5 jobs passed**; **[Run Unit Tests #261](https://github.com/BenBeg/MeshCore/actions/runs/49842414596):** **207/207 succeeded**.
  - **[Build Repeater Firmwares #9](https://github.com/BenBeg/MeshCore/actions/runs/49826450116) (`workflow_dispatch`, commit `4d524792`):** **108/108 build and matrix jobs passed (`0` failed; `create-release` skipped as expected on non-tag dispatch)**.
- **Phase 2 (`feature/all-devices-repeater-room`, commit `8924ca38`) — Cross-platform Repeater + Room Server verified:**
  - Generalized `examples/simple_repeater/main.cpp` and `MyMesh.cpp` to support `ROOM_EXTRA_FS=1` on `nRF52840` (`SafeRoomExtraFS`, `0xD4000–0xED000`) and on `ESP32`, `RP2040`, and `STM32` (non-colliding `/room_*` files on the board filesystem with safe `formatSharedRoomFiles()` for `room.format confirm`).
  - Enabled `ROOM_EXTRA_FS=1` across 155 repeater environments (`87` variant files, including `nrf52840_s140_v6_extrafs.ld` / `v7_extrafs.ld` for nRF52840 boards).
  - **[PR Build Check #482](https://github.com/BenBeg/MeshCore/actions/runs/49789678189):** **21/21 jobs passed** (all native/Python unit tests + `ESP32`, `ESP32-C6`, `RP2040`, `STM32`, and `nRF52840` matrix builds).
  - **[Build Repeater Firmwares #4](https://github.com/BenBeg/MeshCore/actions/runs/49789681761):** **100/100 jobs passed** (`99/99` Repeater device targets + matrix generator, **0 failures**).
- **Multi-device release published (`main`):**
  - Tag `repeater-v1.18.0-room-all-devices` built cleanly in [Build Repeater Firmwares #5](https://github.com/BenBeg/MeshCore/actions/runs/49798011770) (`success`) and is published at [All Repeater Devices — Combined Repeater + Room Server v1.18.0](https://github.com/BenBeg/MeshCore/releases/tag/repeater-v1.18.0-room-all-devices) with **193 firmware assets**.
- **Phase 2.5 hardening (`feature/multi-device-hardening-tests`):**
  - Fixed shared-FS `room.format confirm` cleanup list (`kSharedRoomStorageFiles` / `clearSharedRoomFiles()` in `RoomFsMountCore.h` matching exact production `/room_prefs.*`, `/room_contacts*`, `/room_posts.a`/`.b` files) and guarded `MyMesh::formatFileSystem()` on STM32 (`_room_fs != _fs`).
  - Extracted pure-logic `src/helpers/ClockFloorCore.h` (`isValidRecord`, `computeRestoredEpoch` with `UINT32_MAX` saturation, `shouldPersistFloor`) and `RemoteAdminCore.h` interval validators (`parseLocalAdvertIntervalMinutes`, `parseFloodAdvertIntervalHours`).
  - Added boundary, error-handling, and business-logic tests (`test_clock_floor_core`, `test_room_fs_mount_core`, and expanded `test_remote_admin_core`).
  - Updated `README.md` and `docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md` with clear per-platform instructions for testers outside SenseCAP P1-Pro.
- **Test audit verified:** All active tests in [PR Build Check #470](https://github.com/BenBeg/MeshCore/actions/runs/49734170062) (`0ec24f66`) are genuine and passing (`test_stack_usage_report.py` **2/2**, `native` **150/150**, `native_crypto` **16/16**, `native_kiss_modem` **8/8**; only upstream `test_companion_node_prefs` is `#if 0` disabled upstream).
- **One-shot all-device firmware builds dispatched on `main` (for extended testing):**
  - [Build Repeater Firmwares #2](https://github.com/BenBeg/MeshCore/actions/runs/49736066671)
  - [Build Companion Firmwares #2](https://github.com/BenBeg/MeshCore/actions/runs/49736069698)
  - [Build Room Server Firmwares #2](https://github.com/BenBeg/MeshCore/actions/runs/49736072052)
- **Physical three-device lab validation passed** on SenseCAP P1-Pro (preserved Repeater and Room identities) paired with two ThinkNode M5 units running unmodified `ThinkNode_M5_companion_radio_ble` and the official MeshCore Android app on **910.525 MHz, 62.5 kHz, SF7, CR5**.
- **Latest flashed & lab-verified firmware:** [PR Build Check #469](https://github.com/BenBeg/MeshCore/actions/runs/49731877097) passed **21/21 jobs** on commit `06029b88360003094b5ad09f08074ef4c4758e5f` (artifacts downloaded to the local CI artifact folder and verified against `BUILD-INFO.txt`).
- **Key fixes validated during physical lab testing:**
  - `c37a0d27`: Added local-USB-only `room.format confirm` to initialize `RoomExtraFS` (`0xD4000–0xED000`) on devices previously running Meshtastic/stock Repeater while preserving `InternalFS` (`_main.id`, `/prefs.json`, `/s_contacts`).
  - `9bc7f1d5`: Fixed `roomStorageWindowOpen` RX check (`_radio->isInRecvMode() && !_radio->isReceiving()`) so queued Room posts commit cleanly (`room_ok:1 room_fail:0 storage_fail:0`) and documented the `room.format confirm` upgrade step.
  - `aba106c9` / `eaa56357` / `72ec4d3d`: Aligned Room CLI responses (`OK`), read-only queries, Room adverts, `time` / `clock sync`, `set lat` / `set lon`, `RepeaterOnly` (`Error: please set on Repeater`), and `LocalOnly` (`Error: command is available only through local USB serial`) with the official Android app UI.
  - `0bb13c2b`: Added independent `room_name[32]` to `RoomServerPrefs` and Repeater-side `"Error : Please set on the Room Server"` guardrails for `allow.read.only` and remote `room.post`.
  - `7da846ea`: Added `/clock_floor` monotonic RTC persistence across `reboot` (cleared by `clkreboot`), verified over USB serial (`05:47 - 16/12/2026 UTC` preserved across `reboot`).
  - `06029b88`: Decoupled Room `advert.interval` (`adv_int`) and `flood.advert.interval` (`flood_adv_int`) into `RoomServerPrefs` with dedicated `updateRoomAdvertTimer()` / `updateRoomFloodAdvertTimer()` schedules.
- **Post-test device state:** Repeater defaults restored over USB serial (`set advert.interval 0`, `set flood.advert.interval 47`).

## Mission and operating boundaries

Prepare a reviewable, validated handoff for a SenseCAP P1-Pro running the upstream MeshCore Repeater application with Room Server integrated as an internal service. Preserve standard MeshCore client compatibility, independent Repeater/Room identities and access control, and existing programmed data.

The user authorized routine engineering, documentation, commits, local/CI tests, resource analysis and benchmarks. **Do not flash hardware, transmit RF, perform physical power-interruption tests, merge PR #1, or mark it ready for review without explicit approval.** Do not add Canadian RF-compliance gates. Distinguish CI/static/host evidence from real-device measurements.

## Verified payload hashes (CI #469)

Run `#469` ([Actions summary](https://github.com/BenBeg/MeshCore/actions/runs/49731877097)), commit `06029b88360003094b5ad09f08074ef4c4758e5f`, 21/21 jobs passed:

- `SenseCAP-P1-Pro-combined-repeater-room` (`PR Build Check #469` verified payload digests):
  - `firmware.bin`: `b2df23610f2a932a4ad580882ef6216111f64db866e26979ba4f1e443fdc94ef`
  - `firmware.elf`: `afd0a21613686b5a05a1be892abe507822c93c1c3bd445262f0630d55f49590b`
  - `firmware.zip`: `05c335f5857973127d6f69cb7414296700a3bac149faaebcd0d3b0dd75ab6ac7`
  - `firmware.uf2`: `665d5e82f46a39fee1a8e6abdcb817dd0ed5e5c380c89985250f379bb5b5854a`

## Observed physical lab results

1. **Identity & upgrade preservation:** Repeater public key, node name, and radio preset `910.5250244,62.5,7,5` preserved across all flashes; `room.format confirm` + `reboot` enabled `RoomExtraFS` without touching `InternalFS`.
2. **Interoperability & forwarding:** Both ThinkNode M5 BLE Companions discovered the Repeater and Room Server identities separately; 1-hop Repeater forwarding between both M5 devices succeeded; Room posts from both M5 devices and `room.post` were stored and delivered.
3. **Room Server remote admin & CLI:** Independent `set name` / `get name`, `get guest.password` / `set guest.password`, `get allow.read.only` / `set allow.read.only`, `setperm`, `time` / `clock sync`, `set lat` / `set lon`, `advert` / `advert.zerohop`, `set advert.interval` / `set flood.advert.interval`, `room.post`, `ver`, `reboot`, and Repeater-only guardrails (`Error: please set on Repeater`) all verified.
4. **Repeater remote admin & guardrails:** `ver`, `get role`, `get public.key`, independent `set name`, `clock` persistence across `reboot`, `get radio` / `get tx`, independent `advert.interval` / `flood.advert.interval`, `get repeat` / `set repeat`, `setperm`, `neighbors`, `clear stats`, `reboot`, and Room-exclusive guardrails (`Error : Please set on the Room Server` on `allow.read.only` and remote `room.post`) all verified.
   - *Note on Room Server Status UI:* `RX: ???` in the official Android app occurs because `RoomServerStats` ends with `n_posted` / `n_post_push` rather than `total_rx_air_time_secs` (unlike `RepeaterStats`).

## Plan / next actions

1. **Ready for community testing:** Share [All Repeater Devices - Combined Repeater + Room Server v1.19.0](https://github.com/BenBeg/MeshCore/releases/tag/repeater-v1.19.0-room-all-devices) (`207` firmware assets) with community collaborators across `nRF52840`, `ESP32`, `RP2040`, and `STM32` targets.

## Key project documents

- [Repository operating rules](AGENTS.md)
- [Integration design, first-boot, and upgrade matrix](docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md)
- [Remote-admin command matrix](docs/REMOTE_ADMIN_CONFIGURATION.md)
- [Three-device operator protocol](docs/THREE_DEVICE_LAB_PROTOCOL.md)
- [Resource audit](docs/RESOURCE_AUDIT.md)
- [Storage failure-injection plan](docs/ROOM_STORAGE_FAILURE_INJECTION.md)
- [Fork improvements and measured development history](FORK_IMPROVEMENTS.md)
- [PR Build Check workflow](.github/workflows/pr-build-check.yml)
