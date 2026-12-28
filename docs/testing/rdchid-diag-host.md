# RDCHID diagnostic core host tests

Record 0007, section 11, slice 1. Ran `sh src/core/diag/test/build.sh` under WSL from the repository root. GCC built the diagnostic core and the VxD log wrapper in C89 mode with pedantic warnings treated as errors. The host used stand-ins for the two winlib formatting calls.

- The unmodified suite reported 673 passed and 0 failed.
- Swapping `REASON` and `STATUS` in a build-directory copy of the refusal writer reported 666 passed and 7 failed, with exit status 1. The literal wire offsets, decoded reason and status, and saved reason in the slot table caught the swap. A rerun against the unmodified source passed.
- The standalone GCC core object had no undefined symbols.
- The script's own compile-only VxD check was skipped (no Open Watcom under WSL). On the Windows build host, Open Watcom 2's `wcc386` compiled `src/core/diag/rdchdiag.c` and `src/vxd/hidlog.c` with the VxD flags of `src/dos/build.cmd` (`-bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -nt=_LTEXT -nc=CODE`) without a warning, after the record field named `interrupt` (a Watcom keyword) was renamed `irq_line`.
- After the maintainers chose three log levels (record 0006, 3.2), the level tests were changed first and failed against the five-level filter (the default 2 and the clamp at 4), then the filter was changed: 667 passed, 0 failed, and `wcc386` compiled both files again with the VxD flags.
