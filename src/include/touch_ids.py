# SPDX-License-Identifier: GPL-2.0-or-later
"""The grammar of touch-ids.txt (record 0030, sections 3.2 to 3.4), shared by its readers.

A line is empty, a comment (#), a shipped id, or "test-only " and a shipped id, with no other
white space. A shipped id is
USB\\VID_vvvv&PID_pppp, then optionally &REV_rrrr, then optionally &MI_nn, then optionally one
space and a comma-separated list of package tags. Ids compare without regard to case.
"""
from pathlib import Path
import re

ID = (r"USB\\VID_(?P<vid>[0-9A-F]{4})&PID_(?P<pid>[0-9A-F]{4})"
      r"(?:&REV_(?P<rev>[0-9A-F]{4}))?(?:&MI_(?P<mi>[0-9A-F]{2}))?")
ID_RE = re.compile(ID, re.IGNORECASE)
LINE_RE = re.compile(r"(?P<id>" + ID + r")(?: (?P<tags>[a-z0-9-]+(?:,[a-z0-9-]+)*))?",
                     re.IGNORECASE)
# Section 3.3: the package subsets. A tag is added here with its package.
TAGS = {"hosted", "untried"}
# A device nobody has read on a real unit: no package of its own takes it unasked (subset).
UNTRIED = "untried"
TEST_PREFIX = "test-only "


class Entry:
    """One id line: the id in upper case, its parts, its tags and whether it is test-only."""

    def __init__(self, line, number):
        self.number = number
        self.test = line.startswith(TEST_PREFIX)
        body = line[len(TEST_PREFIX):] if self.test else line
        match = LINE_RE.fullmatch(body)
        if not match:
            raise ValueError("line %d: not an id: %r" % (number, line))
        self.id = match.group("id").upper()
        self.vid = int(match.group("vid"), 16)
        self.pid = int(match.group("pid"), 16)
        self.rev = int(match.group("rev"), 16) if match.group("rev") else None
        self.mi = int(match.group("mi"), 16) if match.group("mi") else None
        tags = (match.group("tags") or "").lower()
        self.tags = tags.split(",") if tags else []
        if len(set(self.tags)) != len(self.tags):
            raise ValueError("line %d: repeated tag: %r" % (number, line))
        unknown = set(self.tags) - TAGS
        if unknown:
            raise ValueError("line %d: unknown tag %s" % (number, ", ".join(sorted(unknown))))

    def key(self):
        return (self.vid, self.pid, self.rev, self.mi)


def parse(text):
    """The entries of an id list, in order. Rejects malformed lines, unknown tags, an id
    listed twice, and an id both shipped and test-only."""
    entries, seen = [], {}
    for number, line in enumerate(text.replace("\r\n", "\n").split("\n"), 1):
        if not line or line.startswith("#"):
            continue
        entry = Entry(line, number)
        if entry.id in seen:
            raise ValueError("line %d: %s is also on line %d" % (number, entry.id, seen[entry.id]))
        seen[entry.id] = number
        entries.append(entry)
    return entries


def read(path):
    """Raises ValueError for a list outside the grammar, a byte outside ASCII included."""
    return parse(Path(path).read_bytes().decode("ascii"))


def shipped(entries):
    return [entry for entry in entries if not entry.test]


def subset(entries, tag=None):
    """Section 3.3: the shipped ids of a package; tag None is every shipped id that the
    ordinary packages bind and reserve, which leaves the untried ones out."""
    return {entry.id for entry in shipped(entries)
            if (UNTRIED not in entry.tags if tag is None else tag in entry.tags)}


def node_ids(vid, pid, rev, mi=None):
    """The hardware ids Windows gives a USB node: a whole device USB\\VID&PID&REV_r and
    USB\\VID&PID; a function the same with &MI_nn after them."""
    base = "USB\\VID_%04X&PID_%04X" % (vid, pid)
    suffix = "" if mi is None else "&MI_%02X" % mi
    return [base + "&REV_%04X" % rev + suffix, base + suffix]


def reserved(node_hardware_ids, reserved_ids):
    """Section 3.4: a node is reserved when any of its hardware ids equals a reserved id."""
    ids = {value.upper() for value in reserved_ids}
    return any(value.upper() in ids for value in node_hardware_ids)
