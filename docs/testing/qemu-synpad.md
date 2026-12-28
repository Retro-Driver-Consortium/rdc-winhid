# Synaptics PS/2 touch pad on QEMU 11.1.2

The offline UCRT64 build linked `qemu-system-x86_64.exe` for
`x86_64-softmmu`. `git apply --check` accepted
`0003-ps2-synpad.patch` against the three affected files exported from the
stock QEMU 11.1.2 tag.

Two headless `-machine pc` runs with TCG stayed running for ten seconds each,
with `dw-i2c-pci` and `i2c-hid` instantiated alongside the PS/2 pad. QMP
`qom-get` on `/machine/peripheral/tp` read these values before the guest
selected absolute mode.

| Profile | ident | model | caps | xmax | ymax | mode |
|---|---|---|---|---:|---:|---|
| NAV50 | `0x024717` | `0x01c0b1` | `0xd04731` | 5612 | 4618 | `0x00` |
| Default (HP Mini 5103) | `0x044717` | `0x01c0b1` | `0xd04733` | 5472 | 4448 | `0x00` |

A separate qtest run sent sliced queries over the emulated i8042 aux port.
The NAV50 returned `00 00 00` for the modes/board query (`01h`),
`08 0f c1` for the firmware ID query (`0Ah`), and `af 56 90` for the
maximum coordinates query (`0Dh`). With explicit `board=0x1234,fwid=0`,
the same queries returned `48 34 00` and `00 00 00`, respectively.
Explicit coordinate and ID values took precedence on both sides of
`profile=nav50` in the option list.

After the advanced gesture mode command and mode byte `C1h`, the model
emitted a W=2 secondary-position packet followed by a W=1 three-finger
packet. The packets decoded to the two supplied positions, including the
NAV50's maximum X and Y. These are emulator readings from QMP and the aux
port.

## i8042 aux IRQ fault

Single headless QEMU smoke reading on the PC model with the NAV50 pad.
QEMU commit `7ec934b` on `synpadmodel`. The bare
`0004-i8042-aux-irq-fault.patch` passed `git apply --check` against the
affected files exported from stock QEMU 11.1.2 after applying
`0003-ps2-synpad.patch`.
`qemu-system-x86_64.exe` SHA-256
`d41f41b9445e3834b26e76e344e714a8cf44302ddab06fd8ca91a003b0e9f17c`.

With `-global i8042.x-aux-irq=off`, QMP read `false`
and toggled the property to `true` and back at run time. With
IRQ 12 held low, the aux ACK remained readable with OBF and AUX set,
and keyboard data still raised IRQ 1. Re-enabling the property raised
IRQ 12 for an already buffered aux byte.
