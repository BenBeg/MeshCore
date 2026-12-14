# MeshCore Lab Capture (Windows)

A small Windows desktop utility for collecting repeatable USB serial evidence from one MeshCore device at a time.

## Use

1. Open the [MeshCore Lab Capture workflow](https://github.com/BenBeg/MeshCore/actions/workflows/meshcore-lab-capture.yml) on GitHub.
2. Select the latest successful run for `feature/sensecap-repeater-room`, then download the `MeshCoreLabCapture-win-x64` artifact from that run and extract the ZIP.
3. Run `MeshCoreLabCapture.exe`.
4. Connect one device using a USB **data** cable.
5. Select its COM port, device, phase and scenario. Enter the firmware commit/version if known.
6. Press **Start capture**. The utility listens at 115200 baud, 8-N-1.
7. Reproduce the scenario.
8. Press **Stop + create ZIP**.
9. Upload the ZIP from Documents\MeshCoreLabCaptures here for analysis.

The scenario selector matches the three-device benchmark protocol: cold start/discovery, direct messaging, repeater forwarding, Room discovery/login, Room post/synchronization, concurrent clients, peer loss/recovery, reboot/persistence, sustained traffic, Room history capacity, resource/idle diagnostics, and unstructured capture. Follow the workload counts and repetition rules in `docs/THREE_DEVICE_LAB_PROTOCOL.md`; the selector labels captures but does not automate traffic or device actions.

Each capture contains:
- `serial.raw.bin`: exact received bytes, without timestamps or text conversion.
- `serial.timestamped.txt`: readable UTF-8 rendering with host receive timestamps. A timestamp applies to a received serial chunk, not to each individual firmware event.
- `manifest.json`: device, phase, scenario, serial settings, firmware identifier, radio-profile reminder and operator notes.
- `checksums.sha256`: SHA-256 checksums of the files captured before the checksum list was written.

## Important

- This is a **serial capture tool**, not a firmware flasher. It never sends commands or transmits radio packets.
- It does not change firmware, radio settings or device configuration.
- Connect one device at a time. Standard ThinkNode M5 companion firmware is intended for clean interoperability testing and may not expose useful serial diagnostics. The separate M5 diagnostic image is supplemental and can perturb timing because it prints BLE and packet events. Do not use it as the clean acceptance firmware; use the same diagnostic build on both M5s and keep its runs separately labelled.
- The radio profile in the manifest is a reminder only. Verify and record the effective settings; do not assume every stock build supports the selected preset.
- Do not share private keys, QR codes containing secrets, admin passwords, or unredacted contact databases. Inspect screenshots and logs before sharing.
- If the app is closed while recording, the partial uncompressed capture folder remains; it may not have a ZIP or completed manifest.
- The raw binary file is authoritative. The timestamped text view is a convenience and may render non-UTF-8 bytes imperfectly.

## Build

The project targets .NET 8 WinForms and is published as a self-contained, single-file Windows x64 executable by the workflow in `.github/workflows/meshcore-lab-capture.yml`.

The Actions artifact is retained for 30 days. The artifact is a ZIP; extract it before launching the executable. A locally built copy can also be published with the `dotnet publish` command in the workflow.

