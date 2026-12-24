# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Run the Bluetooth workers with real threads and local stand-ins for
# Kodi and BlueZ. No system bus, hardware, sleep-based timing or user data.
import runpy
import sys
import threading
import unittest
from types import SimpleNamespace as NS
from unittest.mock import Mock, patch

bluez = NS(Listener=object, Agent=object, INTERFACE_ADAPTER='adapter')
oe = NS(listObject={'btlist': 1300}, _=str, __cwd__='.')
gui = NS()
log = NS(DEBUG=0, INFO=1, log=lambda *a: None, log_function=lambda: lambda f: f)
sys.modules.update(oe=oe, log=log, dbus_bluez=bluez, dbus_obex=NS(Agent=object, Listener=object),
                   xbmc=NS(), xbmcgui=NS(), hostname=NS(), oeWindows=gui,
                   dbussy=NS(DBusError=RuntimeError), modules=NS(Module=object))
settings = runpy.run_path(sys.argv.pop(1))

class Workers(unittest.TestCase):
    def setUp(self):
        self.errors = []
        self.thread_errors = patch.object(threading, 'excepthook', lambda a: self.errors.append(a.exc_value))
        self.thread_errors.start()
        self.addCleanup(self.thread_errors.stop)
        self.abort = threading.Event()
        oe.xbmcm = NS(abortRequested=self.abort.is_set, waitForAbort=lambda seconds: self.abort.set())
        oe.winOeMain = self.win = Mock(visible=True, guiMenList=1000)
        self.menu = self.win.getControl.return_value.getSelectedItem
        self.menu.return_value.getProperty.return_value = 'bluetooth'
        self.bt = settings['bluetooth'](oe)
        self.bt.do_init()
        self.bt.dbusBluezAdapter = 'first'
        self.bt.bluez_agent = Mock()
        self.bt.discover_devices = Mock()
        self.order = []
        self.started = threading.Event()
        self.countdown = threading.Event()
        bluez.adapter_start_discovery = Mock(side_effect=self.start)
        bluez.adapter_stop_discovery = Mock(side_effect=lambda a: self.order.append(('stop', a)))
        gui.pinkeyWindow = Mock()
        self.window = gui.pinkeyWindow.return_value
        self.draw = self.window.getControl.return_value.setPercent
        self.draw.side_effect = lambda value: self.countdown.set()
        self.agent = settings['Bluez_Agent'](self.bt)
        self.listener = settings['Bluez_Listener'](self.bt)

    def start(self, adapter):
        self.order.append(('start', adapter))
        self.started.set()

    def tearDown(self):
        self.abort.set()
        self.bt.exit()
        self.bt.close_pinkey_window()
        self.assertEqual(self.errors, [])

    def gate(self, cls, start, before, *, cancel=False):
        # Thread.start has returned, but the worker has not entered run yet.
        entered, release = threading.Event(), threading.Event()
        actual = cls.run

        def delayed(worker):
            entered.set()
            if not release.wait(4):
                raise AssertionError('worker not released')
            actual(worker)

        with patch.object(cls, 'run', delayed):
            try:
                start()
                self.assertTrue(entered.wait(3))
                worker = before()
                if cancel:
                    worker.stop()
            finally:
                release.set()
            worker.join(3)
            self.assertFalse(worker.is_alive())

    def test_scan_stopped_before_run(self):
        self.gate(settings['discoveryThread'], self.bt.menu_connections,
                  lambda: self.bt.discovery_thread, cancel=True)
        self.assertFalse(self.menu.called, "read the menu after cancellation")
        self.bt.discover_devices.assert_called_once_with()  # opening the menu itself

    def test_countdown_stopped_before_run(self):
        self.gate(settings['pinkeyTimer'], self.bt.open_pinkey_window,
                  lambda: self.bt.pinkey_timer, cancel=True)
        self.assertFalse(self.draw.called, "updated the countdown after cancellation")
        self.window.close.assert_called_once_with()

    def test_timer_expires(self):
        # Let the timer see its deadline immediately, without sleeping.
        cls = settings['pinkeyTimer']
        clock = Mock()
        clock.monotonic.side_effect = [0, 60, 60, 60]
        with patch.dict(cls.__init__.__globals__, time=clock):
            self.gate(cls, self.bt.open_pinkey_window, lambda: self.bt.pinkey_timer)
        errors, self.errors = self.errors, []
        self.assertEqual(errors, [])
        self.window.close.assert_called_once_with()
        self.assertFalse(hasattr(self.bt, 'pinkey_timer'))
        self.assertFalse(hasattr(self.bt, 'pinkey_window'))

    def test_close_during_show(self):
        self.window.show.side_effect = self.bt.close_pinkey_window
        self.bt.open_pinkey_window()
        self.window.set_title.assert_not_called()
        self.window.set_label1.assert_not_called()
        self.window.close.assert_called_once_with()
        self.draw.assert_not_called()
        self.assertFalse(hasattr(self.bt, 'pinkey_timer'))

    def test_close_during_title(self):
        self.window.set_title.side_effect = lambda value: self.bt.close_pinkey_window()
        self.bt.open_pinkey_window()
        self.window.set_label1.assert_not_called()
        self.window.close.assert_called_once_with()
        self.draw.assert_not_called()
        self.assertFalse(hasattr(self.bt, 'pinkey_timer'))

    def test_no_menu_selection(self):
        self.menu.return_value = None
        self.bt.menu_connections()
        worker = self.bt.discovery_thread
        worker.join(3)
        self.assertFalse(worker.is_alive())
        self.menu.assert_called_once_with()
        self.assertEqual(self.order, [])

    def test_replacement_and_late_close(self):
        self.agent.display_passkey('one', 1, 0)
        self.assertTrue(self.countdown.wait(3))
        first = self.bt.pinkey_timer
        self.assertEqual(first.runtime, 60)
        self.assertEqual(self.window.device, 'one')
        self.window.set_label1.assert_called_once_with('Passkey: 000001')
        self.agent.display_passkey('one', 1, 1)
        gui.pinkeyWindow.assert_called_once()
        self.listener.on_interfaces_added('other', {})
        self.window.close.assert_not_called()
        other = gui.pinkeyWindow.return_value = Mock()
        self.agent.display_pincode('two', 'sample')
        self.window.close.assert_called_once_with()
        self.assertFalse(first.is_alive())
        second = self.bt.pinkey_timer
        self.assertEqual(second.runtime, 30)
        other.set_label1.assert_called_once_with('PIN code: sample')
        self.bt.close_pinkey_window(first)
        self.listener.on_interfaces_added('one', {})
        other.close.assert_not_called()
        self.listener.on_interfaces_added('two', {})
        self.assertFalse(second.is_alive())
        other.close.assert_called_once_with()

    def test_paired_closes_the_code(self):
        self.agent.display_passkey('/keyboard', 123456, 0)
        timer = self.bt.pinkey_timer
        self.assertTrue(self.countdown.wait(3))
        for path, changed in (('/keyboard', {'Connected': 1}), ('/keyboard', {'Paired': 0}), ('/other', {'Paired': 1})):
            self.listener.on_properties_changed('device', changed, [], path)
            self.assertTrue(timer.is_alive(), f'{path} {changed} closed the code')
        self.bt.visible = False
        self.listener.on_properties_changed('device', {'Paired': 1}, [], '/keyboard')
        self.assertFalse(timer.is_alive(), 'the code stayed on the screen after pairing')
        self.window.close.assert_called_once_with()
        self.assertFalse(hasattr(self.bt, 'pinkey_window'))
        self.listener.on_properties_changed('device', {'Paired': 1}, [], '/keyboard')
        self.window.close.assert_called_once_with()

    def test_scan_refreshes_the_list(self):
        # Every turn of the scan waits a second. Move the clock there instead.
        cls = settings['discoveryThread']
        now, refreshed = [0], []
        self.bt.discover_devices.side_effect = lambda: refreshed.append((now[0], len(self.order)))
        worker = cls(self.bt, self.win, 'first', None)

        def wait(seconds):
            now[0] += seconds
            return now[0] > 11

        worker._stop_event.wait = wait
        clock = Mock()
        clock.monotonic.side_effect = lambda: now[0]
        with patch.dict(cls.__init__.__globals__, time=clock):
            worker.run()
        self.assertEqual(refreshed, [(0, 1), (5, 1), (10, 1)])
        self.assertEqual(self.order, [('start', 'first'), ('stop', 'first')])

    def test_adapter_removed_and_added(self):
        self.bt.init_adapter = Mock()
        self.bt.menu_connections()
        self.assertTrue(self.started.wait(3))
        worker = self.bt.discovery_thread
        with patch.object(self.bt, 'discover_devices') as refresh:
            self.listener.on_interfaces_removed('/device', ['device'])
            refresh.assert_not_called()  # the scan does it
            self.listener.on_interfaces_removed('first', ['adapter'])
            self.assertIsNone(self.bt.dbusBluezAdapter)
            refresh.assert_called_once_with()
            worker.join(3)
            self.assertFalse(worker.is_alive())
            self.listener.on_interfaces_removed('/device', ['device'])
            self.assertEqual(refresh.call_count, 2)
            self.bt.visible = False
            self.listener.on_interfaces_removed('/device', ['device'])
            self.assertEqual(refresh.call_count, 2)
        self.bt.init_adapter.assert_not_called()
        self.listener.on_interfaces_added('/second', {'adapter': {}})
        self.assertEqual(self.bt.dbusBluezAdapter, '/second')
        self.bt.init_adapter.assert_called_once_with()

    def test_change_of_a_device_on_the_list(self):
        row = Mock()
        self.bt.listItems = {'/speaker': row}

        def written(changed):
            row.setProperty.reset_mock()
            self.listener.on_properties_changed('device', changed, [], '/speaker')
            return [call.args for call in row.setProperty.call_args_list]

        self.assertEqual(written({'Connected': 1, 'Name': 'Speaker'}), [('Connected', '1')])
        for signal, strength in ((-120, 0), (-100, 0), (-65, 29), (-30, 100), (-10, 100)):
            self.assertEqual(written({'RSSI': signal}), [('Strength', str(strength))])
        self.bt.discover_devices.assert_not_called()
        self.listener.on_properties_changed('device', {'Connected': 1}, [], '/new')
        self.bt.discover_devices.assert_called_once_with()
        self.bt.visible = False
        self.assertEqual(written({'Connected': 0}), [])
        self.listener.on_properties_changed('device', {'Connected': 1}, [], '/new')
        self.bt.discover_devices.assert_called_once_with()

    def test_stop_service(self):
        self.bt.menu_connections()
        self.assertTrue(self.started.wait(3))
        self.bt.open_pinkey_window()
        self.assertTrue(self.countdown.wait(3))
        worker, timer = self.bt.discovery_thread, self.bt.pinkey_timer
        self.bt.stop_service()
        self.assertFalse(worker.is_alive())
        self.assertFalse(timer.is_alive())
        self.window.close.assert_called_once_with()
        self.bt.bluez_agent.unregister_agent.assert_called_once_with()
        self.assertEqual(self.order, [('start', 'first'), ('stop', 'first')])
        self.bt.menu_connections()
        self.assertFalse(hasattr(self.bt, 'discovery_thread'))

    def test_leave_settings_and_return(self):
        self.bt.menu_connections()
        self.assertTrue(self.started.wait(3))
        self.bt.exit()
        self.started.clear()
        self.assertFalse(hasattr(self.bt, 'discovery_thread'))
        self.bt.do_init()
        self.bt.menu_connections()
        self.assertTrue(self.started.wait(3))
        self.bt.exit()
        self.assertEqual(self.order, [('start', 'first'), ('stop', 'first')] * 2)

    def test_change_adapter_while_starting(self):
        pending, release, second = threading.Event(), threading.Event(), threading.Event()

        def start(adapter):
            self.order.append(('start', adapter))
            if adapter == 'first':
                pending.set()
                if not release.wait(4):
                    raise AssertionError('start not released')
            else:
                second.set()

        bluez.adapter_start_discovery.side_effect = start
        try:
            self.bt.menu_connections()
            self.assertTrue(pending.wait(3))
            old = self.bt.discovery_thread
            self.bt.dbusBluezAdapter = 'second'
            self.bt.menu_connections()
            self.assertIsNot(self.bt.discovery_thread, old)
            self.assertEqual(self.order, [('start', 'first')])
        finally:
            release.set()
        self.assertTrue(second.wait(3))
        self.bt.exit()
        self.assertFalse(old.is_alive())
        self.assertEqual(self.order, [('start', 'first'), ('stop', 'first'),
                                      ('start', 'second'), ('stop', 'second')])

    def test_return_while_scan_stops(self):
        pending, release = threading.Event(), threading.Event()

        def finish(adapter):
            pending.set()
            if not release.wait(4):
                raise AssertionError('stop not released')
            self.order.append(('stop', adapter))

        bluez.adapter_stop_discovery.side_effect = finish
        try:
            self.bt.menu_connections()
            self.assertTrue(self.started.wait(3))
            old = self.bt.discovery_thread
            self.menu.return_value.getProperty.return_value = 'system'
            self.assertTrue(pending.wait(3))
            self.menu.return_value.getProperty.return_value = 'bluetooth'
            self.started.clear()
            self.bt.menu_connections()
            self.assertIsNot(self.bt.discovery_thread, old)
            self.assertEqual(self.order, [('start', 'first')])
        finally:
            release.set()
        self.assertTrue(self.started.wait(3))
        self.bt.exit()
        self.assertFalse(old.is_alive())
        self.assertEqual(self.order, [('start', 'first'), ('stop', 'first')] * 2)

    def test_reselect_while_reading_menu(self):
        pending, release = threading.Event(), threading.Event()
        selected = self.menu.return_value
        calls = []

        def get_module(name):
            calls.append(name)
            if len(calls) == 1:
                pending.set()
                if not release.wait(4):
                    raise AssertionError('menu not released')
                return 'system'
            return 'bluetooth'

        selected.getProperty.side_effect = get_module
        try:
            self.bt.menu_connections()
            self.assertTrue(pending.wait(3))
            worker = self.bt.discovery_thread
            self.bt.menu_connections()
            self.assertIs(self.bt.discovery_thread, worker)
        finally:
            release.set()
        self.assertTrue(self.started.wait(3))
        self.bt.exit()
        self.assertEqual(self.order, [('start', 'first'), ('stop', 'first')])

    def test_closed_window_does_not_start_discovery(self):
        self.bt.discover_devices.side_effect = lambda: setattr(self.win, 'visible', False)
        self.bt.menu_connections()
        self.assertFalse(hasattr(self.bt, 'discovery_thread'), 'started discovery after closing settings')
        self.win.getControl.assert_not_called()
        self.assertEqual(self.order, [])

    def test_close_during_progress_update(self):
        pending, release, requested = threading.Event(), threading.Event(), threading.Event()

        def draw(value):
            pending.set()
            if not release.wait(4):
                raise AssertionError('display not released')

        self.draw.side_effect = draw
        try:
            self.bt.open_pinkey_window()
            self.assertTrue(pending.wait(3))
            timer = self.bt.pinkey_timer
            original = timer.stop

            def signal():
                original()
                requested.set()

            timer.stop = signal
            closer = threading.Thread(target=self.bt.close_pinkey_window)
            closer.start()
            self.assertTrue(requested.wait(3))
        finally:
            release.set()
        closer.join(3)
        self.assertFalse(closer.is_alive())
        self.assertFalse(timer.is_alive())
        self.window.close.assert_called_once_with()
        self.draw.assert_called_once()


if __name__ == '__main__':
    unittest.main(verbosity=2)
