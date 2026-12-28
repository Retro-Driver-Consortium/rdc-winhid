# 0021 WDM SMBus discovery and removal log

Record 0008, section 3 defines the WDM PS/2 mouse ID lookup. At log
level 1, RDCSMB reports the number of mouse interfaces enumerated,
the number of IDs collected for the first PS/2 stack that yielded
IDs, and its first normalized ID, on the first pass with IDs in each
generation and when either count or the first ID changes. The ID
has the existing eight-character bound. Emit only at passive level.

On final function removal, log once after both host PnP teardown and
the function's queued mouse ID work cleanup. If discovery is still
pending when PnP teardown returns, let the worker emit the message.
The PnP path must remain free to return while the worker is pending.
Keep ID selection, retries, resource ownership and Status unchanged.

Exercise both orders of removal and worker completion in the host
fixture. Catch mutations that omit either message, log an unchanged pass,
or report removal before queued mouse ID work finishes.
Build both WDM SMBus images and check imports and map exclusions.
The XP reading uses the address override in mode 1 and repeats on a
second cold boot in mode 2 without an override to exercise ID lookup
and probing when the generic PS/2 mouse ID is unlisted.
