#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The Windows 95 game pad reading (record 0037, section 5). See README.md."""
import argparse
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent

OEM_KEY = r"HKEY_LOCAL_MACHINE\System\CurrentControlSet\control\MediaProperties\PrivateProperties\Joystick\OEM\RDCUPAD"
CURRENT_KEY = (r"HKEY_LOCAL_MACHINE\System\CurrentControlSet\control\MediaResources\joystick"
               r"\msjstick.drv<0000>\CurrentJoystickSettings")
# JOY_HWS_HASZ, HASPOV, ISGAMEPAD, HASR, HASU, HASV; ten buttons.
OEM_DATA = struct.pack("<II", 0x01880023, 10)
# JOYREGHWCONFIG: the settings, JOY_US_PRESENT | JOY_US_ISOEM, no
# calibration (VJOYD's default range), JOY_HW_CUSTOM.
CONFIGURATION = OEM_DATA + struct.pack("<I", 6) + bytes(92) + struct.pack("<II", 1, 0)


def hexes(data):
    return "hex:" + ",".join(f"{byte:02x}" for byte in data)


def registry():
    current = ""
    # All four of the VxD's slots: with a mini-driver on each of the first
    # four ids, VJOYD asks no resources of the devnode (CONFIGH.C).
    for number in (1, 2, 3, 4):
        current += (f'"Joystick{number}OEMName"="RDCUPAD"\n'
                    f'"Joystick{number}OEMCallout"="rdcupad.vxd"\n'
                    f'"Joystick{number}Configuration"={hexes(CONFIGURATION)}\n')
    return rf"""REGEDIT4

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run]
"PADPROBE"="C:\\E0\\JOYPROBE.EXE"

[HKEY_LOCAL_MACHINE\Enum\Root\Media\0099]
"Class"="MEDIA"
"HardwareID"="*RDCUPAD"
"DeviceDesc"="Game Pad (RDC)"
"Mfg"="Retro Driver Consortium"
"Driver"="Media\\0099"
"ConfigFlags"=hex:00,00,00,00

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Media\0099]
"DriverDesc"="Game Pad (RDC)"
"DevLoader"="mmdevldr.vxd"
"Driver"="vjoyd.vxd"

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Media\0099\Drivers]
"SubClasses"="joystick"

[HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\Media\0099\Drivers\joystick\msjstick.drv]
"Description"="Game Pad (RDC)"
"Driver"="msjstick.drv"

[{OEM_KEY}]
"OEMName"="Game Pad (RDC)"
"OEMCallout"="rdcupad.vxd"
"OEMData"={hexes(OEM_DATA)}

[{CURRENT_KEY}]
{current}"""


SYSTEM_FILES = ("vjoyd.vxd", "msjstick.drv", "joy.cpl", "rdcupad.vxd")
def replaced(source, target):
    """The batch lines that copy a file over whatever is there. A file that
    cannot be deleted fails the setup, so no older one is taken for it."""
    return (f"IF EXIST {target} C:\\WINDOWS\\COMMAND\\ATTRIB.EXE -R {target}\n"
            f"IF EXIST {target} DEL {target}\n"
            f"IF EXIST {target} GOTO fail\n"
            f"COPY /Y {source} {target}\n"
            f"IF NOT EXIST {target} GOTO fail\n")


SETUP_BATCH = ("@ECHO OFF\nC:\nIF NOT EXIST C:\\E0\\NUL MD C:\\E0\n"
               + "".join(replaced(f"D:\\{name.upper()}", f"C:\\WINDOWS\\SYSTEM\\{name.upper()}")
                         for name in SYSTEM_FILES)
               + replaced("D:\\JOYPROBE.EXE", "C:\\E0\\JOYPROBE.EXE")
               + replaced("D:\\PAD.REG", "C:\\E0\\PAD.REG")
               + replaced("D:\\E0AUTO.BAT", "C:\\AUTOEXEC.BAT")
               + "ECHO E0 SETUP OK 95>COM1\nGOTO end\n:fail\nECHO E0 SETUP FAIL 95>COM1\n:end\n")
# The first release's real-mode REGEDIT refuses the floppy's MS-DOS, so the
# import runs from the disk before Windows loads.
DISK_AUTOEXEC = ("@ECHO OFF\nIF EXIST C:\\E0\\REG.DON GOTO end\nC:\nCD \\WINDOWS\n"
                 "REGEDIT /L:SYSTEM.DAT /R:USER.DAT \\E0\\PAD.REG\nCD \\\n"
                 "ECHO done>C:\\E0\\REG.DON\n:end\n")


def crlf(text):
    return text.replace("\n", "\r\n").encode("ascii")


def run(args):
    sys.path[:0] = [str(args.shared)]
    import qemuguest as q
    import run_desktop_serial as desk

    work = args.work
    medium = work / "medium"
    medium.mkdir(parents=True)
    for name in SYSTEM_FILES + ("joyprobe.exe",):
        (medium / name.upper()).write_bytes((args.package / name).read_bytes())
    (medium / "PAD.REG").write_bytes(crlf(registry()))
    (medium / "E0AUTO.BAT").write_bytes(crlf(DISK_AUTOEXEC))
    image = desk.Fat12(args.boot_floppy.read_bytes())
    for name in desk.BOOT95_DROP:
        image.delete(name)
    image.add("AUTOEXEC.BAT", crlf(SETUP_BATCH))
    image.add("CONFIG.SYS", crlf("FILES=30\n"))
    floppy = work / "setup-a.img"
    floppy.write_bytes(bytes(image.img))

    disk = work / "disk.qcow2"
    q.new_overlay(str(args.qemu.with_name("qemu-img.exe")), str(args.base),
                  q.image_format(str(args.qemu.with_name("qemu-img.exe")), str(args.base)), str(disk))

    def start(tag, extra):
        command = [str(args.qemu), *desk.W95_HARDWARE, "-L", str(args.qemu.parent / "pc-bios"),
                   "-accel", "tcg",
                   "-drive", f"file={disk},format=qcow2,if=ide,index=0",
                   "-drive", f"file=fat:rw:{medium},format=raw,if=ide,index=1",
                   "-serial", f"file:{work / f'com1-{tag}.log'}",
                   "-chardev", f"file,id=dbg,path={work / f'probe-{tag}.log'}",
                   "-device", "isa-debugcon,iobase=0x402,chardev=dbg",
                   "-qmp", f"tcp:127.0.0.1:{args.port},server=on,wait=off",
                   "-display", "none", "-nic", "none", *extra]
        print(tag, " ".join(command), flush=True)
        proc = __import__("subprocess").Popen(command)
        deadline = time.monotonic() + 60
        while not q.qmp_up(args.port):
            if proc.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError(f"{tag}: QEMU did not start")
            time.sleep(1)
        return proc

    def text(name):
        path = work / name
        return path.read_text(errors="replace") if path.exists() else ""

    def wait(proc, name, marker, seconds, keys=False):
        deadline = time.monotonic() + seconds
        press = time.monotonic() + 30
        while time.monotonic() < deadline:
            if marker in text(name):
                return True
            if proc.poll() is not None:
                return False
            if keys and time.monotonic() >= press:
                q.send_chord(args.port, "ret", "qwerty")
                press = time.monotonic() + 20
            time.sleep(2)
        return False

    def shot(name):
        q.shot(args.port, str(work / f"{name}.png"), str(work / "scratch.ppm"))

    proc = start("setup", ["-boot", "a", "-drive",
                           f"file={floppy},format=raw,if=floppy,index=0,readonly=on"])
    try:
        ok = wait(proc, "com1-setup.log", "E0 SETUP ", 600, keys=True)
        time.sleep(5)
        if not ok or "E0 SETUP OK 95" not in text("com1-setup.log"):
            shot("setup-failed")
            raise RuntimeError("setup did not finish: " + text("com1-setup.log"))
    finally:
        q.stop_qemu(proc, args.port)

    # Windows makes the joystick's registry key at the first boot; the probe
    # copies the settings to it if Windows gave it another name. The reading
    # is the second boot's.
    for tag in ("first", "boot"):
        proc = start(tag, ["-boot", "c"])
        try:
            name = f"probe-{tag}.log"
            found = wait(proc, name, "probe-end", 900, keys=True)
            shot(f"probe-end-{tag}" if found else f"no-probe-{tag}")
            shown = found and wait(proc, name, "cpl-shown", 300)
            shot(f"control-panel-{tag}")
        finally:
            q.stop_qemu(proc, args.port)
        print(text(name), flush=True)
        if not (found and shown):
            return 1
    return 0 if judge(text("probe-boot.log")) else 1


def judge(log):
    """The second boot: joystick 1 reads the test image's fixed position with
    its capabilities, joystick 2 is ours with no pad, the settings are bound to
    the device's own key and the Control Panel's page opened."""
    lines = log.splitlines()
    want = {"x": 49227, "y": 16405, "z": 8202, "r": 24608, "u": 41012, "v": 57417}
    reading = False
    for line in lines:
        fields = line.split()
        if fields[:2] != ["pos", "0"] or "error" in fields:
            continue
        got = dict(zip(fields[2::2], fields[3::2]))
        # VJOYD scales 0..655 to 0..65535: a step is about 100.
        reading = (all(abs(int(got[axis]) - value) <= 200 for axis, value in want.items())
                   and got["pov"] == "9000" and got["buttons"] == "205")
    titles = lambda kind: {line.partition(" ")[2] for line in lines if line.startswith(kind + " ")}
    opened = titles("window") - titles("before")
    titles = lambda kind: {line.partition(" ")[2] for line in lines if line.startswith(kind + " ")}
    opened = titles("window") - titles("before")
    checks = {
        "joystick 1 reads the fixed position": reading,
        "joystick 1 has ten buttons and six axes": any(
            line.startswith("caps 0 name") and " buttons 10 axes 6/" in line for line in lines),
        # JOYERR_UNPLUGGED, not an id WinMM does not know.
        # Ours (the capabilities name the VxD) and unplugged.
        "joystick 2 has no pad": "pos 1 error 167" in lines and any(
            line.startswith("caps 1 name") and 'oem "rdcupad.vxd"' in line.lower() for line in lines),
        "the settings are on the device's key": any(line.startswith("binding ok") for line in lines),
        "the joystick page opened": any(line.startswith("control panel ") and int(line.split()[2]) > 31
                                        for line in lines)
                                    and any("oystick" in title for title in opened),
    }
    for name, passed in checks.items():
        print(("PASS " if passed else "FAIL ") + name)
    return all(checks.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("qemu", "base", "shared", "package", "work", "boot-floppy"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--port", type=int, required=True)
    return run(parser.parse_args())


if __name__ == "__main__":
    sys.exit(main())
