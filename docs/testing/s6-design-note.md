<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Slice 6 collector design

Record 0010 section 6 uses the record 0006 codecs and the record 0007
log policy. This part provides memory writers and bounded local readers.

- src/include/rdchdiag.h and src/core/diag/rdchdiag.c retain the refusal,
  evidence, start head and wire codecs. src/core/diag/hidlog.c provides
  byte-ring storage operations with no OS dependencies.
- src/vxd/hidlog.c remains the 9x wrapper. It absorbs framework text
  before wrapper text and keeps optional serial capture, interrupt
  serialization and deferred scheduling in the host. src/vxd/vxddiag.c
  owns registry persistence and its deferred events.
- src/core/diag/earlydiag.c and src/include/rdchearlydiag.h provide the
  memory-only collector, using typed device and lifecycle metadata.
  Its inputs follow the schema of record 0010 section 6: enumerated
  codes, 32-bit numbers and records of the same header. The ACPI path
  arrives as up to nine name segments and the device id as two id
  words, each checked against the ACPI name characters.
  src/dos/dosdiag.c and src/vxd/diag386.c open independent states with
  RDCH_DRV_DOS and RDCH_DRV_CORE386. Startup supplies storage in the
  DOS flat extended-memory core or the enhanced image's locked data.
  The host serializes writers and readers, including poll and interrupt
  paths. The collector does no allocation, file I/O, port I/O or callbacks.
- The ring holds 16384 bytes of text plus cursor and occupancy. It wraps
  at the end of the array and returns the newest requested bytes in
  oldest-first order. The separate start head holds 2048 bytes plus
  level, occupancy and full flag. It retains only complete initial lines
  and closes on the first line that cannot fit. Level 0 admits no new
  text, level 1 admits routine lifecycle events and level 2 admits
  retry events and one line for each new detection. Each line carries the
  image-local detection index. The host publishes the current function,
  PCI location and bus address before logging its lifecycle events.
  Refusals can be stored before publication. Lifecycle and refusal lines
  require a unique match in the evidence table.
- Eight refusal slots reuse the common identity and replacement policy
  with its overwrite count. The host supplies an image-local physical
  detection identity separately from the active function, PCI location
  and bus address. The collector assigns a wire index in detection order.
  A repeat observation updates its location, protocol, route, state and
  reason in place, including a PS/2 to SMBus hand-off with a full table.
  Declined and fallback observations supply a typed reason. Full service
  uses reason zero. A new device is rejected once the table has 16 entries.
  A reduced start can write a typed refusal with FALLBACK. A later full
  start clears that refusal using the same refusal identity. The refusal
  writer maps each reason to the step and short text in record 0006.
  Each reason names the functions it can describe, and the writer and
  the publisher reject any other function. The PS/2 aux port can fall
  back to polling (reason 23) or decline without its interrupt (34).
  The touch pad function carries the coexistence reasons 1 to 3 only. A device served by another
  driver carries reason 2. Reasons 1, 32, 33 and 55 require matching
  typed metadata, within range: a setting code of section 4.6, a
  protocol code, a one-byte probe answer, a COM port 1 to 4. The writer
  encodes the setting code and value, attempted protocol and mouse-port
  probe response, recovery protocol and reset count, or COM port,
  respectively, in the version 1 fields. Live keyboard data supplies
  neither metadata nor the decision to store a refusal or emit a line.
  Both stores operate at every log level. The local readers
  return copies of whole records and carry the image identity in the log
  header and each refusal. No transport is exposed by this part.
- src/core/diag/test covers the two identities, log levels, wrap, head
  and record bounds and the existing 9x log behavior. The privacy audit
  checks the schema and the call graph of record 0010 section 6, with
  its seals and references in scripts/log-keys-inventory.txt, and
  src/core/diag/test/tearlysinks.py rejects a change to each.
