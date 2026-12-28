Calibration of a serial touch screen on NT 3.1, 3.5, 3.51 and 4.0 with
RDCTSER.SYS (record 0013). The panel is skewed: its reading is offset,
narrower than the screen and mirrored in Y (calpanel.py). COM1 is a socket
the runner writes ELO SmartSet packets to.

Stage: this folder and ../serial-readings side by side, pkg with
RDCTSER.SYS, RDCTSER.INI, SPROBE.EXE (built as serial-readings/README.md
says) and RDCHCF32.EXE (NT 3.51 and 4.0) or RDCHCFN.EXE (NT 3.1 and 3.5).

    leg.ps1 PYTHON QEMU BASE SHARED WORKROOT nt4|nt31|nt35|nt351 cal|auto|noframes

cal and auto: install; no pointer before the fit; calibrate by keyboard
alone; the right position after it; kept over a restart; reset with the
screen as the only served pointer; an abandoned capture keeps the fit.
auto leaves the controller to the driver. noframes: nothing on the line
during the check, then still no pointer.

The judge (python -B test_calpanel.py checks it) reads the probe's cursor
positions. What the program's boxes say reaches no port, so exit code 3 means
the probes passed and the pictures named in result.json (pictures_to_read)
are still to be read: a run passes only when each shows what it names. The
waits between steps are times and stable pictures; a slow guest can fail a
working calibration, which the pictures then show.
A busy port has no guest leg; the host test of RDCTSER covers it. Nor does
the reading watch the pointer while the program's own stream checks run; the
host test does.
