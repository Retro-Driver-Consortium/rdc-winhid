# 0051 Repair

Status: proposed. The first page of the Setup window offers it for an
installation of the same version. It follows record 0011 (the plan of NT 3.1 to
4.0), record 0019 (2000 to 7) and record 0033 (95 to Me).

## 1. What it is

A repair is the update of an installation to the version it has: the same
parts, without the pages for devices and folder. It has no code of its own that
writes. What an update may write, it may write, and what an update leaves, it
leaves.

| | Put in place again | Never touched |
|---|---|---|
| All | the files of RDC WinHID that are missing or differ, services and registry entries, menu items | the drivers and settings from before that Setup keeps for the removal, the user's settings, the calibration |
| 95 to Me | everything the plan of a new run compares: files, `SYSTEM.INI`, device entries | `SAVE`, the originals in the record |
| NT 3.1 to 4.0 | what the plan of `/upgrade` compares, and the menu items (section 3) | the originals in `Record` |
| 2000 to 7 | every driver is given to its device again, also where it seems to work | the recorded driver of each device |

The record is written as for an update. It keeps the first original of each
item, because an item that is already recorded is not recorded again.

## 2. What it does not do

- A file or a value that someone else changed after the installation, and that
  Setup cannot tell from its own, stays as in an update. The plan names it.
- It takes back no choice: a device that was left out stays out.
- A cut run is not repaired. It is finished or taken back first.
- The installed copy of Setup has no package and cannot repair on 95 to Me.

## 3. Menu items on NT 3.x and 4.0

A run over a complete installation, a repair among them, reads the items Setup
made. One that is missing is made at once and not at the next logon, because no
driver waits. One that is there twice with the command of Setup stays once. An
item of the same name with another command stays, and so does a group that was
there before; a removal then leaves that group.

NT 3.50 is asked for group names only, because its Program Manager can stop when
it lists a group. There Setup makes the items it could not make before, but it
does not notice one that was deleted later. Removing and installing RDC WinHID
brings that one back.

If Program Manager does not take them, the run ends with 4 and says so. The next
run tries again.

## 4. Stops

There is no new state. A repair that is cut is an update that is cut, which the
next run finishes. On 2000 to 7 the record has no `First` value, so the window
offers no undo.
