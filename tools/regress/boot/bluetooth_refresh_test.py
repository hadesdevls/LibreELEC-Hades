# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Exercise the settings add-on with a delayed BlueZ reply and fake Kodi controls.
# No D-Bus connection, devices, settings or Kodi instance are needed.
import runpy
import sys
import threading
import unittest
from types import SimpleNamespace as NS
from unittest.mock import Mock

bluez = NS(Listener=object, Agent=object)
oe = NS(listObject={'btlist': 1300}, _=str)
log = NS(DEBUG=0, INFO=1, log=lambda *a: None, log_function=lambda: lambda f: f)
sys.modules.update(oe=oe, log=log, dbus_bluez=bluez, dbus_obex=NS(Agent=object, Listener=object),
                   xbmc=NS(), xbmcgui=NS(), hostname=NS(), oeWindows=NS(),
                   dbussy=NS(DBusError=RuntimeError), modules=NS(Module=object))
settings = runpy.run_path(sys.argv.pop(1))


class DeviceList(unittest.TestCase):
    def setUp(self):
        self.reset_devices()

    def reset_devices(self):
        self.aborting = False
        oe.xbmcm = NS(abortRequested=lambda: self.aborting)
        oe.winOeMain = self.window = Mock(visible=True)
        self.items = Mock()
        self.label = Mock()
        self.items.getSelectedItem.return_value = None
        self.items.size.return_value = 1
        self.items.getListItem.return_value.getProperty.return_value = 'previous'
        self.window.getControl.side_effect = {1300: self.items, 1301: self.label}.__getitem__
        self.bt = settings['bluetooth'](oe)
        self.bt.do_init()
        self.bt.dbusBluezAdapter = 'adapter'
        self.bt.dbusDevices = {'previous': {}}
        self.bt.listItems = {'previous': Mock()}
        bluez.system_has_bluez = Mock(return_value=True)
        bluez.adapter_get_powered = Mock(return_value=True)
        bluez.find_devices = Mock(return_value={})

    def test_results(self):
        for condition, label in (('disabled', '32346'), ('missing', '32338'),
                                 ('off', '32338'), ('empty', '32339')):
            with self.subTest(condition=condition):
                self.reset_devices()
                if condition == 'disabled':
                    bluez.system_has_bluez.return_value = False
                if condition == 'missing':
                    self.bt.dbusBluezAdapter = None
                if condition == 'off':
                    bluez.adapter_get_powered.return_value = False
                self.bt.discover_devices()
                self.items.reset.assert_called_once_with()
                self.label.setLabel.assert_called_once_with(label)
                self.assertEqual(self.bt.listItems, {})
                self.window.setProperty.assert_called_once_with('show_bt_label', 'true')

    def test_keep_last_good_result_and_recover(self):
        # The log decorator around get_devices returns None on a D-Bus error.
        bluez.find_devices.return_value = None
        self.bt.discover_devices()
        self.items.reset.assert_not_called()
        self.assertEqual(self.bt.dbusDevices, {'previous': {}})
        self.assertIn('previous', self.bt.listItems)
        bluez.find_devices.return_value = {'previous': {'Name': 'Headphones'}, 'new': {'Name': 'Speaker'}}
        self.bt.discover_devices()
        self.bt.listItems['previous'].setLabel.assert_called_once_with('Headphones')
        self.assertIs(self.bt.listItems['new'], self.window.addConfigItem.return_value)
        self.window.clearProperty.assert_called_once_with('show_bt_label')

    def test_replace_device_keep_selection(self):
        keep, gone = Mock(), self.bt.listItems['previous']
        self.bt.listItems['keep'] = keep
        keep.getProperty.return_value = 'keep'
        gone.getProperty.return_value = 'previous'
        rows = [gone, keep]
        self.items.getSelectedItem.return_value = keep
        self.items.getListItem.side_effect = rows.__getitem__
        self.items.size.side_effect = lambda: len(rows)
        self.items.removeItem.side_effect = rows.pop
        self.window.addConfigItem.side_effect = lambda *args: Mock()
        bluez.find_devices.return_value = {'keep': {'Name': 'Speaker', 'Connected': True},
                                           'add': {'Name': 'Remote'}}
        self.bt.discover_devices()
        self.assertEqual(set(self.bt.listItems), {'keep', 'add'})
        self.items.removeItem.assert_called_once_with(0)
        self.assertEqual(self.items.selectItem.call_args.args, (0,))
        keep.setProperty.assert_any_call('Connected', '1')

    def test_nonempty_reply_after_reopen(self):
        def reopen():
            oe.winOeMain = Mock(visible=True)
            return {'stale': {'Name': 'Remote'}}

        bluez.find_devices.side_effect = reopen
        self.bt.discover_devices()
        self.window.getControl.assert_not_called()
        oe.winOeMain.getControl.assert_not_called()
        self.assertEqual(set(self.bt.listItems), {'previous'})

    def test_already_stopping(self):
        self.aborting = True
        self.bt.discover_devices()
        bluez.system_has_bluez.assert_not_called()
        self.window.getControl.assert_not_called()

    def test_late_reply(self):
        for stage in ('system_has_bluez', 'adapter_get_powered', 'find_devices'):
            for action in ('abort', 'close', 'replace', 'change_adapter'):
                with self.subTest(stage=stage, action=action):
                    self.reset_devices()
                    entered = threading.Event()
                    resume = threading.Event()
                    errors = []

                    def query(*args):
                        entered.set()
                        if not resume.wait(5):
                            raise TimeoutError('no release')
                        return {} if stage == 'find_devices' else False

                    def refresh():
                        try:
                            self.bt.discover_devices()
                        except Exception as exc:
                            errors.append(exc)

                    getattr(bluez, stage).side_effect = query
                    worker = threading.Thread(target=refresh, daemon=True)
                    worker.start()
                    try:
                        self.assertTrue(entered.wait(5))
                        if action == 'close':
                            self.window.visible = False
                        elif action == 'replace':
                            oe.winOeMain = Mock(visible=True)
                        elif action == 'change_adapter':
                            self.bt.dbusBluezAdapter = 'other'
                        else:
                            self.aborting = True
                    finally:
                        resume.set()
                        worker.join(5)
                    self.assertFalse(worker.is_alive())
                    self.assertEqual(errors, [])
                    self.items.reset.assert_not_called()
                    self.window.getControl.assert_not_called()
                    oe.winOeMain.getControl.assert_not_called()
                    self.assertEqual(self.bt.dbusDevices, {'previous': {}})
                    self.assertIn('previous', self.bt.listItems)


if __name__ == '__main__':
    unittest.main(verbosity=2)
