#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""nfsd3.py: an NFSv3 server (portmapper, mountd and nfsd over TCP) for tests, of a folder of this host.

usage: nfsd3.py <control socket> <export>=<folder>...

It answers in its own network namespace (unshare -rn) at 127.0.0.1, ports 111, 2049 and 2050. A reply leaves after the
round trip and at the rate of the link that the test sets. The control socket (Unix, a line a command) takes:
  rtt <ms>          the round trip
  mbit <n>          the rate of the link, 0: no limit
  limit <n> <how>   how a connection to nfsd past <n> ends: close, later (closed at its first call but NULL), silent
                    (accepted, never answered), or refuse (its mount is refused with ACCES); n 0: no limit
  stall <0|1>       nothing is answered any more
  mute <proc>       the calls of that NFS procedure aren't answered, 0: all are
  dead              nothing is answered over the connections there are now; others are served
  half              the next read is answered up to its middle, and then its connection is dead
  deaf <0|1>        every connection is closed, and each new one as soon as it is made
  gone <0|1>        ... and new ones are refused, as by a server that is starting
  hold <0|1>        the reads of files are answered once it is 0 again
  drop              every connection is closed
  stats | reset     the counts, as JSON
"""
import asyncio
import json
import os
import stat
import struct
import sys

PMAP, NFS, MOUNT = 100000, 100003, 100005
OK, PERM, NOENT, IO, EXIST, NOTDIR, ISDIR, INVAL, NOTEMPTY, STALE = 0, 1, 2, 5, 17, 20, 21, 22, 66, 70


def opaque(b):
    return struct.pack('>I', len(b)) + b + b'\0' * (-len(b) % 4)


class Reader:
    def __init__(self, data):
        self.data, self.at = data, 0

    def u32(self):
        self.at += 4
        return struct.unpack_from('>I', self.data, self.at - 4)[0]

    def u64(self):
        self.at += 8
        return struct.unpack_from('>Q', self.data, self.at - 8)[0]

    def opaque(self):
        n = self.u32()
        b = bytes(self.data[self.at:self.at + n])
        self.at += n + (-n % 4)
        return b


class Server:
    def __init__(self, exports):
        self.exports = exports
        self.handles, self.paths = {}, {}
        self.rtt, self.mbit, self.limit, self.how, self.stall = 0.0, 0.0, 0, 'close', False
        self.free = 0.0
        self.hold, self.held = False, []
        self.mute, self.dead, self.half, self.deaf = 0, set(), False, False
        self.open, self.writers = 0, set()
        self.reset()

    def reset(self):
        self.count = {'read': 0, 'bytes': 0, 'connections': 0, 'refused': 0, 'most': self.open,
                      'readdir': 0, 'mount': 0, 'ahead': 0}

    # ---- files
    def handle(self, path):
        path = os.path.normpath(path)
        if path not in self.handles:
            self.handles[path] = len(self.handles) + 1
            self.paths[self.handles[path]] = path
        return b'HADESNFS' + struct.pack('>Q', self.handles[path])

    def path(self, fh):
        return self.paths.get(struct.unpack('>Q', fh[8:16])[0]) if len(fh) == 16 else None

    def attr(self, path):
        s = os.lstat(path)
        kind = {stat.S_IFREG: 1, stat.S_IFDIR: 2, stat.S_IFLNK: 5}.get(stat.S_IFMT(s.st_mode), 7)
        times = b''.join(struct.pack('>II', t // 10**9, t % 10**9) for t in (s.st_atime_ns, s.st_mtime_ns, s.st_ctime_ns))
        return struct.pack('>IIIIIQQIIQQ', kind, s.st_mode & 0o7777, s.st_nlink, 0, 0, s.st_size, s.st_size, 0, 0,
                           s.st_dev, s.st_ino) + times

    def post(self, path):
        try:
            return struct.pack('>I', 1) + self.attr(path)
        except OSError:
            return struct.pack('>I', 0)

    WCC = struct.pack('>II', 0, 0)

    def nfs(self, proc, r):
        u = lambda v: struct.pack('>I', v)
        if proc == 0:
            return b''
        try:
            if proc == 1:
                p = self.path(r.opaque())
                return u(STALE) if p is None else u(OK) + self.attr(p)
            path = self.path(r.opaque())
            if path is None:
                return u(STALE) + u(0) + u(0)
            if proc == 2:                                    # SETATTR: mode, uid, gid, size, times
                for _ in range(3):
                    if r.u32():
                        r.u32()
                if r.u32():
                    os.truncate(path, r.u64())
                return u(OK) + self.WCC
            if proc == 3:
                name = r.opaque().decode()
                p = os.path.join(path, name)
                try:
                    a = self.attr(p)
                except FileNotFoundError:
                    return u(NOENT) + self.post(path)
                return u(OK) + opaque(self.handle(p)) + u(1) + a + self.post(path)
            if proc == 4:
                return u(OK) + self.post(path) + u(r.u32())
            if proc == 5:
                return u(OK) + self.post(path) + opaque(os.readlink(path).encode())
            if proc == 6:
                off, n = r.u64(), r.u32()
                fd = os.open(path, os.O_RDONLY)
                try:
                    data = os.pread(fd, n, off)
                    size = os.fstat(fd).st_size
                finally:
                    os.close(fd)
                self.count['read'] += 1
                self.count['bytes'] += len(data)
                return u(OK) + self.post(path) + u(len(data)) + u(off + len(data) >= size) + opaque(data)
            if proc == 7:
                off, n, how = r.u64(), r.u32(), r.u32()
                fd = os.open(path, os.O_WRONLY)
                try:
                    done = os.pwrite(fd, r.opaque(), off)
                finally:
                    os.close(fd)
                return u(OK) + self.WCC + u(done) + u(how) + b'\0' * 8
            if proc in (8, 9):
                p = os.path.join(path, r.opaque().decode())
                if proc == 9:
                    if os.path.lexists(p):
                        return u(EXIST) + self.WCC
                    os.mkdir(p)
                else:
                    how = r.u32()
                    if how and os.path.lexists(p):
                        return u(EXIST) + self.WCC
                    open(p, 'ab').close()
                return u(OK) + u(1) + opaque(self.handle(p)) + self.post(p) + self.WCC
            if proc in (12, 13):
                p = os.path.join(path, r.opaque().decode())
                try:
                    (os.rmdir if proc == 13 else os.unlink)(p)
                except FileNotFoundError:
                    return u(NOENT) + self.WCC
                return u(OK) + self.WCC
            if proc == 14:
                p = os.path.join(path, r.opaque().decode())
                os.rename(p, os.path.join(self.path(r.opaque()), r.opaque().decode()))
                return u(OK) + self.WCC + self.WCC
            if proc in (16, 17):
                self.count['readdir'] += 1
                cookie = r.u64()
                r.u64()
                r.u32()
                names = ['.', '..'] + sorted(os.listdir(path))
                out = u(OK) + self.post(path) + b'\0' * 8
                size, i = 0, cookie
                while i < len(names) and size < 32768:
                    p = os.path.normpath(os.path.join(path, names[i]))
                    e = u(1) + struct.pack('>Q', os.lstat(p).st_ino) + opaque(names[i].encode()) + struct.pack('>Q', i + 1)
                    if proc == 17:
                        e += self.post(p) + u(1) + opaque(self.handle(p))
                    out, size, i = out + e, size + len(e), i + 1
                return out + u(0) + u(i >= len(names))
            if proc == 18:
                return u(OK) + self.post(path) + struct.pack('>QQQQQQI', *[1 << 40] * 6, 0)
            if proc == 19:                                   # 1 MiB of read and of write at most
                m = 1 << 20
                return u(OK) + self.post(path) + struct.pack('>IIIIIIIQIII', m, m, 4096, m, m, 4096, 65536, 1 << 62, 0, 1, 0x1b)
            if proc == 20:
                return u(OK) + self.post(path) + struct.pack('>IIIIII', 32000, 255, 1, 1, 0, 1)
            if proc == 21:
                return u(OK) + self.WCC + b'\0' * 8
        except OSError as e:
            print('nfs', proc, e, file=sys.stderr)
            return u(IO) + u(0) + u(0)
        print('nfs: procedure', proc, file=sys.stderr)
        return None

    def mount(self, proc, r, refuse):
        u = lambda v: struct.pack('>I', v)
        if proc in (0, 3, 4):
            return b''
        if proc == 1:
            path = r.opaque().decode()
            self.count['mount'] += 1
            best = max((e for e in self.exports if path == e or path.startswith(e.rstrip('/') + '/')), key=len, default=None)
            if best is None:
                return u(NOENT)
            if refuse:
                self.count['refused'] += 1
                return u(13)
            return u(OK) + opaque(self.handle(os.path.join(self.exports[best], path[len(best):].strip('/')))) + u(1) + u(1)
        if proc == 5:
            return b''.join(u(1) + opaque(e.encode()) + u(0) for e in self.exports) + u(0)
        return None

    # ---- the wire
    async def serve(self, reader, writer, port):
        nfsd = port == 2049
        writer.transport.set_write_buffer_limits(high=1 << 26)
        silent = later = False
        if nfsd:
            if self.deaf:
                writer.transport.abort()
                return
            if self.limit and self.open >= self.limit:
                self.count['refused'] += self.how != 'refuse'
                if self.how == 'close':
                    writer.transport.abort()
                    return
                silent, later = self.how == 'silent', self.how == 'later'
            self.open += 1
            self.count['connections'] += 1
            self.count['most'] = max(self.count['most'], self.open)
        self.writers.add(writer)
        loop = asyncio.get_running_loop()
        flying = 0

        def send(data):
            nonlocal flying
            flying -= 1
            if not writer.is_closing():
                writer.write(data)
        try:
            while True:
                message = b''
                while True:
                    head = struct.unpack('>I', await reader.readexactly(4))[0]
                    message += await reader.readexactly(head & 0x7fffffff)
                    if head >> 31:
                        break
                if silent or self.stall or writer in self.dead:
                    continue
                r = Reader(message)
                xid, _, _, program, version, proc = (r.u32() for _ in range(6))
                for _ in range(2):
                    r.u32()
                    r.opaque()
                if later and proc:
                    writer.transport.abort()
                    return
                if program == NFS and proc and proc == self.mute:
                    continue
                if program == NFS:
                    body = self.nfs(proc, r)
                elif program == MOUNT:
                    body = self.mount(proc, r, self.how == 'refuse' and self.limit and self.open >= self.limit)
                elif program == PMAP and proc == 3 and version == 2:
                    want = r.u32()
                    body = struct.pack('>I', {NFS: 2049, MOUNT: 2050}.get(want, 0))
                elif program == PMAP and proc == 0:
                    body = b''
                else:
                    print('program', program, version, proc, file=sys.stderr)
                    body = None
                head = struct.pack('>IIIIII', xid, 1, 0, 0, 0, 0 if body is not None else 3)
                body = head + (body or b'')
                data = struct.pack('>I', 0x80000000 | len(body)) + body
                if program == NFS and proc == 6 and self.half:
                    self.half = False
                    self.dead.add(writer)
                    writer.write(data[:len(data) // 2])
                    continue
                flying += 1
                if program == NFS and proc == 6:
                    self.count['ahead'] = max(self.count['ahead'], flying)
                if program == NFS and proc == 6 and self.hold:
                    self.held.append((send, data))
                    continue
                now = loop.time()
                at = now + self.rtt
                if self.mbit:
                    self.free = max(self.free, at) + len(data) * 8 / (self.mbit * 1e6)
                    at = self.free
                if at > now:
                    loop.call_at(at, send, data)
                else:
                    send(data)
        except (asyncio.IncompleteReadError, ConnectionError):
            pass
        finally:
            self.writers.discard(writer)
            self.dead.discard(writer)
            writer.close()
            if nfsd:
                self.open -= 1

    async def listen(self, port):
        listener = await asyncio.start_server(lambda r, w: self.serve(r, w, port), '127.0.0.1', port, limit=1 << 22)
        if port == 2049:
            self.listener = listener

    async def control(self, reader, writer):
        while line := (await reader.readline()).decode().split():
            word, out = line[0], 'ok'
            if word == 'rtt':
                self.rtt = float(line[1]) / 1000
            elif word == 'mbit':
                self.mbit, self.free = float(line[1]), 0.0
            elif word == 'limit':
                self.limit, self.how = int(line[1]), line[2]
            elif word == 'stall':
                self.stall = line[1] == '1'
            elif word == 'hold':
                self.hold = line[1] == '1'
                for send, data in self.held if not self.hold else ():
                    send(data)
                self.held = self.held if self.hold else []
            elif word == 'mute':
                self.mute = int(line[1])
            elif word == 'dead':
                self.dead |= self.writers
            elif word == 'half':
                self.half = True
            elif word in ('drop', 'deaf'):
                self.deaf = word == 'deaf' and line[1] == '1'
                for w in list(self.writers) if word == 'drop' or self.deaf else ():
                    w.transport.abort()
            elif word == 'gone':
                if line[1] == '1':
                    self.listener.close()
                    for w in list(self.writers):
                        w.transport.abort()
                else:
                    await self.listen(2049)
            elif word == 'stats':
                out = json.dumps(dict(self.count, open=self.open, held=len(self.held)))
            elif word == 'reset':
                self.reset()
            else:
                out = 'unknown'
            writer.write((out + '\n').encode())
            await writer.drain()
        writer.close()


async def main():
    server = Server(dict(a.split('=', 1) for a in sys.argv[2:]))
    for port in (111, 2049, 2050):
        await server.listen(port)
    await asyncio.start_unix_server(server.control, sys.argv[1])
    print('READY', flush=True)
    await asyncio.Event().wait()


if __name__ == '__main__':
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
