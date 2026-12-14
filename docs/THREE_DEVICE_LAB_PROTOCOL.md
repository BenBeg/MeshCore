# Three-Device Repeater + Room Server Lab Protocol

Status: prepared for bench execution; **no hardware has been flashed and no RF test has been performed**.

Target: Seeed SenseCAP P1-Pro / SenseCAP Solar combined Repeater + Room Server.
Control devices: two ThinkNode M5 units.
Purpose: compare the stock MeshCore Repeater behavior with the combined firmware while keeping both client devices on unmodified MeshCore firmware.

## 1. Test objectives

Prove with repeatable evidence that:

1. The SenseCAP's original Repeater identity and ordinary Repeater behavior remain intact.
2. The combined firmware also exposes a separate standard MeshCore Room identity.
3. Both ThinkNode clients can discover and use the Repeater and Room services with unmodified MeshCore client firmware.
4. Room traffic shares the radio/dispatcher without starving or corrupting Repeater forwarding.
5. Room posts, contacts/ACL state and sync progress survive reboot.
6. A Room storage/service failure does not take down the Repeater.
7. Sleep/wake behavior remains functional on the solar device.

This protocol distinguishes source/build checks from actual over-the-air evidence. A successful build is not proof of radio interoperability.

## 2. Hardware and roles

| ID | Hardware | Role in both phases |
|---|---|---|
| D1 | SenseCAP P1-Pro / SenseCAP Solar | First stock Repeater, then combined Repeater + Room Server |
| D2 | ThinkNode M5 #1 | MeshCore client A; originates test messages and Room posts |
| D3 | ThinkNode M5 #2 | MeshCore client B; receives/forwards test messages and reads Room posts |

D2 and D3 use the official, unmodified MeshCore ThinkNode M5 BLE companion-radio firmware (`ThinkNode_M5_companion_radio_ble`) for the clean vanilla interoperability baseline and final acceptance run. Build it with `pio run -e ThinkNode_M5_companion_radio_ble`; verify the M5 hardware revision first. The current factory Meshtastic 2.7+ firmware is not a valid MeshCore interoperability control. Record firmware version, build date, device identity prefix and radio settings for each. The standard M5 BLE target sets `BLE_PIN_CODE=123456`; confirm the pairing prompt against the exact binary and do not treat this development default as a secure long-term credential.

For targeted diagnostics, the repository also provides a separate `ThinkNode_M5_companion_radio_ble_debug` image. It retains the same BLE companion role and radio/device configuration while enabling `MESH_DEBUG`, `MESH_PACKET_LOGGING` and `BLE_DEBUG_LOGGING`, removing `DISABLE_DIAGNOSTIC_OUTPUT`, and enabling native USB CDC on boot so `Serial` diagnostics can be captured over USB-C. CI publishes it as `ThinkNode-M5-diagnostic-companion`. This is a diagnostic build only: it adds serial output and can change timing. Do not use it as the clean vanilla acceptance image. If deeper M5 evidence is needed, use the same diagnostic image on both M5s and repeat equivalent scenarios in both phases; label those runs diagnostic and keep them separate from clean acceptance results. Return to the standard companion image for final acceptance. The debug image has not been flashed or hardware-validated.

Use the same D2/D3 firmware, region, frequency, bandwidth, spreading factor, coding rate, transmit-power setting and antenna arrangement in both phases. Do not change client settings between baseline and combined-firmware runs.

A phone running the official MeshCore app is the user interface. Connect it to D2 or D3 using the supported BLE/USB method. One phone can be used sequentially; two phones make simultaneous A/B interaction easier but are optional.

## 3. North American radio preset

Use the project's selected North American MeshCore interoperability preset on D1, D2 and D3, unchanged between stock and combined phases:

- Frequency: **910.525 MHz**
- Bandwidth: **62.5 kHz**
- Spreading factor: **SF7**
- Coding rate: **5**

Keep the radio profile identical across all three devices and both test phases. Record the effective compiled frequency, bandwidth, spreading factor, coding rate and transmit-power setting for each firmware image. Do not infer a transmit-power value from the frequency preset; use and record the actual target configuration.

The user has selected this North American preset as the project's fixed interoperability configuration. Keep it identical across devices and test phases.

Hardware flashing and over-the-air bench testing remain separate operator actions and are not authorized merely by this protocol.

## 4. Software and bench setup

### Host computer

- Laptop/desktop with current PlatformIO Core and the repository cloned.
- USB data cable for the SenseCAP and each M5 (one at a time is acceptable).
- Official MeshCore mobile app.
- Three labelled USB ports/cables if available; avoid charging-only cables.
- A text editor and a folder for raw logs, screenshots and result sheets.

Create a dated evidence folder, for example:

`lab/2026-11-27/`
- `00_inventory.md`
- `01_stock_sensecap_serial.txt`
- `02_m5_a_serial.txt`
- `03_m5_b_serial.txt`
- `10_stock_app_screenshots/`
- `20_combined_sensecap_serial.txt`
- `21_combined_m5_a_serial.txt`
- `22_combined_m5_b_serial.txt`
- `30_combined_app_screenshots/`
- `results.csv`
- `notes.md`

Do not publish private keys, QR codes containing secrets, admin passwords, full identity exports or unredacted contact databases. Identity prefixes are sufficient for correlating logs.

### Pre-flash backup — both ThinkNode M5 devices (Windows)

Do this separately for M5-A and M5-B before converting either device. Keep the two backups in separate folders; each full-flash dump contains device-specific identity and configuration data.

Install the CLI tools once:

```powershell
py -m pip install --upgrade "meshtastic[cli]" esptool
```

For each M5, connect only that device, close MeshCoreLabCapture and other serial monitors, then set the correct COM port and label:

```powershell
$Port = "COM7"       # replace with this M5's COM port
$Label = "M5-A"      # use M5-B for the second device
$BackupRoot = "$env:USERPROFILE\Documents\MeshCoreBackups\$Label"
New-Item -ItemType Directory -Force -Path $BackupRoot | Out-Null

meshtastic --port $Port --export-config | Set-Content -Encoding utf8 "$BackupRoot\meshtastic-config.yaml"
if ($LASTEXITCODE -ne 0) { throw "Meshtastic config export failed" }

py -m esptool --chip esp32s3 --port $Port flash-id
if ($LASTEXITCODE -ne 0) { throw "ESP32-S3 flash identification failed; stop here" }
py -m esptool --chip esp32s3 --port $Port read-flash 0 ALL "$BackupRoot\full-flash.bin"
if ($LASTEXITCODE -ne 0) { throw "Full-flash read failed; do not erase or force the device" }

Get-FileHash "$BackupRoot\meshtastic-config.yaml" -Algorithm SHA256 | Out-File "$BackupRoot\SHA256.txt"
Get-FileHash "$BackupRoot\full-flash.bin" -Algorithm SHA256 | Out-File "$BackupRoot\SHA256.txt" -Append
Get-Item "$BackupRoot\full-flash.bin" | Select-Object Name,Length | Out-File "$BackupRoot\file-info.txt"
```

`read-flash` is a read-only operation; esptool attempts its default serial reset into the ESP32-S3 ROM downloader. If it cannot connect, or reports flash encryption/secure-download restrictions, stop and investigate the exact board revision—do not use `--force`, erase, or write commands. A SHA-256 verifies the backup file's integrity, not that restoration has been tested. Keep the YAML and raw flash dump private and offline; they may contain private keys, channel PSKs and other secrets. Never upload them to chat or commit them to GitHub. The P1-Pro's original-firmware backup must also be verified before any flashing. Official references: [Meshtastic Python CLI](https://meshtastic.org/docs/software/python/cli/) and [Espressif esptool basic commands](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html).

### Serial capture

The repository's PlatformIO configuration specifies `monitor_speed = 115200`. Use 115200 baud, 8 data bits, no parity, 1 stop bit unless the specific device firmware documentation says otherwise. Capture raw serial output with timestamps if the terminal supports them. Record the selected COM/tty port and device ID at the top of each log.

The standard SenseCAP target and standard M5 BLE companion target do not provide the full diagnostic stream. The M5 diagnostic target above was added after inspecting the BLE debug hooks and diagnostic-output suppression. It writes BLE diagnostics through `Serial.printf`; USB CDC on boot is enabled in that target to expose this stream through the M5 USB-C port. It also enables MeshCore debug and packet logging. Capture at 115200 baud, 8-N-1. Expect increased log volume and possible timing perturbation; if output becomes too heavy, reduce the test traffic or narrow the debug macros rather than treating missing lines as missing packets. The normal M5 firmware remains the clean interoperability control. Capture the SenseCAP's own serial output and official-app evidence independently.

If a device exposes no useful serial output, capture the app's event/status screens and note that the corresponding serial evidence is unavailable. Never invent or infer packet events from an app screenshot.

### Resource-audit serial capture (diagnostic image only)

The exact-source diagnostic image is built by the opt-in PlatformIO environment `SenseCap_Solar_repeater_resource_audit` with `RESOURCE_AUDIT=1`. Obtain the artifact [sensecap-fork-resource-reports, run #404](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16647654548), source revision `1ce24baf2bf29e0617d7a0c3c1cc5bd4217a59c7`. This is a diagnostic image, not production firmware.

At 115200 baud, save the complete boot output and periodic `RESOURCE_RUNTIME` lines. The first sample is scheduled around 10 seconds after boot; subsequent samples are approximately 60 seconds apart. Fields include uptime, packet-pool and queue peaks, dispatcher/Room timing, aggregate heap arena/used/free totals, and minimum-ever free stack bytes for the loop, BLE, deferred callback and SOC tasks (`loop_stack_min_free_bytes`, `ble_stack_min_free_bytes`, `callback_stack_min_free_bytes`, `soc_stack_min_free_bytes`). Check `task_count` against `task_status_count`; if the status count is zero or smaller, task-stack values are unavailable and the audit needs adjustment.

The pinned Adafruit nRF52 framework configures the loop task with 4,096 bytes, the BLE task with 5,120 bytes, the deferred callback task with 3,072 bytes, and the SOC task with 800 bytes. These are configured stack capacities, not measured free space. The compiler audit also found a linked 1,000-byte static frame in `BLESecurity::_eventHandler`; the new runtime task high-water fields are intended to show actual remaining BLE-task margin under exercised traffic.

Run and label separate captures for:
- idle after boot, with no client traffic;
- Repeater forwarding only;
- Room discovery/login and low-rate post/sync;
- concurrent Repeater forwarding plus repeated Room posts/sync;
- storage compaction and reboot/recovery scenarios;
- BLE connect/disconnect and security/pairing activity, so the BLE task's stack high-water mark is exercised.

Retain at least 10 minutes of samples per steady-state scenario and note every induced event with a timestamp. `heap_free_total_bytes` is aggregate free allocator space, not the largest contiguous allocatable block. The task-status snapshot adds diagnostic-only static memory; the resource-audit image is therefore not a production memory-equivalent image. These diagnostics do not measure current consumption, RF latency or packet loss; collect those independently. The image has passed CI compilation/linking but has not been run on hardware. Do not flash it or transmit until the user explicitly authorizes hardware testing.

### Record before each run

- Date/time and operator.
- Board model/revision and printed hardware identifiers (redact serial numbers before sharing publicly).
- Firmware source commit, environment name and binary SHA-256.
- Radio profile and antenna.
- Device identity prefix for each device.
- App version and phone OS version.
- Power source, battery state and approximate device temperature.
- Physical positions/distances and whether the two M5s can hear each other directly.
- Any configuration changes, resets or unexpected events.

## 5. Network layout and avoiding false repeater results

A three-node test only proves that D1 repeated a packet if D2 and D3 cannot communicate directly during that test. If D2 and D3 hear each other, a successful message may have travelled directly and does not prove D1 forwarding.

Preferred setup:
- Place D1 between D2 and D3.
- Establish and record a repeatable geometry where D2-to-D3 direct communication fails but D2-to-D1 and D1-to-D3 work.
- Confirm the direct-path failure with D1 powered off, then restore D1 and repeat.
- Do not rely on walls, distance or RSSI assumptions alone; record the actual negative control.
- Do not use illegal power levels, antenna disconnection or unqualified RF attenuation to force the topology.

If the test location cannot create a reliable one-hop relay path, mark repeater-forwarding validation **NOT TESTED**, not PASS. A separate compliant RF-isolated setup or a fourth relay/client device would then be required for definitive forwarding proof.

## 5A. Quantified scenario benchmark matrix

For the vanilla baseline and combined-firmware phase, run three complete repetitions with identical device placement, antennas, power source, radio settings and traffic order. Keep raw captures from D1, D2 and D3 separate and preserve their ZIP manifests.

| Scenario | Repeatable workload | Record |
|---|---|---|
| Cold start/discovery | 3 cold starts; observe 10 minutes after each | Time to first advertisement and all-peer discovery; duplicate/missing peers; resets |
| Direct client traffic | 100 messages D2→D3 and 100 D3→D2; 64-byte payload; 2-second spacing | Unique delivery and ACK counts, duplicates, retries, latency if clock alignment permits |
| Repeater relay | 100 messages each direction through D1 using a verified D2↔D3 direct-path negative control | Delivery/ACK rate, forwarding evidence, retry/latency; a direct path invalidates the relay claim |
| Room sync/persistence | 25 unique posts from each M5 (50 total); normal D1 reboot; sync history again | Accepted/stored/synced/retrieved counts, order, author, duplicates and persistence |
| Concurrent clients | 20 posts/messages per M5 with starts aligned within 1 second | Delivery/ACK, queue drops, ordering, contention and resets |
| Peer loss/recovery | 3 cycles: isolate one M5 for 2 minutes, restore, observe 5 minutes | Peer disappearance/reappearance and route recovery time; missed/duplicate messages |
| Sustained traffic | 30 minutes; each M5 sends one 64-byte message every 10 seconds | Delivery/ACK, latency distribution if valid timestamps exist, queue/drop evidence, resets |
| Room history boundary | Reach 32 retained posts, add further posts, reboot and sync | Retention behavior, sequence ordering, no corrupt history or duplicate replay |

Calculate delivery rate as received unique application messages divided by sent messages; report ACK rate separately. Report median/p95 latency only when sender and receiver timestamps are comparable and clock offset is known. Otherwise mark latency unavailable. A run with missing raw logs, changed topology/configuration, or unexplained traffic changes is not comparable and must be repeated.

The 32-post boundary checks the in-memory history/cache behavior; it does not imply that the persisted journal is limited to 32 records. Host fake-filesystem benchmarks are not substitutes for device flash or RF measurements.

## 6. Phase A — stock MeshCore baseline

### Firmware baseline

- D1: upstream/vanilla MeshCore SenseCAP Solar Repeater source at the PR base commit `75b04ef06def54b348400cb1b138afb6749ffd4f`, built with the selected North American radio preset.
- D2 and D3: official, unmodified MeshCore ThinkNode M5 BLE companion-radio firmware, target `ThinkNode_M5_companion_radio_ble`.
- No Room Server service on D1.
- Before the first Meshtastic-to-MeshCore conversion, back up the original D1 firmware and all recoverable configuration, plus the current firmware/configuration on both M5s. The initial conversion may require the flasher's erase step and will replace Meshtastic state; do not proceed until recovery files are verified. After the vanilla MeshCore baseline is provisioned, do not erase or format D1 storage when moving to the combined build: the Repeater identity must survive that update.

The CI artifacts are the preferred reproducible images:
- `SenseCAP-P1-Pro-vanilla-repeater`: upstream baseline P1-Pro firmware; use `firmware.zip` for the nRF52 OTA custom-firmware path or `firmware.uf2` for UF2 drag-and-drop.
- `ThinkNode-M5-vanilla-companion`: upstream baseline M5 BLE companion; use the merged ESP32-S3 `.bin` image for a clean install.
- `SenseCAP-P1-Pro-combined-repeater-room`: feature-branch combined P1-Pro image, with OTA ZIP and UF2 formats.
- `ThinkNode-M5-standard-companion`: branch-built standard M5 BLE companion, diagnostics disabled. D2/D3 should remain on the exact vanilla images used in Phase A unless the build/hash comparison shows a required client-side change.
- `ThinkNode-M5-diagnostic-companion`: optional diagnostics-only M5 image; never use it for clean baseline or final acceptance.
- `MeshCoreLabCapture-win-x64`: Windows serial capture utility.

Each firmware artifact contains `BUILD-INFO.txt` with the source commit and SHA-256 values. Verify the selected file with PowerShell `Get-FileHash -Algorithm SHA256` before flashing. Do not substitute the raw P1-Pro `.bin` for the OTA `.zip` or UF2 file. The official MeshCore Flasher accepts `.zip` for nRF52 custom firmware and merged `.bin` for ESP32 flash-wipe installs. See the official [MeshCore Flasher](https://flasher.meshcore.io/) and [Seeed SenseCAP Solar MeshCore guide](https://wiki.seeedstudio.com/get_started_with_meshcore_solar_node/).

The base-branch target is `SenseCap_Solar_repeater`; the M5 client target is `ThinkNode_M5_companion_radio_ble`. The combined SenseCAP target is also `SenseCap_Solar_repeater` on the feature branch. Apply the selected 910.525 MHz / 62.5 kHz / SF7 / CR5 preset consistently to all three devices. On each M5, inspect `get radio`; if needed, set `set radio 910.525,62.5,7,5` and reboot, then verify `get radio` again. D1's SenseCAP build flags compile the selected preset; still record the effective `get radio` result where available. Do not assume duplicate compiler definitions resolve safely.

### Baseline procedure

1. Boot D1 and record its serial startup log, Repeater identity prefix, firmware commit and RF configuration.
2. Boot D2 and D3. Record their firmware versions, identity prefixes and radio settings.
3. Connect the official app to D2. Confirm D1 appears as a Repeater using its expected identity.
4. Connect to D1's Repeater service using the normal MeshCore workflow. Record discovery, connection and any route/path details exposed by the app.
5. Send uniquely labelled messages in both directions: `BASE-A-TO-B-001` and `BASE-B-TO-A-001`.
6. For a relay claim, establish the direct-path negative control: power D1 off and confirm the same D2/D3 message fails; power D1 on and confirm it succeeds. Repeat at least three times.
7. Observe for 15 minutes with ordinary low-rate traffic. Record resets, lost messages, unexpected queueing and any abnormal power behavior.
8. Reboot D1 normally. Confirm the Repeater identity and ordinary Repeater service return.
9. Record the stock behavior as the reference. Room discovery/login/post tests are **not applicable** in this phase.

### Baseline expected behavior

- Exactly the stock Repeater role is advertised by D1.
- D2 and D3 discover the Repeater and exchange ordinary MeshCore traffic.
- With a verified no-direct-path topology, traffic succeeds only when D1 is online and forwarding.
- No Room Server identity/service is advertised.
- Reboot returns D1 to the same Repeater identity, assuming its identity store was not deliberately erased.

## 7. Phase B — combined Repeater + Room firmware

Only proceed after the baseline is complete, backed up and reviewed. Flashing is a separate operator decision; this document does not authorize flashing.

- D1: combined firmware from the feature branch, target `SenseCap_Solar_repeater`.
- D2 and D3: unchanged official MeshCore client firmware from Phase A.
- Preserve the exact same RF profile, physical positions, antennas, app version and traffic patterns as Phase A.

### B1. Boot and dual discovery

1. Capture D1's complete boot log.
2. Record both identity prefixes. Confirm the Repeater identity matches the baseline identity; confirm the Room identity is distinct.
3. From the official app, discover the Repeater and Room roles separately.
4. Confirm the Repeater is advertised as a Repeater and Room as a Room Server; record the identity prefix associated with each.
5. Repeat discovery after a normal reboot.

Expected:
- Both roles are discoverable using standard MeshCore discovery.
- The Repeater identity is unchanged from baseline.
- Room has a separate identity.
- No repeated reboot, storage-format loop or Room failure that disables the Repeater.
- Two advert roles do not imply two independent radios; D1 remains one physical radio and one shared scheduler.

### B2. Repeater regression

Repeat the Phase A ordinary messaging and direct-path negative-control tests without changing D2/D3 firmware or RF setup.

Expected:
- Repeater discovery, connection and ordinary messages behave as in Phase A.
- The same verified D2-to-D3 relay path works with D1 on and fails with D1 off.
- Flood forwarding remains associated with the Repeater identity.
- Room adverts and Room activity do not cause measurable loss of ordinary Repeater traffic.
- No unexpected identity changes, packet duplication, reboot or watchdog reset.

### B3. Room service and interoperability

Use the official MeshCore app and unmodified clients; do not use a custom test client.

1. From D2, discover and connect to D1's Room identity.
2. Complete the standard Room login/authentication flow.
3. Submit a unique post: `ROOM-A-POST-001`.
4. Confirm the post is acknowledged only after the server has accepted/persisted it; record the visible result and any serial evidence.
5. From D3, connect to the same Room identity and synchronize/read the post.
6. Submit a reply or second unique post from D3: `ROOM-B-POST-001`.
7. Return to D2 and synchronize; confirm the second post is visible.
8. Disconnect/reconnect each client and repeat sync. Confirm no duplicate replay and no missing accepted post.
9. Leave both clients idle for at least five minutes; record whether normal Repeater traffic remains responsive.

Expected:
- Both unmodified clients discover and use the Room Server.
- Login succeeds only for authorized contacts.
- A valid post appears on the other client after synchronization.
- ACK is not falsely issued for a post that was not durably accepted.
- Reconnect/sync does not create duplicate posts or lose previously accepted posts.
- Repeater discovery and ordinary messaging continue throughout.

### B4. Identity and ACL isolation

1. Record Repeater and Room identity prefixes before and after reboot.
2. Add one test contact through the Room workflow if supported by the official app.
3. Wait at least 6 seconds after Room login or ACL changes so the 5-second debounced ACL save can complete; capture any save warning in the serial log.
4. Verify the Room contact/ACL state survives reboot.
5. Verify the Repeater's pre-existing contacts/configuration remain intact.
6. Confirm Room identity/ACL actions do not replace or mutate the Repeater identity or Repeater contact list.

Expected:
- `_main.id` remains the Repeater identity; `_room.id` is independent.
- Room ACL state is separate from Repeater contacts.
- Room storage changes do not erase or rewrite Repeater settings.

Do not deliberately corrupt flash or interrupt writes during this user-device test. Power-loss and corruption injection should first be covered by automated/sacrificial hardware tests with a recovery image available.

### B5. Persistence and reboot

1. Create at least two uniquely identifiable Room posts and one Room contact/ACL entry.
2. Record the latest visible post and identity prefixes.
3. Perform a normal software reboot.
4. Confirm both identities return and the Repeater remains discoverable.
5. Reconnect a client to Room and synchronize; confirm posts and ACL state remain.
6. Repeat once more to catch first-reboot-only behavior.

Expected:
- Repeater and Room identities persist.
- Accepted Room posts and Room ACL/contact state persist.
- Sync resumes without replaying already-synchronized content.
- Repeater configuration and contacts remain intact.

This is a normal-reboot persistence check, not proof of power-failure atomicity.

### B6. Solar sleep/wake and coexistence

1. With Room idle and no pending work, observe D1's documented sleep/low-power behavior using serial logs and, if available, a USB power meter.
2. Trigger a Room request/post and observe wake, processing and return to idle.
3. Repeat with normal Repeater traffic.
4. Run a mixed test: alternate one ordinary Repeater message and one Room post/sync request for 15 minutes.

Expected:
- Future Room timers do not hold the device continuously awake.
- Due Room work wakes/executes when required.
- Room traffic uses the shared queue at lower priority; ordinary Repeater forwarding/control remains responsive.
- No persistent wake loop, starvation, reset or unexplained battery drain.

A USB power meter can affect power delivery; use a stable supply and compare identical wiring between stock and combined runs. A bench test does not replace outdoor solar validation.

## 8. Logging and evidence rules

For every test, preserve:
- Raw serial text, not only screenshots.
- App screenshots or short screen recordings showing discovery, message/post contents, ACK/sync outcome and timestamps.
- Firmware commit and binary SHA-256.
- Test geometry and direct-path negative-control result.
- A one-line result: PASS / FAIL / NOT TESTED / INCONCLUSIVE.
- If a failure occurs, preserve the first failing log before rebooting or reflashing.

Suggested event labels to use in your own notes (these are test annotations, **not firmware log strings**):
- `BOOT_D1`, `REPEATER_DISCOVERED`, `ROOM_DISCOVERED`
- `A_TO_B_SENT`, `A_TO_B_RECEIVED`, `DIRECT_PATH_NEGATIVE_CONTROL`
- `ROOM_LOGIN_OK`, `ROOM_POST_SUBMITTED`, `ROOM_POST_VISIBLE_ON_PEER`
- `REBOOT_START`, `REBOOT_COMPLETE`, `POSTS_RESTORED`, `ACL_RESTORED`
- `SLEEP_OBSERVED`, `WAKE_ON_ROOM_WORK`, `MIXED_TRAFFIC_COMPLETE`

Do not treat the suggested labels as machine-parsed events; enter them as annotations beside the actual log timestamps.

## 9. Simple pass/fail scorecard

| ID | Test | PASS means |
|---|---|---|
| A-01 | Stock Repeater discovery | D1 stock Repeater discovered by both vanilla clients |
| A-02 | Stock direct messaging | Bidirectional messages work |
| A-03 | Stock relay proof | D2/D3 direct path fails with D1 off and works with D1 on |
| B-01 | Dual discovery | Repeater and Room roles both discoverable |
| B-02 | Repeater identity | Repeater identity unchanged from baseline |
| B-03 | Repeater regression | Baseline messaging/relay behavior preserved |
| B-04 | Room login | Vanilla client completes standard Room login |
| B-05 | Room post | Post from D2 appears on D3 |
| B-06 | Room reverse post | Post from D3 appears on D2 |
| B-07 | Room sync | Reconnect/sync has no missing or duplicate accepted posts |
| B-08 | ACL isolation | Room ACL and Repeater contacts remain separate |
| B-09 | Reboot persistence | Both identities, posts and Room ACL survive normal reboot |
| B-10 | Mixed traffic | Room activity does not break/starve Repeater traffic |
| B-11 | Sleep/wake | Idle sleep and due-work wake behavior are correct |
| B-12 | Failure isolation | Room storage/service failure does not disable Repeater (requires controlled fault test) |
| B-13 | Existing unreadable journal | On a sacrificial device/flash image, an existing unreadable Room journal is preserved, Room disables itself, and Repeater remains operational; it must not initialize an empty journal over the files |

Overall status is **NOT READY** until A-01 through A-03 and B-01 through B-11 have evidence. B-12 and B-13 require separate controlled fault-injection tests on a sacrificial device or verified restorable flash image; never corrupt the user's only device.

## 10. Copy/paste run record

```text
Run ID:
Date/time:
Operator:
Phase: STOCK / COMBINED
D1 hardware revision:
D1 firmware commit:
D1 binary SHA-256:
D1 Repeater identity prefix:
D1 Room identity prefix (combined only):
D2 hardware revision / firmware / identity prefix:
D3 hardware revision / firmware / identity prefix:
App version / phone OS:
RF profile (frequency / BW / SF / CR / TX power):

Antennas:
Power source / battery state:
D1-D2 distance:
D1-D3 distance:
D2-D3 direct path verified unavailable? YES / NO
Serial log filenames:
App evidence filenames:

Test ID:
Expected:
Observed:
Result: PASS / FAIL / NOT TESTED / INCONCLUSIVE
Evidence:
Notes:
```

## 11. Stop conditions and recovery

Stop the run immediately if:
- The effective radio profile differs between devices or phases.
- Device identity changes unexpectedly or a key/ACL store appears to be overwritten.
- The device repeatedly reboots, overheats, reports flash errors or enters a format loop.
- Repeater forwarding stops when Room activity begins.
- A firmware image's board target, commit or SHA-256 is unknown.

Before any flash:
1. Confirm the exact hardware revision and correct target.
2. Save the currently installed firmware and all recoverable configuration/identity data using a verified method.
3. Confirm a known-good official recovery image and physical recovery procedure.
4. Verify the test binary's board target, source commit, RF flags and SHA-256.
5. Keep the original M5 client firmware images and known-good SenseCAP recovery image offline.
6. Do not erase InternalFS/ExtraFS unless the test specifically requires it and the data backup/recovery has been validated.

## 12. Current readiness

### Latest software verification — 2026-12-14

- **Exact-head CI:** [PR Build Check run #418](https://github.com/BenBeg/MeshCore/actions/runs/49221702268) passed on `0f4c36611fb3ee526ad992405ae9cb94893f775d`; all **21/21 jobs** passed, including 17 firmware targets, native tests, the stock and fork resource audits, and the vanilla M5 build. The workflow completed without failed jobs.
- **Native tests:** 153 general native, 16 real-crypto identity-dispatch and 8 KISS modem cases passed (**177 total**); both Python stack-report parser tests passed.
- **P1-Pro production images:** stock BIN 365,396 B, SHA-256 `3c92d957dc3c71cbab6561d8d3c82c20a9efa54d6a9f5b0fd49c4e4c092c4168`; combined Repeater + Room BIN 401,960 B, SHA-256 `9b818a2bdff4f5fde1db35706ed338e7b3c97fa258adab85a3e4913597cf72ec`; Room-only BIN 361,028 B. Combined is +36,564 B (+10.01%) over stock. Combined sections: `.text` 400,088 B, `.data` 1,864 B, `.bss` 46,740 B and linker `.heap` reservation 186,916 B. The heap value is a linker reserve, not measured runtime free heap.
- **M5 comparison:** vanilla merged BIN 1,299,216 B, SHA-256 `22bab0b29fc54ed22c914add32c7e7e840ec7b5e92855b06d68e1dfb73e2531c`; branch-standard merged BIN 1,301,008 B, SHA-256 `69c5c88c08d544a2ead8e1a0a1ce820961612478f5523367267082de7cea44ae`. They differ in size and hash. The hash difference alone does not prove a fork-specific client is needed; use the same vanilla client image in both acceptance phases unless physical evidence establishes otherwise.
- **Host benchmarks:** Room scans at 0/8/32 retained posts: 0.824/6.390/21.633 µs; verified append: 2.773 µs. ACL validation at 0/1/16/32 contacts: 0.113/0.290/2.824/5.635 µs per pass. These are host timings using fake/in-memory storage, not nRF52 flash, radio, or runtime latency measurements.
- **Exact-head artifact archive digests (run #418):** combined P1 `86dacf94c7dd15a999a61171e97618ba0f7a13b17f89fa7455ec1e8a47241178`; stock P1 `51fa8627203845ebfd0c6e263326e919ae500aa3395db98403cc662384742b0a`; fork resource reports `6f7bd8cb671dd4dcc6286fd2cc4c769533118e9469ab09dfd897c6d7462b8115`; stock resource report `9c25f1435d5261f4a37915799106cde0e67f834f2401df55eec7075ea253a882`; vanilla M5 `cec273c0cb73545e9b8050315b9d9fe742b2042f35ba207b5696d14826a45501`; branch-standard M5 `5645a8c8e08ba021b1e6eaa63764a9ab97e36c9eb4832a0d2032edc596f71df1`; diagnostic M5 `889bec92718455164e48751d4dee9f48ee0009edcb951abe22ad9affa8282e5f`; host benchmarks `7e7755134025b8393c98fd1d48b15d535b78416f8b3755432d16b484da1b047c`. These are GitHub artifact ZIP digests, distinct from firmware payload SHA-256 values above.
- **Windows utility:** [capture workflow run #6](https://github.com/BenBeg/MeshCore/actions/runs/49220410964) succeeded for the same source head and published `MeshCoreLabCapture-win-x64` (artifact 16721125149, ZIP digest `dd6d731698719909ab815b2199af6a77ddc1ac08c2a959341c026a7963a528b9`, retained through 2027-01-13). The source README links directly to the workflow and explains downloading/extracting/running it.
- **Windows limitation:** local PlatformIO native suites passed after moving the workspace to `C:\Dev`. The local ARM compiler exits with “Illegal System DLL Relocation”; GitHub's Linux matrix successfully built the exact-head SenseCAP image. This Windows-host compiler failure does not replace or invalidate the CI result.

- **Earlier exact-head CI:** [run #404](https://github.com/BenBeg/MeshCore/actions/runs/49047422669) passed on commit `1ce24baf2bf29e0617d7a0c3c1cc5bd4217a59c7`; all 21 jobs passed.
- **Automated tests:** 153 general native + 16 real-crypto identity-dispatch + 8 KISS modem = **177/177 native cases passed**; the two new Python stack-report parser tests also passed.
- **Firmware matrix:** all 17 target builds passed, including stock and combined SenseCAP targets, standard and diagnostic M5 companion builds, and the full resource-audit image.
- **Production P1-Pro artifacts:** [stock SenseCAP Repeater](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16647393386), BIN 365,396 B, SHA-256 `3c92d957dc3c71cbab6561d8d3c82c20a9efa54d6a9f5b0fd49c4e4c092c4168`; [combined Repeater + Room](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16647997139), BIN 401,960 B, SHA-256 `9b818a2bdff4f5fde1db35706ed338e7b3c97fa258adab85a3e4913597cf72ec`. Both packages include BIN, ELF, OTA ZIP, UF2, build metadata and checksums.
- **M5 artifacts:** [vanilla companion](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16647996895), 1,299,216 B, SHA-256 `22bab0b29fc54ed22c914add32c7e7e840ec7b5e92855b06d68e1dfb73e2531c`; [branch-standard companion](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16646949716), 1,301,008 B, SHA-256 `69c5c88c08d544a2ead8e1a0a1ce820961612478f5523367267082de7cea44ae`; [diagnostic companion](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16647572821), 1,310,640 B, SHA-256 `2cb13d8a42217404ab6c237ca2467c1903d93517f460351dc49832506d50b7c8`. The branch-standard image contains the new identity-aware Mesh APIs and is not byte-identical to vanilla. Use the same vanilla M5 image in both acceptance phases to test unmodified-client compatibility; branch-standard and diagnostic M5 images are optional comparison/debug targets only.
- **Resource audit:** [diagnostic image and reports](https://github.com/BenBeg/MeshCore/actions/runs/49047422669/artifacts/16647654548). Production combined image sections: `.text` 400,088 B, `.data` 1,864 B, `.bss` 46,740 B, reserved `.heap` 186,916 B. Diagnostic image adds instrumentation and has `.bss` 47,372 B / `.heap` 186,284 B; it is not the production memory baseline. The sorted top project-owned static frame is 712 B (`CommonCLI::loadPrefs`), followed by 592 B (`ClientACL::saveAtomic`), 528 B (`ClientACL::loadAtomic`) and 520 B (`Mesh::onRecvPacket`). These are per-function compiler estimates, not call-chain or runtime high-water measurements.
- **Host benchmarks:** Room scans 1.014/6.080/21.820 µs at 0/8/32 retained posts; verified append 2.718 µs; ACL validation 0.08/0.30/1.66/5.78 µs at 0/1/16/32 contacts. Host/fake-storage timings only; not nRF52 flash or RF measurements.
- **Reproducible build timestamps:** verified by documentation-only run [#405](https://github.com/BenBeg/MeshCore/actions/runs/49047989299). Firmware BIN payload SHA-256 values were identical between runs #404 and #405 for stock P1-Pro, combined P1-Pro, Room-only, resource-audit, vanilla M5, branch-standard M5 and diagnostic M5; the combined UF2 hash also matched. `BUILD-INFO.txt` still records each run's source commit, so metadata/package hashes may differ even when the firmware payload is identical.
- **Physical tests:** not started. No device has been flashed and no RF test has been performed. The P1-Pro original backup exists; both M5 Meshtastic config and full-flash backups are still required before conversion.

The automated build/test gate is green at the recorded head; repeat exact-head CI after any subsequent source change. The project is prepared for controlled physical testing, not release-validated. First human action is to back up each M5 separately and verify the P1-Pro recovery image. Keep the M5 vanilla firmware unchanged across the stock and combined P1-Pro phases. Do not flash, transmit, erase storage, or merge without the user's explicit approval. Preserve the P1-Pro Repeater identity when moving from stock to combined firmware.


## 9. Windows one-click log collection

Use the companion utility in `tools/MeshCoreLabCapture/`. The GitHub Actions workflow publishes a self-contained Windows x64 executable as the artifact `MeshCoreLabCapture-win-x64`.

1. Download and extract the artifact; run `MeshCoreLabCapture.exe`.
2. Connect one device at a time with a USB data cable. Select its COM port, device, phase (Vanilla baseline or Combined fork), and scenario.
3. Enter the firmware commit/version if known. The utility defaults to 115200 baud, 8-N-1.
4. Press **Start capture**, run the scenario, then press **Stop + create ZIP**.
5. Upload the generated ZIP from Documents\\MeshCoreLabCaptures for analysis. Keep the original ZIP unchanged.

Each capture includes an exact raw byte stream, a readable timestamped rendering, a JSON manifest, and SHA-256 checksums. Timestamps are host receive-chunk timestamps, not per-packet or per-event timestamps. The raw binary is authoritative; the text rendering is a convenience.

Capture each device/scenario separately and use the same labels in baseline and combined phases. The utility is passive: it does not flash firmware, send serial commands, change radio settings or transmit RF. It cannot manufacture serial diagnostics that a firmware build does not emit. In particular, current ThinkNode M5 companion firmware may provide little or no useful serial debug output; use official-app evidence for client-visible behavior and label missing serial evidence honestly.

Never include private keys, QR codes containing secrets, admin passwords or unredacted contact databases in shared evidence. See `tools/MeshCoreLabCapture/README.md` for details.
