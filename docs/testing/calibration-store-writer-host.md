# Calibration store writer host checks

Run `src/win32/calcli/test/build.sh store` with TMPDIR set to a scratch
directory. The WSL run completed with exit code 0 using GCC in C89 mode
with -pedantic -Wall -Wextra -Werror.

The tests call the Win32 file and registry adapters through a fake
rdch_winapi table over the core durable-store model. They observed:

- An abandoned mutex acquired the registry store, the NT 5 mutex name
  was global, and a second writer was busy while either gate was held.
- Registry and INI commits rejected a stale baseline and skipped
  revision zero on wrap. Reset and COM Verify used their Save flags.
  A COM baud change invalidated the baseline.
- A valid backup repaired a damaged canonical in both stores. Repair
  of a damaged registry pair wrote a sealed reset. A missing INI
  restored backup only with a complete, applicable binding inventory.
- Failed barriers after registry and INI publication left the attempt
  unconfirmed. A fresh acquisition ran the barriers and confirmed
  the observed canonical. A marked INI journal promoted at recovery
  and obtained flag 4 authorization.
- Readback distinguished matching, newer, ambiguous, unreadable and
  conclusively old states. An oversized canonical INI was refused.

The fixture models the adapter calls and durability boundaries on the
host. There were no Windows guest readings.
