<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# W2 Windows mailbox host reading

DRAFT

The DOS host suite ran the Win16 discovery, registration and timer
branches in a flat host process. The INT 2Fh stub uses the resident's
installation answer, registration handler and standard-mode 1605h
branch. The DPMI stub checks the simulated interrupt frame and maps the
resident segment to a fixture selector.

RDCMOU passed direct and DPMI discovery, registration of the mailbox,
wheel4 and aux-window bits, and unregistration. RDCMO12 passed the
real-mode cases. Both kept the direct PS/2 setup and INT 74h hook when
the resident was absent, and rejected a different owner at the same
multiplex number and a platform-only installation answer. A refused
DPMI selector after successful discovery left the resident in charge
of the aux port.

The timer fixture consumed an unread publication at sequence wrap,
cleared its latch and delivered the staged button press and release
once. The standard-mode fixture started with a held button, checked
the 1605h queue and generation change, and supplied a fresh held level
and release after modelling mailbox retirement.

All eleven mailbox cases passed. The full DOS host command first
passed, then exited with status 1 in the concurrently added
wheel-pan-replay ring fixture after the mailbox cases passed.

The DOS and Windows 1.x to 3.x builds and the D3 image and OEM Setup
checks passed.
A Windows 3.1 standard-mode guest still needs to show the live DPMI
calls and selector, the timer and IRQ routing, and pointer delivery
with a button held across 1605h. Real-mode Windows delivery also
remains a guest reading.

## Aux ownership and DPMI refusal

The host fixture runs the extracted driver and resident assembly with
stubbed interrupts. The extracted routines are linked into executable
text.

With cbx_mode clear, RDCMOU kept direct PS/2 in real and standard
mode, and RDCMO12 kept it in real mode. With bit 0 set, both drivers
registered the mailbox. A completed standard-mode scan with no
resident kept direct PS/2. When DPMI refused simulation at the live
resident's multiplex number, RDCMOU left the mailbox disabled without
running PS/2 setup or installing the IRQ 12 or timer hook.

Before the driver change, the three mode-clear runs and the simulation
refusal run failed with exit 1. The active-owner and clean-absence
runs passed. After the change, all 16 mailbox runs passed.

The full DOS host suite reached and passed the mailbox cases, then
exited 134 at the modw2 replace assertion. A repeat exited 1 earlier
when the resident routes fixture assembled two rdch_plat_link labels.
The Windows build and the separate win13check.py invocation exited 0.

## Mailbox delivery with direct PS/2

The mode-clear fixtures require AL=03h registration and the INT 08h
hook together with direct PS/2 setup and the INT 74h hook. The mode-set
fixtures require the mailbox alone. The absent-resident cases exercise
the direct PS/2 fallback, and DPMI refusal exercises unknown ownership.

The ring fixtures put a relative module-source entry with a button
press into the actual ring writer, then run the resident's C ring
reader and mailbox publisher against the control block registered by
the driver. The simulated timer fires only when the driver hooks it.
The fixture checks the button level, both motion axes and that a
second tick delivers no duplicate.

Before the driver change, the three mode-clear binding runs and the
three mode-clear ring runs exited 1. The mode-set, absent-resident and
DPMI refusal controls exited 0. After the change, all 19 mailbox runs
exited 0.

The WSL run-host.sh command passed the mailbox cases on both runs and
exited 1 at the separate w2-native-veto ownership fixture. The
Windows build and the separate win13check.py invocation exited 0.
The mailbox results are host fixture readings. Live Windows delivery
remains unverified.
