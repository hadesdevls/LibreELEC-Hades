# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The settings window opens every module. Send ConnMan signals with another
# page in front, and deliver old replies after changing pages or windows.
# No real D-Bus, Kodi, network, disks or settings.
import asyncio
import copy
import re
import runpy
import sys
import threading
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from types import SimpleNamespace as NS
from unittest.mock import Mock


class Row:
    def __init__(self, label=''):
        self.label, self.props = label, {}

    def getProperty(self, name):
        return self.props.get(name.lower(), '')

    def setProperty(self, name, value):
        self.props[name.lower()] = value

    def getLabel(self):
        return self.label


oe = NS(listObject={'netlist': 1200, 'list': 1100}, XBMC_USER_HOME='', _=str)
bus = NS(Listener=object, Agent=object, PATH_TECH_WIFI='/net/connman/technology/wifi',
         PATH_TECH_ETHERNET='/net/connman/technology/ethernet')
sys.modules.update(
    oe=oe, dbus_connman=bus, modules=NS(Module=object), dbussy=NS(DBusError=RuntimeError),
    log=NS(DEBUG=0, INFO=1, ERROR=4, log=lambda *a: None, log_function=lambda: lambda f: f),
    xbmc=NS(executebuiltin=lambda *_: None, getLocalizedString=lambda n: 'kodi %d' % n), xbmcgui=NS(WindowXMLDialog=object, Dialog=object, ListItem=Row),
    xbmcaddon=NS(Addon=lambda **kw: NS(getAddonInfo=str)), defaults=NS(wizard={'order': ['connman', 'services']}),
    regdomain=NS(), ui_tools=NS(), hades_language=NS(here=lambda *_: False, speak=lambda *_: False))
lib = Path(sys.argv.pop(1)) / 'resources/lib'
windows = runpy.run_path(str(lib / 'oeWindows.py'))
sys.modules['oeWindows'] = NS(**windows)
settings = runpy.run_path(str(lib / 'modules/connman.py'))
service = '/net/connman/service/example'


def services(name='Current', path=service):
    return [(path, {'Name': name, 'Type': 'wifi', 'Strength': 58, 'State': 'online'})]


class ConnectionPages(unittest.TestCase):
    def setUp(self):
        oe._ = str
        self.stopping = False
        oe.xbmcm = NS(abortRequested=lambda: self.stopping, waitForAbort=lambda _: False)
        self.network = settings['connman'](oe)
        self.network.ENABLED = True
        self.network.struct = copy.deepcopy(self.network.struct)
        # Values filled by load_values() on a running system.
        self.network.struct[bus.PATH_TECH_WIFI]['settings']['regdom']['value'] = '00'
        self.network.struct['advanced']['settings']['netfilter']['value'] = 'home'
        self.listener = settings['Listener'](self.network)
        self.network.do_init()
        self.updates = Mock()
        self.modules = {'system': NS(load_menu=Mock()), 'updates': NS(load_menu=self.updates),
                        'connman': self.network, 'bluetooth': NS(menu_connections=Mock())}
        oe.dictModules = self.modules
        bus.manager_get_services = Mock(return_value=services())
        bus.manager_get_technologies = Mock(return_value=[])
        bus.clock_get_properties = Mock(return_value={})
        self.open_window()

    def open_window(self, wizard=False):
        oe.winOeMain = self.window = windows['wizard' if wizard else 'mainWindow']()
        self.window.visible = True
        self.menu, self.rows = Mock(), Mock()
        self.rows.getSelectedItem.return_value = None
        controls = {1000: self.menu, 1200: self.rows}
        self.window.getControl = Mock(side_effect=lambda number: controls.setdefault(number, Mock()))
        self.window.setProperty = Mock()
        self.window.getFocusId = Mock(return_value=1000)
        self.window.setFocusId = Mock()
        self.window.build_menu = Mock()
        if wizard:
            oe.dictModules = {'connman': self.network, 'services': NS(ENABLED=True, do_wizard=Mock())}
            oe.read_setting, oe.write_setting = Mock(return_value=None), Mock()
        else:
            pages = (('system', 'load_menu', 1100), ('updates', 'load_menu', 1100),
                     ('connman', 'menu_loader', 1100), ('connman', 'menu_connections', 1200),
                     ('bluetooth', 'menu_connections', 1300))
            self.pages = []
            for module, loader, kind in pages:
                self.window.addMenuItem('', {'modul': module, 'menuLoader': loader, 'listTyp': kind})
                self.pages.append(self.menu.addItem.call_args.args[0])

    def show(self, position):
        self.menu.getSelectedPosition.return_value = position
        self.menu.getSelectedItem.return_value = self.pages[position]
        self.window.onFocus(1000)

    def signal(self):
        asyncio.run(self.listener.on_services_changed([], []))

    def prop(self, name, value, path=service):
        asyncio.run(self.listener.on_property_changed(name, value, path))

    def technology(self):
        asyncio.run(self.listener.on_technology_changed('Powered', 1, bus.PATH_TECH_WIFI))

    def test_other_pages(self):
        for page in (0, 1, 2, 4):
            self.show(page)
            self.signal()
            self.prop('State', 'online', '/')
            self.prop('Strength', 70)
        self.assertEqual(bus.manager_get_services.call_count, 0, 'queried services from another page')
        self.rows.reset.assert_not_called()
        self.rows.addItem.assert_not_called()
        self.window.setFocusId.assert_not_called()

    def test_row_keeps_focus(self):
        # (the key that opened a window comes after it, when Kodi has the focus on the menu for a moment)
        oe.CANCEL = (9, 10, 92, 216, 247, 257, 275, 61467, 61448)
        self.show(0)
        self.window.setFocusId.reset_mock()
        self.window.onAction(NS(getId=lambda: 7))
        self.assertEqual(self.window.setFocusId.call_args_list, [], 'the focus was kept on the menu')
        self.menu.getSelectedPosition.return_value = 1
        self.window.onAction(NS(getId=lambda: 4))
        self.window.setFocusId.assert_called_once_with(1000)

    def test_windows_say_what_they_ask(self):
        asked = []
        no = lambda said='': lambda kind, title, *a: asked.append(title) or said
        sys.modules['xbmc'].Keyboard = lambda text, title='', *a: asked.append(title) or NS(doModal=lambda: None, isConfirmed=lambda: False)
        kept, sys.modules['xbmcgui'].Dialog = sys.modules['xbmcgui'].Dialog, lambda: NS(numeric=no(), browse=no())
        self.addCleanup(setattr, sys.modules['xbmcgui'], 'Dialog', kept)
        self.show(0)
        lines = self.window.getControl(1100)
        for kind in ('text', 'num', 'ip', 'file', 'folder'):
            line = lines.getSelectedItem.return_value = Row('Its label')
            line.setProperty('typ', kind)
            line.setProperty('menuname', 'Timeserver')
            self.window.onClick(1100)
        self.assertEqual(asked, ['Timeserver'] * 5)
        line.setProperty('menuname', '')
        self.window.onClick(1100)
        self.assertEqual(asked[5:], ['Its label'])

    def adapter(self):
        asyncio.run(self.listener.on_technologies_changed())

    def groups(self):
        return [path for path in (bus.PATH_TECH_WIFI, bus.PATH_TECH_ETHERNET)
                if 'hidden' not in self.network.struct[path]]

    def test_adapter_connected_and_removed(self):
        wifi, wired = (bus.PATH_TECH_WIFI, {'Powered': 0}), (bus.PATH_TECH_ETHERNET, {'Powered': 1})
        bus.manager_get_technologies.return_value = [wired]
        self.show(2)
        self.assertEqual(self.groups(), [bus.PATH_TECH_ETHERNET])
        bus.manager_get_technologies.return_value = [wired, wifi]
        self.adapter()
        self.assertEqual(self.groups(), [bus.PATH_TECH_WIFI, bus.PATH_TECH_ETHERNET])
        self.assertEqual(self.window.build_menu.call_count, 2)
        bus.manager_get_technologies.return_value = [wired]
        self.adapter()
        self.assertEqual(self.groups(), [bus.PATH_TECH_ETHERNET])
        self.assertEqual(self.window.build_menu.call_count, 3)

    def test_adapter_during_query(self):
        # The first reply was made before the adapter was there.
        wifi = (bus.PATH_TECH_WIFI, {'Powered': 0})

        def pending():
            bus.manager_get_technologies.side_effect = None
            bus.manager_get_technologies.return_value = [wifi]
            self.adapter()
            return []

        bus.manager_get_technologies.side_effect = pending
        self.show(2)
        self.assertEqual(self.groups(), [bus.PATH_TECH_WIFI], 'the older reply hid the adapter')
        self.window.build_menu.assert_called_once()

    def test_adapter_other_pages(self):
        for page in (0, 1, 3, 4):
            self.show(page)
            self.adapter()
        bus.manager_get_technologies.assert_not_called()
        self.window.build_menu.assert_not_called()
        self.window.setFocusId.assert_not_called()

    def test_updates_position(self):
        self.show(1)
        self.technology()
        self.assertEqual(self.updates.call_count, 1, 'a technology change reloaded Updates')
        self.window.build_menu.assert_not_called()

    def test_keep_focus(self):
        self.show(3)
        row = self.network.listItems[service]
        self.show(0)
        self.prop('State', 'offline')
        self.prop('Strength', 19)
        self.assertEqual(self.window.setFocusId.call_count, 0, 'stole focus from System')
        self.assertEqual(row.getProperty('State'), 'online')
        self.assertEqual(row.getProperty('Strength'), '58')

    def test_visible_list(self):
        self.show(3)
        bus.manager_get_services.assert_called_once_with()
        row = self.network.listItems[service]
        self.assertEqual(row.label, 'Current')
        self.prop('Strength', 100)
        self.prop('Favorite', True)
        self.prop('State', 'ready')
        self.assertEqual(row.getProperty('Strength'), '100')
        self.assertEqual(row.getProperty('Favorite'), '1')
        self.assertEqual(row.getProperty('State'), 'ready')
        self.assertEqual(self.window.setFocusId.call_args.args, (1000,))
        self.prop('State', 'online', '/')
        self.assertEqual(bus.manager_get_services.call_count, 2)

    def test_wizard(self):
        self.open_window(wizard=True)
        self.window.onClick(1500)
        self.assertEqual(self.window.last_wizard, 'connman')
        bus.manager_get_services.assert_called_once_with()
        self.prop('Strength', 89)
        self.assertEqual(self.network.listItems[service].getProperty('Strength'), '89')
        self.signal()
        self.window.onClick(1500)
        self.assertEqual(self.window.last_wizard, 'services')
        self.signal()
        self.assertEqual(bus.manager_get_services.call_count, 2)

    def test_hidden_change(self):
        self.show(3)
        self.show(0)
        bus.manager_get_services.return_value = services('Renamed')
        self.signal()
        self.show(3)
        self.assertEqual(self.network.listItems[service].label, 'Renamed')
        self.assertEqual(bus.manager_get_services.call_count, 2)
        bus.manager_get_services.return_value = services('Another', '/net/connman/service/another')
        self.signal()
        self.assertEqual(list(self.network.listItems), ['/net/connman/service/another'])
        self.assertEqual(self.rows.addItem.call_count, 3)

    def test_late_reply(self):
        self.show(3)

        started = threading.Event()
        resume = threading.Event()

        def reply():
            started.set()
            self.assertTrue(resume.wait(5))
            return services('Old')

        bus.manager_get_services.side_effect = reply
        with ThreadPoolExecutor(max_workers=1) as worker:
            waiting = worker.submit(self.signal)
            try:
                self.assertTrue(started.wait(5))
                self.show(0)
            finally:
                resume.set()
            waiting.result(timeout=5)
        self.rows.addItem.assert_called_once()
        self.rows.reset.assert_called_once()
        self.assertEqual(self.network.listItems[service].label, 'Current')

    def test_leave_and_return(self):
        self.show(3)

        def reply():
            self.show(0)
            bus.manager_get_services.side_effect = None
            bus.manager_get_services.return_value = services('New', '/net/connman/service/new')
            self.show(3)
            return services('Old')

        bus.manager_get_services.side_effect = reply
        self.signal()
        self.assertEqual([row.args[0].label for row in self.rows.addItem.call_args_list], ['Current', 'New'])
        self.assertEqual(list(self.network.listItems), ['/net/connman/service/new'])

    def test_window_replaced(self):
        self.show(3)
        old = self.rows

        def reply():
            self.network.exit()
            self.open_window()
            self.network.do_init()
            self.show(0)
            return services('Old')

        bus.manager_get_services.side_effect = reply
        self.signal()
        old.reset.assert_called_once()
        self.assertEqual(self.rows.reset.call_count, 0, 'reset the replacement window')
        self.rows.addItem.assert_not_called()
        self.assertEqual(self.network.listItems, {})

    def test_close_and_shutdown(self):
        self.show(3)
        self.window.visible = False
        self.signal()
        self.window.visible = True
        self.stopping = True
        self.signal()
        self.prop('State', 'offline')
        bus.manager_get_services.assert_called_once_with()
        self.window.setFocusId.assert_not_called()
        self.assertEqual(self.network.listItems[service].getProperty('State'), 'online')

    def test_network_setting(self):
        wifi = bus.PATH_TECH_WIFI
        bus.manager_get_technologies.return_value = [(wifi, {'Powered': 0})]
        self.show(2)
        self.technology()
        self.technology()
        self.assertEqual(self.network.struct[wifi]['settings']['Powered']['value'], '1')
        self.assertEqual(self.network.technologie_properties[0][1]['Powered'], 1)
        self.assertEqual(self.window.build_menu.call_count, 2)
        bus.manager_get_technologies.assert_called_once_with()
        bus.clock_get_properties.assert_called_once_with()
        bus.manager_get_services.assert_not_called()
        self.window.setFocusId.assert_not_called()

    def test_network_reply_after_switch(self):
        def reply():
            self.show(0)
            return []

        bus.manager_get_technologies.side_effect = reply
        self.show(2)
        self.window.build_menu.assert_not_called()
        bus.clock_get_properties.assert_not_called()

    def test_translation_after_switch(self):
        self.show(3)

        def translate(code):
            if code == 32208:
                self.show(0)
            return str(code)

        oe._ = translate
        bus.manager_get_services.return_value = [(service, {'Security': ['psk']})]
        self.signal()
        self.rows.reset.assert_called_once()
        self.rows.addItem.assert_called_once()

    def test_network_labels_after_switch(self):
        bus.manager_get_technologies.return_value = [(bus.PATH_TECH_WIFI, {'Powered': 0})]
        self.show(2)
        del self.window.build_menu
        controls = self.window.getControl(1100)

        def translate(code):
            oe._ = str
            self.show(0)
            return str(code)

        oe._ = translate
        self.technology()
        self.modules['system'].load_menu.assert_called_once()
        controls.reset.assert_not_called()
        controls.addItem.assert_not_called()

    def test_keep_selection(self):
        self.show(3)
        self.rows.getSelectedItem.return_value = self.network.listItems[service]
        bus.manager_get_services.return_value = services('Other', '/other') + services()
        self.signal()
        self.rows.selectItem.assert_called_once_with(1)
        self.rows.selectItem.reset_mock()
        bus.manager_get_services.return_value = services('Other', '/other')
        self.signal()
        self.rows.selectItem.assert_not_called()
        self.assertEqual(list(self.network.listItems), ['/other'])

    def test_overlapping_replies(self):
        self.show(3)

        def old_reply():
            bus.manager_get_services.side_effect = None
            bus.manager_get_services.return_value = services('Latest')
            self.network.menu_connections(None, force=True)
            return services('Late')

        bus.manager_get_services.side_effect = old_reply
        self.signal()
        self.assertEqual(self.network.listItems[service].label, 'Latest')
        self.assertEqual(self.rows.reset.call_count, 2)

    def test_focus_after_switch(self):
        self.show(3)

        def focused():
            self.show(0)
            return 1000

        self.window.getFocusId.side_effect = focused
        self.prop('State', 'ready')
        self.window.setFocusId.assert_not_called()

    def test_refresh_after_error(self):
        self.show(3)
        bus.manager_get_services.return_value = None
        self.signal()
        self.rows.reset.assert_called_once()
        self.assertEqual(self.network.listItems[service].label, 'Current')
        bus.manager_get_services.return_value = []
        self.signal()
        self.assertEqual(self.network.listItems, {})
        self.assertEqual(self.rows.reset.call_count, 2)


    def test_reentrant_row_insertion(self):
        self.show(3)
        shown = []
        self.rows.reset.side_effect = shown.clear

        def insert(row):
            if row.label == 'Old':
                bus.manager_get_services.return_value = services('New')
                self.network.menu_connections(None, force=True)
            shown.append(row.label)

        self.rows.addItem.side_effect = insert
        bus.manager_get_services.return_value = services('Old')
        self.signal()
        self.assertEqual(shown, ['New'])
        self.assertEqual(self.network.listItems[service].label, 'New')

    def test_refresh_recovers_after_control_error(self):
        self.show(3)

        def broken(row):
            self.rows.addItem.side_effect = None
            bus.manager_get_services.return_value = services('Recovered')
            self.network.menu_connections(None, force=True)
            raise RuntimeError('discarded control')

        self.rows.addItem.side_effect = broken
        # The stand-in for the log decorator propagates the exception.
        with self.assertRaisesRegex(RuntimeError, 'discarded control'):
            self.signal()
        self.assertEqual(self.network.listItems[service].label, 'Recovered')
        self.signal()
        self.assertEqual(self.rows.addItem.call_count, 4)

    def test_fast_unchanged_list(self):
        self.show(3)
        row = self.network.listItems[service]
        bus.manager_get_services.return_value[0][1]['Strength'] = 81
        self.network.menu_connections(None)
        self.assertIs(self.network.listItems[service], row)
        self.assertEqual(row.getProperty('Strength'), '81')
        self.rows.reset.assert_called_once()
        self.rows.addItem.assert_called_once()
        self.window.setFocusId.assert_not_called()

    def test_service_and_property_selection(self):
        self.show(3)
        old = self.network.listItems[service]
        self.rows.getSelectedItem.return_value = old
        current = []
        notified = False

        def reset():
            current.clear()
            self.rows.getSelectedItem.return_value = None

        def insert(row):
            nonlocal notified
            current.append(row)
            if len(current) == 1:
                self.rows.getSelectedItem.return_value = row
            if not notified:
                notified = True
                self.listener.updateGui('Strength', 95, service)

        self.rows.reset.side_effect = reset
        self.rows.addItem.side_effect = insert
        bus.manager_get_services.return_value = services('Other', '/other') + services()
        self.signal()
        self.assertEqual([row.label for row in current], ['Other', 'Current'])
        self.assertEqual(self.rows.selectItem.call_args.args, (1,), 'property changed selection')
        self.assertEqual(self.network.listItems[service].getProperty('Strength'), '95')
        self.assertEqual(bus.manager_get_services.call_count, 2)

    def test_network_control_overlap(self):
        wifi = bus.PATH_TECH_WIFI
        bus.manager_get_technologies.return_value = [(wifi, {'Powered': 0})]
        del self.window.build_menu
        controls = self.window.getControl(1100)
        entries = []
        controls.reset.side_effect = entries.clear
        changed = False

        def insert(row):
            nonlocal changed
            if not changed:
                changed = True
                self.technology()
            entries.append(row)

        controls.addItem.side_effect = insert
        self.show(2)
        names = [(row.getProperty('category'), row.getProperty('entry'))
                 for row in entries if row.getProperty('entry')]
        self.assertEqual(len(names), len(set(names)), 'duplicate network controls')
        self.assertIn((wifi, 'Tethering'), names)
        self.assertEqual([row.getProperty('value') for row in entries if row.getProperty('entry') == 'Powered'], ['1'])
        bus.manager_get_technologies.assert_called_once_with()
        bus.clock_get_properties.assert_called_once_with()

    def test_system_during_network_insert(self):
        del self.window.build_menu
        controls = self.window.getControl(1100)
        entries = []
        controls.reset.side_effect = entries.clear
        changed = False

        def load_system(_):
            self.window.build_menu({'system': {'order': 1, 'name': 1, 'settings': {}}})

        def insert(row):
            nonlocal changed
            if not changed:
                changed = True
                self.show(0)
            entries.append(row.label)

        self.modules['system'].load_menu = load_system
        controls.addItem.side_effect = insert
        self.show(2)
        self.assertEqual(entries, ['1'], 'network row survived in System')

    def test_network_signal_during_query(self):
        wifi = bus.PATH_TECH_WIFI

        def pending():
            self.technology()
            return [(wifi, {'Powered': 0})]

        bus.manager_get_technologies.side_effect = pending
        self.show(2)
        self.assertEqual(self.network.struct[wifi]['settings']['Powered']['value'], '1',
                         'stale network query replaced notification')
        self.assertEqual(self.network.technologie_properties[0][1]['Powered'], 1)
        self.window.build_menu.assert_called_once()

    def test_service_query_updates(self):
        self.show(3)

        def delayed():
            self.listener.updateGui('State', 'ready', service)
            self.listener.updateGui('Strength', 70, service)
            self.listener.updateGui('Strength', 72, service)
            return services()

        bus.manager_get_services.side_effect = delayed
        self.signal()
        row = self.network.listItems[service]
        self.assertEqual(row.getProperty('Strength'), '72')
        self.assertEqual(row.getProperty('State'), 'ready')
        self.assertEqual(bus.manager_get_services.call_count, 2)

    def test_state_in_words(self):
        # What ConnMan calls a state is the same in every language: a row says it with the words of the interface.
        said = {'online': 'kodi 15207', 'ready': 'kodi 15207', 'association': '35245', 'configuration': '35245',
                'failure': '35246', 'idle': '', 'disconnect': '', 'something new': 'something new'}
        how = {'dhcp': 'kodi 148', 'manual': 'kodi 413', 'auto': 'kodi 36588', 'fixed': 'kodi 147', 'off': 'kodi 351'}
        self.show(3)
        for state, words in said.items():
            for method, way in how.items():
                listed = services()
                listed[0][1].update({'State': state, 'IPv4': {'Method': method}})
                bus.manager_get_services.return_value = listed
                self.network.menu_connections(None, force=True)
                row = self.network.listItems[service]
                self.assertEqual((row.getProperty('State'), row.getProperty('StateSaid')), (state, words))
                self.assertEqual((row.getProperty('Method'), row.getProperty('MethodSaid')), (method, way))
        for state, words in said.items():
            self.prop('State', state)
            self.assertEqual((row.getProperty('State'), row.getProperty('StateSaid')), (state, words))
        for method, way in how.items():
            self.prop('IPv4', {'Method': method})
            self.assertEqual((row.getProperty('Method'), row.getProperty('MethodSaid')), (method, way))

    def test_state_shown(self):
        # The windows show those words, and never ConnMan's own; facts are parted by spaces.
        shown = 0
        for path in (lib.parent / 'skins/Default/1080i').glob('*.xml'):
            text = path.read_text(encoding='utf-8')
            self.assertNotIn('\u00b7', text, path.name)
            for words in re.findall(r'<(?:label|info)>(.*?)</(?:label|info)>', text):
                self.assertNotRegex(words, r'Property\((State|Method)\)', path.name)
                shown += 'Property(StateSaid)' in words or 'Property(MethodSaid)' in words
        self.assertEqual(shown, 27)

    def test_ipv4_method_only(self):
        self.show(3)
        row = self.network.listItems[service]
        row.setProperty('Address', '192.0.2.1')
        self.prop('IPv4', {'Method': 'dhcp'})
        self.assertEqual(row.getProperty('Address'), '192.0.2.1', 'method overwrote the address')
        self.assertEqual(row.getProperty('Method'), 'dhcp')

    def test_ipv4_address_and_method(self):
        self.show(3)
        row = self.network.listItems[service]
        self.prop('IPv4', {'Address': '192.0.2.1', 'Method': 'manual'})
        self.assertEqual(row.getProperty('Address'), '192.0.2.1')
        self.assertEqual(row.getProperty('Method'), 'manual', 'method was dropped')
        self.prop('IPv4', {'Address': '192.0.2.2'})
        self.assertEqual(row.getProperty('Address'), '192.0.2.2')
        self.assertEqual(row.getProperty('Method'), 'manual')
        self.assertEqual(self.window.setFocusId.call_count, 4)
        bus.manager_get_services.assert_called_once_with()

    def test_ipv4_page_change(self):
        self.show(3)
        row = self.network.listItems[service]
        original = row.setProperty

        def switch(name, value):
            original(name, value)
            self.show(0)

        row.setProperty = switch
        self.prop('IPv4', {'Address': '192.0.2.9', 'Method': 'manual'})
        self.assertEqual(row.getProperty('Address'), '192.0.2.9')
        self.assertEqual(row.getProperty('Method'), '')
        self.window.setFocusId.assert_not_called()

    def test_ipv4_during_insert(self):
        self.show(3)

        def insert(row):
            self.listener.updateGui('IPv4', {'Method': 'manual'}, service)
            self.listener.updateGui('IPv4', {'Address': '192.0.2.3'}, service)

        self.rows.addItem.side_effect = insert
        self.signal()
        row = self.network.listItems[service]
        self.assertEqual(row.getProperty('Address'), '192.0.2.3')
        self.assertEqual(row.getProperty('Method'), 'manual')
        self.assertEqual(self.rows.addItem.call_count, 2)
        self.window.setFocusId.assert_not_called()

    def test_ipv4_interleaved_changes(self):
        other = '/net/connman/service/other'
        paths = services() + services('Second', other)
        bus.manager_get_services.return_value = paths
        self.show(3)
        self.rows.getSelectedItem.return_value = self.network.listItems[other]

        def notify(index):
            # Opposite field order on two paths. Repeat each field with
            # a newer value, different for each refresh and service.
            for path, change in (
                    (service, {'Method': 'manual'}), (other, {'Address': '192.0.2.20'}),
                    (service, {'Address': '192.0.2.10'}), (other, {'Method': 'dhcp'}),
                    (service, {'Method': 'dhcp'}), (other, {'Address': '192.0.2.2' + index}),
                    (service, {'Address': '192.0.2.1' + index}), (other, {'Method': 'manual'})):
                self.listener.updateGui('IPv4', change, path)

        def query():
            notify('1')
            return paths

        def insert(row):
            self.rows.addItem.side_effect = None
            notify('2')

        for stage in ('1', '2'):
            with self.subTest(during='query' if stage == '1' else 'insertion'):
                bus.manager_get_services.side_effect = query if stage == '1' else None
                self.rows.addItem.side_effect = insert if stage == '2' else None
                self.signal()
                first = self.network.listItems[service]
                second = self.network.listItems[other]
                self.assertEqual(first.getProperty('Address'), '192.0.2.1' + stage)
                self.assertEqual(first.getProperty('Method'), 'dhcp')
                self.assertEqual(second.getProperty('Address'), '192.0.2.2' + stage)
                self.assertEqual(second.getProperty('Method'), 'manual')
                self.assertEqual(self.rows.selectItem.call_args.args, (1,))
        self.assertEqual(bus.manager_get_services.call_count, 3)
        self.assertEqual(self.rows.addItem.call_count, 6)


if __name__ == '__main__':
    unittest.main(verbosity=2)
