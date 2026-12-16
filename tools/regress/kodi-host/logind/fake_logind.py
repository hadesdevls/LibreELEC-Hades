#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""fake_logind.py: a logind and a systemd of test on a bus of the test's own (logind_test.cpp), for Kodi's
CLogindUPowerSyscall.

usage: fake_logind.py <bus address> <ready file>

On the bus: org.freedesktop.login1 (/org/freedesktop/login1: Manager.Inhibit, the Can* methods, the property
PreparingForSleep and the signal PrepareForSleep), org.freedesktop.systemd1 (the unit sleep.target: ActiveState and
Job), and org.hades.Test, which the test drives it with. As the real logind, it keeps the delay locks across its own
restart (systemd-logind reads them again from /run/systemd/inhibit and reopens their FIFOs): a lock is the read end of
a pipe whose write end the client was given, and it is let go when the client closes that end. A restart is a new
connection that takes the name again: the bus tells NameOwnerChanged, the old owner then nobody, then the new one.
"""
import os
import select
import sys

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

LOGIND = 'org.freedesktop.login1'
LOGIND_PATH = '/org/freedesktop/login1'
MANAGER = 'org.freedesktop.login1.Manager'
PROPS = 'org.freedesktop.DBus.Properties'
SYSTEMD = 'org.freedesktop.systemd1'
SLEEP_PATH = '/org/freedesktop/systemd1/unit/sleep_2etarget'
UNIT = 'org.freedesktop.systemd1.Unit'
TEST = 'org.hades.Test'

ADDRESS = sys.argv[1]
DBusGMainLoop(set_as_default=True)
LOOP = GLib.MainLoop()


class State:
    preparing = False
    active_state = 'inactive'
    job = 0
    locks = {}  # read fd -> (what, mode, GLib source)
    taken = 0
    lowest = None  # the fewest locks held since Mark()
    logind = None  # (connection, object)
    pid1 = None  # systemd's connection


def changed():
    n = len(State.locks)
    if State.lowest is None or n < State.lowest:
        State.lowest = n


def drop(fd):
    what = State.locks.pop(fd, None)
    if what is not None:
        GLib.source_remove(what[2])
        os.close(fd)
        changed()


def collect():
    # every lock whose client closed its end, before anything else is counted (so that the order of what the client
    # did is the order of the counts)
    if not State.locks:
        return
    r, _, _ = select.select(list(State.locks), [], [], 0)
    for fd in r:
        drop(fd)


def on_hup(fd, cond):
    drop(fd)
    return False


class Logind(dbus.service.Object):
    def __init__(self, conn):
        dbus.service.Object.__init__(self, conn, LOGIND_PATH)

    @dbus.service.method(MANAGER, in_signature='ssss', out_signature='h')
    def Inhibit(self, what, who, why, mode):
        collect()
        r, w = os.pipe()
        fd = dbus.types.UnixFd(w)
        os.close(w)
        State.locks[r] = (str(what), str(mode), GLib.io_add_watch(r, GLib.IO_HUP | GLib.IO_ERR | GLib.IO_IN, on_hup))
        State.taken += 1
        changed()
        return fd

    @dbus.service.method(MANAGER, in_signature='', out_signature='s')
    def CanPowerOff(self):
        return 'yes'

    @dbus.service.method(MANAGER, in_signature='', out_signature='s')
    def CanReboot(self):
        return 'yes'

    @dbus.service.method(MANAGER, in_signature='', out_signature='s')
    def CanHibernate(self):
        return 'yes'

    @dbus.service.method(MANAGER, in_signature='', out_signature='s')
    def CanSuspend(self):
        return 'yes'

    @dbus.service.method(PROPS, in_signature='ss', out_signature='v')
    def Get(self, interface, prop):
        if interface == MANAGER and prop == 'PreparingForSleep':
            return dbus.Boolean(State.preparing, variant_level=1)
        raise dbus.exceptions.DBusException('no such property', name='org.freedesktop.DBus.Error.UnknownProperty')

    @dbus.service.signal(MANAGER, signature='b')
    def PrepareForSleep(self, start):
        pass


class SleepTarget(dbus.service.Object):
    def __init__(self, conn):
        dbus.service.Object.__init__(self, conn, SLEEP_PATH)

    @dbus.service.method(PROPS, in_signature='ss', out_signature='v')
    def Get(self, interface, prop):
        if interface == UNIT and prop == 'ActiveState':
            return dbus.String(State.active_state, variant_level=1)
        if interface == UNIT and prop == 'Job':
            path = '/org/freedesktop/systemd1/job/%d' % State.job if State.job else '/'
            return dbus.Struct((dbus.UInt32(State.job), dbus.ObjectPath(path)), signature='uo', variant_level=1)
        raise dbus.exceptions.DBusException('no such property', name='org.freedesktop.DBus.Error.UnknownProperty')


class Stranger(dbus.service.Object):
    # a program on the bus that is not logind, which sends a signal of logind's name
    def __init__(self, conn):
        dbus.service.Object.__init__(self, conn, LOGIND_PATH)

    @dbus.service.signal(MANAGER, signature='b')
    def PrepareForSleep(self, start):
        pass


class Test(dbus.service.Object):
    def __init__(self, conn):
        dbus.service.Object.__init__(self, conn, '/test')
        self.stranger = Stranger(conn)

    @dbus.service.method(TEST, in_signature='b', out_signature='s')
    def Start(self, keep_locks):
        # logind starts (again): it keeps the locks, as systemd-logind reads them again, or not (its state lost)
        if State.logind is not None:
            raise dbus.exceptions.DBusException('logind runs already')
        collect()
        if not keep_locks:
            for fd in list(State.locks):
                drop(fd)
        conn = dbus.bus.BusConnection(ADDRESS)
        obj = Logind(conn)
        conn.request_name(LOGIND, dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
        State.logind = (conn, obj)
        State.preparing = False
        return conn.get_unique_name()

    @dbus.service.method(TEST, in_signature='', out_signature='')
    def Crash(self):
        conn, obj = State.logind
        obj.remove_from_connection()
        conn.close()
        State.logind = None

    @dbus.service.method(TEST, in_signature='b', out_signature='')
    def Sleep(self, start):
        # logind's signal of a sleep, and what PreparingForSleep says
        State.preparing = bool(start)
        State.logind[1].PrepareForSleep(start)

    @dbus.service.method(TEST, in_signature='b', out_signature='')
    def SetPreparing(self, preparing):
        State.preparing = bool(preparing)

    @dbus.service.method(TEST, in_signature='su', out_signature='')
    def SetSleepTarget(self, state, job):
        State.active_state = str(state)
        State.job = int(job)

    @dbus.service.method(TEST, in_signature='b', out_signature='')
    def StrangerSleep(self, start):
        self.stranger.PrepareForSleep(start)

    @dbus.service.method(TEST, in_signature='b', out_signature='')
    def Systemd(self, on):
        # systemd's name on the bus, or not (its questions then answered by the bus with an error)
        if on:
            State.pid1.request_name(SYSTEMD, dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
        else:
            State.pid1.release_name(SYSTEMD)

    @dbus.service.method(TEST, in_signature='', out_signature='')
    def Mark(self):
        collect()
        State.lowest = len(State.locks)

    @dbus.service.method(TEST, in_signature='', out_signature='iii')
    def Locks(self):
        # the locks held now, the fewest held since Mark(), and all those ever taken
        collect()
        return len(State.locks), State.lowest if State.lowest is not None else -1, State.taken

    @dbus.service.method(TEST, in_signature='', out_signature='')
    def Quit(self):
        GLib.idle_add(LOOP.quit)


def main():
    control = dbus.bus.BusConnection(ADDRESS)
    Test(control)
    control.request_name(TEST, dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
    State.pid1 = dbus.bus.BusConnection(ADDRESS)
    SleepTarget(State.pid1)
    State.pid1.request_name(SYSTEMD, dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
    with open(sys.argv[2], 'w') as f:
        f.write('ready\n')
    LOOP.run()


main()
