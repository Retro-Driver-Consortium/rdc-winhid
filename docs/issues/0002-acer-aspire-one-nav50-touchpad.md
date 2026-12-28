# 0002 - Acer Aspire One NAV50: Synaptics PS/2 touch pad on Windows 9x

**State:** open. A tester asked for touch pad support on this machine. No reading on the machine yet: the first release of the winhid drivers comes first (no test kit is given before it), with the troubleshooting report of record 0006 and the missing-interrupt rule of record 0007, section 9. The QEMU `synpad` model has the pad's profile (`profile=nav50`, `docs/testing/qemu-synpad.md`) for the emulator readings.

## What was observed

A Linux boot on the machine reported the pad through the i8042 aux port with IRQ 12 working under ACPI:

- Synaptics TouchPad, firmware 7.2, model 1, identity 1C0B1h.
- Capabilities D04731h, extended capabilities A40000h and 0A0000h; board id 0; firmware id 528321.
- Not a ClickPad: a pointer with semi-multitouch reporting; two buttons; up to three fingers detected.
- x maximum 5612, y maximum 4618.

No Windows 9x log was reported.

## What is not known

Whether the aux interrupt reaches a VxD under Windows 9x on this machine (its firmware's routing under 9x without ACPI is not known). Record 0007, section 9 makes that case visible in the log, the refusal record and the report, and offers an opt-in polled mode.
