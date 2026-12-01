# SenseCAP P1-Pro USB-C management and laboratory diagnostics

## Purpose and operating contract

Provide a standalone, computer-connected management interface for the SenseCAP P1-Pro combined MeshCore Repeater + Room Server. It uses the existing USB-C serial connection at 115200 baud, 8 data bits, no parity, 1 stop bit (8N1). It does not require a MeshCore phone-app change, display, network connection, or additional hardware.

The Repeater remains the primary application. Management, Room Server work, diagnostic output and test facilities must never block the main loop, starve the radio dispatcher, or weaken the existing bounded Room transmit/storage policy.

## Top-level menu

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
- Persist through a verified temporary-file / read-back / replacement transaction; retain the prior valid configuration if validation or write verification fails.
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

The initial fixed-memory diagnostic primitives and partial event instrumentation are implemented. The local diag command family and bounded serial event drain are integrated. The top-level menu, transactional config transfer, independent Room settings, complete diagnostics coverage, self-test and simulator are still pending. No hardware validation has been performed.
