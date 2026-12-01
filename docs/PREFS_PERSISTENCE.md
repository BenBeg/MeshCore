# Repeater NodePrefs persistence

## Scope and compatibility

The Repeater's preferences are the actual `NodePrefs` type declared in
`src/helpers/CommonCLI.h`. Its existing `ConfigSerializer` schema and JSON
field names remain unchanged. The new storage envelope is outside the JSON
payload, so the phone protocol, CLI commands and preference serializer are not
changed. This is distinct from the Companion Radio's separate preferences.

## Slot layout

The primary filesystem stores two snapshots:

- `/prefs.0`
- `/prefs.1`

Each file contains a fixed-size `NodePrefsSlotHeader`, followed by the
existing serialized JSON payload. Header version 1 contains a magic value,
header size, wrap-safe generation number, bounded payload length, FNV-1a
payload checksum and header checksum. The payload is capped at 4096 bytes.
Checksums detect accidental corruption and incomplete writes; they are not
cryptographic authentication.

## Save transaction

A save always targets the inactive slot. It removes only that slot, writes an
invalid placeholder header, serializes the existing NodePrefs JSON through a
short-write-aware stream, flushes and closes the file, then reopens it for an
in-place finalized header update. It finally reopens the complete slot, checks exact file length and both
checksums, and parses the entire JSON payload into a temporary NodePrefs
object. The payload checksum is computed over the exact bytes consumed by the
parser in that same read pass. Only after all checks pass does CommonCLI
advance its active-slot/generation metadata. A failed operation leaves the
previous active snapshot untouched and keeps the preference dirty flag set.

The generic transaction-stage, exact-read and boot-fallback helpers are shared
with native tests. Fault injection covers inactive-slot removal, payload
writing, header finalization and readback validation, including short writes at
every payload/header byte boundary. Tests also cover short legacy reads and
fallback when the newest slot fails its second read.

## Boot and recovery

Boot first validates both bounded headers and their exact file lengths, then
selects the newest generation using wrap-safe serial-number ordering. It
reopens that slot, requires the header to match the initial scan, and verifies
the payload checksum while parsing the complete JSON into a temporary
NodePrefs. If the preferred slot fails its full read/parse, the other
header-valid slot is attempted. No live values are changed until one complete
snapshot passes.

If neither slot validates but either slot file exists, both files are
preserved and the loader does not fall back to an older legacy snapshot. It
leaves the in-memory preferences at safe constructor defaults; no automatic
format, delete or rewrite occurs.

## Legacy migration

If no slot file exists, the loader may migrate the prior `/prefs.json`
serializer format. The legacy file is retained until a new slot has been
written, reopened, checksummed and parsed successfully. The old `/com_prefs` binary format is also retained as a migration source.
Every field and padding range in its documented 295-byte layout is read
completely into a staged NodePrefs. Short reads abort migration before any
live values are published, and fixed-width strings are terminated before
C-string use. The legacy source is removed only after the new slot is verified.

## Remaining verification

CI compilation and native helper tests do not prove that every target
filesystem implements in-place update mode identically. Confirm `r+` or
`FILE_O_READ | FILE_O_WRITE` behavior on each target filesystem, and perform
sacrificial-device power interruption tests before relying on the persistence
path in deployment. No hardware flashing or RF testing is part of this work.


## Latest automated verification

Verified on the exact current firmware source revision
`3fe0ed8b732afbe8060b865171736ac200d8f595`:

- Native unit tests: [run 46569900893](https://github.com/BenBeg/MeshCore/actions/runs/46569900893), **124/124 test cases passed**. The dedicated `NodePrefsSlotCore` suite passed **11/11**; native job wall time was approximately **1m19s**.
- Full firmware matrix/resource audit: [run 46569900920](https://github.com/BenBeg/MeshCore/actions/runs/46569900920), **18/18 jobs succeeded** in approximately **4m15s**: all 16 firmware targets plus both resource-audit jobs.
- Both current-head resource archives were downloaded and inspected. The combined production image is **394,744 bytes**; static data+BSS is **48,556 bytes**; linker heap reserve is **186,964 bytes**; configured application flash headroom is **313,864 bytes**. The diagnostic image is **396,456 bytes**. Detailed measurements and stack-frame estimates are in [RESOURCE_AUDIT.md](./RESOURCE_AUDIT.md).
- Requested historical run [46561164059](https://github.com/BenBeg/MeshCore/actions/runs/46561164059) passed 18/18, but its artifacts identify older source revision `107c781291c9e5f72e4e217cfd6d27cdb35266c8`; it is not current-head verification.
- No hardware flashing, RF transmission/testing or physical power-interruption test was performed. The source-level LittleFS update-mode audit is not a substitute for sacrificial-device power-cut and reboot-recovery testing.

## JSON root validation and bounded legacy input

The existing `ConfigSerializer::loadSerial` parser treats end-of-stream before
its first token as a successful empty parse. That behavior is left unchanged
for compatibility. The CommonCLI persistence wrapper now requires the first
non-whitespace byte of a slot payload or legacy `/prefs.json` to be `{` and
rewinds the stream before the normal parser/checksum pass. Legacy JSON is also
capped at the same 4096-byte maximum as a new slot. This prevents an empty or
whitespace-only file left by an interrupted old single-file save from being
mistaken for a valid all-default configuration and then migrated/deleted.

The prefix check is a small production-shared helper with native tests for
leading JSON whitespace, a nonzero stream offset, empty input, whitespace-only
input and non-object roots.

## SenseCAP filesystem source audit

The pinned SenseCAP nRF52 framework is
`meshcore-dev/Adafruit_nRF52_Arduino` commit
`d541301665b40959682252911e57b11df3ee651a`. Its
`libraries/Adafruit_LittleFS/src/Adafruit_LittleFS_File.cpp` implementation
maps `FILE_O_WRITE` to `LFS_O_RDWR | LFS_O_CREAT` without
`LFS_O_TRUNC`; opening in that mode initially seeks to EOF, and
`File::seek(0)` uses `LFS_SEEK_SET`. The header-update path therefore opens
the existing file without truncating it, explicitly seeks to byte zero, and
rewrites only the fixed header while retaining the payload. In this API
`FILE_O_READ` is zero and `FILE_O_WRITE` is one, so
`FILE_O_READ | FILE_O_WRITE` selects the same read/write mode.

The pinned File API's `flush()` and `close()` return no status, which is why
the implementation does not treat either call as proof of durability: it
reopens the completed slot and validates the complete header, exact file size,
JSON parse and payload checksum. This is a source-level confirmation of the
in-place update semantics, not a substitute for sacrificial-device power-cut
and reboot-recovery testing.

The USB page-9 save action now uses the same public CommonCLI save wrapper as
ordinary CLI-triggered saves. It therefore retains the normal advert-interval
normalization and clears the dirty flag only after the callback reports a
verified write; a failed save leaves pending changes dirty.
