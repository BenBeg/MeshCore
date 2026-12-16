## About MeshCore

MeshCore is a lightweight, portable C++ library that enables multi-hop packet routing for embedded projects using LoRa and other packet radios. It is designed for developers who want to create resilient, decentralized communication networks that work without the internet.

## 🔍 What is MeshCore?

MeshCore now supports a range of LoRa devices, allowing for easy flashing without the need to compile firmware manually. Users can flash a pre-built binary using tools like Adafruit ESPTool and interact with the network through a serial console.
MeshCore provides the ability to create wireless mesh networks, similar to Meshtastic and Reticulum but with a focus on lightweight multi-hop packet routing for embedded projects. Unlike Meshtastic, which is tailored for casual LoRa communication, or Reticulum, which offers advanced networking, MeshCore balances simplicity with scalability, making it ideal for custom embedded solutions, where devices (nodes) can communicate over long distances by relaying messages through intermediate nodes. This is especially useful in off-grid, emergency, or tactical situations where traditional communication infrastructure is unavailable.

## This fork: Combined Repeater + Room Server (SenseCAP P1-Pro & Multi-Device)

This fork extends the MeshCore Repeater firmware to preserve the full MeshCore Repeater while adding a standard, standalone Room Server service. The implementation log and verification status are in [FORK_IMPROVEMENTS.md](./FORK_IMPROVEMENTS.md) and [Current Project Status and Plan.md](./Current%20Project%20Status%20and%20Plan.md).

**Hardware & testing matrix:**

| Platform Family | Room Storage Backend | Upgrade / Provisioning Behavior | Validation Status |
|---|---|---|---|
| **SenseCAP P1-Pro** (`SenseCap_Solar_repeater`) | Dedicated `SafeRoomExtraFS` (`0xD4000–0xED000`) | If previously flashed with stock Repeater or Meshtastic, open USB serial (115200 8-N-1), run `room.format confirm`, then `reboot` (preserves `_main.id` and `/prefs.json`). | **3-device RF lab validated** |
| **Other nRF52840 boards** (S140 v6 / v7) | Dedicated `SafeRoomExtraFS` (`0xD4000–0xED000`) | Same as SenseCAP P1-Pro: on first upgrade from stock/Meshtastic, run `room.format confirm` + `reboot` over USB serial. | CI built & verified; ready for community hardware testing |
| **ESP32 / ESP32-S3 / ESP32-C3 / ESP32-C6 / RP2040 / STM32** | Shared board FS (`SPIFFS` / `LittleFS` / `InternalFS`) with `/room_*` files | Provisions `_room` + `/room_*` automatically on boot without erasing Repeater files. `room.format confirm` removes only `/room_*` files. | CI built & verified; ready for community hardware testing |

### Devices without Combined Room Server (Repeater-Only)

All `157` standard `_repeater` targets with sufficient flash enable `-D ROOM_EXTRA_FS=1` and include the combined Repeater + Room Server firmware. The following **3 STM32 repeater targets cannot run the combined Repeater + Room Server firmware** because linking the Room Server subsystem (dual-identity dispatch, separate Room ACL, v2 persistent post journal, and Room preferences/CLI handlers) overflows their `224–256 KiB` MCU flash budget:

- **`wio-e5-mini_repeater`** (`variants/wio-e5-mini/platformio.ini` — STM32WL, `256 KiB` flash; overflowed `.rodata`/flash by ~`3.7 KiB` when `ROOM_EXTRA_FS=1` was enabled)
- **`LilyGo_T3_STM32_repeater`** (`variants/lilygo_t3_stm32/platformio.ini` — STM32, `224 KiB` usable flash; overflowed flash by ~`12.9 KiB` with `ROOM_EXTRA_FS=1`)
- **`LilyGo_T3_STM32_repeater_ina219`** (`variants/lilygo_t3_stm32/platformio.ini` — same STM32 `224 KiB` flash limit)

On these 3 targets, `ROOM_EXTRA_FS` is omitted and Room Server state/handlers are compiled out via `#if defined(ROOM_EXTRA_FS)`, so they continue to build and run cleanly as standard standalone Repeaters without overflowing flash.

See [docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md](./docs/SENSECAP_REPEATER_ROOM_INTEGRATION.md) for architecture and upgrade details.

## ⚡ Key Features

* Multi-Hop Packet Routing
  * Devices can forward messages across multiple nodes, extending range beyond a single radio's reach.
  * Supports up to a configurable number of hops to balance network efficiency and prevent excessive traffic.
  * Nodes use fixed roles where "Companion" nodes are not repeating messages at all to prevent adverse routing paths from being used.
* Supports LoRa Radios – Works with Heltec, RAK Wireless, and other LoRa-based hardware.
* Decentralized & Resilient – No central server or internet required; the network is self-healing.
* Low Power Consumption – Ideal for battery-powered or solar-powered devices.
* Simple to Deploy – Pre-built example applications make it easy to get started.

## 🎯 What Can You Use MeshCore For?

* Off-Grid Communication: Stay connected even in remote areas.
* Emergency Response & Disaster Recovery: Set up instant networks where infrastructure is down.
* Outdoor Activities: Hiking, camping, and adventure racing communication.
* Tactical & Security Applications: Military, law enforcement, and private security use cases.
* IoT & Sensor Networks: Collect data from remote sensors and relay it back to a central location.

## 🚀 How to Get Started

- Watch the [MeshCore QuickStart Playlist](https://www.youtube.com/watch?v=iaFltojJrAc&list=PLshzThxhw4O4WU_iZo3NmNZOv6KMrUuF9) by The Comms Channel
- Watch the [MeshCore Technical Presentation](https://www.youtube.com/watch?v=OwmkVkZQTf4) by Liam Cottle.
- Read through our [Frequently Asked Questions](./docs/faq.md) and [Documentation](https://docs.meshcore.io).
- Flash the MeshCore firmware on a supported device.
- Connect with a supported client.

For developers:

- Install [PlatformIO](https://docs.platformio.org) in [Visual Studio Code](https://code.visualstudio.com).
- Clone and open the MeshCore repository in Visual Studio Code.
- For the LilyGO T3 STM32, see the [board build and flashing guide](./variants/lilygo_t3_stm32/README.md).
- See the example applications you can modify and run:
  - [Companion Radio](./examples/companion_radio) - For use with an external chat app, over BLE, USB or Wi-Fi.
  - [KISS Modem](./examples/kiss_modem) - Serial KISS protocol bridge for host applications. ([protocol docs](./docs/kiss_modem_protocol.md))
  - [Simple Repeater](./examples/simple_repeater) - Extends network coverage by relaying messages.
  - [Simple Room Server](./examples/simple_room_server) - A simple BBS server for shared Posts.
  - [Simple Secure Chat](./examples/simple_secure_chat) - Secure terminal based text communication between devices.
  - [Simple Sensor](./examples/simple_sensor) - Remote sensor node with telemetry and alerting.

The Simple Secure Chat example can be interacted with through the Serial Monitor in Visual Studio Code, or with a Serial USB Terminal on Android.

## ⚡️ MeshCore Flasher

We have prebuilt firmware ready to flash on supported devices.

- Launch https://meshcore.io/flasher
- Select a supported device
- Flash one of the firmware types:
  - Companion, Repeater or Room Server
- Once flashing is complete, you can connect with one of the MeshCore clients below.

## 📱 MeshCore Clients

**Companion Firmware**

The companion firmware can be connected to via BLE, USB or Wi-Fi depending on the firmware type you flashed.

- Web: https://app.meshcore.nz
- Android: https://play.google.com/store/apps/details?id=com.liamcottle.meshcore.android
- iOS: https://apps.apple.com/us/app/meshcore/id6742354151?platform=iphone
- NodeJS: https://github.com/liamcottle/meshcore.js
- Python: https://github.com/fdlamotte/meshcore-cli

**Repeater and Room Server Firmware**

The repeater and room server firmware can be set up via USB in the web config tool.

- https://config.meshcore.io

They can also be managed via LoRa in the mobile app by using the Remote Management feature.

## 🛠 Hardware Compatibility

MeshCore is designed for devices listed in the [MeshCore Flasher](https://meshcore.io/flasher)

## 📜 License

MeshCore is open-source software released under the MIT License. You are free to use, modify, and distribute it for personal and commercial projects.

## Contributing

Please submit PR's using 'dev' as the base branch!
For minor changes just submit your PR and we'll try to review it, but for anything more 'impactful' please open an Issue first and start a discussion. It is better to sound out what it is you want to achieve first, and try to come to a consensus on what the best approach is, especially when it impacts the structure or architecture of this codebase.

Here are some general principles you should try to adhere to:
* Keep it simple. Please, don't think like a high-level lang programmer. Think embedded, and keep code concise, without any unnecessary layers.
* No dynamic memory allocation, except during setup/begin functions.
* Use the same brace and indenting style that's in the core source modules. (A .clang-format is probably going to be added soon, but please do NOT retroactively re-format existing code. This just creates unnecessary diffs that make finding problems harder)

Help us prioritize! Please react with thumbs-up to issues/PRs you care about most. We look at reaction counts when planning work.

### Running unit tests

To run unit tests, run the following command:

```bash
pio test --environment native --verbose
```

## Road-Map / To-Do

There are a number of fairly major features in the pipeline, with no particular time-frames attached yet. In very rough chronological order:
- [X] Companion radio: UI redesign
- [X] Repeater + Room Server: add ACL's (like Sensor Node has)
- [X] Standardise Bridge mode for repeaters
- [ ] Repeater/Bridge: Standardise the Transport Codes for zoning/filtering
- [X] Core + Repeater: enhanced zero-hop neighbour discovery
- [ ] Core: round-trip manual path support
- [ ] Companion + Apps: support for multiple sub-meshes (and 'off-grid' client repeat mode)
- [ ] Core + Apps: support for LZW message compression
- [ ] Core: dynamic CR (Coding Rate) for weak vs strong hops
- [ ] Core: new framework for hosting multiple virtual nodes on one physical device
- [ ] V2 protocol spec: discussion and consensus around V2 packet protocol, including path hashes, new encryption specs, etc

## 📞 Get Support

- Report bugs and request features on the [GitHub Issues](https://github.com/meshcore-dev/meshcore/issues) page.
- Find additional guides and components on [my site](https://buymeacoffee.com/ripplebiz).
- Join [MeshCore Discord](https://meshcore.gg) to chat with the developers and get help from the community.
