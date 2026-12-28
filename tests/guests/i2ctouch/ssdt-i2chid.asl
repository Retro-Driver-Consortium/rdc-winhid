// SPDX-License-Identifier: GPL-2.0-or-later
// Match -device dw-i2c-pci,id=i2c0,bus=pcie.0,addr=0x15
// and -device i2c-hid,bus=i2c0.0,address=0x2c,desc-reg=0x20.
DefinitionBlock ("", "SSDT", 1, "RDC", "I2CHID", 1)
{
    // QEMU supplies SA8_ with _ADR 0x00150000 in the DSDT.
    // This declaration is for ASL compilation. mkssdt.py emits the Scope directly.
    External (\_SB.PCI0.SA8_, DeviceObj)

    Scope (\_SB.PCI0.SA8_)
    {
        Device (TCH0)
        {
            Name (_HID, "PNP0C50")
            Name (_CRS, ResourceTemplate ()
            {
                I2cSerialBus (0x002C, ControllerInitiated, 400000,
                    AddressingMode7Bit, "\\_SB.PCI0.SA8_", 0,
                    ResourceConsumer, , )
            })

            // The model's data-ready output is unwired. The driver polls.
            Method (_DSM, 4, NotSerialized)
            {
                If (LEqual (Arg0, ToUUID ("3cdff6f7-4267-4555-ad05-b30a3d8938de")))
                {
                    If (LEqual (Arg1, One))
                    {
                        If (LEqual (Arg2, One))
                        {
                            Return (0x0020)
                        }

                        If (LEqual (Arg2, Zero))
                        {
                            Return (Buffer (One) { 0x03 })
                        }
                    }
                }

                Return (Buffer (One) { 0x00 })
            }
        }
    }
}
