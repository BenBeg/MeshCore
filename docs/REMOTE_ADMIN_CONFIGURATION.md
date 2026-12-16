# SenseCAP P1-Pro remote administration

This document records the remote configuration surface for the combined Repeater + Room Server firmware. It uses the existing MeshCore remote administrator command path; it does not add a new BLE service or require an official-app modification.

## Access model

1. Connect the official MeshCore app to a ThinkNode M5 running Companion firmware over BLE.
2. Use the app's existing remote administration flow to reach the P1-Pro over LoRa.
3. Authenticate separately against the P1-Pro Repeater identity and the Room Server identity. The two identities have independent administrator credentials and ACLs.
4. Commands are sent through the authenticated role's existing CLI handler. Do not route Room settings through the Repeater preferences object.

BLE is only the phone-to-M5 link. The P1-Pro is administered remotely over LoRa.

## Repeater settings

The existing CommonCLI remote `get`/`set` commands expose these settings (among other standard Repeater options):

| Setting | Read | Write | Notes |
|---|---|---|---|
| Node name | `get name` | `set name <name>` | Existing name validation |
| Forwarding | `get repeat` | `set repeat on|off` | |
| Local advert interval | `get advert.interval` | `set advert.interval <minutes>` | Remote setter enforces 60–240 minutes, or 0 |
| Flood advert interval | `get flood.advert.interval` | `set flood.advert.interval <hours>` | 0 or 3–168 hours |
| Power saving | `get powersaving` | `set powersaving on|off` | Exact-token validation; persistence failure restores the previous in-memory value |
| Latitude / longitude | `get lat`, `get lon` | `set lat <value>`, `set lon <value>` | |
| Flood limits | `get flood.max`, `get flood.max.unscoped`, `get flood.max.advert` | Corresponding `set` commands | Existing limits |
| Loop detection | `get loop.detect` | `set loop.detect off|minimal|moderate|strict` | |
| Owner information | `get owner.info` | `set owner.info <text>` | Use `|` for line breaks |
| Radio profile | `get radio` / `get freq` | `set radio`, `tempradio`, and `set freq` are local USB-serial only | Remote profile writes are rejected. Keep 910.525 MHz / SF7 / 62.5 kHz / CR5 fixed. |
| Repeater administrator password | Never reveal | `password <new-password>` | Validates 1–15 printable non-space ASCII characters; save failure restores prior value; replies never echo the secret. |
| Repeater identity private key | Public key: `get public.key` | `set prv.key <private-key>` is local USB-serial only | Remote rekey attempts are rejected; preserve existing identity. |

Repeater commands are dispatched through the upstream CommonCLI and remain bound to Repeater preferences and identity. Commands that change the radio profile or Repeater identity key are restricted to local USB serial. A `room.post` command sent through the Repeater identity is also rejected; submit Room commands through the Room identity. The Room command handler is deliberately isolated: it does not fall through to the Repeater CommonCLI. Unknown Room commands return `Unknown Room command`.

## Room Server settings

Authenticate to the separate Room Server identity before using Room commands.

| Setting | Read | Write |
|---|---|---|
| Room administrator password | `get status` reports configured / not set only | `password <new-password>` |
| Room guest password | `get guest.password` reports configured / not set only; `get status` reports configured state | `set guest.password <password>`; use `none` to clear |
| Password-free read-only guest access | `get allow.read.only` | `set allow.read.only on|off` |
| Room ACL | Existing role-specific `setperm <pubkey> <permissions>` | Same command |

Room credentials and ACLs must remain independent of Repeater credentials and ACLs. Failed persistence must roll back live settings. Never return passwords in a remote response.

## Required follow-up implementation

- The pure remote-admin helper tests cover exact `on|off` parsing, printable-password validation and credential-state redaction. End-to-end handler isolation and persistence rollback still require CI and code-path review.
- Continue auditing role-specific dispatch and test that Room-admin commands cannot mutate Repeater preferences or identity.
- Keep radio frequency/profile, identity rekeying, filesystem erase/format, raw diagnostic controls and USB-only provisioning operations unavailable remotely.
- Confirm exact official-app navigation and command routing during the operator lab; do not claim app-level validation from source inspection alone.
- Keep the pull request draft/open. Do not flash hardware or perform RF tests as part of this change.


## USB serial configuration

The custom interactive USB configuration menu has been removed. USB serial configuration now follows the upstream MeshCore CLI behavior; no separate `menu`, staged settings editor, or USB-only Repeater/Room configuration workflow is provided. USB-only diagnostics remain separate and are not remotely dispatched.

Remote administration is the intended configuration path. Source routing now handles Room-admin CLI commands separately from Repeater CommonCLI; official-app navigation and end-to-end over-the-air command behavior still require operator lab confirmation.


## Repeater credential and power-saving behavior

- `get guest.password` now returns only `configured` / `not set`; it never returns the credential value.
- Authenticated Repeater `get powersaving` and `set powersaving on|off` are available through CommonCLI. The setter accepts only the exact tokens `on` and `off`; on persistence failure it restores the prior in-memory value and reports an error.
- These changes use the existing NodePrefs persistence path. They do not alter the radio profile or power-management hardware implementation.


## Credential safety

Repeater administrator and guest password setters validate printable non-space ASCII input and restore the previous value if preference persistence fails. Password-setting replies contain only a success/error status. The Repeater guest-password getter reports configured-state only. Room password commands follow the same no-secret-in-reply rule.
