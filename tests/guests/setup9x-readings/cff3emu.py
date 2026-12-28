# SPDX-License-Identifier: GPL-2.0-or-later
"""Two USB touch screens over usbredir: the Panasonic CF-F3 one
(USB\\VID_0430&PID_056A, one finger) and the ThinkPad P14s one
(USB\\VID_04F3&PID_2D4A, ten fingers).

Test-only. The report descriptors are the maintainers' dumps of the devices, as
src/wdm/test/tcff3drv.c and tp14sdrv.c carry them; the reports are synthetic. QEMU reaches it
with -chardev socket,...  -device usb-redir, one connection per start of the
guest. The framing is that of SPICE's usb-redirection-protocol.txt. A control
request the screen is not known to answer is stalled.

Panel(port, log, model) listens; drag and tap play a finger, two_tap and
two_scroll two fingers (P14S alone);
unplug() and plug() take the device off the bus and put it back.
"""
import socket
import struct
import threading
import time

REPORT_DESCRIPTOR = bytes.fromhex(
    '050d0904a1010920a1000942150025017501950181029507810305011500'
    '26ff3f550e65113500 46610a751095010930810246c90775109501093181'
    '02c0050d550c66011047ffff000027ffff000075109501095681020600ff'
    '09c5150026ff0075089600 01b102c0'.replace(' ', ''))
DEVICE = bytes((18, 1, 0, 2, 0, 0, 0, 8, 0x30, 0x04, 0x6A, 0x05, 2, 0, 1, 2, 0, 1))
HID = bytes((9, 0x21, 0x11, 1, 0, 1, 0x22)) + struct.pack('<H', len(REPORT_DESCRIPTOR))
CONFIG = (bytes((9, 2, 34, 0, 1, 1, 0, 0xA0, 18, 9, 4, 0, 0, 1, 3, 1, 2, 0)) + HID +
          bytes((7, 5, 0x81, 3, 8, 0, 10)))
STRINGS = {0: b'\x04\x03\x09\x04'}
for _number, _text in ((1, 'Panasonic'), (2, 'CF-F3 touch screen (simulated)')):
    STRINGS[_number] = bytes((2 + 2 * len(_text), 3)) + _text.encode('utf-16-le')
MAXIMUM = 16383
CFF3 = {'name': 'CF-F3', 'vid': 0x0430, 'pid': 0x056A, 'release': 2, 'device': DEVICE, 'config': CONFIG,
        'hid': HID, 'descriptor': REPORT_DESCRIPTOR, 'strings': STRINGS, 'packet': 8, 'interval': 10,
        'boot': (1, 2), 'out': False, 'features': {}, 'range': (MAXIMUM, MAXIMUM)}
# The same screen without the HID boot-mouse subclass and protocol (03/00/00): the
# BIOS does not take it for its mouse.
CFF3_PLAIN = dict(CFF3, config=CONFIG.replace(bytes((9, 4, 0, 0, 1, 3, 1, 2, 0)), bytes((9, 4, 0, 0, 1, 3, 0, 0, 0))),
                  boot=(0, 0))

P14S_DESCRIPTOR = bytes.fromhex(
    '050d0904a10185010922a1020942150025017501950181027501810375060951253f810226ff007508094881020949810295'
    '010501a426500d7510550f6511093035004635019502810226500746ae0009318102b4c0050d0922a102050d094215002501'
    '7501950181027501810375060951253f810226ff007508094881020949810295010501a426500d7510550f65110930350046'
    '35019502810226500746ae0009318102b4c0050d0922a102050d0942150025017501950181027501810375060951253f8102'
    '26ff007508094881020949810295010501a426500d7510550f6511093035004635019502810226500746ae0009318102b4c0'
    '050d0922a102050d0942150025017501950181027501810375060951253f810226ff007508094881020949810295010501a4'
    '26500d7510550f6511093035004635019502810226500746ae0009318102b4c0050d0922a102050d09421500250175019501'
    '81027501810375060951253f810226ff007508094881020949810295010501a426500d7510550f6511093035004635019502'
    '810226500746ae0009318102b4c0050d0922a102050d0942150025017501950181027501810375060951253f810226ff0075'
    '08094881020949810295010501a426500d7510550f6511093035004635019502810226500746ae0009318102b4c0050d0922'
    'a102050d0942150025017501950181027501810375060951253f810226ff007508094881020949810295010501a426500d75'
    '10550f6511093035004635019502810226500746ae0009318102b4c0050d0922a102050d0942150025017501950181027501'
    '810375060951253f810226ff007508094881020949810295010501a426500d7510550f651109303500463501950281022650'
    '0746ae0009318102b4c0050d0922a102050d0942150025017501950181027501810375060951253f810226ff007508094881'
    '020949810295010501a426500d7510550f6511093035004635019502810226500746ae0009318102b4c0050d0922a102050d'
    '0942150025017501950181027501810375060951253f810226ff007508094881020949810295010501a426500d7510550f65'
    '11093035004635019502810226500746ae0009318102b4c0050d09565500650027ffffff7f9501752081020954257f950175'
    '088102850a0955250ab10285440600ff09c5150026ff007508960001b102c006ff010901a1018502150026ff007508954009'
    '008102c00600ff0901a10185037508953f09019102c00601ff0901a1018504150026ff007508951309008102c0')
P14S_HID = bytes((9, 0x21, 0x11, 1, 0, 1, 0x22)) + struct.pack('<H', len(P14S_DESCRIPTOR))
P14S = {'name': 'P14s', 'vid': 0x04F3, 'pid': 0x2D4A, 'release': 0x5711,
        'device': bytes((18, 1, 0, 2, 0, 0, 0, 64, 0xF3, 0x04, 0x4A, 0x2D, 0x11, 0x57, 1, 2, 0, 1)),
        'config': (bytes((9, 2, 41, 0, 1, 1, 0, 0x80, 50, 9, 4, 0, 0, 2, 3, 0, 0, 0)) + P14S_HID +
                   bytes((7, 5, 0x81, 3, 64, 0, 1, 7, 5, 0x02, 3, 64, 0, 2))),
        'hid': P14S_HID, 'descriptor': P14S_DESCRIPTOR, 'packet': 64, 'interval': 1, 'boot': (0, 0), 'out': True,
        'strings': {0: b'\x04\x03\x09\x04', 1: bytes((10, 3)) + 'ELAN'.encode('utf-16-le'),
                    2: bytes((22, 3)) + 'Simulated.'.encode('utf-16-le')},
        'features': {0x0A: b'\x0A\x0A'}, 'range': (3408, 1872)}


def other(model, name, vid, pid, descriptor=None):
    """The same device under ids no INF names, or with another report descriptor."""
    descriptor = descriptor or model['descriptor']
    hid = model['hid'][:7] + struct.pack('<H', len(descriptor))
    device = model['device'][:8] + struct.pack('<HH', vid, pid) + model['device'][12:]
    return dict(model, name=name, vid=vid, pid=pid, device=device, hid=hid, descriptor=descriptor,
                config=model['config'].replace(model['hid'], hid))


# pid.codes test ids, as touch-ids.txt has them.
UNLISTED = other(P14S, 'unlisted', 0x1209, 0x0005)
# A Touch Screen collection Windows accepts, with a tip switch and a contact
# number and no position: no driver can make a pointer of it.
NOWHERE = other(P14S, 'no position', 0x1209, 0x0006, bytes.fromhex(
    '050d0904a10185010922a102 0942150025017501950181 02 0951257f75079501 8102 c0 c0'.replace(' ', '')))

HELLO, CONNECT, DISCONNECT, RESET, IFACE_INFO, EP_INFO = 0, 1, 2, 3, 4, 5
SET_CONFIG, GET_CONFIG, CONFIG_STATUS = 6, 7, 8
SET_ALT, GET_ALT, ALT_STATUS = 9, 10, 11
START_INT, STOP_INT, INT_STATUS = 15, 16, 17
CANCEL, CONTROL, INTERRUPT = 21, 100, 103
# connect_device_version, ep_info_max_packet_size, 64 bit ids
CAPS = (1 << 1) | (1 << 4) | (1 << 5)


class Panel:
    def __init__(self, port, log, model=CFF3, attached=True):
        self.model = model
        self.log_path = log
        self.lock = threading.RLock()
        self.connection = None
        self.attached = attached # on the bus, as far as the person is concerned
        self.receiving = False
        self.config = 0
        self.ids64 = False
        self.peer_caps = 0
        self.scan = 0
        self.sent = 0
        self.closed = False
        self.server = socket.socket()
        self.server.bind(('127.0.0.1', port))
        self.server.listen(1)
        self.thread = threading.Thread(target=self._serve, daemon=True)
        self.thread.start()

    def log(self, text):
        with open(self.log_path, 'a', encoding='ascii', errors='replace') as out:
            out.write(f'{time.strftime("%H:%M:%S")} {text}\n')

    # -- the connection
    def _serve(self):
        while not self.closed:
            try:
                connection, _ = self.server.accept()
            except OSError:
                return
            try:
                self._session(connection)
            except (OSError, EOFError, ValueError) as error:
                self.log(f'session ended: {error!r}')
            finally:
                with self.lock:
                    self.connection, self.receiving = None, False
                connection.close()

    def _read(self, connection, count):
        data = b''
        while len(data) < count:
            chunk = connection.recv(count - len(data))
            if not chunk:
                raise EOFError
            data += chunk
        return data

    def _session(self, connection):
        self.ids64 = False
        with self.lock:
            self.connection, self.config, self.receiving = connection, 0, False
        self._send(HELLO, data=b'rdc-winhid touch simulation'.ljust(64, b'\0') + struct.pack('<I', CAPS))
        kind, length, _ = struct.unpack('<III', self._read(connection, 12))
        if kind != HELLO or not 64 <= length <= 4096:
            raise ValueError('invalid hello')
        body = self._read(connection, length)
        self.peer_caps = struct.unpack('<I', body[64:68])[0] if length >= 68 else 0
        with self.lock:
            self.ids64 = bool(self.peer_caps & (1 << 5))
            if self.attached:
                self._connect()
        while True:
            header = self._read(connection, 16 if self.ids64 else 12)
            kind, length, ident = struct.unpack('<IIQ' if self.ids64 else '<III', header)
            if length > 65536:
                raise ValueError('message too long')
            packet = self._read(connection, length)
            with self.lock:
                self._handle(kind, ident, packet)

    def _send(self, kind, ident=0, data=b''):
        if self.connection:
            header = '<IIQ' if self.ids64 else '<III'
            self.connection.sendall(struct.pack(header, kind, len(data), ident) + data)

    def _info(self):
        types, intervals, interfaces = bytearray([255] * 32), bytearray(32), bytearray(32)
        packets = [0] * 32
        for index in (0, 16):
            types[index], packets[index] = 0, self.model['device'][7]
        types[17], intervals[17], packets[17] = 3, self.model['interval'], self.model['packet']
        if self.model['out']:
            types[2], intervals[2], packets[2] = 3, 2, self.model['packet']
        data = bytes(types + intervals + interfaces)
        if self.peer_caps & (1 << 4):
            data += struct.pack('<32H', *packets)
        self._send(EP_INFO, data=data)
        classes, subs, protos = bytearray(32), bytearray(32), bytearray(32)
        classes[0], (subs[0], protos[0]) = 3, self.model['boot']
        self._send(IFACE_INFO, data=struct.pack('<I', 1) + bytes(32) + classes + subs + protos)

    def _connect(self):
        self._info()
        data = struct.pack('<BBBBHH', 1, 0, 0, 0, self.model['vid'], self.model['pid'])   # Full Speed
        if self.peer_caps & (1 << 1):
            data += struct.pack('<H', self.model['release'])
        self._send(CONNECT, data=data)
        self.log('connected')

    def _control(self, ident, packet):
        endpoint, request, reqtype, _, value, index, length = struct.unpack('<BBBBHHH', packet[:10])
        result, status, kind, number = b'', 0, value >> 8, value & 255
        if request == 6 and reqtype == 0x80:
            result = {1: self.model['device'], 2: self.model['config']}.get(kind) if not number else None
            if kind == 3:
                result = self.model['strings'].get(number)
            if result is None:
                result, status = b'', 4
        elif request == 6 and reqtype == 0x81 and kind in (0x21, 0x22):
            result = self.model['hid'] if kind == 0x21 else self.model['descriptor']
        elif reqtype & 0x60 == 0 and request == 0:
            result = b'\0\0'
        elif reqtype & 0x60 == 0 and request in (1, 3):
            pass
        elif reqtype == 0x80 and request == 8:
            result = bytes((self.config,))
        elif reqtype == 0x21 and request in (0x0A, 0x0B):
            pass                    # SET_IDLE, SET_PROTOCOL
        elif reqtype == 0xA1 and request == 1 and kind == 3 and number in self.model['features']:
            result = self.model['features'][number]
        else:
            status = 4
        result = result[:length]
        actual = len(result) if reqtype & 0x80 else (0 if status else length)
        self._send(CONTROL, ident, struct.pack('<BBBBHHH', endpoint, request, reqtype, status, value, index,
                                              actual) + result)
        self.log(f'control {reqtype:02x} {request:02x} value {value:04x} index {index} '
                 f'length {length} status {status}')

    def _handle(self, kind, ident, packet):
        if kind == RESET:
            self.config, self.receiving = 0, False
            self.log('reset')
        elif kind in (SET_CONFIG, GET_CONFIG):
            if kind == SET_CONFIG:
                self.config, self.receiving = packet[0], False
                self._info()
                self.log(f'configuration {self.config}')
            self._send(CONFIG_STATUS, ident, bytes((0, self.config)))
        elif kind in (SET_ALT, GET_ALT):
            self._send(ALT_STATUS, ident, bytes((0, packet[0], 0)))
        elif kind in (START_INT, STOP_INT):
            ok = packet[0] == 0x81 and self.config == 1
            self.receiving = ok and kind == START_INT
            self._send(INT_STATUS, ident, bytes((0 if ok else 4, packet[0])))
            self.log(f'interrupt receiving {int(self.receiving)}')
        elif kind == CONTROL:
            self._control(ident, packet)
        elif kind != CANCEL:
            self.log(f'message {kind} ignored')

    # -- the person
    def _report(self, tip, x, y):
        """One finger, in the CF-F3's range whatever the model."""
        if self.model['descriptor'] != REPORT_DESCRIPTOR:     # CFF3_PLAIN keeps the CF-F3 reports
            return self.fingers([(x * self.model['range'][0] // MAXIMUM, y * self.model['range'][1] // MAXIMUM, tip)])
        with self.lock:
            self.scan = (self.scan + 100) & 0xFFFF      # 10 ms, in 100 us
            if not self.receiving:
                return False
            data = struct.pack('<BHHH', tip, x, y, self.scan)
            self._send(INTERRUPT, 0, struct.pack('<BBH', 0x81, 0, len(data)) + data)
            self.sent += 1
            return True

    def fingers(self, contacts):
        """One P14s report of (x, y, tip), 116 bytes in packets of 64."""
        with self.lock:
            self.scan = (self.scan + 100) & 0x7FFFFFFF
            if not self.receiving:
                return False
            data = b'\x01'
            for index in range(10):
                if index < len(contacts):
                    x, y, tip = contacts[index]
                    data += struct.pack('<BBBHHHH', (tip & 1) | (index + 1) << 2, 12, 14, x, x, y, y)
                else:
                    data += bytes(11)
            data += struct.pack('<IB', self.scan, len(contacts))
            for start in range(0, len(data), 64):
                part = data[start:start + 64]
                self._send(INTERRUPT, 0, struct.pack('<BBH', 0x81, 0, len(part)) + part)
            self.sent += 1
            return True

    def two(self, x, y, down, steps, pause=0.01):
        """Two fingers side by side at x, y, moved down the screen together."""
        before, apart = self.sent, self.model['range'][0] // 8
        for step in range(steps + 1):
            at = y + down * step // max(1, steps)
            self.fingers([(x, at, 1), (x + apart, at, 1)])
            time.sleep(pause)
        self.fingers([(x, y + down, 0), (x + apart, y + down, 0)])
        time.sleep(pause)
        return self.sent - before

    def two_tap(self):
        width, height = self.model['range']
        return self.two(width // 3, height // 2, 0, 6)

    def two_scroll(self):
        width, height = self.model['range']
        return self.two(width // 3, height // 4, height // 2, 60, 0.02)

    def drag(self, x1, y1, x2, y2, steps=60, pause=0.01):
        """A finger down at x1, y1, moved to x2, y2 and lifted; the logical
        range is 0 to MAXIMUM. Returns the reports that could be sent."""
        before = self.sent
        for step in range(steps + 1):
            self._report(1, x1 + (x2 - x1) * step // steps, y1 + (y2 - y1) * step // steps)
            time.sleep(pause)
        self._report(0, x2, y2)
        time.sleep(pause)
        return self.sent - before

    def tap(self, x, y, held=0.08):
        return self.drag(x, y, x, y, steps=max(1, int(held / 0.01)))

    def unplug(self):
        with self.lock:
            self.attached, self.receiving, self.config = False, False, 0
            self._send(DISCONNECT)
            self.log('unplugged')

    def plug(self):
        with self.lock:
            self.attached = True
            self._connect()

    def close(self):
        self.closed = True
        self.server.close()
        with self.lock:
            if self.connection:
                try:
                    self.connection.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
