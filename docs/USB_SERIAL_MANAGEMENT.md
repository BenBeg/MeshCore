# SenseCAP P1-Pro USB-C management and laboratory diagnostics

## Purpose and operating contract

Provide a standalone, computer-connected management interface for the SenseCAP P1-Pro combined MeshCore Repeater + Room Server. It uses the existing USB-C serial connection at 115200 baud, 8 data bits, no parity, 1 stop bit (8N1). It does not require a MeshCore phone-app change, display, network connection, or additional hardware.

The Repeater remains the primary application. Management, Room Server work, diagnostic output and test facilities must never block the main loop, starve the radio dispatcher, or weaken the existing bounded Room transmit/storage policy.

## Using the USB-C serial interface (current firmware)

### Connect

1. Use a USB-C **data** cable to connect the SenseCAP P1-Pro to the computer. A charge-only cable will power the board but will not create a serial port.
2. Open a serial-terminal application (for example, PuTTY or Tera Term on Windows, or a serial terminal such as `screen` on macOS/Linux) and select the serial/COM device that appears when the board is connected.
3. Set **115200 baud, 8 data bits, no parity, 1 stop bit (8N1)**. Use CR or CRLF line endings. Firmware echoes all typed input, including Room admin/guest password characters, so the characters remain visible while typing. Turn **local echo off** in the terminal application to avoid duplicate characters.
4. Open the port, then press Enter once if the prompt appears inactive. The firmware provides a numbered navigation menu and a number-selected staged settings editor.

Port discovery:
- **Windows:** Device Manager → Ports (COM & LPT); select the new COM port.
- **macOS:** inspect `/dev/cu.usb*` or `/dev/cu.usbmodem*`.
- **Linux:** inspect `/dev/ttyACM*` or `/dev/ttyUSB*`; the account may need serial-device group permission.

If no port appears, try a known data-capable cable and another USB port. Board/OS driver requirements depend on the USB interface exposed by the installed firmware; do not assume a particular COM-port name.

### Open the management menu

Type `menu` at the USB prompt. The numbered menu is a non-blocking navigation and staged-configuration layer over the existing Repeater state:

| Key | Page |
|---|---|
| `1` | System overview |
| `2` | Repeater configuration and staged editor |
| `3` | Room service and journal status |
| `4` | Repeater and Room ACL counts |
| `5` | Filesystem and journal status |
| `6` | Power-saving state (battery/charger telemetry is not exposed here) |
| `7` | Diagnostic command reference |
| `8` | Backup/restore status |
| `9` | Save current preferences |

Use `back`, `0`, `help` or `?` to return to the menu; use `exit` or
`quit` to return to the existing CLI. Diagnostic commands such as
`diag status` pass through to the existing diagnostic handler while the menu
is open. On page 2, select a setting by its number, enter the requested value, use `show` to review, and `apply` to save through the normal single-file `/prefs.json` path. On page 9, `save` still saves the current live preferences.

The editor supports node name, forwarding enable/disable, local advertisement interval, flood advertisement interval and power-saving enable/disable. Edits remain staged until `apply`; invalid values are rejected without changing the staged value. `apply` uses the existing single-file preference path and rolls live settings back if saving fails. Room enable/disable, backup/restore, typed destructive-action confirmations and reboot controls are not yet available. Independent Room credentials and read-only guest access are edited on page 3. Do not treat a displayed status page as proof of live hardware telemetry or filesystem write health.

### Edit Repeater settings from USB

Open the menu with `menu`, then select page `2`. Settings are selected directly by number; no edit command or setting name is required. The example selects local advertisement interval (setting 3) and stages 2 minutes. Enter 0 to disable it, or an even value from 2 to 240. Select 1 for name, 2 for forwarding, 4 for flood interval, or 5 for power saving, then enter the prompted value. Type back to cancel a pending value prompt:

```text
menu
2
3
2
show
apply
```

- Name follows the upstream Repeater CLI's forbidden-character rules and 31-character storage limit.
- Forwarding and power saving accept `on` or `off`.
- Local advertisement accepts `0` (disabled) or an even number from 2 to 240 minutes. Even values preserve the existing NodePrefs two-minute storage unit. The USB-only editor intentionally permits intervals below the stock CLI's 60-minute minimum for controlled lab testing; the stock CLI behavior is unchanged.
- Flood advertisement accepts `0` (disabled) or 3 to 168 hours.
- `show`: reports whether the values are staged, live-but-unsaved, or saved. It never prints passwords or keys.
- `apply`: validates the staged model, applies it, and saves with the existing NodePrefs serializer. If persistence fails, live settings are restored and the staged edits remain available for retry or discard.
- `discard`: drops staged edits and reloads the current live preferences.

The initial Repeater editor excludes credentials, identity, radio parameters, ACLs and destructive storage operations. Room credentials and guest access use a separate page with independent staging, validation and persistence. The upstream serial CLI remains available after `exit` and retains its existing immediate-save behavior.

### Submit a local Room post

From the ordinary Repeater CLI (exit the numbered menu first), enter:

```text
room.post <message>
```

The command returns `Queued` when the bounded local-post queue accepts the message. This is an enqueue confirmation, not proof that the journal write has completed. The main loop commits and read-back-verifies the post later, when the radio is receiving and both packet queues are empty. The local command does not provide a later per-post completion response; inspect the Room journal/post counters and diagnostics to confirm subsequent storage activity. An empty message or full pending queue returns an error. The same command is available to an authenticated Room administrator through the Room CLI.

### Available live diagnostic commands

Enter each command as a line in the terminal:

| Command | Effect |
|---|---|
| `diag status` | Shows live state, event history/stream depth, dropped-event count and current counters |
| `diag on` | Starts streaming diagnostic events to this USB serial terminal |
| `diag off` | Stops live event output; counters and recent history remain available |
| `diag level 0` | Errors only |
| `diag level 1` | Warnings and errors |
| `diag level 2` | Information, warnings and errors |
| `diag level 3` | Debug and more severe events |
| `diag level 4` | Trace and all more severe events |
| `diag filter radio` | Shows radio-subsystem events only |
| `diag filter room` | Shows Room Server events only |
| `diag filter storage` | Shows storage events only |
| `diag filter queue` | Shows queue events only |
| `diag filter repeater` | Shows Repeater events only |
| `diag filter access` | Shows access-control events only |
| `diag filter system` / `power` | Filters to the named subsystem |
| `diag filter all` | Re-enables all subsystems |
| `diag history` | Prints the retained recent-event history |
| `diag clear` | Clears event queues, history and diagnostic counters |

The numeric event fields are compact diagnostic metadata, not decoded packet contents. The current integration intentionally does not print credentials, private keys, shared secrets or decrypted message text. The live stream is bounded: if the computer cannot keep up, events may be dropped; check `diag status` for the drop count. The serial drain writes at most one event per main-loop pass.

### Suggested first lab session

1. Connect the board and confirm that the serial terminal is set to 115200 8N1.
2. Run `diag status` to capture the starting counters.
3. Run `diag level 2`, then `diag filter all`, then `diag on`.
4. Reproduce one test condition at a time. For focused investigation, change the filter to `radio`, `room`, `storage` or `queue`.
5. Run `diag off`, then `diag history` and `diag status` to review retained events and any dropped output.
6. Save the terminal transcript with the firmware commit/build identifier when reporting a defect.

### Current limitation

The numbered management navigation, staged Repeater settings, independent Room authentication settings and diagnostic commands are available in the current firmware. Transactional backup/restore and guided self-test are still **not implemented**. Do not use undocumented commands to alter persistent configuration. Hardware flashing and RF tests remain separate, explicitly authorized steps.

## Planned top-level menu

1. System overview
2. Repeater configuration
3. Room Server configuration
4. Access control and credentials
5. Storage management
6. Power management
7. Diagnostics and self-test
8. Configuration backup / restore
9. Save changes / reboot

The menu is a non-blocking serial state machine layered over the existing local CLI. No menu interaction may wait synchronously for a user response. Existing CLI commands and the MeshCore phone protocol remain compatible.

## Configuration behavior

- Display current values, staged changes, validation errors and reboot requirements.
- Preserve the existing NodePrefs JSON serializer and existing CLI commands where possible.
- Validate all input before changing active preferences.
- Persist through the normal single-file `NodePrefs` save path documented in [PREFS_PERSISTENCE.md](./PREFS_PERSISTENCE.md); leave preferences dirty when the save callback reports failure; preference persistence is a simple single-file write.
- Export a redacted configuration by default. A separate, explicit local-console confirmation is required to export secrets.
- Import uses a bounded transfer buffer and explicit framing/length validation; never parse an incomplete transfer or apply a partial configuration.
- Restore defaults requires a typed confirmation and creates a recoverable backup first.
- Room enable/disable is a persistent Room preference. Repeater operation must remain available if Room identity, storage, configuration or service startup fails.
- Room administrator and guest credentials must be independent from Repeater credentials. Never display stored passwords in status output.
- Existing radio settings remain available, with a one-action project preset of 910.525 MHz, SF7, 62.5 kHz bandwidth, CR5. Do not expose safety-critical packet-pool or Room queue capacities as user settings.

## Live diagnostics

- Verbosity: errors, warnings, information, debug, trace.
- Subsystem filters: system, radio, Repeater, Room, storage, access control, queues, power.
- One monotonic millisecond timestamp for each event.
- Metadata-only packet events: payload type, length, route class, RSSI/SNR where available, and processing decision. No private payload logging by default.
- Room lifecycle events: received, validated, queued, committed, read-back verified, acknowledged, rejected, and storage failure.
- Repeater lifecycle events: receive, forwarding decision, transmit queued/completed/failed.
- Runtime metrics: RX/TX/forwarded/rejected counters, queue current/high-water, packet pool pressure, Room backlog, storage transaction duration, free heap / stack high-water where target APIs are proven reliable, and available power/battery telemetry.
- Fixed-size event storage, no heap allocation in event producers, no blocking serial writes in packet callbacks, and a bounded serial drain from the main loop.
- Separate recent-event history from the live serial stream so a failure can be inspected after the event occurs.
- Sensitive material (passwords, private keys, shared secrets, tokens, decrypted message text) must never be written to diagnostics.

## Self-test and RF-free diagnostic test mode

- Read-only self-test checks firmware/build identity, active radio configuration, service readiness, filesystem mount state, journal/ACL readability, queue invariants and available memory telemetry.
- RF-free simulator exercises invalid Room credentials, queue saturation, stale/replayed timestamps, storage append/verification failure, journal compaction failure and service-disable fallback using mocks or isolated in-memory test doubles.
- Simulator must not invoke radio transmit APIs, alter production persistent data, or change live queue limits.
- Clearly label simulated events so they cannot be mistaken for real network traffic.

## Storage and power management

- Display filesystem mount/read/write health, journal generation/count/retention, Room queue depth, and ACL load state.
- Offer export of diagnostic logs and safe read-only integrity checks.
- Destructive format/erase/reinitialize actions require typed confirmation and must never be used as automatic recovery for nonblank/unreadable data.
- Display battery voltage, USB/external/solar power detection and charger state only where the board exposes those readings.
- Display power-saving state and pending work that prevents sleep. Do not claim estimated runtime unless a defensible power model is available.

## Verification gates

1. Native tests for menu parser/state machine, config framing/validation, event queue/history, counters and fault simulator.
2. Full firmware matrix and SenseCAP production/resource-audit builds.
3. Review generated map/ELF sizes and stack-usage reports; compare added RAM/flash against recorded baseline.
4. Verify no blocking serial writes or filesystem work in packet receive callbacks.
5. Review command authorization: management/configuration/test commands are local USB serial only, never remotely callable through MeshCore admin CLI or Ethernet CLI.
6. Bench-only USB terminal verification for menu navigation, save/reboot persistence, export/import round trip, live event chronology and output backpressure.
7. Separate explicit user authorization is required before flashing hardware or transmitting RF.

## Implementation status — 2026-12-01

The fixed-memory diagnostic primitives and partial event instrumentation are implemented. The local diag command family and bounded serial event drain are integrated. The top-level navigation, staged Repeater editor and independent Room settings editor are implemented. Transactional config transfer, complete diagnostics coverage, self-test and simulator are still pending. No hardware validation has been performed.


## Configuration persistence

The Repeater's actual `NodePrefs` uses the existing single-file `/prefs.json`
save/load path described in [PREFS_PERSISTENCE.md](./PREFS_PERSISTENCE.md).
Transactional two-slot persistence was intentionally removed because these
infrequently changed preferences are recoverable by reflashing and reconfiguring.

Room `room.post` commands from both the local USB CLI and Room admin command
path are copied into the bounded post queue. Journal writes/compaction and Room
ACL saves are performed only when the radio is in RX mode and inbound/outbound
packet queues are empty; at most one durable Room operation runs per idle loop
pass. Room TX uses the lowest queue priority so Repeater forwarding/control
always wins. Failed posts remain queued for a timed retry.

The numbered USB configuration menu has two independent staged editors. Page 2 controls the selected Repeater settings; page 3 controls Room admin password, guest password and password-free read-only guest access. Choose a numbered setting, enter its value at the prompt, review with show, then apply or discard. Room passwords are never echoed by show or the page summary. Room changes use the dedicated /room_prefs.json persistence path and roll back in-memory settings if saving fails. Native parser tests cover password length/character rules and read-only values. Transactional backup/restore, safe config import/export and typed confirmation for destructive actions remain future work.

## Source-of-truth clarification

The combined Repeater uses the `NodePrefs` declared in `src/helpers/CommonCLI.h`, owned by `examples/simple_repeater/MyMesh.h`, and serialized by the existing `CommonCLI` implementation. The similarly named `examples/companion_radio/NodePrefs.h` belongs to the separate Companion firmware and is not the Repeater configuration object. Persistence and management-menu changes must target the Repeater's CommonCLI preferences path.


## Staged Repeater editor implementation — 2026-12-02

The menu's page 2 now supports a fixed-size staging model for node name, forwarding enable/disable, local advertisement interval, flood advertisement interval and power-saving enable/disable. Users select settings by number and enter prompted values; they do not need to type edit commands or setting names. The parser rejects unsupported fields, malformed booleans, invalid name characters, out-of-range values and numeric overflow. The advertisement interval accepts zero or even values from 2–240 minutes for USB lab use because the existing NodePrefs representation stores two-minute units; flood interval accepts zero or 3–168 hours.

The editor does not modify live preferences while the user is staging. `apply` snapshots the current NodePrefs, applies the staged subset, marks preferences dirty and calls the existing CommonCLI save callback. If the save fails, it restores the previous in-memory preferences and retains the staged edits for retry. On success, it refreshes the staged view and updates both advertisement timers. The page-2 Repeater editor does not expose credentials, identity, radio parameters, Room settings or ACL data.

The ordinary upstream CLI remains unchanged and continues its existing immediate-save behavior. The new editor is dispatched only from the physical USB serial path; it is not available through MeshCore admin or Ethernet command handling. Native parser tests cover supported values, malformed inputs, boundaries, unknown keys and integer overflow. Full CI on the exact implementation commit is required before considering this increment complete.


## Independent Room settings USB editor

From the numbered menu, select page **3 — Room Server configuration**. The page offers:

| Selection | Setting | Input |
|---|---|---|
| `1` | Room administrator password | 1–15 printable non-space ASCII characters |
| `2` | Room guest password | 1–15 printable non-space ASCII characters, or `none` to clear |
| `3` | Password-free read-only guests | `on` or `off` |

The editor stages values in RAM. Use `show` to review status (passwords are reported only as configured/not set), `apply` to persist, or `discard` to reload saved settings. `back` cancels a pending value prompt. Firmware visibly echoes password characters while they are being entered, as requested for this lab workflow, and clears the completed command buffer after processing. Disable terminal local echo to avoid duplicate characters. Be aware that visible echo can expose a password to anyone viewing the terminal. A failed save restores the previous live Room settings and retains the staged values for retry. These settings are stored independently from Repeater credentials and use the dedicated Room filesystem. The page is unavailable when Room startup/settings initialization failed; Repeater operation remains available.
