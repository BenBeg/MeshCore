# Three-Device Repeater + Room Server Lab Protocol

**Current status (2026-12-15):** software build/test/artifact verification passed on `f01eecd1883d122747901595f7f01d4c2e81a2bb` in [PR Build Check #460](https://github.com/BenBeg/MeshCore/actions/runs/49709057964) (**21/21 jobs**), with all 8 artifacts downloaded and SHA-256 verified against `BUILD-INFO.txt` in `C:\Dev\artifacts\ci-49709057964\`. Local M5 backup packages (`M5-A_20261214_230903` and `M5-B_20261214_231609`, each containing a 4,194,304-byte `full-flash.bin`, `meshtastic-config.yaml`, and `SHA256.txt`) have been verified on disk without inspecting secrets. The exact installed M5 MeshCore image variant (`ThinkNode_M5_companion_radio_ble` vs USB-only companion), BLE discovery, P1-Pro flashing, and all RF/physical tests remain unverified. See [CODEX_HANDOFF.md](../CODEX_HANDOFF.md) for the single current project checkpoint.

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

The exact-source diagnostic image is built by the opt-in PlatformIO environment `SenseCap_Solar_repeater_resource_audit` with `RESOURCE_AUDIT=1`. Obtain the `sensecap-fork-resource-reports` artifact from the current exact-head PR Build Check run linked in [CODEX_HANDOFF.md](../CODEX_HANDOFF.md) (Section 12 lists the latest verified run). This is a diagnostic image, not production firmware.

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
- The user reports that both M5 pre-flash backups completed and both devices now boot a recent vanilla MeshCore image. Confirm locally that the separate backup folders contain the expected config, full-flash dump, hashes, and file sizes; do not ask the user to repeat a successful backup without cause. Confirm the installed image is the BLE Companion target before app discovery. The P1-Pro original backup was previously reported to exist but is not independently verified here; verify its files, hashes, board match, and recovery procedure before any P1 flash. Preserve P1 InternalFS/ExtraFS and the Repeater identity when moving from stock to combined firmware.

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

### Verified software checkpoint

- Exact-head CI: [PR Build Check #460](https://github.com/BenBeg/MeshCore/actions/runs/49709057964) passed **21/21 jobs** on `f01eecd1883d122747901595f7f01d4c2e81a2bb`: 17 firmware targets, native tests, stock and fork SenseCAP resource audits, vanilla M5 companion, and host benchmarks. All 8 artifacts were downloaded to `C:\Dev\artifacts\ci-49709057964\` and every firmware payload SHA-256 was verified locally against `BUILD-INFO.txt`:
  - `SenseCAP-P1-Pro-combined-repeater-room` ([16959536141](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16959536141)): `firmware.bin` 397,816 B (`91e45dde541d7ebcc77c49633845b0d7180d7a62564e2ecdf2735633eaead1c4`), `firmware.uf2` 795,648 B (`92e0f3ccf89e7ffc594a2564a3e811e3aaca991a9f2d7ee56c4dc23681c33be9`).
  - `SenseCAP-P1-Pro-vanilla-repeater` ([16959002389](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16959002389), pinned upstream `75b04ef0`): `firmware.bin` 365,396 B (`3c92d957dc3c71cbab6561d8d3c82c20a9efa54d6a9f5b0fd49c4e4c092c4168`), `firmware.uf2` 731,136 B (`ac04138a5fb2433947055f3ecce16250a499d58470d6bc4677dc0fe3e73158e3`).
  - `ThinkNode-M5-vanilla-companion` ([16958382846](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16958382846), pinned upstream `75b04ef0`): `firmware-merged.bin` 1,299,216 B (`22bab0b29fc54ed22c914add32c7e7e840ec7b5e92855b06d68e1dfb73e2531c`).
  - `ThinkNode-M5-standard-companion` ([16957299902](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16957299902)): `firmware-merged.bin` 1,301,008 B (`e737c35b97673650b42952d5276f17992e704f37fca2f166ca4ae9778812e006`) — differs from vanilla (+1,792 B) due to fork `Mesh` updates; use `ThinkNode-M5-vanilla-companion` in both acceptance phases.
  - `ThinkNode-M5-diagnostic-companion` ([16958991009](https://github.com/BenBeg/MeshCore/actions/runs/49709057964/artifacts/16958991009)): `firmware-merged.bin` 1,310,640 B (`46f2f662f19b84ca291ecd9a3639c179e3167f5c52b76960fc37e8c3be9173ab`).
  - Reports & benchmarks: `sensecap-fork-resource-reports` (`16957904371`), `sensecap-stock-repeater-resource-report` (`16959271539`), `MeshCore-host-benchmarks` (`16957763589`).
- Combined production SenseCAP ELF/BIN (`#460`): RAM `.data+.bss` **48,532 / 235,520 B** (`.bss` 46,668 B, `.heap` reserve 186,988 B), BIN **397,816 / 708,608 B**. Diagnostic: RAM **49,164 / 235,520 B**, BIN **401,256 / 708,608 B**.
- Local M5 backup verification (file presence, sizes, and SHA-256 manifests only; YAML/bin contents not read):
  - `C:\Dev\MeshCoreBackups\M5-A_20261214_230903\full-flash.bin` (4,194,304 B, SHA-256 `E67F322D2D288812FE74B4615CF9491AF51E8EF5D7BA2A0A4E571938E8C568F0`) + `meshtastic-config.yaml` (1,442 B).
  - `C:\Dev\MeshCoreBackups\M5-B_20261214_231609\full-flash.bin` (4,194,304 B, SHA-256 `97C2A60E89A4C921495D3133F477B589FCB1D6B7EFCEB564234716ADBDF289CD`) + `meshtastic-config.yaml` (1,466 B).

### Physical status and next operator gate

No physical or RF test result has been confirmed. User-reported M5 flash/boot progress is not independent verification of the target variant (`ThinkNode_M5_companion_radio_ble` vs USB-only companion). Confirm BLE discovery on both M5s using the vanilla BLE companion target before proceeding.

Before any P1-Pro flash, verify the P1-Pro original-firmware recovery backup and the exact-head `BUILD-INFO.txt` target/payload SHA-256 from the latest CI run. Preserve the existing Repeater identity and programmed storage; never erase or format storage as a routine upgrade step.

**Required ExtraFS initialization on previously flashed P1-Pro units:** when upgrading a device that previously ran Meshtastic or stock MeshCore Repeater, `0xD4000–0xED000` contains non-`0xFF` data, so `SafeRoomExtraFS` will fail closed (`WARNING: Room ExtraFS unavailable; Repeater will run without Room service`) while keeping the Repeater running. After flashing the combined firmware, connect over local USB serial (115200 8-N-1) and run `room.format confirm` followed by `reboot` to format **only** `RoomExtraFS` (`0xD4000–0xED000`) while preserving `InternalFS` (`_main.id`, `/prefs.json`, `/s_contacts`).

After first combined boot with Room active, authenticate separately to both Repeater and Room identities and set distinct administrator/guest passwords. Keep the selected radio preset fixed at **910.525 MHz, 62.5 kHz, SF7, CR5** across devices and phases.

Codex must not flash devices or transmit RF. Do not conduct physical power-interruption testing. Stop immediately on the recovery, identity, storage, power, or radio-profile conditions in Section 11.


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
