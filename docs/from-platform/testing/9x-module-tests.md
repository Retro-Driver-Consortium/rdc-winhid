# The 9x host's module tests, first run

The module tests of the 9x line (`i2chid`, `smbtp`, `ps2tp`) were staged as
WINUSB 1.4 laid them out (record 0001, section 9, the layout adapter), built
with Open Watcom's `wcl386 -bt=nt` as 32-bit Windows console programs, and run
on the build machine. The test and module sources are unchanged from WINUSB
1.4: `src/host/9x/test/layout.txt` names each file and its hash, and
`src/host/9x/test/stage.py` checks each hash as it stages. The data files two
of the tests read (`rd.bin`, `rep.bin`, `aml.bin`) are written by
`src/host/9x/test/modtest.py` the way WINUSB's own runner wrote them.

Built from the commit that adds `layout.txt`, `stage.py` and `modtest.py`
(`5ec62d4`), with Open Watcom 2.0.

## What was run

| Test | Checks | Result |
|---|---|---|
| `ps2test.c` | 44 | ok |
| `smbtest.c` | 14 | ok; one warning (no prototype for `smbtp_stop`) |
| `acpitest.c` | 3 | ok |
| `i2ctest.c` | 5 | does not build with Open Watcom (below) |

Three of the four build and pass, 61 checks in all.

## `i2ctest.c` with gcc

`i2ctest.c` fills a local array from a value that is read at run time:

```
u16 v[15] = { 30, 0x100, (u16)rdlen, ... };
```

`rdlen` is the length read from `rd.bin`, so the initialiser is not a constant
expression. Open Watcom rejects it (E1054 "Expression must be constant"), and
its C99 flag does not change that. WINUSB built these tests with gcc, which
allows it. The test is left unchanged, as it arrived; `modtest.py` builds it
with gcc -m32 under WSL, as record 0001, section 9 allows where gcc is
present, with WINUSB's flags (`-w -O1`, its `run.sh`).

## Second run

With `modtest.py` building `i2ctest.c` with gcc -m32 (gcc 15.2), the other
three with Open Watcom 2.0:

| Test | Compiler | Result |
|---|---|---|
| `ps2test.c` | Open Watcom | ok |
| `smbtest.c` | Open Watcom | ok; the same warning |
| `i2ctest.c` | gcc -m32 | ok: pointer 240 0 wheel -4, left 1 right 1, 179 input reads (5 empty), 5967 line reads |
| `acpitest.c` | Open Watcom | ok |

All four build and pass.

## Second merge-gate follow-up

Host validation used Open Watcom 2 and NASM, with gcc -m32
for `i2ctest`. The ABI checks used the public Windows 95, Windows 98
(including the combined kit), and Windows ME DDK headers. The lifecycle
mocks use the CONFIGMG subfunctions and flag bits for each system and put
the buffer pointer before the byte count in each IOS scatter/gather
descriptor.

| Command | Result |
|---|---|
| `build.cmd` | DOS core and driver, PLAT.386, PLAT.VXD and PLAT.PDR built; the link check passed on core.map, vxd.map and vxd9x.map |
| `build-win.cmd` | Both mouse drivers, PLATWHL, PLATINST and PLATUNIN built |
| `test/test.cmd` | At that point: 106 HID/options, 231 block adapter, 11 blank-media and 480 lifecycle checks passed (the block adapter tests were removed with the SD card readers, see the scope note in the README). Now: t_host 101, tvxdlife 470, tcorei2c 18/18 and the snapshot header tests passed |
| `test/run.cmd` | winfix passed all 83 checks |
| `test/modtest.py` | PS/2, SMBus, I2C, ACPI, owner and resolver tests passed |

Mocks cover observing a completed PS/2 restore through function 3 before
consuming it through function 4, the prune-only export and its retry,
failed promotion and rollback, stale temporary files, CONFIG callbacks
during polling validation, and retirement of a vanished PCI devnode.
The block tests cover invalid GPT entries overlapping valid ones,
384-byte entries, the entry-count limit, and withholding drive letters
until a failed array read can be retried. The SMBus tests cover a busy
I2C core, suppression of nested SMBus polls, and stop, retirement and
restart against the modeled PCI host. No guest run was performed.
