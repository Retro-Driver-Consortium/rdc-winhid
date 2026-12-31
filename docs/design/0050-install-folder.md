# 0050. The folder RDC WinHID is installed in

Status: Proposed. Changes record 0011, section 4 (application directory) and
record 0033, sections 2 and 5.

## 1. What changes

Setup lets the user choose the folder on every Windows, in the window and with
`/DIR=`. The folder Setup used until now stays the default, so an installation
nobody chose a folder for is the same as before, byte for byte.

| System | Default |
|---|---|
| 95, 98, Me | `<system drive>\RDCHID` |
| NT 3.1 to 4.0, 2000 to 7 | `%SystemRoot%\RDCHID` |

## 2. What is in the folder

Everything that was in the default folder goes to the chosen one, with one
exception:

- 95, 98, Me: the programs, the installed `SETUP.EXE` with its helper, `PKG`,
  `SAVE`, the saved originals and the record.
- 2000 to 7: the programs, the installed `SETUP.EXE` and the 64-bit part. The
  record is in the registry and does not move.
- NT 3.1 to 4.0: the programs and the installed `SETUP.EXE`. The private
  `Record` folder stays in `%SystemRoot%\RDCHID`: it is found there after any
  stop, on any drive's failure, and with its own access list. That folder then
  holds nothing else.

Drivers, INF files and the Control Panel applet stay in Windows' folders.

A folder of programs alone, with the installed Setup in the default folder,
was considered. It leaves a folder in the root of the system drive on 95 to Me
that the user did not choose, and does not make the programs any safer.

## 3. How the folder is found again

`HKLM\Software\RDC\WinHid Setup`, value `Folder` (REG_SZ, a full path without
a final backslash). On 64-bit Windows it is in the native view. No value: the
default folder. The key is not below `Software\RDC\WinHid`, because `/purge`
deletes that one before a removal is over.

Order of an installation into a chosen folder:

1. The folder is judged (section 4), made, and Setup's lock taken (section 8).
2. Every fact is read again under the lock, `Folder` first.
3. `Folder` is written and the registry flushed. Everything else follows.

A stop between 1 and 3 leaves an empty folder, on 95 to Me with the lock file
in it. The lock file alone counts as nothing.

Order of a removal: `Folder` is deleted after the record is gone, as the last
write. A stop before that leaves the value, and the next run finds what is
left. The key goes with it, and `Software\RDC` when nothing is in it.

`Folder` binds a run when the folder it names has anything in it, or a record
says that RDC WinHID is installed. Otherwise a first installation was stopped
before it wrote a file: the value is only the suggestion, and another choice
replaces it. The marker of a helper job that may still run (95 to Me) is such a
file, so a run with another folder cannot miss it.

On 95 to Me the disk is written between the deletion of the record and that of
`Folder`: otherwise a power cut could bring the record back whole with nothing
left that names its folder. What it can still bring back are emptied files. A
folder with nothing but files without content, also in `PKG` and `SAVE`, is
taken as an empty one.

95 to Me: when Setup runs from a folder that holds its record, that is the
folder, whatever the registry says: a registry put back from a backup must not
part a removal from its saved originals. For the same reason a folder with a
record is taken when the user names it: Setup then goes on with that
installation, as it does in the default folder, and the window shows its first
page again. A removal after such a backup is started from the folder, or from
that page.

An installation of 0.1.0.0 or before has no value and a record: it stays in
the default folder. An update never moves a folder. `/DIR=` with another
folder than the installed one is refused.

Where the drive of the bound folder is not there:

- 95 to Me: Setup refuses and names the folder, for the saved originals are in
  it.
- NT 3.1 to 7: an installation is refused. A removal goes on: a program whose
  drive has no root is gone, and nothing on that drive is flushed. A drive that
  is there and cannot be read is an error, as before.

### 95 to Me: the 8.3 form

`Folder` has the name as the user wrote it, and that is what Setup shows. All
paths Setup uses and records are the 8.3 form Windows gives the folder once it
is made: `WININIT.INI`, the 16-bit helper and `COMMAND.COM` take no other, and
the record, the queue and the undo compare paths as text. The uninstall
command and the check at the next start then need no quotation marks. The
value `Short` has that form, so that a folder whose 8.3 name changed (a copy
to another disk) is told: Setup refuses and names both.

## 4. Which folders are taken

One rule for all Setups, `setup_folder_name`, `setup_folder_fits` and
`setup_folder_holds` in `src/nt/setup/setupargs.c`:

- `X:\` and at least one name; no name from a server, no `\\?\`.
- 80 characters at most: Program Manager, `WIN.INI` and the 95 helper have
  short limits, and the longest file below the folder must still fit.
- Printable ASCII without `" * / : < > ? |`, and without `,` `;` `=` `[` `]`
  `+` `%`, which INI files, Program Manager and command lines read otherwise.
  No `.` or `..`, no name that ends with a dot or a blank, no device name.
- NT 3.1 to 3.51: no blanks. Program Manager there refuses a command whose
  path has quotation marks (`portshell.c`, `program_command`).
- No name longer than the volume takes (`lpMaximumComponentLength`): 8.3 on
  a FAT volume under NT 3.1.

And what the system says about it:

- A local hard disk (`DRIVE_FIXED`). A letter made by `SUBST` is refused where
  Windows tells: it is not there at the next start.
- Not Windows' folder, its system folder, or one below them, save the default.
- Not a link to another place, nor below one (NT). An 8.3 name of a folder
  that has a longer one is replaced by that (NT): the file port compares names
  with those the disk has.
- Not there, or empty, or bound to this installation. A folder with anything
  else in it is refused: Setup would have to tell its files from others, and
  on NTFS it could not protect its programs without changing the access of
  other people's files.
- No file of an earlier removal waits there for the next start.

## 5. Access on NTFS

`SETUP.EXE` and the settings program run as administrator, and the status
program at every logon, so nobody else may change them. A chosen folder is
made with an access list of its own that does not inherit: administrators and
the system all, users read and run. An empty folder that is there already is
removed and made anew, so that its owner is not an ordinary user. Folders
above it that Setup makes inherit as usual. A FAT volume has no access lists;
the default folder has none on FAT either.

Whoever may delete or rename a folder above the chosen one can put another in
its place. That is so under most folders a person makes: Windows 2000 gives
everybody everything on a new disk, and Vista and 7 let every user change what
lies below a folder made in a drive's root. On Windows 2000 to 7 Setup reads the
access lists of the folders above and the window asks before it goes on. `/DIR=`
is an answer already, and the plan says it. On NT 3.1 to 4.0 the
Windows folder itself is no better protected by default, and Setup asks nothing.

## 6. The window and the switch

The window has a page of its own for the folder, between the devices and the
check, in a first installation only: an installed system has its folder, and
the check names it. The engines give the page:

- the folder now, and the suggested one: what `/DIR=` said, what a first try
  that was stopped had chosen, or the default;
- a check of a text, which says one code (`enum setup_folder_code` in
  `src/nt/setup/setupargs.h`, the first eleven as `enum wiz_folder_code` of the
  window) and writes nothing. A text that is refused leaves the choice before;
- "others can change it" as one of the codes (section 5): the page asks, and
  the same text with the user's yes is taken.

The words are the window's. The command line has its own, one a code
(`setup_folder_sentence`). The plan is made for the folder that was taken, the
facts read again under the lock are for the same one, and the plan names a
folder that is not the default.

`/DIR=<folder>`, in quotation marks where it has a blank, for `/yes`, `/list`
and the window, where it fills the field. Not with `/uninstall`, `/verify`,
`/recover`, `/resume`, `/restore` or `/shellitems`. A folder that is refused ends the run
with result 1 and the same sentence. The root `SETUP.EXE` passes the switch on.

## 7. What holds the path

| Where | How it follows |
|---|---|
| Add/Remove Programs, uninstall command | from the folder; on NT in quotation marks where it has a blank |
| Start menu and Program Manager items, Startup item, `Run`, the check at the next start | from the folder, as before |
| Control Panel applet | 95 to Me: the uninstall command, as before; NT: `Folder`, then the default |
| Status program: "give this device back" | reads `Folder` from HKLM, never its own place |
| Status program: settings, calibration, report | the programs beside it, as before |
| Setup, which status program to stop | from the folder |
| Setup, whether it is the installed copy | 95 to Me: its own folder is the one found; x64: as before, once the folder is known |
| 64-bit Setup | the request to the 64-bit part carries the folder; the part finds an installed one itself |
| 2000 to 7: table of programs, `SHA256.NEW`, files that wait for the next start | from the folder; `RDCHID.CPL` stays below Windows |
| NT 3.1 to 4.0: objects named `RDCHID\...` in the plan and the record | the name stays; it stands for the folder. The record's format does not change |
| NT 3.1 to 4.0: the group's file name `RDCWHID.GRP` | stays in `%SystemRoot%\RDCHID`, which is there with the record |
| NT 3.1 to 4.0: a running `SETUP.EXE` set aside until the next start | beside the folder, on its own drive |
| Flushes of a volume | the folder's volume too, where it is another |
| Messages that name `RDCHID\SETUP.EXE` | the folder |

The list of Program Manager items names the folder each item belongs to
(record 0011). It is as valid as before, since the folder does not change
while the list is there.

## 8. Setup's lock

On 95 to Me the lock is a file in the folder. Two Setups with two folders
would not see each other, so the lock is also a named event that lives to the end of
the run: a removal deletes the lock file before it deletes the folder and
`Folder`. The first fact read under it is `Folder`.

## 9. Removal

Only the files Setup placed are deleted, as before. The folder goes when it is
empty, at the next start where Setup runs from it. A file somebody else put
there stays, with the folder. Folders above it that Setup made stay.

## 10. Tests

Host: the rule's table, with a mutation for each condition; for each engine an
installation, update, repair and removal in a chosen folder; the same stopped
at every change, and then finished, removed, or run with another folder; the
default without `Folder` against the snapshots of before; a folder with other
files; a drive that is gone; two Setups with two folders. Guest: section
"rows" of the test plan, one default and one chosen folder on each family, a
path with a blank from 95 and NT 4.0 on, 8.3 on NT 3.1.
