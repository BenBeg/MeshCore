# Stock MeshCore interoperability contract

Status: required design and release gate for the SenseCAP Repeater + Room hybrid.

## User-facing compatibility promise

This firmware is a MeshCore Repeater first, with an additional standard MeshCore Room Server identity and service. It is not a new network protocol and does not require the MeshCore community to install this fork.

Unmodified MeshCore repeaters, companion radios and clients must continue to exchange ordinary MeshCore traffic through the hybrid node. Users who do not use the Room feature should be able to ignore it. A client must already implement the standard MeshCore Room feature to use Room functions; no custom client firmware or fork-specific packet format is intended.

Compatibility is a release requirement, not something inferred solely from a successful build.

## Protocol invariants

1. Preserve the upstream Repeater identity and existing identity file (`_main.id`). Never replace it with the Room identity.
2. Preserve the upstream Repeater packet formats, cryptographic operations, discovery behavior, forwarding rules, route/path handling, duplicate suppression, ACK behavior and CLI/phone protocol.
3. Keep the Repeater as the primary application and the only `mesh::Mesh` / Dispatcher / radio scheduler instance.
4. The Room service uses the standard MeshCore Room discovery and client packet formats. It must not require a new packet type or a modified generic Repeater.
5. Advertise the Repeater using `ADV_TYPE_REPEATER` signed by the existing Repeater identity. Advertise Room separately using `ADV_TYPE_ROOM` signed by the Room identity. Never swap the active receive identity.
6. Keep flood forwarding under the Repeater identity. A single physical repeater must not alternate the identity appended to ordinary flood paths.
7. Route a packet to exactly one local service only after destination matching and successful authentication with that service's identity/ACL. A short-hash collision must not cause cross-service delivery or double dispatch.
8. Room traffic must use the shared packet pool and queue, remain lower priority than all Repeater forwarding/control traffic, and be bounded so it cannot consume the Repeater's reserved capacity.
9. Room storage, ACL, identity or service-startup failure must degrade to Repeater-only operation. It must not alter the Repeater identity, preferences, contacts, or forwarding state.
10. Keep the selected radio profile consistent between this node and its intended lab peers: 910.525 MHz, SF7, 62.5 kHz bandwidth, CR5. Radio-profile consistency is required for RF communication; it is not a protocol extension.

## Expected behavior by peer type

| Peer | Expected behavior |
|---|---|
| Unmodified MeshCore Repeater | Forwards ordinary MeshCore traffic through the hybrid node using the normal Repeater path and identity |
| Unmodified MeshCore companion radio/client | Discovers and uses the Repeater normally; does not need Room support to use ordinary mesh functions |
| Stock MeshCore client with standard Room support | Can discover and use the separately advertised Room service using the existing Room protocol |
| Client without Room support | Ignores or does not expose the Room service; ordinary Repeater connectivity remains available |

The exact visibility of a second advertised identity depends on the stock app's normal discovery and contact model. That must be checked with official clients during the separately authorized interoperability session; it must not be assumed from source inspection.

## Required automated verification

- Keep the unmodified upstream Repeater build in the CI matrix as a baseline.
- Build the combined SenseCAP target and the stock companion-radio targets on every relevant change.
- Test that Repeater TX priorities always outrank Room TX priorities, including maximum-depth flood forwarding.
- Test identity selection for Repeater-only packets, Room-only packets, mismatched destinations and colliding short identity hashes.
- Native `test_identity_dispatch_core` exercises the same allocation-free selector used by both encrypted peer and anonymous-login receive paths: colliding one-byte destination hashes, authentication fallback, null/mismatched candidates, no-authentication rejection and stop-after-first-success. Its authenticator is simulated; this is selector-control-flow coverage, not a full cryptographic packet integration test.
- Test that a packet authenticated for one identity is never dispatched to the other service and is never dispatched twice.
- Test that Room queue saturation cannot consume the Repeater's reserved packet buffers.
- Test Room startup/storage failure leaves the ordinary Repeater path active.
- Keep standard packet-format fixtures and expected discovery/advertisement types under test when the upstream protocol implementation changes.

## Physical interoperability evidence (not yet performed)

When separately authorized, use unmodified stock MeshCore peers to verify:

1. Stock peer discovers the hybrid node's Repeater identity.
2. Stock peer sends ordinary direct traffic through it and receives a response.
3. A second stock repeater forwards ordinary traffic through it without path/identity regression.
4. Stock Room-capable client discovers the Room identity and completes standard Room login, post, ACK and synchronization.
5. Room traffic and ordinary Repeater traffic run concurrently without Repeater starvation.
6. Disable/fail the Room service and confirm ordinary Repeater operation remains available.

No RF transmission, firmware flashing or physical test is authorized by this document. Source/build tests do not substitute for the physical evidence above.
