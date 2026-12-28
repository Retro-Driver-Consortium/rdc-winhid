# 0004: I2C owner start diagnostics

Status: Accepted

Pin the platform checkout with the AML parent lookup fix so ACPI can resolve
the QEMU touch controller's PCI owner. The platform continues to supply the
same build inputs and interfaces.

When a PCI I2C start is refused, identify the controller and the reason in the
existing driver log. If an unresolved ACPI device blocks the usual-address
probe, name the first such device and its controller path when available.
Report a full ACPI device list if that alone blocks the probe. The platform's
entry for tables it could not read fully has no name and gets its own
reason. Log at most
once per PCI owner and reason until a successful start clears that owner's
entries. The list holds eight entries. At capacity, new pairs are quiet
until a successful start frees an entry. Owner selection, probing, retry
and teardown follow their existing rules.

The host I2C harness checks each refusal reason, retry suppression across
reasons and owners, and logging after a successful start. Run the DOS and
9x move build and host gates with the updated platform pin.

### User-visible strings (approved by the maintainers)

The maintainers approved the six start-refusal messages below. The uncertain
owner message includes the controller path when available.

- `i2c: %02x:%02x.%u: PCI function not found`
- `i2c: %02x:%02x.%u: controller does not open`
- `i2c: %02x:%02x.%u: ACPI device list is full, not started`
- `i2c: %02x:%02x.%u: ACPI device %s on %s has no certain owner, not started`
  or `i2c: %02x:%02x.%u: ACPI device %s has no certain owner, not started`.
- `i2c: %02x:%02x.%u: ACPI tables not fully read, not started`
  This message applies to the nameless incomplete ACPI inventory entry.
- `i2c: %02x:%02x.%u: HID device setup failed`
