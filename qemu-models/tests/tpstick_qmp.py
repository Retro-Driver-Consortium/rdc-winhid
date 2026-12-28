# SPDX-License-Identifier: GPL-2.0-only
# The command bytes and answers follow Linux drivers/input/mouse/trackpoint.c
# and trackpoint.h (record 0001, section 19.9).
"""Read the TrackPoint aux port in a paused, headless QEMU PC."""

import argparse
import json
from pathlib import Path
import sys
import subprocess
from tempfile import TemporaryDirectory
from threading import Timer
import time

DEVICE = "/machine/peripheral/tp"
ACK = 0xfa
DEFAULTS = {
    0x4a: 0x80, 0x4d: 0x06, 0x57: 0x0a, 0x58: 0xff, 0x59: 0x14,
    0x5a: 0xff, 0x5c: 0x08, 0x5d: 0x87, 0x5e: 0x26, 0x5f: 0x05,
    0x60: 0x61,
}


class Machine:
    def __init__(self, config, *devices, reject=False):
        args = [str(config.qemu.resolve()), "-machine", "pc,accel=tcg", "-display", "none",
                "-nodefaults", "-nic", "none", "-S",
                "-L", str(config.bios.resolve())]
        if not reject:
            args += ["-qmp", "stdio"]
        for device in devices:
            args += ["-device", device]
        self.proc = subprocess.Popen(
            args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        self.events = set()
        self.qmp_active = False
        self.watchdog = Timer(45, self.proc.kill)
        self.watchdog.start()

    def __enter__(self):
        try:
            assert "QMP" in json.loads(self.proc.stdout.readline())
            self.qmp("qmp_capabilities")
            self.qmp_active = True
            return self
        except Exception:
            stderr = self.close()
            if stderr:
                print(stderr.decode(errors="replace"), file=sys.stderr, end="")
            raise

    def __exit__(self, *exc):
        self.close()

    def close(self):
        if self.proc.poll() is None:
            try:
                if self.qmp_active:
                    self.qmp("quit")
                    self.proc.wait(timeout=3)
            except (AssertionError, OSError, subprocess.TimeoutExpired):
                pass
            if self.proc.poll() is None:
                self.proc.kill()
        _, stderr = self.proc.communicate(timeout=5)
        self.watchdog.cancel()
        return stderr

    def qmp(self, command, **args):
        self.proc.stdin.write(json.dumps({"execute": command, "arguments": args}).encode() + b"\n")
        self.proc.stdin.flush()
        while True:
            response = self.read_qmp()
            if "event" in response:
                self.events.add(response["event"])
                continue
            assert "return" in response, response
            return response["return"]

    def read_qmp(self):
        line = self.proc.stdout.readline()
        assert line, "QMP EOF"
        return json.loads(line)

    def reset(self):
        self.events.discard("RESET")
        self.qmp("system_reset")
        while "RESET" not in self.events:
            self.events.add(self.read_qmp()["event"])

    def wait_job(self, job_id):
        for _ in range(200):
            job, = self.qmp("query-jobs")
            assert job["id"] == job_id, job
            if job["status"] == "concluded":
                assert "error" not in job, job
                self.qmp("job-dismiss", id=job_id)
                return
            time.sleep(0.05)
        raise AssertionError(job)

    def snapshot(self, action, tag):
        self.qmp(f"snapshot-{action}", **{
            "job-id": action, "tag": tag, "vmstate": "state",
            "devices": ["state"],
        })
        self.wait_job(action)

    def monitor(self, command):
        return self.qmp("human-monitor-command", **{"command-line": command}).strip()

    def get(self, prop):
        return self.qmp("qom-get", path=DEVICE, property=prop)

    def stick(self, dx, dy, buttons):
        self.qmp("qom-set", path=DEVICE, property="stick", value=f"{dx},{dy},{buttons}")

    def io(self, command):
        result = self.monitor(command)
        if command.startswith("i/"):
            return int(result.split(" = ")[1], 0)
        assert not result, (command, result)

    def send(self, byte):
        self.io("o/b 0x64 0xd4")
        self.io(f"o/b 0x60 {byte}")

    def recv(self, expected):
        for byte in expected:
            status = self.io("i/b 0x64")
            assert status & 0x21 == 0x21, (hex(status), hex(byte))
            value = self.io("i/b 0x60")
            assert value == byte, (hex(value), hex(byte))
        self.empty()

    def empty(self):
        status = self.io("i/b 0x64")
        assert status & 1 == 0, hex(status)

    def cmd(self, byte, *reply):
        self.send(byte)
        self.recv(reply)

    def tp(self, *command, reply=()):
        self.cmd(0xe2, ACK)
        for byte in command[:-1]:
            self.cmd(byte, ACK)
        self.cmd(command[-1], ACK, *reply)


def knocks(vm):
    for rates in [(200, 100, 80), (200, 200, 80)]:
        for rate in rates:
            vm.cmd(0xf3, ACK)
            vm.cmd(rate, ACK)
        vm.cmd(0xf2, ACK, 0)


def check_registers(vm, writes):
    for addr in range(256):
        assert vm.get(f"reg-{addr:02x}") == DEFAULTS.get(addr, 0), addr
        assert vm.get(f"writes-{addr:02x}") == writes.get(addr, 0), addr


def prime_mouse(vm):
    vm.cmd(0xf4, ACK)
    vm.cmd(0xf0, ACK)
    vm.cmd(0xe7, ACK)
    vm.cmd(0xe8, ACK)
    vm.cmd(3, ACK)
    vm.cmd(0xf3, ACK)
    vm.cmd(80, ACK)
    vm.stick(2, -1, 6)


def read_aux(config):
    with Machine(config, "tpstick,id=tp") as vm:
        vm.cmd(0xe1, ACK, 0x01, 0x0e)
        vm.cmd(0xf4, ACK)
        vm.cmd(0xfe, ACK)
        print("E1, F4, FE: FA 01 0E, FA, FA.")
        vm.cmd(0xff, ACK, 0xaa, 0x00)
        vm.cmd(0xf2, ACK, 0)
        vm.cmd(0xfe, 0)
        vm.cmd(0xfe, 0)
        print("F2: FA 00. Two host FE commands each replayed 00.")
        vm.cmd(0xe9, ACK, 0x00, 0x02, 0x64)
        check_registers(vm, {})
        for rate in (10, 20, 40, 60, 80, 100, 200):
            vm.cmd(0xf3, ACK)
            vm.cmd(rate, ACK)
        vm.cmd(0xf3, ACK)
        vm.cmd(7, 0xfe)
        vm.cmd(100, ACK)
        vm.cmd(0xf3, ACK)
        vm.cmd(90, 0xfe)
        vm.cmd(101, 0xfc)
        vm.cmd(0xe9, ACK, 0, 2, 100)
        print("F3 accepted all seven rates; invalid bytes gave FE then FA on correction, or FE then FC.")
        vm.tp(0x81, 0x4a, 0x90)
        vm.tp(0x4a, reply=(0x90,))
        assert vm.get("reg-4a") == 0x90 and vm.get("writes-4a") == 1
        vm.tp(0x47, 0x2c, 0x01)
        vm.tp(0x2c, reply=(0x01,))
        assert vm.get("reg-2c") == 1 and vm.get("writes-2c") == 1
        vm.cmd(0xe2, ACK)
        vm.cmd(0x47, ACK)
        vm.cmd(0x2f, 0xfe)
        vm.cmd(0x2e, ACK)
        vm.cmd(0x01, ACK)
        vm.tp(0x2e, reply=(1,))
        assert vm.get("writes-2f") == 0 and vm.get("writes-2e") == 1
        print("Invalid toggle address 2F: FE. Retried with 2E, mask 01, readback 01.")
        print("IBM E1: FA 01 0E. All 256 register defaults and counters read through QMP.")
        print("E2 81 4A 90: four ACKs. E2 4A: FA FA 90. E2 47 2C 01: four ACKs; 2C reads 01.")

        vm.cmd(0xe8, ACK)
        vm.cmd(4, 0xfe)
        vm.cmd(3, ACK)
        vm.cmd(0xe8, ACK)
        vm.cmd(4, 0xfe)
        vm.cmd(0xff, 0xfc)
        vm.cmd(0xe9, ACK, 0, 3, 100)
        vm.cmd(0xfe, 0, 3, 100)
        print("E8: invalid bytes gave FE then FA on correction, or FE then FC.")
        print("E9 immediately after FC: FA 00 03 64. FE replayed 00 03 64.")
        vm.cmd(0xe7, ACK)
        vm.cmd(0xe9, ACK, 0x10, 0x03, 0x64)
        vm.cmd(0xf4, ACK)
        vm.stick(3, -4, 5)
        vm.recv((0x2d, 0x03, 0xfc))
        vm.cmd(0xfe, 0x2d, 0x03, 0xfc)
        vm.cmd(0xe6, ACK)
        vm.stick(12, -5, 5)
        vm.recv((0x2d, 0x0c, 0xfb))
        vm.tp(0x47, 0x20, 0x80)
        vm.stick(-7, 9, 2)
        vm.recv((0x12, 0xf9, 0x09))
        vm.tp(0x47, 0x20, 0x80)
        vm.stick(-7, 9, 2)
        vm.recv((0x1a, 0xf9, 0x09))
        vm.cmd(0xe9, ACK, 0x21, 0x03, 0x64)
        vm.stick(0, 0, 0)
        vm.recv((0x08, 0x00, 0x00))
        vm.tp(0x47, 0x23, 0x01)
        vm.stick(1, 2, 4)
        vm.recv((0x08, 0x01, 0x02))
        vm.tp(0x47, 0x23, 0x01)
        vm.cmd(0xf5, ACK)
        vm.stick(4, 3, 4)
        vm.empty()
        vm.cmd(0xf0, ACK)
        vm.stick(2, -1, 6)
        vm.empty()
        vm.cmd(0xeb, ACK, 0x2e, 0x02, 0xff)
        vm.stick(2, -1, 6)
        vm.cmd(0xfe, 0x2e, 0x02, 0xff)
        vm.cmd(0xeb, ACK, 0x2e, 0x02, 0xff)
        vm.cmd(0xeb, ACK, 0x0e, 0x00, 0x00)
        for command, reply in (
            (0xe9, (ACK, 0x43, 0x03, 0x64)),
            (0xf4, (ACK,)),
            (0xf5, (ACK,)),
        ):
            vm.stick(2, -1, 6)
            vm.cmd(command, *reply)
            vm.cmd(0xeb, ACK, 0x0e, 0, 0)
        vm.stick(2, -1, 1)
        vm.cmd(0xf6, ACK)
        vm.cmd(0xeb, ACK, 0x09, 0, 0)
        vm.cmd(0xe9, ACK, 0x04, 0x02, 0x64)
        vm.tp(0x4a, reply=(0x90,))
        print("Stick with E7: 2D 03 FC; FE replayed it. Other packets: 2D 0C FB; tag 12 F9 09, clear 1A F9 09.")
        print("Release: 08 00 00. Middle disable: 08 01 02. Disabled stream silent.")
        print("Remote EB: FA 2E 02 FF. FE replayed 2E 02 FF and preserved pending motion for the next EB.")
        print("E9, F4 and F5 cleared pending motion. F6 held left: EB gave FA 09 00 00; E9 gave FA 04 02 64.")

        vm.cmd(0xf4, ACK)
        for dx in range(1, 6):
            vm.stick(dx, -1, 6)
        assert vm.io("i/b 0x64") & 0x21 == 0x21
        vm.cmd(0xff, ACK, 0xaa, 0x00)
        vm.cmd(0xfe, 0xaa, 0x00)
        vm.cmd(0xeb, ACK, 0x0e, 0, 0)
        vm.cmd(0xe9, ACK, 3, 2, 100)
        vm.tp(0x4a, reply=(0x90,))
        vm.tp(0x2c, reply=(0x01,))
        assert vm.get("writes-4a") == vm.get("writes-2c") == 1
        print("FF with five unread packets: FA AA 00 alone; FE replayed AA 00.")
        print("After FF: EB gave FA 0E 00 00; E9 gave FA 03 02 64; 4A=90 and 2C=01 held.")

        vm.tp(0x7f, reply=(0xaa, 0x00))
        vm.tp(0x4a, reply=(0x80,))
        vm.tp(0x2c, reply=(0x00,))
        assert vm.get("writes-4a") == vm.get("writes-2c") == 1
        vm.tp(0x81, 0x4a, 0x90)
        assert vm.get("reg-4a") == 0x90 and vm.get("writes-4a") == 2
        expected_writes = {0x4a: 2, 0x2c: 1, 0x2e: 1, 0x20: 2, 0x23: 2}
        for addr in range(256):
            assert vm.get(f"writes-{addr:02x}") == expected_writes.get(addr, 0), addr
        vm.tp(0x81, 0x4a, 0x55)
        expected_writes[0x4a] += 1
        vm.tp(0x47, 0x2c, 0x01)
        expected_writes[0x2c] += 1
        prime_mouse(vm)
        vm.cmd(0xe2, ACK)
        vm.reset()
        check_registers(vm, expected_writes)
        vm.cmd(0xff, ACK, 0xaa, 0)
        prime_mouse(vm)
        vm.reset()
        vm.cmd(0xfe, 0xfe)
        vm.cmd(0xeb, ACK, 0x08, 0, 0)
        vm.cmd(0xe9, ACK, 0, 2, 100)
        knocks(vm)
        print("E2 7F: FA FA AA 00. Restored 4A=80, 2C=00. Counters survived; reapply raised 4A to 2.")
        print("Both sample-rate knocks left F2 at FA 00.")
        print("After E2 and system_reset: FF returned FA AA 00. All registers reset and counters held.")
        print("After a reset from enabled remote mode: FE gave FE; EB gave FA 08 00 00; E9 gave FA 00 02 64.")

    with Machine(config, "tpstick,id=tp,variant=alps") as vm:
        vm.cmd(0xe1, ACK, 0x02, 0x0e)
    print("ALPS E1 with default firmware: FA 02 0E.")

    for variant, ident in enumerate(("ibm", "alps", "elan", "nxp", "jyt-syn", "syn", "jyt-ndt"), 1):
        with Machine(config, f"tpstick,id=tp,variant={ident},fw=0x32") as vm:
            vm.cmd(0xe1, ACK, variant, 0x32)
            if ident == "alps":
                vm.tp(0x81, 0x4a, 0x90)
                vm.tp(0x4a, reply=(0x90,))
                vm.tp(0x47, 0x2c, 1)
                vm.tp(0x2c, reply=(1,))
                assert vm.get("writes-4a") == vm.get("writes-2c") == 1
                assert vm.get("writes-4d") == 0
    print("All seven variants returned FA 01..07 32. ALPS returned FA 02 32 and register readbacks 90 and 01.")

    for mode in ("reject", "timeout"):
        with Machine(config, f"tpstick,id=tp,idfail={mode}") as vm:
            if mode == "reject":
                vm.cmd(0xe1, 0xfe)
            else:
                vm.send(0xe1)
                start = time.monotonic()
                for _ in range(10):
                    vm.empty()
                    time.sleep(0.01)
                assert time.monotonic() - start >= 0.100
            vm.cmd(0xf5, ACK)
            vm.cmd(0xff, ACK, 0xaa, 0x00)
            knocks(vm)
            vm.cmd(0xf4, ACK)
            vm.stick(-1, 7, 4)
            vm.recv((0x1c, 0xff, 0x07))
            vm.cmd(0xe7, ACK)
            vm.stick(3, -4, 5)
            vm.recv((0x2d, 0x03, 0xfa))
    print("Reject: FE. Timeout: empty aux output for >=100 ms. Reset and both knocks left plain three-byte mice.")
    print("Fallback with E7: 2D 03 FA in both failure modes.")

    for devices in [("synpad,id=pad", "tpstick,id=tp"), ("tpstick,id=tp", "synpad,id=pad"),
                    ("tpstick,id=tp", "tpstick,id=tp2")]:
        vm = Machine(config, *devices, reject=True)
        try:
            _, err = vm.proc.communicate(timeout=12)
            assert vm.proc.returncode != 0 and b"aux port already has a model" in err, err
        finally:
            vm.close()
    print("Both synpad/tpstick orders and two tpsticks rejected the second model.")


def snapshot_round_trip(config):
    # QEMU saves VMState to a disposable image in the working directory.
    with TemporaryDirectory(prefix="tpstick-qmp-", dir=Path.cwd()) as directory:
        image = Path(directory) / "snapshot.qcow2"
        image.touch()
        with Machine(config, "tpstick,id=tp") as vm:
            vm.qmp("blockdev-add", **{
                "node-name": "file", "driver": "file", "filename": image.as_posix(),
            })
            vm.qmp("blockdev-create", **{
                "job-id": "create",
                "options": {"driver": "qcow2", "file": "file", "size": 1024 * 1024},
            })
            vm.wait_job("create")
            vm.qmp("blockdev-add", **{
                "node-name": "state", "driver": "qcow2", "file": "file",
            })
            vm.tp(0x81, 0x4a, 0x90)
            prime_mouse(vm)
            vm.cmd(0xe9, ACK, 0x73, 0x03, 0x50)
            vm.snapshot("save", "resend")
            vm.reset()
            vm.snapshot("load", "resend")
            vm.cmd(0xfe, 0x73, 0x03, 0x50)
            vm.stick(2, -1, 6)
            vm.cmd(0xe2, ACK)
            vm.cmd(0x47, ACK)
            vm.cmd(0x2c, ACK)

            vm.snapshot("save", "tpstick")
            vm.reset()
            check_registers(vm, {0x4a: 1})
            vm.snapshot("load", "tpstick")

            assert vm.get("reg-4a") == 0x90 and vm.get("writes-4a") == 1
            vm.cmd(0x01, ACK)
            vm.cmd(0xfe, ACK)
            vm.tp(0x2c, reply=(1,))
            assert vm.get("writes-2c") == 1
            vm.cmd(0xeb, ACK, 0x2e, 0x02, 0xff)
            vm.cmd(0xe9, ACK, 0x73, 0x03, 0x50)

            vm.cmd(0xf3, ACK)
            vm.cmd(7, 0xfe)
            vm.snapshot("save", "rate-retry")
            vm.reset()
            vm.snapshot("load", "rate-retry")
            vm.cmd(8, 0xfc)
            vm.cmd(0xe9, ACK, 0x73, 0x03, 0x50)

            vm.cmd(0xe8, ACK)
            vm.cmd(4, 0xfe)
            vm.snapshot("save", "resolution-retry")
            vm.reset()
            vm.snapshot("load", "resolution-retry")
            vm.cmd(5, 0xfc)
            vm.cmd(0xe9, ACK, 0x73, 0x03, 0x50)
    print("Snapshot restore replayed the E9 payload 73 03 50.")
    print("Snapshot restore preserved registers, counters, pending toggle, mode and polled motion.")
    print("Snapshot restore preserved both retries; a second invalid byte returned FC.")
    print("E9 after each FC confirmed the sample rate of 80 and resolution of 3.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("qemu", type=Path, help="path to qemu-system-x86_64")
    parser.add_argument("bios", type=Path, help="QEMU firmware directory")
    config = parser.parse_args()
    read_aux(config)
    snapshot_round_trip(config)


if __name__ == "__main__":
    main()
