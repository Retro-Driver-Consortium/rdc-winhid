#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""rdcutpsim.py - a simulated USB precision touch pad for QEMU's usb-redir device (usbredir
protocol), for the guest readings of rdcutpad.sys (design record 0034).

    rdcutpsim.py <port> ptp|ptp1 [--start-delay S] [--repeat S]

QEMU connects with  -chardev socket,id=ur,host=127.0.0.1,port=<port>
                    -device usb-redir,chardev=ur,bus=x.0
(or hot-plugged: QMP chardev-add + device_add). Once the host sets Input Mode 3 the pad plays
a fixed set of gestures. Log on stderr. A simulation: it reads nothing of any real pad.

The protocol and the pad are those of usbwin:src/tests/qemu/uredir.py (USBWIN 1.3)."""
import socket, struct, sys, threading, time
# ---------------------------------------------------------------- protocol
HELLO, CONNECT, DISCONNECT, RESET, IFINFO, EPINFO = 0, 1, 2, 3, 4, 5
SETCFG, GETCFG, CFGSTATUS, SETALT, GETALT, ALTSTATUS = 6, 7, 8, 9, 10, 11
STARTISO, STOPISO, ISOSTATUS = 12, 13, 14
STARTINT, STOPINT, INTSTATUS = 15, 16, 17
CANCEL = 21
CONTROL, BULK, ISO, INTR = 100, 101, 102, 103
CAP_CONNECT_VERSION, CAP_EP_MPS, CAP_64IDS, CAP_32BULK = 1, 4, 5, 6
MYCAPS = (1 << CAP_CONNECT_VERSION) | (1 << CAP_EP_MPS) | (1 << CAP_64IDS) | (1 << CAP_32BULK)
OK, CANCELLED, INVAL, IOERROR, STALL = 0, 1, 2, 3, 4

VERBOSE = True


def log(*a):
    print("rdcutpsim:", *a, file=sys.stderr, flush=True)


class Redir:
    def __init__(self, sock, dev):
        self.s = sock
        self.dev = dev
        dev.redir = self
        self.lock = threading.Lock()
        self.peer_caps = 0
        self.iso_eps = {}           # ep -> running
        self.int_eps = set()
        self.pending = {}           # id -> (ep, length) bulk IN waiting for data
        self.alive = True
        self.ids64 = False
        self.bulk32 = False

    def send(self, typ, pid, hdr, data=b""):
        if self.ids64:
            msg = struct.pack("<IIQ", typ, len(hdr) + len(data), pid) + hdr + data
        else:
            msg = struct.pack("<III", typ, len(hdr) + len(data), pid) + hdr + data
        with self.lock:
            try:
                self.s.sendall(msg)
            except OSError:
                self.alive = False

    def recvn(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise EOFError
            b += c
        return b

    def hello(self):
        self.send(HELLO, 0, b"rdcutpsim.py 1.0".ljust(64, b"\0"), struct.pack("<I", MYCAPS))

    def send_info(self):
        d = self.dev
        ifs = d.interfaces()
        hdr = struct.pack("<I", len(ifs))
        cols = [bytes(32)] * 4
        a = [bytearray(32) for _ in range(4)]
        for i, (num, cls, sub, proto) in enumerate(ifs):
            a[0][i], a[1][i], a[2][i], a[3][i] = num, cls, sub, proto
        self.send(IFINFO, 0, hdr + b"".join(bytes(x) for x in a))
        typ, iv, itf, mps = bytearray([255] * 32), bytearray(32), bytearray(32), [0] * 32
        typ[0] = typ[16] = 0                # control endpoints
        mps[0] = mps[16] = d.mps0
        for ep, t, interval, iface, m in d.endpoints():
            k = (ep & 0x0F) | (0x10 if ep & 0x80 else 0)
            typ[k], iv[k], itf[k], mps[k] = t, interval, iface, m
        body = bytes(typ) + bytes(iv) + bytes(itf)
        if self.peer_caps & (1 << CAP_EP_MPS):
            body += struct.pack("<32H", *mps)
        self.send(EPINFO, 0, body)

    def connect(self):
        d = self.dev
        dd = d.device_desc()
        speed = d.speed
        hdr = struct.pack("<BBBBHH", speed, dd[4], dd[5], dd[6], d.vid, d.pid)
        if self.peer_caps & (1 << CAP_CONNECT_VERSION):
            hdr += struct.pack("<H", 0x0100)
        self.send_info()
        self.send(CONNECT, 0, hdr)
        log("device connected:", d.__class__.__name__)

    def run(self):
        self.hello()
        threading.Thread(target=self.iso_thread, daemon=True).start()
        while self.alive:
            try:
                if self.ids64:
                    typ, length, pid = struct.unpack("<IIQ", self.recvn(16))
                else:
                    typ, length, pid = struct.unpack("<III", self.recvn(12))
                body = self.recvn(length)
            except (EOFError, OSError):
                break
            self.handle(typ, pid, body)
        self.alive = False
        log("connection closed")

    def handle(self, typ, pid, b):
        d = self.dev
        if typ == HELLO:
            ver = b[:64].rstrip(b"\0").decode(errors="replace")
            self.peer_caps = struct.unpack("<I", b[64:68])[0] if len(b) >= 68 else 0
            log("peer", ver, "caps %x" % self.peer_caps)
            both = self.peer_caps & MYCAPS
            self.ids64 = bool(both & (1 << CAP_64IDS))
            self.bulk32 = bool(both & (1 << CAP_32BULK))
            self.connect()
        elif typ == RESET:
            d.reset()
        elif typ == SETCFG:
            d.config = b[0]
            self.send_info()
            self.send(CFGSTATUS, pid, bytes([OK, d.config]))
        elif typ == GETCFG:
            self.send(CFGSTATUS, pid, bytes([OK, d.config]))
        elif typ == SETALT:
            d.set_alt(b[0], b[1])
            self.send_info()
            self.send(ALTSTATUS, pid, bytes([OK, b[0], b[1]]))
        elif typ == GETALT:
            self.send(ALTSTATUS, pid, bytes([OK, b[0], d.alts.get(b[0], 0)]))
        elif typ == STARTISO:
            self.iso_eps[b[0]] = True
            self.send(ISOSTATUS, pid, bytes([OK, b[0]]))
            log("iso stream on ep %02x, %d pkts/urb, %d urbs" % (b[0], b[1], b[2]))
        elif typ == STOPISO:
            self.iso_eps.pop(b[0], None)
            self.send(ISOSTATUS, pid, bytes([OK, b[0]]))
        elif typ == STARTINT:
            self.int_eps.add(b[0])
            self.send(INTSTATUS, pid, bytes([OK, b[0]]))
        elif typ == STOPINT:
            self.int_eps.discard(b[0])
            self.send(INTSTATUS, pid, bytes([OK, b[0]]))
        elif typ == CANCEL:
            self.pending.pop(pid, None)
        elif typ == CONTROL:
            ep, req, rt, st, val, idx, ln = struct.unpack("<BBBBHHH", b[:10])
            data = b[10:]
            status, out = d.control(rt, req, val, idx, ln, data)
            if VERBOSE:
                log("ctrl %02x %02x %04x %04x %d -> %d, %d bytes" % (rt, req, val, idx, ln, status, len(out)))
            if rt & 0x80:
                out = out[:ln]
                self.send(CONTROL, pid, struct.pack("<BBBBHHH", ep, req, rt, status, val, idx, len(out)), out)
            else:
                self.send(CONTROL, pid, struct.pack("<BBBBHHH", ep, req, rt, status, val, idx, ln))
        elif typ == BULK:
            ep, st, ln, stream = struct.unpack("<BBHI", b[:8])
            hl = 8
            if self.bulk32:
                ln |= struct.unpack("<H", b[8:10])[0] << 16
                hl = 10
            if ep & 0x80:
                self.pending[pid] = (ep, ln)
                self.serve_bulk()
            else:
                d.bulk_out(ep, b[hl:])
                self.send(BULK, pid, self.bulk_hdr(ep, OK, ln))
                self.serve_bulk()
        else:
            log("message type %d ignored" % typ)
        if VERBOSE and typ != CONTROL:
            log("msg %d len %d" % (typ, len(b)))

    def bulk_hdr(self, ep, st, ln):
        h = struct.pack("<BBHI", ep, st, ln & 0xFFFF, 0)
        if self.bulk32:
            h += struct.pack("<H", ln >> 16)
        return h

    def serve_bulk(self):
        for pid, (ep, ln) in list(self.pending.items()):
            data = self.dev.bulk_in(ep, ln)
            if data is None:
                continue
            del self.pending[pid]
            self.send(BULK, pid, self.bulk_hdr(ep, OK, len(data)), data)

    def iso_thread(self):
        """isochronous IN packets and bulk IN data paced in real time"""
        period = self.dev.iso_period
        t = time.monotonic()
        n = 0
        while self.alive:
            t += 0.004
            now = time.monotonic()
            if t > now:
                time.sleep(t - now)
            else:
                t = now
            k = int(round(0.004 / period))
            for ep in list(self.iso_eps):
                for _ in range(k):
                    pkt = self.dev.iso_in(ep)
                    self.send(ISO, n, struct.pack("<BBH", ep, OK, len(pkt)), pkt)
                    n += 1
            for ep in list(self.int_eps):
                for _ in range(4):
                    pkt = self.dev.int_in(ep)
                    if pkt is None:
                        break
                    self.send(INTR, n, struct.pack("<BBH", ep, OK, len(pkt)), pkt)
                    n += 1
            if self.pending:
                self.serve_bulk()


# ---------------------------------------------------------------- devices
def desc(t, *b):
    body = bytes(b)
    return bytes([len(body) + 2, t]) + body


def w16(v):
    return [v & 0xFF, v >> 8]


def w32(v):
    return [v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF]


class Device:
    speed = 1               # full speed
    mps0 = 64
    vid, pid = 0x1234, 0x0001
    iso_period = 0.001
    strings = {}

    def __init__(self):
        self.config = 0
        self.alts = {}
        self.redir = None

    def reset(self):
        self.config = 0
        self.alts = {}

    def string(self, i):
        if i == 0:
            return bytes([4, 3, 0x09, 0x04])
        s = self.strings.get(i)
        if s is None:
            return None
        e = s.encode("utf-16-le")
        return bytes([len(e) + 2, 3]) + e

    def control(self, rt, req, val, idx, ln, data):
        if rt == 0x80 and req == 6:
            t, i = val >> 8, val & 0xFF
            if t == 1:
                return OK, self.device_desc()
            if t == 2:
                return OK, self.config_desc()
            if t == 3:
                s = self.string(i)
                return (OK, s) if s else (STALL, b"")
            return STALL, b""
        if rt == 0x00 and req == 9:
            self.config = val
            return OK, b""
        if rt == 0x01 and req == 11:
            self.set_alt(idx, val)
            return OK, b""
        if rt == 0x80 and req == 0:
            return OK, b"\0\0"
        return self.class_control(rt, req, val, idx, ln, data)

    def class_control(self, rt, req, val, idx, ln, data):
        return STALL, b""

    def set_alt(self, iface, alt):
        self.alts[iface] = alt

    def bulk_out(self, ep, data):
        pass

    def bulk_in(self, ep, ln):
        return None

    def iso_in(self, ep):
        return b""

    down = []

    def lifted(self, cs, count):
        r = bytearray(self.report(cs, 0, count))
        for k in range(len(cs)):
            r[1 + 6 * k] = 0x01                     # confidence, no tip
        return bytes(r)

    def int_in(self, ep):
        return None


# ---- USB video class camera ----
NV12 = bytes([0x4E, 0x56, 0x31, 0x32, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71])
YUY2 = bytes([0x59, 0x55, 0x59, 0x32, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71])


def ptp_finger():
    return bytes([0x09, 0x22, 0xA1, 0x02,
                  0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x09, 0x47, 0x81, 0x02,   # confidence
                  0x09, 0x42, 0x81, 0x02,                                                 # tip
                  0x95, 0x06, 0x81, 0x03,
                  0x75, 0x08, 0x25, 0x0F, 0x95, 0x01, 0x09, 0x51, 0x81, 0x02,             # contact ID
                  0x05, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x55, 0x0E, 0x65, 0x11,
                  0x09, 0x30, 0x35, 0x00, 0x46, 0x1A, 0x04, 0x81, 0x02,                   # X 0..4095 = 105 mm
                  0x26, 0xFF, 0x07, 0x46, 0x8A, 0x02, 0x09, 0x31, 0x81, 0x02,             # Y 0..2047 = 65 mm
                  0x05, 0x0D, 0xC0])


def ptp_rd(fingers):
    return (bytes([0x05, 0x0D, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01]) + ptp_finger() * fingers + PTP_TAIL)


PTP_TAIL = (bytes([
    0x55, 0x0C, 0x66, 0x01, 0x10, 0x47, 0xFF, 0xFF, 0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,
    0x75, 0x10, 0x95, 0x01, 0x05, 0x0D, 0x09, 0x56, 0x81, 0x02,                         # scan time
    0x09, 0x54, 0x25, 0x7F, 0x95, 0x01, 0x75, 0x08, 0x81, 0x02,                         # contact count
    0x05, 0x09, 0x09, 0x01, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,             # button
    0x95, 0x07, 0x81, 0x03,
    0x05, 0x0D, 0x85, 0x02, 0x09, 0x55, 0x09, 0x59, 0x75, 0x04, 0x95, 0x02, 0x25, 0x0F, 0xB1, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x22, 0xA1, 0x02,             # configuration
    0x09, 0x52, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0,       # input mode
    0x09, 0x22, 0xA1, 0x00, 0x85, 0x04, 0x09, 0x57, 0x09, 0x58, 0x75, 0x01, 0x95, 0x02,
    0x25, 0x01, 0xB1, 0x02, 0x95, 0x06, 0xB1, 0x03, 0xC0,                               # selective reporting
    0xC0,
    0x35, 0x00, 0x45, 0x00, 0x55, 0x00, 0x65, 0x00,                                     # not the touch pad's size
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x05, 0x09, 0x01, 0xA1, 0x00,             # mouse (mouse mode)
    0x05, 0x09, 0x19, 0x01, 0x29, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F,
    0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0]))
PTP_RD = ptp_rd(3)

XU = 4095 / 105.0       # units per mm
YU = 2047 / 65.0


class PTP(Device):
    """USB precision touchpad that plays a fixed set of gestures once it is in touchpad mode:
       move 30 mm right, tap, two fingers 20 mm down, 10 mm up, two-finger tap, pad click"""
    vid, pid = 0x1209, 0x000C       # a pid.codes test id
    start_delay = 2.0               # seconds after the mode switch
    repeat = 0.0                    # seconds between runs of the script, 0: once
    strings = {1: "SIMULATED", 2: "Test Touchpad"}
    slots = 3

    def __init__(self):
        super().__init__()
        self.mode = 0
        self.script = None
        self.t0 = 0
        self.scan = 0

    def device_desc(self):
        return desc(1, *w16(0x0200), 0, 0, 0, self.mps0, *w16(self.vid), *w16(self.pid), *w16(0x0100), 1, 2, 0, 1)

    def config_desc(self):
        body = desc(4, 0, 0, 1, 3, 0, 0, 0) + desc(0x21, *w16(0x0111), 0, 1, 0x22, *w16(len(ptp_rd(self.slots))))
        body += desc(5, 0x81, 0x03, *w16(64), 1)
        return desc(2, *w16(9 + len(body)), 1, 1, 0, 0x80, 50) + body

    def interfaces(self):
        return [(0, 3, 0, 0)]

    def endpoints(self):
        return [(0x81, 3, 1, 0, 64)]

    def class_control(self, rt, req, val, idx, ln, data):
        if rt == 0x81 and req == 6 and val >> 8 == 0x22:
            return OK, ptp_rd(self.slots)
        if rt == 0x21 and req == 9:
            log("SET_REPORT %04x" % val, data.hex())
            if val == 0x0303 and len(data) >= 2:
                self.mode = data[1]
                if self.mode == 3:
                    self.script = self.make_script()
                    self.t0 = time.monotonic() + self.start_delay
            return OK, b""
        if rt == 0x21 and req == 10:
            return OK, b""
        if rt == 0xA1 and req == 1:
            if val & 0xFF == 2:
                return OK, bytes([2, 0x03 | (0 << 4)])
            return OK, bytes([val & 0xFF] + [0] * 2)
        return STALL, b""

    def make_script(self):
        """list of (time, contacts [(id, x_mm, y_mm)], button) reports, 10 ms apart"""
        out, t = [], 0.0
        def add(cs, b=0):
            nonlocal t
            out.append((t, cs, b))
            t += 0.01
        def pause(s):
            nonlocal t
            t += s
        for i in range(51):                         # one finger, 30 mm right
            add([(1, 20 + 30 * i / 50, 30)])
        add([])
        pause(1.0)
        for i in range(8):                          # tap
            add([(2, 50, 30)])
        add([])
        pause(1.0)
        for i in range(51):                         # two fingers 20 mm down
            add([(3, 40, 20 + 20 * i / 50), (4, 60, 20 + 20 * i / 50)])
        add([])
        pause(1.0)
        for i in range(51):                         # two fingers 10 mm up
            add([(5, 40, 40 - 10 * i / 50), (6, 60, 40 - 10 * i / 50)])
        add([])
        pause(1.0)
        for i in range(8):                          # two-finger tap
            add([(7, 40, 30), (8, 60, 30)])
        add([])
        pause(1.0)
        for i in range(30):                         # pad click
            add([(9, 50, 50)], 1 if 5 <= i < 20 else 0)
        add([])
        return out

    def report(self, cs, b, count=None, step=True):
        if step:
            self.scan = (self.scan + 100) & 0xFFFF
        r = bytearray([1])
        for k in range(self.slots):
            if k < len(cs):
                cid, x, y = cs[k]
                r += bytes([0x03, cid & 15]) + struct.pack("<HH", int(x * XU), int(y * YU))
            else:
                r += bytes(6)
        r += struct.pack("<HBB", self.scan, len(cs) if count is None else count, b)
        return bytes(r)

    def int_in(self, ep):
        if getattr(self, "queue", None):
            return self.queue.pop(0)
        if self.mode != 3:
            return None
        if not self.script:
            if not self.repeat:
                return None
            self.script = self.make_script()
            self.t0 = time.monotonic() + self.repeat
        now = time.monotonic() - self.t0
        if now < self.script[0][0]:
            return None
        t, cs, b = self.script.pop(0)
        if not cs:
            # every contact that was down is reported once more with its tip off, as the
            # precision touch pad rules require
            gone, self.down = self.down, []
            if not gone:
                return self.report([], 0)
            first = self.lifted(gone[:self.slots], len(gone))
            self.queue = [self.lifted(gone[k:k + self.slots], 0)
                          for k in range(self.slots, len(gone), self.slots)]
            return first
        self.down = list(cs)
        if len(cs) > self.slots:
            # hybrid reporting: the first report has the contact count, the others 0
            reps = []
            for k in range(0, len(cs), self.slots):
                reps.append(self.report(cs[k:k + self.slots], b, len(cs) if k == 0 else 0, k == 0))
            self.queue = reps[1:]
            return reps[0]
        return self.report(cs, b)


class PTP1(PTP):
    """the same touchpad with one contact per report (hybrid reporting)"""
    slots = 1


DEVICES = {"ptp": PTP, "ptp1": PTP1}


def main():
    args = sys.argv[1:]
    if len(args) < 2 or args[1] not in DEVICES:
        sys.exit(__doc__)
    cls = DEVICES[args[1]]
    for name, attr in (("--start-delay", "start_delay"), ("--repeat", "repeat")):
        if name in args:
            setattr(cls, attr, float(args[args.index(name) + 1]))
    ls = socket.socket()
    ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    ls.bind(("127.0.0.1", int(args[0])))
    ls.listen(1)
    log("listening on", args[0], "as", args[1])
    while True:
        s, _ = ls.accept()
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        log("QEMU connected")
        Redir(s, cls()).run()


if __name__ == "__main__":
    main()
