# SenseCAP Solar Repeater + Room Server Integration

> **Current status & CI checkpoint:** see [Current Project Status and Plan.md](../Current%20Project%20Status%20and%20Plan.md) for the live branch head, PR status, and latest CI run summary. Hardware RF testing is completed on SenseCAP P1-Pro and ready for extended community testing on other boards.

### Multi-device platform support

| MCU Family | Room Storage | Shared Repeater FS? | `room.format confirm` Effect | Verification Status |
|---|---|---|---|---|
| **nRF52840** (`SenseCap_Solar_repeater`, S140 v6/v7 boards) | Dedicated `SafeRoomExtraFS` (`0xD4000–0xED000`) | No (isolated 100 KiB LFS region) | Formats `0xD4000–0xED000` only; leaves `InternalFS` (`_main.id`, `/prefs.json`, `/s_contacts`) untouched | SenseCAP P1-Pro 3-device RF lab validated; other nRF52840 targets CI-compiled and ready for community hardware testing |
| **ESP32 / S3 / C3 / C6 / RP2040 / STM32** | Non-colliding `/room_*` files on `SPIFFS` / `LittleFS` / `InternalFS` | Yes | Removes only the 8 Room files (`/room_prefs.*`, `/room_contacts*`, `/room_posts.*`); leaves Repeater identity, prefs, contacts, and regions untouched | CI-compiled and unit-tested (`clearSharedRoomFiles`); ready for community hardware testing |

### Devices without Combined Room Server (Repeater-Only)

While `157` repeater environments compile cleanly with `-D ROOM_EXTRA_FS=1` and include the combined Room Server, **3 STM32 repeater targets cannot fit the combined firmware** due to `224–256 KiB` flash limits (linking dual-identity dispatch, Room ACL, v2 persistent Room journal, and Room CLI/prefs causes flash region overflow):

- `wio-e5-mini_repeater` (`variants/wio-e5-mini/platformio.ini` — STM32WL `256 KiB` flash; overflowed by ~`3.7 KiB`)
- `LilyGo_T3_STM32_repeater` (`variants/lilygo_t3_stm32/platformio.ini` — STM32 `224 KiB` usable flash; overflowed by ~`12.9 KiB`)
- `LilyGo_T3_STM32_repeater_ina219` (`variants/lilygo_t3_stm32/platformio.ini` — STM32 `224 KiB` usable flash)

These 3 targets omit `-D ROOM_EXTRA_FS=1` and gate out Room Server code via `#if defined(ROOM_EXTRA_FS)` in `examples/simple_repeater/MyMesh.*` so they remain standard Repeater-only builds without flash overflow.


**Bench protocol:** see [Three-Device Lab Protocol](./THREE_DEVICE_LAB_PROTOCOL.md) for the complete stock-versus-combined test plan using one SenseCAP P1-Pro and two vanilla MeshCore ThinkNode M5 clients, including setup, logs, expected behavior and pass/fail scorecard.

Target branch: `feature/sensecap-repeater-room`
Target PlatformIO environment: `SenseCap_Solar_repeater`
Base: upstream-compatible MeshCore `main`

## Stock MeshCore compatibility contract

See [STOCK_MESHCORE_COMPATIBILITY.md](./STOCK_MESHCORE_COMPATIBILITY.md) for the explicit compatibility promise, protocol invariants, peer expectations, automated verification requirements and separately authorized physical interoperability matrix. This is a release gate: ordinary MeshCore operation must remain fully usable by unmodified stock nodes; Room is an optional additive service using the standard Room protocol.

## Objective

Keep the complete upstream Repeater application and add a standard MeshCore Room Server service to it. The combined device must use one SX1262 radio, one Dispatcher, one Mesh transport engine, one packet pool/queue, and the existing Repeater main loop. It must operate without Internet access and remain compatible with unmodified MeshCore clients and repeaters.

## Verified source facts

- The SenseCAP Solar variant defines the SX1262 wrapper and pins in `variants/sensecap_solar/platformio.ini` and `target.h`.
- The two existing target environments compile separate source sets: `examples/simple_repeater/*.cpp` and `examples/simple_room_server/*.cpp`.
- Both application classes derive from `mesh::Mesh`; both instantiate their own `StaticPoolPacketManager` and both call `Mesh::begin/loop`. They cannot simply be linked together.
- `Mesh::onRecvPacket()` currently uses the single public `self_id` for direct destination matching and anonymous login decryption. `routeRecvPacket()` appends `self_id` to flood paths. `createDatagram()` and `createPathReturn()` encode `self_id` as sender.
- `createAdvert(const LocalIdentity&, ...)` already accepts an explicit signing identity.
- The Room implementation has a separate `ClientACL`, and the ACL persistence format is currently hard-coded to `/s_contacts`. Its union contains Room-specific sync/ACK state, so the Room ACL cannot share the Repeater ACL instance.
- The original standalone Room implementation held posts only in a cyclic RAM array (`MAX_UNSYNCED_POSTS`, default 32). This fork replaces that volatile-only history with the dedicated persistent Room journal described below.
- Room responses and sync posts use standard MeshCore payloads (`PAYLOAD_TYPE_TXT_MSG`, `PAYLOAD_TYPE_REQ`, `PAYLOAD_TYPE_RESPONSE`, signed-plain text). No new client packet format is needed.
- Repeater discovery currently responds only as `ADV_TYPE_REPEATER`; combined firmware must also support standard Room discovery as `ADV_TYPE_ROOM`.
- Dispatcher selects one outbound packet by priority from one queue. The shared packet manager therefore provides the correct single radio scheduler, but Room service work must be bounded and use lower priority than Repeater forwarding/control traffic.
- `IdentityStore` stores files as `<dir>/<name>.id`; the Repeater and Room identities are `_main.id` and `_room.id`. On NRF52, `save()` removes the target before opening it for write, so it is not an atomic replacement operation. Boot now verifies first-time identity writes by reading them back, refuses to replace an existing unreadable Repeater identity, and preserves an unreadable Room identity while falling back to Repeater-only mode.

## Room journal format and retry recovery

The Room journal uses format version 2. Each durable post stores both its server publication timestamp and the originating Room client's timestamp. On a sender retry, the deferred commit worker checks retained journal records for the same author and origin timestamp: identical content is treated as an already-committed post and the replay guard can advance without appending a duplicate; different content reusing that timestamp is rejected without an ACK. The origin timestamp is preserved through journal compaction.

Version 1 journals remain readable. Their existing posts are loaded with no origin timestamp, and the next successful compaction rewrites them in version 2. If a legacy journal cannot be validated, normal fail-closed recovery remains in effect; existing files are not silently replaced.

Retry lookup is bounded by the retained Room journal history (default 32 posts). It closes the normal commit-before-ACL-save reboot window while the committed post remains in retained history; it does not claim indefinite deduplication after a post ages out of that history.

## Identity and packet-routing design

1. Preserve the Repeater's existing `_main.id` and its public identity as the primary identity.
2. Load or generate a separate Room keypair in `_room.id`. Never overwrite or repurpose `_main.id`.
3. Keep both identities continuously receive-active. Do not swap `self_id` around callbacks and do not alternate receive identities.
4. Add explicit identity context to the core receive path:
   - For `PAYLOAD_TYPE_PATH/REQ/RESPONSE/TXT_MSG`, test each local destination identity that matches the destination hash; attempt peer lookup and authenticated decryption against that identity's ACL; dispatch only the successfully authenticated service.
   - For `PAYLOAD_TYPE_ANON_REQ`, test each matching local identity and derive/decrypt with that identity. Deliver the authenticated login to that service only.
   - If truncated hashes collide, try each candidate independently and dispatch only the candidate whose MAC/authentication succeeds. Never dispatch one packet twice.
5. Make local packet construction identity-explicit. Room-generated datagrams and path returns use the Room identity; Repeater-generated packets use the Repeater identity. Keep the existing default overloads bound to the Repeater identity for backward compatibility with the Repeater code.
6. Keep flood forwarding identity fixed to the Repeater identity. A single physical relay must append only the Repeater identity to flood paths, not alternate path identities. This is essential to preserve Repeater transport behavior.
7. Keep ACK ownership service-specific. ACK payloads do not encode a destination identity; only the Room service may consume ACKs matching a pending Room push, while unrelated ACKs continue through the Repeater's normal handling.
8. Sign separate standard advertisements using the explicit identity: `ADV_TYPE_REPEATER` and `ADV_TYPE_ROOM`. Alternate advertisement transmissions on a timer, never radio receive identity. Add Room support to node-discovery request/response handling.

## Service composition

- Retain the upstream Repeater `MyMesh` as the single `mesh::Mesh` subclass and retain its full routing, neighbour, rate-limiting, region, bridge, telemetry, power-saving, watchdog and CLI behavior.
- Integrate Room logic as a service owned by the Repeater application, not as a second `mesh::Mesh` instance.
- Keep one shared `NodePrefs`, `CommonCLI`, radio parameter set, region map/default flood scope, and advertisement scheduling source. Do not instantiate two independent preference/CLI stacks that could overwrite the same persisted settings.
- Give Room its own `ClientACL` instance and a distinct persistence file (`/room_contacts`); retain Repeater contacts at `/s_contacts`.
- Refactor the Room application loop into a service tick that does not call `Mesh::loop()`. The Repeater main loop remains the only place that runs Dispatcher/radio processing. Call the Room service tick once per main-loop iteration.
- Bound Room post-push work per tick and enqueue Room-generated packets at a lower priority than direct Repeater forwarding and essential control traffic. Share the same packet pool and queue; never create a second Dispatcher.

## Persistent Room posts

Room posts are stored in a bounded two-slot journal on the dedicated 100 KiB Room ExtraFS. Records carry a versioned header, sequence, timestamp, author key, bounded text and integrity checks. Startup verifies both slots, selects the newest valid generation with wrap-safe ordering, and falls back to the other valid slot if needed. Recovery retains valid records before a damaged/truncated tail. Compaction writes and verifies a replacement generation before switching the active slot; the latest 32 posts are retained for synchronization.

### Receive, commit and ACK ordering

A received non-guest plain-text post is copied into a fixed-capacity queue (two pending entries). The receive callback does not write the filesystem and does not ACK the post at enqueue time. The copied item contains the author, timestamp, bounded text, ACK hash and path-hash size; no pointer to the temporary decrypted receive buffer or packet escapes the callback.

The Repeater dispatcher runs before `roomLoop()`. A queued post is committed only when the radio is back in RX mode and both inbound and outbound packet queues are empty. At most one durable Room storage operation is performed per loop pass. Journal append/compaction is verified by reopening and reading back the record before the sender's replay timestamp is advanced in RAM and its attempt-specific ACK is queued. Replay timestamp changes are marked dirty for prompt persistence through the Room ACL during a subsequent idle storage pass. If the queue is full or storage commit fails, no ACK is sent; storage failures are retried after a five-second delay, allowing the normal client retry path to recover. This defers storage out of the synchronous receive callback, but filesystem operations themselves remain synchronous and can still occupy the main loop during a commit or compaction.

Room ACL persistence is also deferred to an idle storage window and is postponed while a Room post is pending. Room filesystem failures remain isolated from Repeater InternalFS, identity, contacts and preference data.

### Local Room-admin post command

Use `room.post <message>` from the existing Repeater CLI or Room-admin CLI to enqueue a local Room post. The immediate response is `Queued`, not a durable-commit confirmation. The post is appended and verified later by `roomLoop()` during an idle storage window. The command reports an error if the Room service is unavailable, the message is empty, or the bounded queue is full.

### Independent Room authentication settings

Room authentication settings are stored separately from Repeater preferences in `/room_prefs.json` on the dedicated Room ExtraFS. The file contains the Room administrator password, Room guest password and read-only guest-access flag. Repeater credentials and Repeater contacts remain on InternalFS and are not used by Room login.

On first startup after this change, the firmware copies the existing Room access values from the legacy shared preferences into the new Room settings file. It verifies the saved file before enabling Room service. If an existing Room settings file is corrupt and no verified backup can be recovered, Room service is disabled rather than silently replacing credentials. Settings updates use a verified temporary file and backup/restore sequence.

## First-boot, upgrade, and storage-failure matrix (source-verified)

Verified directly against `examples/simple_repeater/main.cpp`, `examples/simple_repeater/MyMesh.cpp`, `src/helpers/RoomFsMountCore.h`, `src/helpers/ClientACL.cpp`, and `src/helpers/RoomJournalCore.h`:

| State / Condition | Repeater Behavior | Room Behavior |
|---|---|---|
| Fresh boot (blank `InternalFS` + erased `RoomExtraFS`) | Generates `_main.id`, saves and read-back verifies via `identitySaveAndVerify`; halts safely on failure (`setup()`). | Generates `_room.id`, saves and read-back verifies; formats `RoomExtraFS` (`0xD4000`, 100 KiB) **only** after `roomFlashRegionIsErased` confirms every byte is `0xFF`; initializes `/room_prefs.json` and empty v2 journal. |
| Upgrade from stock Repeater (`_main.id`, `/prefs.json`, `/s_contacts` already exist; `_room.id` absent) | Preserves existing `_main.id`, `/prefs.json`, `/s_contacts`, and region map unchanged. | Provisions `_room.id` without touching `_main.id`; mounts/formats blank `RoomExtraFS`; performs one-time copy of `_prefs.password`, `_prefs.guest_password`, `_prefs.allow_read_only` into `/room_prefs.json` (verified `.tmp` -> `.bak` -> `.json`). |
| Existing `_main.id` unreadable / corrupt | `identityMayBeProvisioned(false, store.exists("_main"))` returns `false`; logs `FATAL` and halts rather than minting a new keypair over an existing node identity. | Not reached. |
| Existing `_room.id` unreadable / corrupt | Continues normal Repeater startup (`room_service_enabled = false`). | Preserves corrupt `_room.id` file and disables Room service (`Repeater-only` mode). |
| Non-blank `RoomExtraFS` fails to mount | Continues normal Repeater startup (`room_service_enabled = false`). | `SafeRoomExtraFS::begin()` detects non-`0xFF` bytes or flash read error via `roomFlashRegionIsErased`, refuses `formatRegion()`, preserves flash bytes for recovery, and disables Room. |
| `/room_prefs.json` corrupt or missing after interrupted save | Continues normal Repeater startup (`room_service_enabled = false`). | `loadRoomSettings()` falls back to verified `/room_prefs.bak`; if neither validates and either file exists, fails closed and disables Room rather than resetting passwords. |
| `/room_contacts` (Room ACL) corrupt or legacy `/s_contacts` | Repeater `/s_contacts` untouched. | `ClientACL::loadAtomic` verifies magic/version/count/header hash/records/payload hash/EOF on both slots, falls back to older valid generation if second read fails, and blocks legacy fallback if any slot file exists (fail closed). |
| Room journal (`/room_posts.a`/`.b`) v1 upgrade or tail damage | Repeater untouched. | Loads valid v1 records (`ROOM_JOURNAL_LEGACY_VERSION`) and schedules v2 compaction; recovers valid records before a damaged tail; if both slots are unreadable while either file exists, preserves files and disables Room. |

**Mandatory operator ExtraFS initialization on upgraded units:** any SenseCAP P1-Pro that previously ran Meshtastic, stock MeshCore Repeater (which uses the full `0x27000–0xED000` flash layout), or another firmware that wrote non-`0xFF` bytes into `0xD4000–0xED000` will trigger `SafeRoomExtraFS`'s fail-closed guard on first combined boot (`WARNING: Room ExtraFS unavailable; Repeater will run without Room service`). The Repeater remains operational, while Room stays disabled to protect against accidental data loss. To initialize `RoomExtraFS` without touching `InternalFS` (`_main.id`, `/prefs.json`, `/s_contacts`), connect over local USB serial (115200 8-N-1) and run `room.format confirm`, then `reboot`.

**Mandatory operator credential-separation step:** on first combined boot (or upgrade from stock Repeater), `/room_prefs.json` is seeded from `_prefs.password` (which defaults to `"password"` unless changed prior to upgrade) and `_prefs.guest_password`. Because Room and Repeater credentials are independent once `/room_prefs.json` exists, changing the Repeater admin password later does **not** change the Room admin password. Immediately after first combined boot, authenticate separately to both identities and set distinct Repeater and Room administrator (and guest) passwords.

Room-admin CLI commands:
- `password <new-password>` changes only the Room administrator password.
- `set guest.password <new-password>` changes only the Room guest password.
- `set allow.read.only on|off` controls unauthenticated read-only guest access.
- `get guest.password` reports only whether a guest password is configured; it never reveals the secret.
- `get allow.read.only` reports the current read-only access setting.

Passwords use the existing 15-character storage limit and accept printable non-space ASCII only. The Room-admin CLI rejects empty, overlength or invalid values rather than silently truncating them; `set guest.password none` clears the guest password. An unset guest password never matches an empty-password login, preventing an accidental blank-password read/write account. When read-only guest access is enabled, clients without a matching admin or guest password can connect with guest/read-only permissions. When disabled, a valid Room admin or guest password is required. These commands are handled by the Room-admin command path and do not modify Repeater credentials. Failed persistence restores the previous in-memory Room settings.

## Contact-table capacity and administrator protection

The shared `ClientACL` implementation evicts the least-recently-active non-administrator when a contact table is full. It never evicts an administrator. If all entries are administrators, a new login or permission addition is rejected cleanly rather than replacing an administrator or dereferencing a null slot. Four native tests cover the candidate-selection policy.

## Repeater behavior that must remain unchanged

- Full existing flood and direct forwarding, duplicate suppression, route-path handling, retransmit timing, airtime budgeting, CAD and rate limiting.
- Existing Repeater ACL, discovery, neighbour tracking, region/scope filtering, CLI, telemetry, bridge hooks and power management.
- Existing boot order, watchdog servicing, board housekeeping, sensors, RTC and SenseCAP Solar sleep/power-off behavior.
- Repeater identity, existing `_main.id`, and existing client-facing packet formats.

## Design constraints and remaining audit checklist

- Verify current branch head and compare it with upstream `main`; keep all changes on this feature branch.
- Inspect exact SenseCAP Solar InternalFS implementation, partition/available capacity, file write/flush/rename/remove semantics, and the installed Adafruit nRF52 core version. Do not infer usable filesystem size from the linker script alone.
- Inspect all Room methods and identify every use of `self_id`, ACL state, `CommonCLI`, prefs, region/scope, packet send priority and ACK processing before extraction.
- Inspect the full Repeater main loop and `hasPendingWork()` to preserve sleep correctness with Room service work and pending Room posts.
- Confirm standard discovery protocol details and validate whether official clients tolerate two distinct advertised identities from one physical device.
- Keep the selected North American MeshCore interoperability preset consistent across the Repeater and lab clients: 910.525 MHz, SF7, 62.5 kHz bandwidth, CR5.

## Acceptance tests

The detailed execution sequence, device roles, logging/evidence requirements and result sheet are maintained in [THREE_DEVICE_LAB_PROTOCOL.md](./THREE_DEVICE_LAB_PROTOCOL.md). The protocol explicitly separates source/build verification from physical interoperability evidence and does not authorize RF transmission or firmware flashing.

1. Unmodified MeshCore clients discover and connect to the Repeater identity.
2. Existing repeaters forward through the combined device exactly as through the unmodified Repeater.
3. Unmodified MeshCore clients discover and connect to the Room identity.
4. Standard Room login, post submission, reply, ACK and post synchronization work.
5. Both identities receive traffic continuously; no identity swapping or packet loss caused by advert alternation.
6. Repeater forwarding remains under the Repeater identity.
7. Repeater and Room traffic coexist without starving Repeater forwarding/control.
8. ACLs, both identities and Room posts survive normal reboot; power-loss recovery preserves all valid journal records.
9. Deliberately colliding short identity hashes do not cause wrong-service delivery or duplicate dispatch.
10. Corrupt/missing Room storage does not damage Repeater identity, contacts or forwarding.
11. Build both the untouched upstream Repeater baseline and the combined target reproducibly before any device flash.
12. Back up existing device firmware/data and verify a documented recovery path before hardware flashing.

## Implementation progress (2026-11-27)

Implemented on the feature branch:
- Core Mesh now enumerates local identities and tries each matching destination identity; authenticated MAC validation selects the service. Short-hash collisions are tried without duplicate dispatch.
- Packet construction has explicit sender-identity overloads. Existing APIs continue to use the Repeater identity by default.
- The Repeater application loads the existing `_main.id` unchanged and a separate `_room.id`.
- Room and Repeater use independent ACL instances and files. Repeater ACL remains on InternalFS at `/s_contacts`; Room ACL is on the dedicated ExtraFS at `/room_contacts`.
- Both standard advert types are signed by their respective identities; Room discovery responses are supported and Room advertisements are staggered from Repeater advertisements.
- Room login, standard request handling, text posts, ACK handling, CLI replies and post synchronization have been integrated into the Repeater application.
- Room peer-route changes and flood-login route invalidations are now debounced into the independent Room ACL journal; unused route-buffer bytes are zero-normalized before change detection and persistence.
- All Room service transmissions, including ACKs, use queue priority 4, below normal Repeater forwarding/control traffic (priorities 0–3). The shared packet manager and Dispatcher remain the only TX scheduler.
- Room outbound enqueue is capped when the shared queue has four or more packets or fewer than four packet buffers remain free. The SenseCAP target pool is increased from 32 to 36, preserving the Repeater's original 32-buffer capacity while reserving a small bounded allowance for Room traffic.
- Room post storage and Room contacts use the dedicated 100 KiB ExtraFS; Repeater settings, Repeater contacts and both identity files remain on the original InternalFS.
- Room posts use a two-slot LittleFS journal on ExtraFS with per-record checksums, generation selection, bounded compaction at 48 KiB, recovery of valid records before a corrupt/truncated tail, and no ACK until the new post has been written, flushed, closed, reopened and read back with its record checksum and identity fields verified. The service retains the latest 32 posts for client synchronization.
- The SenseCAP Solar Repeater target reserves and mounts the 100 KiB ExtraFS region at `0xD4000`–`0xED000`, using `nrf52840_s140_v7_extrafs.ld`. The existing 28 KiB InternalFS at `0xED000` remains available for the Repeater's existing settings and identities. Room contacts and posts use ExtraFS.
- The SenseCAP Solar target uses the selected MeshCore North American interoperability preset: 910.525 MHz, SF7, 62.5 kHz bandwidth, CR5. Keep this preset consistent across the combined Repeater and lab clients.

Storage source audit:
- Adafruit InternalFS reserves seven 4 KiB pages (28,672 bytes).
- MeshCore's nRF52 ExtraFS configuration reserves 0x19000 bytes (102,400 bytes) at 0xD4000, with 128-byte blocks.
- The pinned CustomLFS 0.2.3 library normally erases/formats its entire region on any mount failure. The SenseCAP firmware now wraps it with SafeRoomExtraFS: mount first; if mounting fails, scan the entire 100 KiB region in 128-byte chunks; format only if every byte is erased (0xFF); if any existing data is present or a read fails, refuse to format and let the Repeater start without Room. The ExtraFS region is excluded from the application image by the alternate linker script.
- The ExtraFS region is a reserved portion of the nRF52840 internal flash. It is not the separate 2 MB onboard flash listed in Seeed's board specification.
- If ExtraFS is nonblank but fails to mount, or the blank-region scan/read fails, the firmware starts as a Repeater only; the Room identity is not receive-active and existing Room storage bytes are not intentionally erased. A completely blank first-use partition is formatted and mounted.
- Atomic Room ACL clearing now writes and verifies a newer empty ACL generation before removing the previous slot, preventing an interrupted clear from selecting an older contact snapshot. Room journal generation comparison is wrap-safe. This isolates Room storage faults from core Repeater availability.
- Each new Room post append now performs a post-close read-back of the final record and verifies its checksum, sequence, timestamp and author before returning success/ACK. This is necessary because the Adafruit LittleFS `File::flush()` and `File::close()` APIs return no status to the caller; a full-length write alone cannot prove the record can be read back.
- The SafeRoomExtraFS wrapper must pass the SenseCAP target build and be verified on hardware with both a blank first-use partition and a deliberately unmountable nonblank test partition before deployment.

## Preliminary SenseCAP resource baseline

The upstream stock SenseCAP Solar Repeater build from the pinned-baseline job in PR Build Check run [46582492302](https://github.com/BenBeg/MeshCore/actions/runs/46582492302) produced:

| Metric | Stock Repeater |
|---|---:|
| Firmware BIN | 365,396 bytes |
| ELF text | 363,536 bytes |
| ELF data | 1,860 bytes |
| ELF BSS (including configured heap region) | 233,660 bytes |
| ELF section `.bss` | 33,016 bytes |
| Configured ELF `.heap` section | 200,644 bytes |

This is the stock baseline only. The combined fork and instrumented resource-audit image did not complete on that run because the shared USB Room settings compile error stopped those builds. Do not infer combined firmware headroom from this baseline; the current branch still needs a successful combined build and matching ELF/BIN report.
