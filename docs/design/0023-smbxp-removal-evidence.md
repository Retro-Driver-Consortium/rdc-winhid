# 0023 SMBus XP controller and removal evidence

Capture the ICH9 devnode from E0CM tree on both reading boots.
Require one matching controller, DN_STARTED and a zero problem code.

On discovery, E0CM exit 3 records a successful DIF_REMOVE request
with DI_NEEDREBOOT or DI_NEEDRESTART. Proceed to the existing clean
shutdown and collect the driver serial output until QEMU exits.
For exit 0 also require the controller to be absent from E0CM find.
Either result requires the corresponding E0CM success message and
the function removal drain line defined in record 0021. A completed
batch can still fail the removal check.

Test both successful exit codes and reject missing or duplicate drain
lines, mismatched tool output and controller rows without started
status or with a problem. The driver and its package stay the same.

## Designed outcome (supersedes the removal rule above)

The platform keeps its query-remove veto for a started function whose
image runs (platform record 0009, 0007 question 38), so live removal
of the running SMBus function is restart-gated by the host's design.
The host veto is by design. Exit 3 is the observed restart-needed
result: DIF_REMOVE succeeds and sets the restart flag. The capture
does not say which stack vetoed the live removal. The removal check
judges that outcome instead of the drain line:

- E0CM exit 3 with the restart-needed message, the controller row
  without a problem code, and a further movement with pointer events
  and a rising model report counter after the attempt;
- after a clean restart, XP enumerates the controller again and binds
  RDCSMB: a restart, not an uninstall. The same instance is started
  with no problem code, E0CM find exits 0 with it, its Enum key names
  Service rdcsmb, the driver log of that boot shows the RDCSMB start
  and the SMBus pad attachment, and a fourth movement shows pointer
  events and a rising model report counter. The check detail records
  DeviceDesc and FriendlyName without judging them.

The judge rejects exit 0, and a capture that carries both exit 0 and
exit 3. It also requires every record of the restart boot in batch
order inside that phase. The drain stays proven by the host test
`twdm`.
