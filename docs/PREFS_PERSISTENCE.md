# Repeater NodePrefs persistence

## Scope and compatibility

The Repeater's preferences are the actual `NodePrefs` type declared in
`src/helpers/CommonCLI.h`. Preferences use the existing
`ConfigSerializer` JSON schema and field names. The phone protocol and CLI
commands are unchanged.

## Storage behavior

The normal CommonCLI path reads `/prefs.json` and writes the same file using
the platform's ordinary filesystem write mode. Serialization is performed
directly by `NodePrefs::saveSerial()`; loading uses
`NodePrefs::loadSerial()`.

The older `/com_prefs` binary format remains readable for migration. The
legacy reader checks that the complete fixed-size record is available, reads
into a staged `NodePrefs`, terminates fixed-width strings and sanitizes values
before publishing them. After a successful legacy load, the normal JSON save
path writes `/prefs.json`; the original legacy file is retained.

A save reports failure if the filesystem cannot be opened or the serializer
reports failure. The CommonCLI callback clears the dirty flag only after the
save callback succeeds. Saving does not normalize the local advertisement
interval: the USB-only menu may persist even intervals from 2 to 58 minutes
for controlled lab testing, while the ordinary CLI setter continues to reject
nonzero values below 60 minutes. This also prevents unrelated later CLI saves
from silently disabling a short interval configured through USB. This is
ordinary single-file persistence, not a transactional or power-loss-safe
storage system.

## Recovery expectations

Preferences are configuration data, not irreplaceable user data. If a
configuration file becomes unusable, the practical recovery path is to restore
the firmware and configure the device again. No automatic filesystem format,
slot fallback, generation tracking, checksums or power-interruption recovery
is provided.

Native tests and firmware builds validate compilation and the surrounding
firmware behavior. Physical power-interruption qualification is not a project
requirement for this preference file.

## Explicit project boundary

The two-slot NodePrefs experiment was removed because its recovery guarantees
do not justify its additional code, RAM/flash use and maintenance burden for
this device's infrequent, recoverable configuration changes. This decision
applies only to Repeater NodePrefs. Room journal and Room ACL persistence are
separate data paths with their own integrity requirements.
