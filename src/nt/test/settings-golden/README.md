# Frozen NT settings fixture

The fixture records the x86 legacy and WDM settings readers of
`platps2`, `platsmb` and `plathidi` at platform freeze F
(`9c85322d5b13fd95a544bb8f55cefa5b140b395e`). It supplies the baseline for
record 0018 section 2.7 and record 0017 W5.

From the checkout root in WSL or Linux, set `PLATFORMDIR` to the
`platform-9c85322` export using a Linux path. Replay and capture require
Python 3 and GCC with x86 multilib.

```sh
fixture=src/nt/test/settings-golden/run-fixture.sh
sh "$fixture" --check-golden
sh "$fixture"
sh "$fixture" --capture out/nt-settings-capture
sh "$fixture" --mutations
```

Capture writes to a new directory. Replay verifies the SHA-256 inventory,
the input blob and the export's LF-normalized Git blob IDs before
compiling. It compares the LF-normalized golden and fresh output byte
for byte. The runner stages compilation in a temporary directory under
`out/`. Mutation runs first verify the clean baseline and then compile
each change in isolation. A changed observation must return replay
status 1. Compilation or inventory errors do not count as catches.

## Input and output format

`inputs.txt` is independent of the platform adapter. A `cases` row names
an ordered list of type and payload pairs. A `matrix` row expands
left to right over driver, variant, key, name and then case. Commas
separate driver, variant and key alternatives. Each case starts with a
fresh cache, and other values are absent except for these companions.

- `precedence-u32` and `precedence-sz` supply the indicated type in
  Parameters and DWORD 7 at the service root. The remaining cases provide
  the value at the one named key. `missing` leaves the key present and
  `no-key` removes the key.
- For a legacy `SmbOwned0` through `SmbOwned7` case, Parameters also
  contains DWORD 8 for `SmbOwnedCount`. This permits all eight slots to
  reach the BDF decision.
- WDM Enum rows supply a single representative instance. `id` is a
  matching ID for the driver, `driver` is the matching service name, and
  `other` is a nonmatching string. Hardware and compatible ID rows supply
  a matching filter or service binding. Rows for that binding supply a
  matching HardwareID. The path shows the enumerator and a synthetic
  instance. The host exercises instance queries with representative
  roles.

The TSV columns are named in the third line. Each tuple of driver,
variant, name, path, type and input is a stable replay key. The default
column records the argument supplied to OsGetConfig. A dash indicates
no numeric fallback or no observed value in that column. Stored values
are the cache entry for service settings and the supplied value returned
by the fake query for other keys. Effective values are the consumer's
value or decision under the fixture conditions. Boolean values are 0 or
1. For DisableKeyboard, DisableMouse and NoPollTimer, 1 means the port
or timer is enabled. ConnectMultiplePorts shows the value after a
successful write. Start shows whether i8042prt is active for platps2,
or whether the service is absent or disabled for platsmb. Enum rows
show the candidate count for the instance. PS/2 edge scroll shows the
ordinary and one-finger pad states. SmbusTouchpad shows the direct
probe selection and, for legacy, the takeover addresses. Each address pair
is Synaptics/ELAN. Zero in a direct pair means no probe for that family.

Each driver's full startup read list is in its Parameters rows. All
variants cache the whole table at start, trying the service root when
the Parameters query fails or returns the absent sentinel. The
consumer-phase column describes when code uses the cached setting or
queries a separate key. A stored-only row has a query but no exercised
consumer for that image and setting. InterTouch and DeviceWake are
negative controls, with no registry lookup in these images at F.

## Scope of the readings

The host compiles the registry cache and service checks, the class
parameter and mouse settings functions, the portable HID input and pad
engine, WDM instance query functions, and selected driver decision
statements from the freeze. It reuses stubs from the platform's NT host
fixtures. Some decisions represent a specific reachable context, such
as no wheel-bearing descriptor for ReportWheel, an eligible PTP
descriptor for TouchpadGestures and an available RTC for ClockCheck.
For hardware-dependent code, the fixture records the value handed to
the next operation. The numeric PS/2 rate is the selected rate, and
the resolution is the argument for the mouse command. These are host readings.

QueryDword calls the kernel DIRECT interface with a DWORD destination
and no explicit type-check flag. For a string at that interface the
fake registry returns an error without touching the destination. Those
rows show the reader's fallback under that contract. They are not
observations of old NT kernels' DIRECT behavior on wrong-type values.
The ZwQueryValueKey paths return the supplied type to the actual
platform checks.

For the winhid comparison, run RDCPS2, RDCSMB and RDCHIDI through an
adapter reading the same `inputs.txt`. Map the owner and key to the
platform replay key when emitting the same TSV columns. Compare each
key and its observations against the baseline. Preserve the new
owner's decision site for diagnosis and account for its expected
source-path difference in the comparison. The golden and neutral
matrix remain available after the platform readers are removed.

`--capture` takes a new folder inside the repository, or inside the folder named by `RDC_SCRATCH` or `RDC_VM` (on Windows the defaults are `C:/rdc-scratch` and `C:/rdc-vm`).
