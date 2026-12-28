# NT SMBus engine

`smbus.c` runs transfers through the pinned platform SMBus adapter in
the legacy image. `smbtp.c` handles touch pad discovery, reporting and
power transitions. On suspend, it lets the engine return a retained
FCH hand-off once the controller is idle. A controller that stays
busy retains the hand-off.

On legacy NT, unbuffered i801 block transfers require paced service.
Missing timing support or an unverifiable i801 buffer setting can make
Block Data unavailable while byte and byte-data transfers still work.
See the [NT SMBus guide](../../../nt/smbus/README.md) for the affected
controllers, timing requirements and claim rules.

The RMI probe diagnostic omits the version byte because the responder
has yet to be identified as a touch pad. The `tsmbpm` host fixture
compares the full log for an unknown RMI responder at the configured
address and checks that a successful byte read emits no diagnostic.
