# W1a platform generation

Single host readings on Windows and WSL, using the pinned platform checkout.
PLATFORMDIR identified that checkout. WATCOM and MSVC6DIR identified the
installed compiler kits. The scratch commands used the same platform pin.

| Command | Exit | Reading |
|---|---:|---|
| `sh src/core/platgen/test/build.sh` before the implementation | 1 | The new fixture referenced the missing touch-pad function and NT ownership API. |
| `gcc -std=c89 -pedantic -Wall -Wextra -Werror -Isrc/core/platgen -I"$PLATFORMDIR/src/common/winusb9x" baseline-w0.c src/core/platgen/platgen.c -o baseline-w0` | 0 | Scratch build of the same W0 rows using the old API. |
| `baseline-w0` before the implementation | 1 | DOS 0121h with all switches expected PS/2 served, and got free. |
| `sh src/core/platgen/test/build.sh` after the implementation | 0 | 1,252 classifier rows, 4,096 9x differential rows and 11 reason rows. |
| `src/core/platgen/test/build.cmd` | 0 | Four compilers exited 0. |
| `sh src/vxd/test/build.sh` | 0 | 42 coexist checks and both 386 gate runs passed. |
| `python -B src/vxd/test/capcheck.py --self-test` | 0 | Shared C and NASM values matched, 29 mutations and two assembled store omissions caught. |
| `python -B scripts/check_log_keys.py --update-inventory` | 0 | Refreshed the seal for coexist.h and added the floor pair. |
| `python -B scripts/check_names.py` | 0 | Names passed. |
| `python -B scripts/check_settings.py` | 0 | Settings passed. |
| `python -B scripts/check_log_keys.py` | 0 | Log keys passed. |

The classifier rows were 352 word, 64 NT generation, 792 serves, 11 floor,
22 W0 and 11 NT ownership. The 352 word rows include 13 shipped words with
the base word and every bit from 6 through 30 set in turn. The initial 9x fixture
compared four functions per row and found zero differences. Its 11 named
cases covered the detailed reasons and the corresponding coexist results.

The independent differential was built under WSL with the command below.
The original `tdiff.c` build and run both exited 0 and reported 928 PS/2,
512 SMBus, 1,760 touch-pad and zero I2C differences on 9x, plus 40 DOS
and 16 Windows 3.x enhanced differences. The same build and run with
`tdiff2.c` both exited 0 and reported zero differences for all four
9x functions in 4,096 rows, DOS in 512 rows and Windows 3.x enhanced
in 256 rows. The copy changed only the touch-pad function queried.

```sh
gcc -std=c89 -include string.h -Isrc/include -Isrc/vxd -Isrc/core/platgen \
    -I"$PLATFORMDIR/src/common/winusb9x" -I"$PLATFORMDIR/src/i2c/i2chid" \
    "$scratch/diff9x/tdiff2.c" src/core/platgen/platgen.c src/vxd/coexist.c \
    -o "$scratch/diff9x/tdiff2"
"$scratch/diff9x/tdiff2"
```

The compile commands below omit kit-specific include and object paths.
The first batch run exited 1 because cl exited 2 on an implicit conversion
of the version floor. The other three compiler invocations exited 0.
Using an unsigned local for the floor made all four exit 0 on the rerun.

| Compiler command | Final exit |
|---|---:|
| `wcc386 -q -bt=windows -mf -s -zl -ox -wx -we -zp4 -ei -nt=_LTEXT -nc=CODE platgen.c` | 0 |
| `cl /nologo /TC /c /W4 /WX /Zl platgen.c` | 0 |
| `wcc -q -ml -bt=dos -wx -we -zl -s platgen.c` | 0 |
| `wcc -q -ml -zw -bt=windows -wx -we -zl -s platgen.c` | 0 |

The original mutation command, `python3 "$scratch/mutw1a.py" "$worktree"`,
exited 0. Fifteen substitutions ran and were killed. The search strings
were absent for M1-M4, M7-M12, M14-M15, M18, M22-M23 and M25. They
matched twice for M0, M13, M16-M17 and M26. The adapted run retained all
original mutations and added cases for DOS switches, 9x switch separation,
the input-clear floors, NT ownership, word reasons and undefined bits.

The adapted command, `python3 "$scratch/mutw1a2.py" "$worktree"`, exited 0.
Both no-op controls exited 0. The 59 behavior mutations all exited 1,
and the three compile mutations each made the batch exit 1.

| Compile mutation | wcc386 | cl | wcc DOS | wcc Windows |
|---|---:|---:|---:|---:|
| Declaration after statement | 1 | 2 | 1 | 1 |
| Unsigned long long | 0 | 2 | 0 | 0 |
| Unused local | 1 | 2 | 1 | 1 |

## 9x I2C hold values

Single host readings after adding the hold API. The shell build and
mutation run used WSL with MSYS_NO_PATHCONV=1 and PLATFORMDIR pointing
to the same pinned checkout as above.

| Command | Exit | Reading |
|---|---:|---|
| `sh src/core/platgen/test/build.sh` | 0 | All 1,252 classifier rows passed. The four function checks and the exact I2C hold comparison each had zero differences over 4,096 9x rows. All 16 named cases passed. |
| `src/core/platgen/test/build.cmd` | 0 | wcc386, cl, wcc DOS and wcc Windows each exited 0. |
| `python -B scripts/check_names.py` | 0 | Names passed. |
| `python -B scripts/check_settings.py` | 0 | Settings passed. |
| `python -B scripts/check_log_keys.py` | 0 | Log keys passed with the existing inventory. |

The named cases cover all five hold values and the version, validity and
presence conditions. Below the bit 4 floor the hold is OLD even when the
word is unreadable. At or above the floor an unreadable word holds NO_BUS.
An absent platform with a valid bus word can hold CLIENT when the in-tree
bit is set. With that bit clear, an absent platform gives NONE even when
the input bit is set. The cases still check the detailed log reasons.

`python3 "$scratch/mutw1a2.py" "$worktree"` exited 0. Both no-op controls
exited 0. All 67 mutations were caught, including each hold substitution.
Each of the five substitutions made the host build exit 1.

| Original hold | Replaced with | 9x hold differences |
|---|---|---:|
| NONE | INPUT | 128 |
| INPUT | NO_BUS | 128 |
| NO_BUS | OLD | 1,536 |
| OLD | CLIENT | 2,048 |
| CLIENT | NONE | 256 |

## Reason and hold coverage

Single host readings on WSL and Windows with the pinned platform checkout.
In the commands below, `PLATFORMDIR` identifies that checkout, `scratch`
identifies the scratch test directory, and `worktree` identifies the
checkout under test. The batch build also used `WATCOM` and `MSVC6DIR`
to locate the installed kits.

| Command | Exit | Reading |
|---|---:|---|
| `sh src/core/platgen/test/build.sh` with the new fixtures and the original implementation | 1 | DOS 0122h before client-free returned NONE where the fixture expected NO_BUS. Hold/serves differences were 16,000 in DOS and 15,872 in 386. The 9x differential and reason map had zero differences. |
| `python3 "$scratch/mutw1a3.py" "$worktree"` | 0 | N0 was the unchanged control and its build exited 0. N1 through N26 were all killed, each with build exit 1. There were no unmatched substitutions. |
| `gcc` independent differential build shown below | 0 | Built the differential with the worktree's platgen.c and coexist.c. |
| `"$scratch/diff9x/tdiff3-w1a-nl"` | 0 | Zero differences in 4,096 9x, 512 DOS and 256 Windows 3.x enhanced rows. The 9x hold comparisons emitted no differences. |
| `sh src/core/platgen/test/build.sh` after the implementation | 0 | 1,252 classifier rows and 18 named reason rows passed. The legacy 9x differential and the documented reason map both had zero differences in 4,096 rows. The hold/serves checks had zero differences in 32,768 DOS, 32,768 Windows 3.x enhanced and 4,096 9x rows. |
| `cmd.exe /d /c src\core\platgen\test\build.cmd` | 0 | wcc386, MSVC 6.0 cl, DOS wcc and Win16 wcc each exited 0. |
| `sh src/vxd/test/build.sh` | 0 | All 42 coexist checks and both 386 gate runs passed. The script derives its output path from its source tree, so it ran from a scratch copy of the tracked src tree under OUTDIR. |
| `python -B scripts/check_names.py` | 0 | Names passed. |
| `python -B scripts/check_settings.py` | 0 | Settings passed. |
| `python -B scripts/check_log_keys.py` | 0 | Log keys passed. |

N17 removes the 9x bus check before input ownership. The 0122h row with
INPUT set and BUS clear expects BUS_CLEAR and NO_BUS. N18 removes the
DOS version guard on OPTS_UNREADABLE. The DOS 0121h row with INPUT set
and unreadable options expects INPUT_SET. Both precedences were already
implemented. The non-9x hold now follows the classifier: INPUT for input
ownership, CLIENT for interim ownership, NO_BUS for unknown ownership,
and NONE for absent or client-free. The non-9x hold/serves checks vary
the presence and both readability flags in addition to every version,
capability and option combination of the 9x differential. The 9x check
uses the present, readable words of that differential. Named rows also
compare the 9x gate with coexist on absent and unreadable words.

```sh
TMPDIR="$scratch/diff9x" gcc -std=c89 -include string.h \
    -Isrc/include -Isrc/vxd -Isrc/core/platgen \
    -I"$PLATFORMDIR/src/common/winusb9x" -I"$PLATFORMDIR/src/host/9x/inc" \
    "$scratch/diff9x/tdiff3.c" src/core/platgen/platgen.c src/vxd/coexist.c \
    -o "$scratch/diff9x/tdiff3-w1a-nl"
```

## Full gate

The full winhid gate (the 20 steps of the release gate script: pin, names,
settings, log keys, NT host suite, NT legacy and WDM builds, 9x VxD and its
Windows parts, the 3.x static image, the DOS builds, the Win32 builds and
tests, the diagnostics, touch-host and VxD host suites, the move check, the
VxD runner and the whitespace check) ran on this branch after the rebase onto
the W0 merge with the pinned platform export. Every step exited 0; this record's
commit is covered by the rerun named in the merge request.
