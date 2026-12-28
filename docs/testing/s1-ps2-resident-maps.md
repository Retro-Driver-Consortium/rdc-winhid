# S1 PS/2 resident maps and receive stack

Open Watcom flat builds used the pinned platform export. The separate
pre-move source was 17d2a153. Stock builds used the default PS/2 family
mask. The all-family builds enabled PS2_DOS9X_ALPS_V3_V5 and
PS2_DOS9X_ALPS_V7 alongside the stock protocols. No guest ran.

| Map and section | Pre-move bytes | Stock bytes | All-family bytes | Stock change | Family change |
| --- | ---: | ---: | ---: | ---: | ---: |
| core.map resident span | 186768 | 193056 | 198320 | +6288 | +5264 |
| core.map _TEXT | 84732 | 90212 | 95400 | +5480 | +5188 |
| vxd.map _LTEXT | 96459 | 101937 | 107125 | +5478 | +5188 |
| vxd9x.map _LTEXT | 143201 | 148679 | 153867 | +5478 | +5188 |
| rdchid.map _LTEXT | 135125 | 140496 | 145684 | +5371 | +5188 |

The DOS span runs from _HDR through _ZZEND and includes the 24576-byte
flat stack reservation. The stock and all-family DOS _BSS sizes are
both 68681 bytes, up from 68269 before the move. The stock and
all-family maps retain common PS/2 transport, reset and pointer output.
At that stage the DOS and 9x maps excluded relative negotiation and
decode. The map check rejected a prior DOS map containing
Ps2MouseIdentify, Ps2MouseDecode and Ps2MouseFeed.

For the all-family DOS build, disassembly of the ELAN v4 contact path
from plat_aux_irq through plat_mouse gives a static subtotal of 536
bytes for the listed C frames. It counts each emitted push and
constant ESP subtraction, including instructions on mutually exclusive
branches, plus one return address per listed frame. Two such paths
would account for 1072 bytes before the interrupt entry, mode switch,
callback subcalls and other interrupt sources. The DOS shim holds the
ELAN decode contacts in the pad instance, which leaves the adapter's
64-byte conversion frame as the major contact buffer on this path.
A due ALPS flush is staged for the DOS service call.

The 1072-byte subtotal is a static worst-case estimate for two nested
IRQ12 C paths, with the exclusions above. A measured IRQ12 stack
high-water value and the Q67 resident budget remain open for the
maintainers.

The Q63 link-only fixture uses Open Watcom in C89 large model
(wcc -ml -za). It checks for 16-bit int and far data pointers, compiles
the common pad, mouse and TrackPoint objects with both optional ALPS
family flags, and links them with a stub adapter. It runs no guest
and makes no runtime claim. Restoring the flat int typedef failed
with error E1020 at the DOS width assertion. Using the checked
wh_s32 and wh_u32 types passed compilation and the DOS executable link.
The Windows-toolchain trace gate runs this check.

## Rebased controller stock maps

The table records the stock PLAT core, PLAT.386, PLAT.VXD and RDCHID.VXD
builds around the 5.11 controller rebase, using the pinned platform
export and rebased baseline a0b43b1a. The final reading is recorded with the D-PS-52 rebase at
67acebe0. It precedes the D-PS-53 to D-PS-55 and follow-up changes.
The table measures the full rebased image and reflects all inputs to
those builds.
The DOS map gate checks the resident for an accidental VxD relative path.
The VxD map gates require the common relative decoder and negotiation.

| Map and section | Snapshot 00 bytes | D-PS-52 stock bytes | Change |
| --- | ---: | ---: | ---: |
| core.map resident span | 195872 | 196880 | +1008 |
| core.map _TEXT | 92152 | 93152 | +1000 |
| vxd.map _LTEXT | 102639 | 104890 | +2251 |
| vxd9x.map _LTEXT | 149386 | 151637 | +2251 |
| rdchid.map _LTEXT | 141144 | 143368 | +2224 |

## Slice T stock maps

Single Open Watcom readings from the pinned platform export. The
repaired DOS link list is used in both readings. The before build uses
the controller from the D-PS-52 rebase (67acebe0), and the after build
uses the D-PS-53 controller (7593e158). The repaired link includes the common stock PS/2
decoders. The map gate passed for both readings.

| DOS core measurement | Before (bytes) | After (bytes) | Change |
| --- | ---: | ---: | ---: |
| Resident span (_HDR to _ZZEND) | 78128 | 78336 | +208 |
| _TEXT | 27384 | 27572 | +188 |
| RDCHCORE.BIN | 28165 | 28353 | +188 |

## Final stock RDCHCORE.BIN maps

Single Open Watcom core-only builds used the same repaired stock source
list, link options and pinned platform export. The D-PS-53 reading
was reproduced. All three resident map checks passed.

| DOS measurement | D-PS-53 (7593e158) | Controller and fix tail (1e8f53cc) | After setup and recovery fixes | Final change from 1e8f53cc |
| --- | ---: | ---: | ---: | ---: |
| Resident span (_HDR to _ZZEND) | 78336 | 78752 | 79168 | +416 |
| _TEXT | 27572 | 27988 | 28404 | +416 |
| RDCHCORE.BIN | 28353 | 28769 | 29185 | +416 |

The controller and fix tail adds 416 bytes to the same-build resident
span. These are image sizes. Measured nested IRQ12 use and the Q67
budget remain open.
