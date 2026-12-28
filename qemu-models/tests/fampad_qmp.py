# SPDX-License-Identifier: GPL-2.0-only
# The command sequences and the packet formulas follow Linux v6.12
# drivers/input/mouse (psmouse-base.c, synaptics.c, alps.c, elantech.c,
# focaltech.c, cypress_ps2.c, sentelic.c, lifebook.c, byd.c), as the model
# they read does (record 0027, section 3.7).
"""Read the fampad PS/2 pad families in a paused, headless QEMU PC.

    python fampad_qmp.py --qemu <qemu-system-x86_64> --bios <firmware dir>
    python fampad_qmp.py --engine <shared library of fampad_core.c>

The second form runs the same exchanges against the model's engine without
an emulator (gcc -shared -fPIC -o libfampad.so hw/input/fampad_core.c).
Each family is started on its own machine, reset, met with every detection
probe of the other families, switched to its native mode with the Linux set-up
sequence and touched once; the packet is decoded with the Linux formulas.
A second round meets each family with its fault switch on: the pad is
identified, stops at the third byte of its set-up and is a plain mouse after a
reset.
"""

import argparse
import ctypes
import json
from pathlib import Path
import subprocess
import sys
from threading import Timer
import time

DEVICE = "/machine/peripheral/tp"
ACK = 0xfa
FAMILIES = ["plain", "alps-v1", "alps-v3", "alps-v3r", "alps-v4", "alps-v5", "alps-v6",
            "alps-v7", "alps-v8", "syn-old", "elan-v1", "focaltech", "cypress",
            "sentelic", "lifebook", "byd"]
# the coordinate ranges Linux reports (fam_range)
RANGES = {
    "alps-v1": (0, 1023, 0, 767), "alps-v3": (0, 2000, 0, 1400), "alps-v3r": (0, 2000, 0, 1400),
    "alps-v4": (0, 2000, 0, 1400), "alps-v5": (0, 1152, 0, 512), "alps-v6": (0, 2047, 0, 1535),
    "alps-v7": (0, 0xfff, 0, 0x7ff), "alps-v8": (0, 5120, 0, 2816), "alps-v8-ss5": (0, 3840, 0, 2048),
    "syn-old": (1472, 5472, 1408, 4448), "elan-v1": (32, 544, 32, 352),
    "focaltech": (0, 3072, 0, 1664), "cypress": (0, 1600, 0, 900), "sentelic": (0, 967, 0, 711),
    "lifebook": (0, 1023, 1, 1024), "byd": (0, 11220, 0, 6630),
}


def scale(pm, lo, hi):
    return lo + pm * (hi - lo) // 1000


class QemuPort:
    def __init__(self, config, device):
        args = [str(config.qemu.resolve()), "-machine", "pc,accel=tcg", "-display", "none",
                "-nodefaults", "-nic", "none", "-S", "-L", str(config.bios.resolve()),
                "-qmp", "stdio", "-device", device]
        self.proc = subprocess.Popen(
            args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        self.watchdog = Timer(120, self.proc.kill)
        self.watchdog.start()
        assert "QMP" in json.loads(self.proc.stdout.readline())
        self.qmp("qmp_capabilities")

    def close(self):
        if self.proc.poll() is None:
            try:
                self.qmp("quit")
                self.proc.wait(timeout=3)
            except (AssertionError, OSError, subprocess.TimeoutExpired):
                pass
            if self.proc.poll() is None:
                self.proc.kill()
        self.proc.communicate(timeout=5)
        self.watchdog.cancel()

    def qmp(self, command, **args):
        self.proc.stdin.write(json.dumps({"execute": command, "arguments": args}).encode() + b"\n")
        self.proc.stdin.flush()
        while True:
            line = self.proc.stdout.readline()
            assert line, "QMP EOF"
            response = json.loads(line)
            if "event" in response:
                continue
            assert "return" in response, response
            return response["return"]

    def io(self, command):
        result = self.qmp("human-monitor-command", **{"command-line": command}).strip()
        if command.startswith("i/"):
            return int(result.split(" = ")[1], 0)
        assert not result, (command, result)
        return None

    def write(self, byte):
        self.io("o/b 0x64 0xd4")
        self.io(f"o/b 0x60 {byte:#x}")

    def read(self, polls=25):
        for _ in range(polls):
            status = self.io("i/b 0x64")
            if status & 0x21 == 0x21:
                return self.io("i/b 0x60")
            time.sleep(0.002)
        return None

    def set(self, prop, value):
        self.qmp("qom-set", path=DEVICE, property=prop, value=value)

    def get(self, prop):
        return self.qmp("qom-get", path=DEVICE, property=prop)


class EnginePort:
    """The same exchanges on fampad_core.c, without QEMU."""

    def __init__(self, lib, family, opts, fail=0, silent=False):
        self.lib = lib
        self.dev = ctypes.create_string_buffer(lib.fam_size())
        lib.fam_init(self.dev, FAMILIES.index(family), opts, 0)
        if fail:
            assert lib.fam_fail(self.dev, fail, int(silent))

    def close(self):
        pass

    def write(self, byte):
        self.lib.fam_write(self.dev, byte)

    def read(self, polls=25):
        byte = self.lib.fam_read(self.dev)
        return None if byte < 0 else byte

    def set(self, prop, value):
        v = [int(x) for x in str(value).split()]
        if prop == "touch":
            if not v:
                self.lib.fam_touch(self.dev, 0, None, 0, 0, 0)
            else:
                xy = [v[0], v[1]] + v[5:]
                array = (ctypes.c_int * len(xy))(*xy)
                self.lib.fam_touch(self.dev, v[3], array, len(xy) // 2, v[2], v[4])
            self.lib.fam_report(self.dev)
        elif prop == "move":
            self.lib.fam_move(self.dev, *v)
        elif prop == "stick":
            self.lib.fam_stick(self.dev, *v)
        else:
            raise KeyError(prop)

    def get(self, prop):
        if prop == "native":
            return bool(self.lib.fam_native(self.dev))
        raise KeyError(prop)


OPTS = {"ss5": 0x01, "buttonpad": 0x02, "dualpoint": 0x04, "lifebook6": 0x10}


class Reading:
    def __init__(self, port, name):
        self.port = port
        self.name = name
        self.failures = 0

    def check(self, ok, what):
        print(f"{'PASS' if ok else 'FAIL'} {self.name}: {what}")
        self.failures += not ok

    def drain(self):
        while self.port.read(polls=3) is not None:
            pass

    def command(self, cmd, arg=None, nresp=0):
        """libps2 ps2_command: the reply bytes, or None when a byte is refused."""
        self.drain()
        self.port.write(cmd)
        if self.port.read() != ACK:
            self.drain()
            return None
        if arg is not None:
            self.port.write(arg)
            if self.port.read() != ACK:
                self.drain()
                return None
        reply = []
        for _ in range(nresp):
            byte = self.port.read()
            if byte is None:
                return None
            reply.append(byte)
        return reply

    def sendbyte(self, byte):
        self.drain()
        self.port.write(byte)
        return self.port.read()

    def getinfo(self):
        return self.command(0xe9, nresp=3)

    def sliced(self, value):
        self.command(0xe6)
        for shift in (6, 4, 2, 0):
            self.command(0xe8, (value >> shift) & 3)

    def reset(self):
        return self.command(0xff, nresp=2) == [0xaa, 0x00]

    def packet(self):
        data = []
        while (byte := self.port.read(polls=10)) is not None:
            data.append(byte)
        return data

    def touch(self, text):
        self.drain()
        self.port.set("touch", text)
        return self.packet()

    # ---- the detection functions ----

    def synaptics(self):
        for _ in range(4):
            self.command(0xe8, 0)
        reply = self.getinfo()
        return bool(reply) and reply[1] == 0x47

    def alps_rpt(self, init, cmd):
        if init and self.command(0xe8, 0) is None:
            return None
        for _ in range(3):
            if self.command(cmd) is None:
                return None
        return self.getinfo()

    def alps(self):
        e6 = self.alps_rpt(True, 0xe6)
        if not e6 or e6[0] & 0xf8 or e6[1] or e6[2] not in (10, 100):
            return None
        e7, ec = self.alps_rpt(True, 0xe7), self.alps_rpt(True, 0xec)
        self.command(0xea)
        if not e7 or not ec:
            return None
        if e7 == [0x33, 0x02, 0x0a]:
            return 0x100
        if e7 == [0x73, 0x00, 0x14]:
            return 0x600
        if e7 == [0x73, 0x02, 0x64] and ec[2] == 0x8a:
            return 0x400
        if e7 == [0x73, 0x03, 0x50] and ec[0] == 0x73 and ec[1] in (1, 2):
            return 0x500
        if ec[0] == 0x88 and ec[1] & 0xf0 in (0xb0, 0xc0):
            return 0x700
        if ec[0] == 0x88 and ec[1] == 0x08:
            return 0x310
        if ec[0] == 0x88 and ec[1] == 0x07 and 0x90 <= ec[2] <= 0x9d:
            return 0x300
        if e7[:2] == [0x73, 0x03] and e7[2] in (0x14, 0x28):
            return 0x800
        return None

    def elantech(self):
        self.command(0xf6)
        for cmd in (0xf5, 0xe6, 0xe6, 0xe6):
            self.command(cmd)
        if self.getinfo() not in ([0x3c, 0x03, 0xc8], [0x3c, 0x03, 0x00]):
            return False
        self.sliced(0x01)
        ver = self.getinfo()
        return bool(ver) and ver[0] != 0 and (ver[1] == 0 or ver[2] not in (200, 100, 80, 60, 40, 20, 10))

    def cypress_cmd(self, cmd, nresp=3):
        for shift in (0, 2, 4, 6):
            self.command(0xe8, (cmd >> shift) & 3)
        return self.command(0xe9, nresp=nresp)

    def cypress(self):
        reply = self.cypress_cmd(0)
        return bool(reply) and reply[:2] == [0x33, 0xcc]

    def fsp_read(self, reg):
        if self.sendbyte(0xf3) != ACK:
            return None
        self.sendbyte(0x66)
        self.sendbyte(0x88)
        if self.sendbyte(0xf3) != ACK:
            return None
        self.sendbyte(0x66)
        self.sendbyte(reg)
        reply = self.getinfo()
        return reply[2] if reply else None

    def fsp_write(self, reg, value):
        for byte in (0xf3, 0x55, reg, 0xf3, 0x33, value):
            self.sendbyte(byte)

    def fsp(self):
        return self.fsp_read(0x00) == 0x01

    def trackpoint(self):
        reply = self.command(0xe1, nresp=2)
        return bool(reply) and 1 <= reply[0] <= 7

    # ---- ALPS register access (alps_command_mode_*) ----

    NIBBLES = [(0xf0, None), (0xf6, None), (0xe7, None), (0xf3, 0x0a), (0xf3, 0x14),
               (0xf3, 0x28), (0xf3, 0x3c), (0xf3, 0x50), (0xf3, 0x64), (0xf3, 0xc8),
               (0xf2, "id"), (0xe8, 0), (0xe8, 1), (0xe8, 2), (0xe8, 3), (0xe6, None)]

    def nibble(self, n, v4=False):
        cmd, arg = self.NIBBLES[n]
        if v4 and n == 0:
            cmd = 0xf4
        if arg == "id":
            return self.command(cmd, nresp=1) is not None
        return self.command(cmd, arg) is not None

    def alps_addr(self, addr, v4=False):
        self.command(0xf5 if v4 else 0xec)
        for shift in (12, 8, 4, 0):
            self.nibble((addr >> shift) & 0xf, v4)

    def alps_read(self, addr, v4=False):
        self.alps_addr(addr, v4)
        reply = self.getinfo()
        return reply[2] if reply and (reply[0] << 8 | reply[1]) == addr else None

    def alps_write(self, value, v4=False):
        self.nibble(value >> 4, v4)
        self.nibble(value & 0xf, v4)


def decode(name, p, ss5=False):
    """The first contact of a native packet with the Linux formulas."""
    if name == "alps-v1":
        return p[1] | (p[0] & 7) << 7, p[4] | (p[3] & 7) << 7
    if name in ("alps-v3", "alps-v3r"):
        return ((p[1] & 0x7f) << 4 | (p[4] & 0x30) >> 2 | (p[0] & 0x30) >> 4,
                (p[2] & 0x7f) << 4 | p[4] & 0x0f)
    if name == "alps-v4":
        return ((p[1] & 0x7f) << 4 | (p[3] & 0x30) >> 2 | (p[0] & 0x30) >> 4,
                (p[2] & 0x7f) << 4 | p[3] & 0x0f)
    if name == "alps-v5":
        return (p[1] & 0x7f) | (p[4] & 0x0f) << 7, (p[2] & 0x7f) | (p[4] & 0xf0) << 3
    if name == "alps-v6":
        return p[1] | (p[3] & 0x78) << 4, p[2] | (p[4] & 0x78) << 4
    if name == "alps-v7":
        return ((p[2] & 0x80) << 4 | (p[2] & 0x3f) << 5 | (p[3] & 0x30) >> 1 | p[3] & 7,
                0x7ff - (p[1] << 3 | p[0] & 7))
    if name == "alps-v8":
        return ((p[0] & 7) | (p[1] << 3) & 0x78 | (p[1] << 2) & 0x380 | (p[2] << 5) & 0x1c00,
                (p[2] & 0xf) | (p[3] >> 2) & 0x30 | (p[4] << 6) & 0x3c0 | (p[4] << 5) & 0xc00)
    if name == "syn-old":
        return (p[1] & 0x1f) << 8 | p[2], 1408 + 4448 - ((p[4] & 0x1f) << 8 | p[5])
    if name == "elan-v1":
        return (p[1] & 0x0c) << 6 | p[2], 352 - ((p[1] & 3) << 8 | p[3])
    if name == "focaltech":
        return (p[7] & 0x0f) << 8 | p[8], 1664 - (p[9] << 8 | p[10])
    if name == "cypress":
        return (p[1] & 0x70) << 4 | p[2], (p[1] & 7) << 8 | p[3]
    if name == "sentelic":
        return p[1] << 2 | (p[3] >> 2) & 3, p[2] << 2 | p[3] & 3
    if name == "lifebook":
        return p[1] | (p[0] & 0x30) << 4, 1024 - (p[2] | (p[0] & 0xc0) << 2)
    if name == "byd":
        return p[1] * 44, (255 - p[2]) * 26
    raise KeyError(name)


def native_setup(r, name, opts):
    """The Linux set-up of each family; returns the packet size of one contact."""
    if name == "alps-v1":
        r.getinfo(); r.command(0xf5); r.command(0xf5); r.command(0xf3, 0x0a)
        for _ in range(4):
            r.command(0xf5)
        r.command(0xf4); r.command(0xf0); r.command(0xea)
        return 6
    if name in ("alps-v3", "alps-v3r", "alps-v7"):
        reg = 0x0004 if name == "alps-v3" else 0xc2c4
        r.alps_rpt(False, 0xec)
        value = r.alps_read(reg)
        r.check(value is not None, f"read register {reg:04x}")
        r.alps_write((value or 0) | (0x06 if name == "alps-v3" else 0x02))
        r.command(0xea)
        r.command(0xf3, 0x64)
        return 6
    if name == "alps-v4":
        r.alps_rpt(False, 0xec)
        value = r.alps_read(0x0004, v4=True)
        r.alps_write((value or 0) | 0x02, v4=True)
        r.command(0xea)
        for rate in (0xc8, 0x64, 0x50):
            r.command(0xf3, rate)
        r.command(0xf2, nresp=1)
        return 8
    if name == "alps-v5":
        r.command(0xea); r.command(0xf3, 0x64); r.command(0xf3, 0x28)
        return 6
    if name == "alps-v6":
        r.command(0xec); r.getinfo(); r.command(0xf5); r.command(0xf5)
        r.command(0xe7); r.command(0xe6); r.command(0xe7); r.getinfo()
        r.command(0xf4)
        v6 = [(0xf4, None), (0xf3, 0x0a), (0xf3, 0x14), (0xf3, 0x28), (0xf3, 0x3c),
              (0xf3, 0x50), (0xf3, 0x64), (0xf3, 0xc8), (0xf2, 1), (0xe9, 3), (0xe8, 0),
              (0xe8, 1), (0xe8, 2), (0xe8, 3), (0xe7, None), (0xe6, None)]
        for word in (0x0a0, 0x000, 0x181):
            for shift in (0, 4, 8):
                cmd, arg = v6[(word >> shift) & 0xf]
                if cmd in (0xf2, 0xe9):
                    r.command(cmd, nresp=arg)
                else:
                    r.command(cmd, arg)
        r.command(0xf5); r.command(0xec)
        return 6
    if name == "alps-v8":
        r.command(0xea); r.command(0xea); r.command(0xf3, 0x64); r.command(0xf3, 0x28)
        return 6
    if name == "syn-old":
        r.sliced(0xc0); r.command(0xf3, 0x14)
        return 6
    if name == "elan-v1":
        for reg, value in ((0x10, 0x16), (0x11, 0x8f)):
            r.sliced(0x11); r.sliced(reg); r.sliced(value); r.command(0xe6)
        return 4
    if name == "focaltech":
        for arg in (0, 0, 0, 1):
            r.command(0xf8, arg)
        r.command(0xe6)
        return 12
    if name == "cypress":
        r.cypress_cmd(0x11)
        return 5
    if name == "sentelic":
        for rate in (200, 200, 80):
            r.command(0xf3, rate)
        r.check(r.command(0xf2, nresp=1) == [4], "4-byte packet format")
        r.fsp_write(0x90, 0x1d)
        return 4
    if name == "lifebook":
        r.command(0xe8, 0x07)
        r.sendbyte(0x07)
        return 3
    if name == "byd":
        for rate in (0xc8, 0x64, 0x50):
            r.command(0xf3, rate)
        r.command(0xf2, nresp=1)
        r.command(0xf4)
        for cmd, arg in ((0xe2, 0), (0xe0, 2), (0xd1, 2), (0xe0, 0), (0xe2, 1)):
            r.command(cmd, arg)
        return 4
    return 3


def read_family(port, name, opts):
    r = Reading(port, name + "".join(f",{k}" for k, v in OPTS.items() if opts & v))
    r.check(r.reset(), "reset answers FA AA 00")
    probes = (("synaptics_detect", r.synaptics, name == "syn-old"),
              ("alps_identify", lambda: r.alps() is not None, name.startswith("alps")),
              ("cypress_detect", r.cypress, name == "cypress"),
              ("elantech_detect", r.elantech, name == "elan-v1"),
              ("TP_READ_ID", r.trackpoint, False),
              ("fsp_detect", r.fsp, name == "sentelic"))
    for what, probe, expected in probes:
        r.check(probe() == expected, f"{what} {'finds' if expected else 'refuses'} the pad")
        r.reset()
    r.check(r.port.get("native") is False, "relative after the probes")
    size = native_setup(r, name, opts)
    r.command(0xf4)
    if name == "plain":
        data = r.touch("500 500 60 1 0")
        data = r.touch("520 490 60 1 0")
        r.check(data == [0x08, 20, 10, 0][:len(data)] and len(data) in (3, 4), "relative packet")
        return r.failures
    r.check(r.port.get("native") is True, "native after the Linux set-up")
    data = r.touch("300 600 50 1 0")
    r.check(len(data) == size, f"one {size}-byte report (got {len(data)})")
    if len(data) >= size:
        key = "alps-v8-ss5" if name == "alps-v8" and opts & OPTS["ss5"] else name
        x0, x1, y0, y1 = RANGES[key]
        x, y = decode(name, data, bool(opts & OPTS["ss5"]))
        ex, ey = scale(300, x0, x1), scale(600, y0, y1)
        if name == "byd":
            ex, ey = ex // 44 * 44, ey // 26 * 26
        r.check((x, y) == (ex, ey), f"contact at {x}, {y} (expected {ex}, {ey})")
    r.touch("")
    return r.failures


NO_FAULT = ("plain", "lifebook")      # fam_fail refuses them
FAIL_AT = 3


def read_fault(port, name, silent):
    """The set-up of the pad stops at byte FAIL_AT; a reset gives a plain mouse."""
    r = Reading(port, f"{name},fail={FAIL_AT}" + (",failsilent" if silent else ""))
    refusal = None if silent else 0xfe
    r.reset()
    if name == "syn-old":
        known = r.synaptics() and r.reset() and r.synaptics()
    elif name == "cypress":
        known = r.cypress() and r.reset() and r.cypress()
    elif name.startswith("alps"):
        known = r.alps() is not None and r.reset() and r.alps() is not None
    elif name == "elan-v1":
        known = r.elantech()
    elif name == "sentelic":
        known = r.fsp()
    elif name == "focaltech":
        r.command(0xe6)
        for arg in (0, 0, 0, 2):
            r.command(0xe8, arg)
        known = r.getinfo() == [0, 24, 13]
    else:
        for _ in range(4):
            r.command(0xe8, 3)
        known = r.getinfo() == [0, 3, 100] and r.reset()
    r.check(bool(known), "identified before the fault")
    r.check([r.sendbyte(0xe6) for _ in range(FAIL_AT + 1)] == [ACK] * (FAIL_AT - 1) + [refusal] * 2,
            f"stops at byte {FAIL_AT} and after it")
    r.check(r.sendbyte(0xf4) == refusal, "refuses to stream" if not silent else "does not answer the enable")
    if isinstance(port, QemuPort):
        r.check(port.get("failures") == 1, "one failure counted")
    r.check(r.reset() and r.port.get("native") is False, "the reset works")
    r.command(0xf4)
    r.touch("500 500 60 1 0")
    r.check(r.touch("520 490 60 1 0") == [0x08, 20, 10], "plain mouse packet")
    return r.failures


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--qemu", type=Path)
    parser.add_argument("--bios", type=Path)
    parser.add_argument("--engine", type=Path)
    parser.add_argument("--family", action="append", choices=FAMILIES)
    config = parser.parse_args()
    if bool(config.engine) == bool(config.qemu and config.bios):
        parser.error("give --qemu and --bios, or --engine")
    lib = None
    if config.engine:
        lib = ctypes.CDLL(str(config.engine.resolve()))
        lib.fam_size.restype = ctypes.c_uint
    runs = [(name, 0) for name in (config.family or FAMILIES)]
    if not config.family:
        runs += [("alps-v7", OPTS["buttonpad"]), ("alps-v8", OPTS["ss5"]),
                 ("alps-v3", OPTS["dualpoint"])]
    failures = 0
    for name, opts in runs:
        if lib:
            port = EnginePort(lib, name, opts)
        else:
            device = f"fampad,id=tp,family={name}" + "".join(
                f",{k}=on" for k, v in OPTS.items() if opts & v)
            port = QemuPort(config, device)
        try:
            failures += read_family(port, name, opts)
        finally:
            port.close()
    for name in config.family or FAMILIES:
        for silent in (False, True):
            if name in NO_FAULT:
                continue
            if lib:
                port = EnginePort(lib, name, 0, FAIL_AT, silent)
            else:
                port = QemuPort(config, f"fampad,id=tp,family={name},fail={FAIL_AT}" +
                                (",failsilent=on" if silent else ""))
            try:
                failures += read_fault(port, name, silent)
            finally:
                port.close()
    print(f"{'FAIL' if failures else 'PASS'}: {failures} failed checks")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
