# SenseCAP P1-Pro Remote Administration & Command Matrix

This document records the complete command and settings surface for the combined SenseCAP P1-Pro Repeater + Room Server firmware (`examples/simple_repeater/MyMesh.cpp`, `src/helpers/CommonCLI.cpp`, `src/helpers/CommonRadioPrefs.cpp`, `src/helpers/RemoteAdminCore.h`). Remote administration uses the existing MeshCore encrypted administrator channel over LoRa (`PAYLOAD_TYPE_TXT_MSG` with `TXT_TYPE_CLI_DATA` / `TXT_TYPE_CLI_COMMAND`, plus `PAYLOAD_TYPE_REQ` binary requests); it does not add a BLE service or modify the official companion app.

## Access model & dispatch isolation

1. Connect the official MeshCore app to a ThinkNode M5 running BLE Companion firmware (`ThinkNode_M5_companion_radio_ble`).
2. Reach the P1-Pro over LoRa using the app's standard remote administration flow.
3. Authenticate separately against the **Repeater** identity (`_main.id`, `/s_contacts`) and the **Room Server** identity (`_room.id`, `/room_contacts`).
4. Packet decryption (`Mesh::onRecvPacket`) authenticates each candidate local identity and dispatches only the matching service (`onPeerDataRecv` vs. `onRoomPeerDataRecv`).
5. Remote CLI packets with `sender_timestamp == 0` are rejected (`isRemoteCommandTimestampValid`), reserving timestamp `0` exclusively for local USB serial / Ethernet CLI input.
6. Room CLI commands (`handleRoomCommand`) never fall through to Repeater `CommonCLI`; unsupported Room commands fail closed with `Unknown Room command`. Both Repeater and Room CLI handlers reflect an optional `XX|` companion command prefix.

BLE is only the phone-to-M5 link. P1-Pro administration travels over LoRa.

---

## Repeater command & settings matrix (`MyMesh::handleCommand` + `CommonCLI` + `CommonRadioPrefs`)

Authenticated remote access requires `client->isAdmin()` on `/s_contacts` and `sender_timestamp != 0`. Local USB serial (`sender_timestamp == 0`) bypasses remote-only restrictions.

### Identity, credentials, and ACL

| Command | Remote Admin | Local USB | Validation & Persistence | Secrets in Reply | Notes |
|---|---|---|---|---|---|
| `password <new>` | Write | Write | 1–15 printable non-space ASCII (`isValidPassword`); `savePrefsNow()`, restores prior password on save failure | Never | Changes Repeater admin password only |
| `get guest.password` | Read | Read | Reports `> configured` or `> not set` (`credentialState`) | Redacted | Never reveals Repeater guest password |
| `set guest.password <pw>` | Write | Write | 1–15 printable non-space ASCII; `savePrefsNow()`, restores prior password on save failure | Never | Repeater guest login credential (`_prefs.guest_password`) |
| `get public.key` | Read | Read | Hex-encoded Repeater public key | Public only | Safe |
| `get prv.key` | **Rejected** | Read | `sender_timestamp == 0` required | Local USB only | Never exposed over RF |
| `set prv.key <hex>` | **Rejected** | Write | `isLocalConsoleOnlyCommand` blocks when `sender_timestamp != 0`; validates key | Local USB only | Preserves Repeater identity remotely |
| `setperm <hex> <perms>` | Write | Write | Applies permissions to Repeater `acl` (`_fs`); deferred ACL save (`LAZY_CONTACTS_WRITE_DELAY`) | None | Separate from Room ACL |
| `get acl` | **Rejected** | Read | `sender_timestamp == 0` required; prints to `Serial` | Local USB only | Never sent over RF |

### Radio profile & RF tunables

| Command | Remote Admin | Local USB | Validation & Persistence | Notes |
|---|---|---|---|---|
| `get radio` / `get freq` | Read | Read | Formats current `freq,bw,sf,cr` / `freq` | Safe read-only diagnostic |
| `set radio <f>,<bw>,<sf>,<cr>` | **Rejected** | Write | Blocked remotely by `isLocalConsoleOnlyCommand` | Prevents remote off-frequency lockout; keep `910.525,62.5,7,5` |
| `set freq <f>` | **Rejected** | Write | Blocked remotely by `isLocalConsoleOnlyCommand` | Prevents remote off-frequency lockout |
| `tempradio <f> <bw> <sf> <cr> <m>` | **Rejected** | Write | Blocked remotely by `isLocalConsoleOnlyCommand` | Local temporary RF bench tests only |
| `get/set tx` | Read / Write | Read / Write | Integer TX power dBm; `savePrefs()` | Standard MeshCore remote RF power control |
| `get/set af`, `get/set dutycycle` | Read / Write | Read / Write | `af` 0–9 (`dutycycle` 1–100%); `savePrefs()` | Standard MeshCore airtime budget control |
| `get/set cad` | Read / Write | Read / Write | `on` / `off` (`memcmp` in `CommonRadioPrefs`); `savePrefs()` | Standard CAD toggle |
| `get/set radio.rxgain` | Read / Write | Read / Write | `on` / `off`; applies via `radio_driver.setRxBoostedGainMode`; `savePrefs()` | Standard RX boost toggle |
| `get/set int.thresh` | Read / Write | Read / Write | Integer interference threshold; `savePrefs()` | Standard interference threshold |
| `get/set rxdelay` | Read / Write | Read / Write | Float 0–20; `savePrefs()` | Standard RX delay base |
| `get/set agc.reset.interval` | Read / Write | Read / Write | Clamped 0–1020 s (4 s steps); `savePrefs()` | Standard AGC reset |
| `get/set path.hash.mode` | Read / Write | Read / Write | 0, 1, or 2; `savePrefs()` | Standard path-hash width |
| `get/set multi.acks` | Read / Write | Read / Write | Integer; `savePrefs()` | Standard extra ACK setting |
| `get/set txdelay`, `get/set direct.txdelay` | Read / Write | Read / Write | Float 0–2.0; `savePrefs()` | Standard TX delay factors |

### Repeater forwarding, adverts, identity metadata, and power

| Command | Remote Admin | Local USB | Validation & Persistence | Notes |
|---|---|---|---|---|
| `get/set name` | Read / Write | Read / Write | `isValidName` character filter; `savePrefs()` | Node advert name (Room appends ` Room` at advert time) |
| `get/set repeat` | Read / Write | Read / Write | Exact `on` / `off` (`parseOnOff`); `savePrefsNow()`, restores prior `disable_fwd` on save failure | Controls packet forwarding |
| `get/set advert.interval` | Read / Write | Read / Write | Strict uint (`parseUint32Strict`): `0` or `60–240` min; `savePrefsNow()`, restores prior value on save failure | Lab minimum 60 min |
| `get/set flood.advert.interval` | Read / Write | Read / Write | Strict uint (`parseUint32Strict`): `0` or `3–168` hr; `savePrefsNow()`, restores prior value on save failure | Periodic flood advert |
| `get/set powersaving`, `powersaving [on\|off]` | Read / Write | Read / Write | Exact `on` / `off` (`parseOnOff`); `savePrefsNow()`, restores prior value on save failure | Immediate on nRF52 |
| `get/set lat`, `get/set lon` | Read / Write | Read / Write | `atof`; `savePrefs()` | Coordinates |
| `get/set flood.max`, `.unscoped`, `.advert` | Read / Write | Read / Write | `0–64`; `savePrefs()` | Hop limits |
| `get/set loop.detect` | Read / Write | Read / Write | `off\|minimal\|moderate\|strict`; `savePrefs()` | Flood loop filter |
| `get/set owner.info` | Read / Write | Read / Write | `\|` translated to `\n`; `savePrefs()` | Owner metadata |
| `get/set allow.read.only` | **Rejected** | **Rejected** | Returns `Error : Please set on the Room Server` when `ROOM_EXTRA_FS` is enabled | None | Room-exclusive setting |
| `get role`, `get bootloader.ver`, `ver`, `board`, `power`, `get pwrmgt.*`, `get/set adc.multiplier` | Read (+`adc.multiplier` Write) | Same | Read-only status except `adc.multiplier`; `savePrefs()` | Standard diagnostics |
| `advert`, `advert.zerohop`, `discover.neighbors`, `neighbors`, `neighbor.remove`, `clock`, `clock sync`, `time`, `region ...`, `gps ...`, `sensor ...`, `clear stats`, `log start/stop/erase` | Allowed | Allowed | Upstream `CommonCLI` behavior | Standard Repeater operations |
| `reboot`, `clkreboot`, `poweroff`, `shutdown`, `start ota` | Allowed | Allowed | Upstream `CommonCLI` power/OTA actions | Use with care over RF |
| `room.post ...` | **Rejected** | Allowed (local queue) | Blocked remotely on Repeater identity (`Error : Please set on the Room Server`) | Must target Room identity remotely |
| `room.format confirm` | **Rejected** | Write | `sender_timestamp == 0` and exact `confirm` token required; `isLocalConsoleOnlyCommand` blocks remotely | Formats **only** `RoomExtraFS` (`0xD4000–0xED000`); preserves `InternalFS` (`_main.id`, `/prefs.json`); reboot required |
| `erase` | **Rejected** | Write | `sender_timestamp == 0` required | Formats `InternalFS` (+ `RoomExtraFS` if enabled) |
| `log`, `stats-packets`, `stats-radio`, `stats-core` | **Rejected** | Read | `sender_timestamp == 0` required | Local serial telemetry/log dump |
| `diag <on\|off\|level\|filter\|status\|history\|clear>` | **Rejected** | Read / Write | Dispatched in `main.cpp` before `handleCommand`; never network-dispatched | USB serial diagnostics only |

---

## Room Server command & settings matrix (`MyMesh::handleRoomCommand` + `onRoomPeerDataRecv`)

Authenticated remote access requires `client->isAdmin()` on `/room_contacts` and `sender_timestamp != 0`. Non-admin `TXT_TYPE_CLI_DATA` / `TXT_TYPE_CLI_COMMAND` packets update `last_timestamp` and receive no reply and no ACK.

| Command | Remote Admin | Local USB | Validation & Persistence | Secrets in Reply | Notes |
|---|---|---|---|---|---|
| `password <new>` | Write | Write (if local) | 1–15 printable non-space ASCII (`roomPasswordIsValid`); `saveRoomSettings()` (`.tmp` verify + `.bak` + final verify), rolls back `room_prefs` on failure; replies `OK` | Never | Changes Room admin password only |
| `set guest.password <pw\|none>` | Write | N/A | `none` clears; otherwise 1–15 printable non-space ASCII; `saveRoomSettings()` with rollback; replies `OK` | Never | Changes Room guest password only; unset password never matches empty login |
| `get guest.password` | Read | N/A | Reports `> configured` or `> not set` (`credentialState`) | Redacted | Never reveals Room guest password |
| `set allow.read.only on\|off` | Write | N/A | Exact `on` / `off` (`parseOnOff`); `saveRoomSettings()` with rollback; replies `OK` | None | Controls unauthenticated read-only Room login (`PERM_ACL_GUEST`) |
| `get allow.read.only` | Read | N/A | Reports `> on` or `> off` | None | |
| `get status` / `status` | Read | N/A | Reports Room ready/disabled, settings ready/unavailable, admin/guest `configured`\|`not set`, read-only `on`\|`off` | Redacted | Safe summary |
| `get name`, `set name <name>`, `get public.key`, `get role` | Read / Write (`name`) | N/A | `set name` validates `isValidNodeName`, saves `room_prefs.room_name` via `saveRoomSettings()` with rollback, replies `OK`; `get name` defaults to `<node_name> Room` until set | Public only | Independent Room advert/display name |
| `get radio`, `get freq`, `get tx`, `get af`, `get dutycycle`, `get int.thresh`, `get cad`, `get radio.rxgain`, `get rxdelay`, `get agc.reset.interval`, `get path.hash.mode`, `get multi.acks`, `get txdelay`, `get direct.txdelay`, `get lat`, `get lon`, `get owner.info`, `get advert.interval`, `get flood.advert.interval`, `get repeat`, `get loop.detect`, `get powersaving`, `get bootloader.ver`, `ver`, `board`, `power`, `clock` | Read | N/A | Read-only queries delegated to `CommonCLI` | None | Supports app Remote Management Refresh without mutating Repeater state |
| `advert`, `advert.zerohop` | Op | N/A | Sends Room flood / zero-hop advert via `sendRoomSelfAdvertisement` | None | Room identity only |
| `clock sync`, `time <epoch>`, `reboot` | Op | N/A | Syncs shared RTC / reboots device | None | Authenticated Room Admin only |
| `set lat <v>`, `set lon <v>`, `set advert.interval <m>`, `set flood.advert.interval <h>` | Write | N/A | Updates shared physical coordinates / advert timers (strict uint32 + rollback on advert intervals) | None | Shared device schedule & location |
| `setperm <hex> <perms>` | Write | N/A | Hex pubkey + strict uint `0–255` (`parseUint32Strict`); updates `room_acl` (`room_dirty_contacts_expiry`) | None | Separate from Repeater ACL |
| `room.post <msg>` | Write (Admin) | Via Repeater CLI | Word-boundary checked (`room.post` + space); queued into `room_pending_posts`, committed & verified in `roomLoop()` | None | Non-admin read/write clients post via `TXT_TYPE_PLAIN` |
| Repeater-only mutators & controls (`set owner.info`, `set repeat`, `set flood.max*`, `set loop.detect`, `set powersaving`, `powersaving`, `set adc.multiplier`, `set tx`, `set af`, `set dutycycle`, `set cad`, `set radio.rxgain`, `set int.thresh`, `set rxdelay`, `set agc.reset.interval`, `set path.hash.mode`, `set multi.acks`, `set txdelay`, `set direct.txdelay`, `neighbors`, `discover.neighbors`, `region`, `gps`, `sensor`, `log start/stop/erase`, `clear stats`, `poweroff`, `shutdown`, `clkreboot`, `start ota`) | **Rejected** | N/A | Returns `Error: please set on Repeater` (`RoomCliCommand::RepeaterOnly`) | None | Must be configured on Repeater identity |
| Local-only commands (`set radio`, `set freq`, `tempradio`, `set prv.key`, `get prv.key`, `get acl`, `erase`, `room.format`, `log`, `stats-*`, `diag ...`) | **Rejected** | N/A | Returns `Error: command is available only through local USB serial` (`RoomCliCommand::LocalOnly`) | None | Local USB serial only |
| Any other command | **Rejected** | N/A | Fails closed with `Unknown Room command` (`RoomCliCommand::Unknown`) | None | Never falls through to Repeater `CommonCLI` |

### Room binary requests & plain post durability
- `PAYLOAD_TYPE_REQ` (`handleRoomRequest`): `0x01` stats, `0x03` telemetry (external sensor mask zeroed for `PERM_ACL_GUEST`), `0x05` admin-only access list (`sender->isAdmin()`), `0x02` direct keep-alive/sync (`sync_since` update).
- `TXT_TYPE_PLAIN` posts (`onRoomPeerDataRecv` + `processRoomPostQueue`): non-guest posts (including equal-timestamp retries) enter `room_pending_posts`; `processRoomPostQueue()` commits to the two-slot Room journal and verifies readback before updating `client->last_timestamp` and sending an ACK. Equal-timestamp retries are acknowledged only if a matching committed post exists in retained Room history (`committed_match > 0`), preventing false ACKs if a timestamp was previously used by login or CLI.

## USB serial configuration

The custom interactive USB configuration menu was removed. USB serial configuration follows the upstream MeshCore CLI behavior; USB-only `diag` commands remain separate and are never remotely dispatched.

## Remaining lab validation

- Pure native tests (`test_remote_admin_core`) verify `parseOnOff`, `parseUint32Strict`, `isValidPassword`, `isRemoteCommandTimestampValid`, `isLocalConsoleOnlyCommand`, `stripCompanionPrefix`, `classifyRoomCliCommand` isolation, and `credentialState` redaction.
- Over-the-air official MeshCore app navigation, dual-identity remote admin routing, and on-device save-failure recovery still require operator lab confirmation.
