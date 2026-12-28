# RDCHID runner and Win32 snapshot reservation host checks

Run on a Windows host from the repository root, with Windows PowerShell
and the Open Watcom 2 kit.

    python -B tests/guests/rdchid-readings/test_judge.py
    src\win32\test\test.cmd
    src\win32\build.cmd

The Python baseline ran 20 tests and reported seven failures counting
subtests. The runner returned 2 for the verdict needing a person, an
existing run folder and four usage or port cases. The dry run without
site paths or queue variables exited 4 after using a hard-coded VM path
and finding inputs missing. It lacked the missing-root diagnostic.

After the fixes all 20 tests passed, including the missing VM and
missing bases diagnostics from a temporary copy of the wrapper. An
isolated PowerShell check supplied site content and preflight inputs
through test doubles. The wrapper selected the site bases without
queue variables, used the queue bases when a queue root was supplied,
and rejected port 65534. A stub runner returned 3, which the old
wrapper mapped to 1 and the fixed wrapper passed through. The fixed
wrapper also mapped runner exit 2 to 1 and passed through exit 4.

Before the portable reservation checked NAME.SET, the real reservation
function passed 92 checks and failed the settings-only collision check.
With that check in place all 93 C checks passed, along with five ZIP
checks, three subsystem checks and the VxD open check. The Win32 build
produced RDCHCF32.EXE with 78 imports from five modules.

These were host checks. The stage script was not run and no guest was
booted.

## Report and restart evidence checks

Two focused tests failed before report validation required section
evidence. A report with just the headings and exit 0 passed, as did a
report naming an unknown incomplete section. A separate test failed
before the restart judge matched the rendered refusal heading, whose
closing parenthesis is followed by the reason text on the same line.

The final Python run passed all 25 tests. Cases covered a wrong guest
version, missing settings and driver evidence, missing NT markers in
either applicable section, the report exit status, and a reason 34
that belongs to a current-start record. The portable C report writer
was built on the host and exercised with mocked section data in the
client's format for Windows 98 SE, XP and NT 4.0. The judge accepted
all three generated reports with exit 3. The Windows 98 SE fixture
used the C refusal renderer for step 6 and reason 34, and its rendered
heading and detail fields matched the Python fixture.

## Explicit section results and saved-run recheck

Two focused Python tests ran first with the earlier judge. They
reported five failing assertions counting subtests. Empty refusal
sections on Windows 98 SE and XP, blank NT Settings and Coexistence
sections, and bare log labels on Windows 98 SE were accepted.

All 29 Python tests passed with the final judge. The fixtures use the
client's refusal, settings, coexistence and log text. An unavailable
result must agree with the Incomplete footer. An empty log buffer has an
explicit result. The saved-run check read both a current report and a
legacy blank report, printed their respective report verdicts and
preserved the saved result and serial capture byte for byte. The C
client also passed its empty-log rendering assertion. These were host
runs.
