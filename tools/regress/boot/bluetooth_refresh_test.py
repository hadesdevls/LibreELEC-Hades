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
        oe._ = str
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

    def test_late_translation(self):
        # A lookup can read settings and the language file. This is still
        # part of preparing a reply, before the first control is borrowed.
        for result in ('missing', 'disabled', 'off', 'empty', 'connected', 'idle'):
            for action in ('close', 'replace', 'abort', 'adapter'):
                with self.subTest(result=result, action=action):
                    self.reset_devices()
                    if result == 'missing':
                        self.bt.dbusBluezAdapter = None
                    elif result == 'disabled':
                        bluez.system_has_bluez.return_value = False
                    elif result == 'off':
                        bluez.adapter_get_powered.return_value = False
                    elif result != 'empty':
                        bluez.find_devices.return_value = {'next': {'Connected': result == 'connected'}}

                    def translate(key):
                        if action == 'close':
                            self.window.visible = False
                        elif action == 'replace':
                            oe.winOeMain = Mock(visible=True)
                        elif action == 'abort':
                            self.aborting = True
                        else:
                            self.bt.dbusBluezAdapter = 'other'
                        return str(key)

                    oe._ = Mock(side_effect=translate)
                    self.bt.discover_devices()
                    oe._.assert_called_once()
                    self.window.getControl.assert_not_called()
                    self.window.clearProperty.assert_not_called()
                    self.window.addConfigItem.assert_not_called()
                    oe.winOeMain.getControl.assert_not_called()
                    self.assertEqual(self.bt.dbusDevices, {'previous': {}})
                    self.assertEqual(set(self.bt.listItems), {'previous'})

    def test_window_changes_during_update(self):
        for result in ('empty', 'populated'):
            for stage in ('get_label', 'label', 'get_list', 'list'):
                with self.subTest(result=result, stage=stage):
                    self.reset_devices()
                    if result == 'populated':
                        bluez.find_devices.return_value = {'new': {'Name': 'Speaker'}}
                    controls = {1300: self.items, 1301: self.label}
                    calls = []

                    def check(name):
                        self.assertIs(oe.winOeMain, self.window)
                        calls.append(name)
                        if stage == name:
                            oe.winOeMain = Mock(visible=True)

                    def control(key):
                        check('get_label' if key == 1301 else 'get_list')
                        return controls[key]

                    self.window.getControl.side_effect = control
                    self.label.setLabel.side_effect = lambda text: check('label')
                    self.items.reset.side_effect = lambda: check('list')
                    self.items.getSelectedItem.side_effect = lambda: check('list')
                    self.bt.discover_devices()
                    self.assertIn(stage, calls)
                    oe.winOeMain.getControl.assert_not_called()
                    self.window.addConfigItem.assert_not_called()
                    self.window.setProperty.assert_not_called()
                    self.assertEqual(set(self.bt.listItems), {'previous'})
                    self.assertEqual(self.bt.dbusDevices, {'previous': {}})

    def test_connection_labels_per_refresh(self):
        bluez.find_devices.return_value = {
            'a': {'Connected': True}, 'b': {'Connected': False}, 'c': {'Connected': True}}
        added = {}

        def add(name, properties, control):
            item = Mock()
            added[properties['entry']] = properties
            return item

        self.window.addConfigItem.side_effect = add
        oe._ = Mock(side_effect=lambda key: 'first-' + str(key))
        self.bt.discover_devices()
        self.assertCountEqual([args[0] for args, _ in oe._.call_args_list], [32334, 32335])
        self.assertEqual([added[k]['ConnectedState'] for k in 'abc'],
                         ['first-32334', 'first-32335', 'first-32334'])
        oe._ = Mock(side_effect=lambda key: 'second-' + str(key))
        self.bt.discover_devices()
        self.assertEqual(oe._.call_count, 2)
        for key, value in zip('abc', ('32334', '32335', '32334')):
            self.bt.listItems[key].setProperty.assert_any_call('ConnectedState', 'second-' + value)

    def test_batch_selection(self):
        for selected in ('four', 'two', None):
            with self.subTest(selected=selected):
                self.reset_devices()
                rows = []
                self.bt.listItems = {}

                def add(name, properties, control):
                    self.assertEqual(control, 1300)
                    item = Mock()
                    item.getProperty.side_effect = properties.get
                    rows.append(item)
                    return item

                for key in ('one', 'two', 'three', 'four', 'five'):
                    self.bt.listItems[key] = add(key, {'entry': key}, 1300)
                self.window.addConfigItem.side_effect = add
                self.items.getListItem.side_effect = rows.__getitem__
                self.items.getSelectedItem.return_value = self.bt.listItems.get(selected)
                self.items.size.side_effect = lambda: len(rows)
                self.items.removeItem.side_effect = rows.pop
                bluez.find_devices.return_value = {
                    'six': {'Alias': 'Remote'}, 'four': {'Name': 'Headphones', 'RSSI': -30},
                    'seven': {'Name': 'Pad'}, 'two': {'Name': 'Speaker', 'Connected': True}}
                self.bt.discover_devices()
                self.assertEqual([r.getProperty('entry') for r in rows], ['two', 'four', 'six', 'seven'])
                self.assertEqual(set(self.bt.listItems), set(bluez.find_devices.return_value))
                self.assertEqual(self.items.removeItem.call_count, 3)
                self.assertEqual(self.window.addConfigItem.call_count, 2)
                self.assertEqual(self.window.addConfigItem.call_args_list[0].args[0], 'Remote')
                rows[1].setProperty.assert_any_call('Strength', '100')
                rows[0].setProperty.assert_any_call('ConnectedState', '32334')
                if selected == 'four':
                    self.items.selectItem.assert_called_once_with(1)
                elif selected == 'two':
                    self.items.selectItem.assert_called_once_with(0)
                else:
                    self.items.selectItem.assert_not_called()
                self.assertLessEqual(self.items.getListItem.call_count, 5)

    def test_unchanged_list_and_removed_selection(self):
        gone = self.bt.listItems['previous']
        gone.getProperty.return_value = 'previous'
        self.items.getSelectedItem.return_value = gone
        bluez.find_devices.return_value = {'previous': {'Name': 'Headphones'}}
        self.bt.discover_devices()
        gone.setLabel.assert_called_once_with('Headphones')
        self.items.getSelectedItem.assert_not_called()
        self.items.getListItem.assert_not_called()
        bluez.find_devices.return_value = {'other': {'Name': 'Remote'}}
        self.bt.discover_devices()
        self.items.selectItem.assert_not_called()
        self.assertEqual(set(self.bt.listItems), {'other'})
        self.items.getSelectedItem.return_value = None
        self.items.getListItem.reset_mock()
        bluez.find_devices.return_value = {'other': {}, 'new': {}}
        self.bt.discover_devices()
        self.items.getListItem.assert_not_called()
        self.assertEqual(set(self.bt.listItems), {'other', 'new'})

    def test_close_during_row_update(self):
        for stage in ('add', 'rename', 'property', 'remove'):
            with self.subTest(stage=stage):
                self.reset_devices()
                old = self.bt.listItems['previous']
                old.getProperty.return_value = 'previous'
                self.items.getSelectedItem.return_value = old
                entered = []

                def close(*args):
                    entered.append(stage)
                    self.bt.visible = False
                    self.bt.clear_list()
                    return Mock()

                if stage in ('rename', 'property'):
                    bluez.find_devices.return_value = {'previous': {'Name': 'Headphones'}, 'new': {}}
                    (old.setLabel if stage == 'rename' else old.setProperty).side_effect = close
                else:
                    bluez.find_devices.return_value = {'new': {}, 'next': {}}
                    if stage == 'add':
                        self.window.addConfigItem.side_effect = close
                    else:
                        self.items.removeItem.side_effect = close
                self.bt.discover_devices()
                self.assertEqual(entered, [stage])
                self.assertEqual(self.bt.listItems, {})
                self.items.selectItem.assert_not_called()
                if stage in ('rename', 'property'):
                    self.window.addConfigItem.assert_not_called()
                    self.assertEqual(old.setProperty.call_count, int(stage == 'property'))

    def test_overlapping_replies(self):
        # An interface notification and the discovery timer share the same
        # window. Force a late reply without a timeout or a hardware device.
        for latest in ('value', 'empty', 'failed'):
            with self.subTest(latest=latest):
                self.reset_devices()
                self.bt.listItems.clear()
                paused = threading.Event()
                finish = threading.Event()
                errors = []
                previous = {'old': {'Name': 'Old'}}
                newer = {'value': {'new': {'Name': 'New'}}, 'empty': {}, 'failed': None}[latest]

                def query():
                    if threading.current_thread() is worker:
                        paused.set()
                        if not finish.wait(5):
                            raise TimeoutError('second query did not finish')
                        return previous
                    return newer

                def receive():
                    try:
                        self.bt.discover_devices()
                    except Exception as exc:
                        errors.append(exc)

                bluez.find_devices.side_effect = query
                bluez.INTERFACE_ADAPTER = 'adapter'
                listener = settings['Bluez_Listener'](self.bt)
                worker = threading.Thread(target=receive, daemon=True)
                worker.start()
                try:
                    self.assertTrue(paused.wait(5))
                    listener.on_interfaces_added('remote', {})
                    if newer is not None:
                        self.assertEqual(self.bt.dbusDevices, newer)
                finally:
                    finish.set()
                    worker.join(5)
                self.assertFalse(worker.is_alive())
                self.assertEqual(errors, [])
                expected = previous if newer is None else newer
                self.assertEqual(self.bt.dbusDevices, expected)
                self.assertEqual(set(self.bt.listItems), set(expected))
                self.assertEqual(self.window.addConfigItem.call_count, len(expected))
                self.assertEqual(self.items.reset.call_count, int(not expected))

    def test_notification_during_insert(self):
        self.bt.listItems.clear()
        rows = []
        self.items.getListItem.side_effect = rows.__getitem__
        self.items.removeItem.side_effect = rows.pop
        self.items.size.side_effect = lambda: len(rows)
        bluez.find_devices.side_effect = [
            {'a': {'Name': 'First'}}, {'b': {'Name': 'Second'}}, {'a': {'Name': 'Third'}}]

        def add(name, props, control):
            row = Mock()
            row.getProperty.side_effect = props.get
            rows.append(row)
            if name == 'First':
                self.bt.discover_devices()
                self.bt.discover_devices()
            return row

        self.window.addConfigItem.side_effect = add
        self.bt.discover_devices()
        self.assertEqual(bluez.find_devices.call_count, 3)
        self.assertEqual(self.bt.dbusDevices, {'a': {'Name': 'Third'}})
        self.assertEqual([r.getProperty('entry') for r in rows], ['a'])
        self.assertEqual(self.bt.listItems, {'a': rows[0]})
        rows[0].setLabel.assert_called_once_with('Third')
        self.window.addConfigItem.assert_called_once()

    def test_control_error_does_not_block_a_newer_result(self):
        bluez.find_devices.side_effect = [{}, {'previous': {'Name': 'Radio'}}, {}]

        def reject_first(label):
            self.label.setLabel.side_effect = None
            self.bt.discover_devices()
            raise RuntimeError('closed control')

        self.label.setLabel.side_effect = reject_first
        with self.assertRaisesRegex(RuntimeError, 'closed control'):
            self.bt.discover_devices()
        self.assertEqual(self.bt.dbusDevices, {'previous': {'Name': 'Radio'}})
        self.bt.listItems['previous'].setLabel.assert_called_once_with('Radio')
        self.bt.discover_devices()
        self.items.reset.assert_called_once_with()
        self.assertEqual(self.bt.listItems, {})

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
