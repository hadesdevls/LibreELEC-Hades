# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# A fake meter plugged into a virtual machine: the protocol of usbredir (SPICE; docs/usb-redirection-protocol.md of
# usbredir), over which QEMU's usb-redir device takes a USB device from somewhere else. The machine's kernel sees a USB
# device like any other: its controller, its descriptors, its transfers, and that it goes away.
import socket
import struct
import threading
import time

HELLO, CONNECT, DISCONNECT, RESET, INTERFACES, ENDPOINTS = range(6)
SET_CONFIGURATION, GET_CONFIGURATION, CONFIGURATION, SET_ALT, GET_ALT, ALT = range(6, 12)
START_INTERRUPT, STOP_INTERRUPT, INTERRUPT = 15, 16, 17
CANCEL = 21
CONTROL, BULK, ISO, INTERRUPT_DATA = 100, 101, 102, 103
SUCCESS, CANCELLED, INVALID, IOERROR, STALL, TIMEOUT = range(6)


class Plug(threading.Thread):
    """one end of the socket of QEMU's character device; plug() a meter, and unplug() it"""

    def __init__(self, path, speed=1.0):
        super().__init__(daemon=True)
        self.path, self.speed = path, speed
        self.lock = threading.RLock()
        self.meter = None
        self.ids64 = False
        self.answers = []  # what a bulk endpoint has for whoever reads it next
        self.reads = []  # and who is reading
        self.receiving = False
        self.server = socket.socket(socket.AF_UNIX)
        self.server.bind(path)
        self.server.listen(1)
        self.end = None
        self.ready = threading.Event()
        self.asked = 0
        self.wrong = []

    def send(self, kind, body=b'', number=0):
        with self.lock:
            self.end.sendall(struct.pack('<II', kind, len(body)) + struct.pack('<Q' if self.ids64 else '<I', number) + body)

    def exact(self, size):
        out = b''
        while len(out) < size:
            more = self.end.recv(size - len(out))
            if not more:
                raise EOFError
            out += more
        return out

    def run(self):
        self.end, _ = self.server.accept()
        # what this end can do: tell its version (1), the largest packet of each endpoint (4), ids of 64 bits (5) and
        # lengths of 32 (6): QEMU asks for the last three to put it into a controller of USB 3, and has them itself
        self.send(HELLO, b'hades fake meter'.ljust(64, b'\0') + struct.pack('<I', 1 << 1 | 1 << 4 | 1 << 5 | 1 << 6))
        try:
            while True:
                kind, size = struct.unpack('<II', self.exact(8))
                number, = struct.unpack('<Q' if self.ids64 else '<I', self.exact(8 if self.ids64 else 4))
                self.take(kind, number, self.exact(size))
        except (EOFError, OSError):
            pass

    def take(self, kind, number, body):
        if self.meter is None and kind in (CONTROL, BULK, INTERRUPT_DATA, SET_CONFIGURATION, SET_ALT, START_INTERRUPT):
            return  # it was on its way when the meter was unplugged
        if kind == HELLO:
            if len(body) < 68 or struct.unpack_from('<I', body, 64)[0] >> 5 & 3 != 3:
                raise EOFError
            self.ids64 = True  # from here on
            self.ready.set()
        elif kind == RESET:
            self.answers, self.reads = [], []
        elif kind == SET_CONFIGURATION:
            self.send(CONFIGURATION, struct.pack('<BB', SUCCESS, body[0]), number)
        elif kind == GET_CONFIGURATION:
            self.send(CONFIGURATION, struct.pack('<BB', SUCCESS, 1), number)
        elif kind == SET_ALT:
            self.send(ALT, struct.pack('<BBB', SUCCESS, body[0], body[1]), number)
        elif kind == GET_ALT:
            self.send(ALT, struct.pack('<BBB', SUCCESS, body[0], 0), number)
        elif kind == START_INTERRUPT:
            self.send(INTERRUPT, struct.pack('<BB', SUCCESS, body[0]), number)
            with self.lock:
                self.receiving = True
            self.serve()
        elif kind == STOP_INTERRUPT:
            self.receiving = False
            self.send(INTERRUPT, struct.pack('<BB', SUCCESS, body[0]), number)
        elif kind == CANCEL:
            with self.lock:
                mine = [r for r in self.reads if r[0] == number]
                self.reads = [r for r in self.reads if r[0] != number]
            for _, endpoint, _ in mine:
                self.send(BULK, struct.pack('<BBHIH', endpoint, CANCELLED, 0, 0, 0), number)
        elif kind == CONTROL:
            endpoint, request, what, _, value, index, size = struct.unpack_from('<4B3H', body)
            answer = self.meter.control(what, request, value, index, size, body[10:]) if self.meter else None
            if answer == 'gone':
                self.unplug()
                return
            if answer == 'silent':
                return
            status, out = (STALL, b'') if answer is None else (SUCCESS, answer[:size] if what & 0x80 else b'')
            self.send(CONTROL, struct.pack('<4B3H', endpoint, request, what, status, value, index,
                                           len(out) if what & 0x80 else size) + out, number)
            if self.meter.later:  # (one that is asked this way answers through its endpoint, all of it when it has it)
                later, self.meter.later = self.meter.later, []
                threading.Thread(target=self.later, args=(self.meter, later, kind), daemon=True).start()
        elif kind in (BULK, INTERRUPT_DATA):
            head = 10 if kind == BULK else 4
            endpoint, _, size = struct.unpack_from('<BBH', body)
            if endpoint & 0x80:
                with self.lock:
                    self.reads.append((number, endpoint, size))
                self.serve()
                return
            answer = self.meter.out(body[head:]) if self.meter else None
            self.asked += 1
            back = struct.pack('<BBH', endpoint, STALL if answer == 'stall' else SUCCESS, size)
            if answer == 'gone':
                self.unplug()
                return
            self.send(kind, back + (struct.pack('<IH', 0, 0) if kind == BULK else b''), number)
            if isinstance(answer, tuple):
                threading.Thread(target=self.later, args=(self.meter, answer, kind), daemon=True).start()
        else:
            self.wrong.append(kind)

    def later(self, meter, answer, kind):
        for seconds, body in answer if isinstance(answer, list) else [answer]:
            time.sleep(seconds * self.speed)
            with self.lock:
                if self.meter is not meter:
                    return
                self.answers.append(body)
            self.serve()

    def serve(self):
        """a device keeps its answer until it is asked for it"""
        with self.lock:
            while self.receiving and self.answers:
                body = self.answers.pop(0)
                self.send(INTERRUPT_DATA, struct.pack('<BBH', 0x81, SUCCESS, len(body)) + body)
            while self.reads and self.answers:
                number, endpoint, size = self.reads.pop(0)
                body = self.answers.pop(0)[:size]
                self.send(BULK, struct.pack('<BBHIH', endpoint, SUCCESS, len(body), 0, 0) + body, number)

    def plug(self, meter):
        """what USB would say of it: its interfaces and its endpoints, then that it is there"""
        with self.lock:
            self.meter, self.answers, self.reads, self.receiving = meter, [], [], False
        whole = meter.config()
        interfaces, kinds = [], [[255] * 32, [0] * 32, [0] * 32, [0] * 32]  # 255: there is no such endpoint
        kinds[0][0] = kinds[0][16] = 0
        kinds[3][0] = kinds[3][16] = 64
        at, now = whole[0], 0
        while at + 2 <= len(whole) and whole[at] >= 2:
            one = whole[at:at + whole[at]]
            if one[1] == 4:
                now = one[2]
                interfaces.append((one[2], one[5], one[6], one[7]))
            elif one[1] == 5:
                slot = (one[2] & 0x0f) + (16 if one[2] & 0x80 else 0)
                kinds[0][slot], kinds[1][slot], kinds[2][slot] = one[3] & 3, one[6], now
                kinds[3][slot] = struct.unpack_from('<H', one, 4)[0]
            at += whole[at]
        columns = [bytes(i[c] for i in interfaces).ljust(32, b'\0') for c in range(4)]
        self.send(INTERFACES, struct.pack('<I', len(interfaces)) + b''.join(columns))
        self.send(ENDPOINTS, b''.join(bytes(k) for k in kinds[:3]) + struct.pack('<32H', *kinds[3]))
        self.send(CONNECT, struct.pack('<4B3H', 1, meter.device()[4], 0, 0, meter.vendor, meter.product, 0x0100))

    def unplug(self):
        with self.lock:
            self.meter, self.answers, self.reads, self.receiving = None, [], [], False
        self.send(DISCONNECT)
