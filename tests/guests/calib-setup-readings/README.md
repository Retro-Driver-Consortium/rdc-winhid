# NT 4.0 Setup calibration reading

The queue leg uses the NT 4.0 raw base and the existing I2C HID touch model.
Run `python -B test_judge.py` for the host judge tests. Use
`python -B stage.py --help` for the stage inputs. A dry run with the I2C stage,
QEMU image, Watcom kit and temporary root builds the observer and checks
the staged runner imports. Supply `--package` to also check the Setup payload.
A full stage requires the release-shaped K8 payload and its original
SHA256.TXT inventory. The staging script never submits.

Bootstrap uses the I2C rig's NT 4.0 Run-box and power-off flow. It installs
only the platform bus prerequisite on the overlay, and appends the observer
to the overlay's Userinit list so it can see modal Setup RunOnce windows.
The first measured boot starts interactive Setup from the package with the
I2C device present. The observer logs Setup listbox text and accepts the
displayed plan and restart prompt. It checks the product's installed-Setup
RunOnce entry before agreeing to the restart. On the next boot it observes
Setup's offer, operates the calibration window and logs Setup's actual
completion message and result. The host sends four reflected-X touches
when the painted targets appear and sends a separate tap after the saved
record is read. The pointer starts at screen center for that tap.

The boot witness is the BootNonce DWORD in
`HKLM\HARDWARE\RDCWinHidCalibrationWitness` (record 0013 section 9.5).
The observer requires a clean first boot, a nonzero DWORD at the offer and
an absent witness key on a cold boot after completion. The HARDWARE hive is
rebuilt at boot. The extra boot gives a direct lifetime reading without
depending on undocumented key metadata or searching raw hive slack. This
leg does not perform the optional Setup rerun after the cold boot.

The judge requires the install/restart and offer/Complete markers in order
and on the correct boots, the boot witness lifetime, the live RDCHIDI
service, exactly four target injections and a tap, a sealed mode-2
four-point record with the expected reflected transform, and a cursor
sample at the transformed tap. A QEMU failure, a Setup refusal or a
missing continuation fails the reading. Serial logs, screenshots and
result.json are left in the queue run directory.

## K8 inputs and product limits

At K8 head 9aa86326, `src/nt/setup/setupfacts.c:1212` clears the facts.
The production owner collector at `src/nt/setup/setupfacts.c:690` leaves
`i2c_bus_ready` unset. The planner blocks RDCHIDI with
REASON_PLATFORM_BUS at `src/nt/setup/setupplan.c:2640`. The rig leaves
Setup's qualification and continuation in place. Even with a qualified
payload there is no expected passing reading at this head.

The dry stage can be exercised without release media. A runnable stage
requires the NT 4.0 payloads listed by `src/nt/setup/setupfacts.c:54`,
including RDCHID.CPL at line 60. The package check rejects incomplete
media before the guest boots.
