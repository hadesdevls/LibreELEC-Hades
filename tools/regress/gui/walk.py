# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Runs INSIDE Kodi (RunScript(walk.py,[enable,][only=<step>+<step>...,]<skin>,<skin>...)), started by skin_walk.sh: opens every window and dialog that a
# person can reach, one after the other, in each skin, moves through it with the keys of a remote and leaves it with
# Back. Writes /storage/shots/walk.out, one line of JSON per step:
#   {"plan": [names]}                                 what every skin has to show
#   {"skin": id, "ok": true}                          the skin was changed to, and kept
#   {"skin": id, "step": name, "open": bool, "focus": id, "keys": [ids], "lost": n, "left": n, "back": n}
#        lost: presses after which no control had the focus; left: presses after which the window was not on top any
#        more; back: how many presses of Back closed it (0: it did not close)
#   {"done": true}
# and /storage/shots/<skin>/<name>.png. It decides nothing: skin_walk_verdict.py compares the skins on the host.
import json
import os
import sqlite3
import sys
import threading
import time

import xbmc
import xbmcgui
import xbmcvfs

MEDIA = '/storage/pay/media/'
OUT = '/storage/shots/walk.out'
ENABLE = 'enable' in sys.argv[1:2]
ONLY = next((a[5:].split('+') for a in sys.argv[1:3] if a.startswith('only=')), None)
SKINS = [a for a in sys.argv[1:] if a.startswith('skin.')]
KEYS = ['Down', 'Down', 'Down', 'Up', 'Right', 'Right', 'Left', 'Up', 'Down', 'Left']
out = open(OUT, 'a', encoding='utf-8')


def say(**line):
    out.write(json.dumps(line) + '\n')
    out.flush()


def do(command, ms=0):
    # (never waited for: a dialog opened by a builtin runs its loop inside it)
    xbmc.executebuiltin(command)
    if ms:
        xbmc.sleep(ms)


def rpc(method, **params):
    return json.loads(xbmc.executeJSONRPC(json.dumps(
        {'jsonrpc': '2.0', 'id': 1, 'method': method, 'params': params})))


def wait(condition, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if xbmc.getCondVisibility(condition):
            return True
        xbmc.sleep(100)
    return False


def focus():
    """The control that has the focus, '' for none. The settings make theirs as they open, with numbers below 0."""
    return xbmc.getInfoLabel('System.CurrentControlID')


def home():
    do('Dialog.Close(all,true)', 200)
    do('ActivateWindow(home)')
    wait('Window.IsActive(home)', 5)
    xbmc.sleep(300)


class Dialog(threading.Thread):
    """A dialog of an add-on, open until Back closes it."""

    def __init__(self, show):
        super().__init__(daemon=True)
        self.show = show
        self.start()

    def run(self):
        try:
            self.show(xbmcgui.Dialog())
        except Exception as error:  # the step says that it did not open
            xbmc.log('hades-walk: dialog: %r' % (error,), xbmc.LOGERROR)


ITEMS = ['Entry number %d' % i for i in range(1, 25)]


def detailed(dialog):
    items = []
    for i in range(1, 13):
        item = xbmcgui.ListItem('A film with a rather long title, number %d' % i, '4K · Dolby Vision · 7.1 · %d min' % (90 + i))
        item.setArt({'icon': MEDIA + 'movies/The Quiet Harbour (2024)/poster.jpg'})
        items.append(item)
    dialog.select('Choose a version', items, useDetails=True)


def progress(_):
    dialog = xbmcgui.DialogProgress()
    dialog.create('Working', 'First line of the text\nSecond line of the text')
    dialog.update(40)
    while not dialog.iscanceled():
        xbmc.sleep(100)
    dialog.close()


def item():
    """To the first entry that is not the way back: whether that one has the focus at first is up to the skin, and so
    is whether the entries stand in a column or in a row."""
    for place in range(4):
        if xbmc.getInfoLabel('ListItem.Label') and not xbmc.getCondVisibility('ListItem.IsParentFolder'):
            return
        do('SetFocus(%s,%d,absolute)' % (focus(), place), 400)


# name, how it is opened, the window that must be on top, what else: 'draw' is only looked at (it takes no keys of its
# own, or its keys would act on what is behind), 'play' runs during a playback, 'seen' with a film and an episode that
# were left half way
W = 'ActivateWindow(%s)'
STEPS = [
    ('home', W % 'home', 'home', 'stay'),
    ('home_seen', W % 'home', 'home', 'stay seen'),
    ('settings', W % 'settings', 'settings', ''),
    ('playersettings', W % 'playersettings', 'playersettings', ''),
    ('mediasettings', W % 'mediasettings', 'mediasettings', ''),
    ('pvrsettings', W % 'pvrsettings', 'pvrsettings', ''),
    ('servicesettings', W % 'servicesettings', 'servicesettings', ''),
    ('gamesettings', W % 'gamesettings', 'gamesettings', ''),
    ('interfacesettings', W % 'interfacesettings', 'interfacesettings', ''),
    ('systemsettings', W % 'systemsettings', 'systemsettings', ''),
    ('skinsettings', W % 'skinsettings', 'skinsettings', ''),
    ('profiles', W % 'profiles', 'profiles', ''),
    ('systeminfo', W % 'systeminfo', 'systeminfo', ''),
    ('screencalibration', W % 'screencalibration', 'screencalibration', 'draw'),
    ('eventlog', W % 'eventlog', 'eventlog', ''),
    ('filemanager', W % 'filemanager', 'filemanager', ''),
    ('favouritesbrowser', W % 'favouritesbrowser', 'favouritesbrowser', ''),
    ('addonbrowser', W % 'addonbrowser,addons://,return', 'addonbrowser', ''),
    ('addonbrowser_mine', W % 'addonbrowser,addons://user/all,return', 'addonbrowser', ''),
    ('programs', W % 'programs,addons://sources/executable/,return', 'programs', ''),
    ('weather', W % 'weather', 'weather', ''),
    ('games', W % 'games', 'games', ''),
    ('videos_files', W % 'videos,files,return', 'videos', ''),
    ('videos_movies', W % 'videos,videodb://movies/titles/,return', 'videos', ''),
    ('videos_tvshows', W % 'videos,videodb://tvshows/titles/,return', 'videos', ''),
    ('videos_genres', W % 'videos,videodb://movies/genres/,return', 'videos', ''),
    ('videos_playlist', W % 'videoplaylist', 'videoplaylist', ''),
    ('music_files', W % 'music,files,return', 'music', ''),
    ('music_songs', W % 'music,musicdb://songs/,return', 'music', ''),
    ('music_playlist', W % 'musicplaylist', 'musicplaylist', ''),
    ('music_editor', W % 'musicplaylisteditor', 'musicplaylisteditor', ''),
    ('pictures', W % ('pictures,%spictures/,return' % MEDIA), 'pictures', ''),
    ('movieinformation', [W % 'videos,videodb://movies/titles/,return', item, 'Action(Info)'],
     'movieinformation', ''),
    ('contextmenu', [W % 'videos,videodb://movies/titles/,return', item, 'Action(ContextMenu)'],
     'contextmenu', ''),
    ('addoninformation', [W % 'addonbrowser,addons://user/kodi.resource.language/,return', item,
                          'Action(Info)'], 'addoninformation', ''),
    ('songinformation', [W % 'music,musicdb://songs/,return', item, 'Action(Info)'], 'songinformation', ''),
    ('pictureinfo', [W % ('pictures,%spictures/,return' % MEDIA), item, 'Action(Info)'], 'pictureinfo', ''),
    ('shutdownmenu', W % 'shutdownmenu', 'shutdownmenu', ''),
    ('gamecontrollers', W % 'gamecontrollers', 'gamecontrollers', ''),
    ('volumebar', 'Action(VolumeDown)', 'volumebar', 'draw'),
    ('dialog_ok', lambda d: d.ok('A heading', 'First line of the text.\nSecond line of the text.'), 'okdialog', ''),
    ('dialog_yesno', lambda d: d.yesno('A heading', 'First line of the text.\nSecond line of the text.'),
     'yesnodialog', ''),
    ('dialog_yesnocustom', lambda d: d.yesnocustom('A heading', 'Three buttons.', 'Another answer'),
     'yesnodialog', ''),
    ('dialog_select', lambda d: d.select('A list', ITEMS), 'selectdialog', ''),
    ('dialog_select_details', detailed, 'selectdialog', ''),
    ('dialog_multiselect', lambda d: d.multiselect('A list', ITEMS, preselect=[1, 3]), 'selectdialog', ''),
    ('dialog_contextmenu', lambda d: d.contextmenu(ITEMS[:6]), 'contextmenu', ''),
    ('dialog_textviewer', lambda d: d.textviewer('A long text', '\n'.join('Line %d of the text.' % i for i in range(1, 90))),
     'textviewer', ''),
    ('dialog_keyboard', lambda d: d.input('A heading', 'some text'), 'virtualkeyboard', ''),
    ('dialog_numeric', lambda d: d.numeric(0, 'A number', '42'), 'numericinput', ''),
    ('dialog_colorpicker', lambda d: d.colorpicker('A colour', 'FFFF8800'), 'dialogcolorpicker', ''),
    ('dialog_browse', lambda d: d.browseSingle(0, 'A folder', 'files', '', False, False, MEDIA), 'filebrowser', ''),
    ('dialog_progress', progress, 'progressdialog', ''),
    ('dialog_notification', lambda d: d.notification('A heading', 'A line of text', xbmcgui.NOTIFICATION_INFO, 9000),
     'notification', 'draw'),
    ('fullscreenvideo', '', 'fullscreenvideo', 'play draw'),
    ('videoosd', W % 'videoosd', 'videoosd', 'play'),
    ('playercontrols', [home, W % 'playercontrols'], 'playercontrols', 'play'),
    ('playerprocessinfo', 'Action(PlayerProcessInfo)', 'playerprocessinfo', 'play draw'),
    ('hadesplayerinfo', W % 'hadesplayerinfo', 'hadesplayerinfo', 'play draw'),
    ('osdvideosettings', W % 'osdvideosettings', 'osdvideosettings', 'play'),
    ('osdaudiosettings', W % 'osdaudiosettings', 'osdaudiosettings', 'play'),
    ('osdsubtitlesettings', W % 'osdsubtitlesettings', 'osdsubtitlesettings', 'play'),
    ('hadesprojector', W % 'hadesprojector', 'hadesprojector', 'play'),
    ('hadestv', W % 'hadestv', 'hadestv', 'play'),
    ('dialogselectvideo', W % 'dialogselectvideo', 'dialogselectvideo', 'play'),
    ('dialogselectaudio', W % 'dialogselectaudio', 'dialogselectaudio', 'play'),
    ('dialogselectsubtitle', W % 'dialogselectsubtitle', 'dialogselectsubtitle', 'play'),
    ('videobookmarks', W % 'videobookmarks', 'videobookmarks', 'play'),
    ('subtitlesearch', W % 'subtitlesearch', 'subtitlesearch', 'play'),
    ('seekbar', 'Seek(5)', 'seekbar', 'play draw'),
    # (last: without a tuner each leaves a notice, which stays over the windows that follow)
    ('tvchannels', W % 'tvchannels', 'tvchannels', ''),
    ('tvguide', W % 'tvguide', 'tvguide', ''),
    ('tvrecordings', W % 'tvrecordings', 'tvrecordings', ''),
    ('tvtimers', W % 'tvtimers', 'tvtimers', ''),
    ('tvsearch', W % 'tvsearch', 'tvsearch', ''),
    ('radiochannels', W % 'radiochannels', 'radiochannels', ''),
]


def library():
    """The films, the series and the songs of the test in Kodi's own library, from their .nfo files."""
    base = xbmcvfs.translatePath('special://database/')
    video = sorted(n for n in os.listdir(base) if n.startswith('MyVideos') and n.endswith('.db'))[-1]
    db = sqlite3.connect(os.path.join(base, video), timeout=20)
    # (as "Set content" of the source would: films in folders of their own, a folder of series)
    for content, recurse, by_folder in (('movies', 2147483647, 1), ('tvshows', 0, 0)):
        db.execute('INSERT INTO path (strPath, strContent, strScraper, scanRecursive, useFolderNames, noUpdate, exclude) '
                   "VALUES (?, ?, 'metadata.local', ?, ?, 0, 0)", (MEDIA + content + '/', content, recurse, by_folder))
    db.commit()
    db.close()
    rpc('VideoLibrary.Scan', showdialogs=False)
    rpc('AudioLibrary.Scan', directory=MEDIA + 'music/', showdialogs=False)
    end = time.time() + 90
    films = songs = shows = 0
    while time.time() < end:
        xbmc.sleep(1000)
        films = rpc('VideoLibrary.GetMovies').get('result', {}).get('limits', {}).get('total', 0)
        shows = rpc('VideoLibrary.GetTVShows').get('result', {}).get('limits', {}).get('total', 0)
        songs = rpc('AudioLibrary.GetSongs').get('result', {}).get('limits', {}).get('total', 0)
        if films >= 4 and shows >= 1 and songs >= 3 and not xbmc.getCondVisibility('Library.IsScanning'):
            break
    say(library=dict(films=films, shows=shows, songs=songs))


def seen(yes):
    """A film and an episode left half way, or none."""
    resume = dict(position=1500 if yes else 0, total=5400)
    for film in rpc('VideoLibrary.GetMovies').get('result', {}).get('movies', [])[:1]:
        rpc('VideoLibrary.SetMovieDetails', movieid=film['movieid'], resume=resume)
    for episode in rpc('VideoLibrary.GetEpisodes').get('result', {}).get('episodes', [])[:1]:
        rpc('VideoLibrary.SetEpisodeDetails', episodeid=episode['episodeid'], resume=resume)
    # (a detail set like this renews no row of the home screen, as the end of a playback does: a scan does)
    rpc('VideoLibrary.Scan', directory=MEDIA + 'movies/', showdialogs=False)
    xbmc.sleep(1000)
    wait('!Library.IsScanning', 30)
    xbmc.sleep(2500)


def change(skin):
    if ENABLE:  # a skin put in the storage by the test: Kodi leaves such an add-on off
        rpc('Addons.SetAddonEnabled', addonid=skin, enabled=True)
        xbmc.sleep(2000)
    if xbmc.getSkinDir() != skin:
        answer = rpc('Settings.SetSettingValue', setting='lookandfeel.skin', value=skin)
        if wait('Window.IsActive(yesnodialog)', 30):
            xbmc.sleep(800)
            do('SendClick(yesnodialog,11)', 1500)
        else:
            say(skin=skin, ok=False, why='it was not asked whether to keep it: %s' % answer)
            return False
        # (the question goes back to the skin before by itself after a while: not this time)
        xbmc.sleep(15000)
    ok = xbmc.getSkinDir() == skin
    say(skin=skin, ok=ok, why='' if ok else 'the skin is ' + xbmc.getSkinDir())
    return ok


def playing():
    if not xbmc.getCondVisibility('Player.HasVideo'):
        do('PlayMedia(%sclip.avi)' % MEDIA)
        wait('Player.HasVideo', 20)
        wait('Window.IsActive(fullscreenvideo)', 10)
        xbmc.sleep(1500)
    if not xbmc.getCondVisibility('Window.IsActive(fullscreenvideo)'):
        do('Dialog.Close(all,true)', 200)
        do(W % 'fullscreenvideo')
        wait('Window.IsActive(fullscreenvideo)', 5)
    # (from the start again: the clip never ends inside a step)
    rpc('Player.Seek', playerid=1, value=dict(percentage=0))
    xbmc.sleep(500)


def walk(skin, name, how, window, flags):
    xbmc.log('hades-walk: %s %s' % (skin, name), xbmc.LOGINFO)
    if 'play' in flags:
        do('Dialog.Close(all,true)', 300)
        playing()
    else:
        home()
    if window == 'home':
        seen('seen' in flags)
    thread = None
    if callable(how):
        thread = Dialog(how)
    else:
        for i, command in enumerate([how] if isinstance(how, str) else how):
            if callable(command):
                command()
            elif command:
                do(command, 0 if isinstance(how, str) else 1200)
    shown = 'Window.IsActive(%s)' % window if 'draw' not in flags else 'Window.IsVisible(%s)' % window
    if window == 'playercontrols':
        # Both skins close this dialog over full-screen video. It belongs
        # over Home with playback continuing in the background.
        shown += ' + Player.HasVideo + Window.IsActive(home) + Window.IsModalDialogTopmost(playercontrols)'
    opened = wait(shown, 8)
    xbmc.sleep(1200)
    if window == 'playercontrols':
        opened = opened and xbmc.getCondVisibility(shown)
    before = focus()
    # With no service both skins can lose focus. Compare Hades to the
    # available actions, even when the reference has the same problem.
    if skin == 'skin.hades' and window == 'subtitlesearch':
        services = xbmc.getInfoLabel('Container(150).NumItems')
        search = xbmc.getCondVisibility('Control.IsVisible(160)')
        close = xbmc.getCondVisibility('Control.IsVisible(161)')
        notice = xbmc.getCondVisibility('Control.IsVisible(130)')
        tracks = xbmc.getCondVisibility('VideoPlayer.HasSubtitles')
        if (not services.isdecimal() or search != (int(services) > 0) or close == search
                or (close and before != '161') or notice != tracks):
            say(error=skin + ': subtitle actions must match the services and tracks')
    do('TakeScreenshot(/storage/shots/%s/%s.png)' % (skin, name), 1500)
    lost = left = back = 0
    keys = []
    if opened and 'draw' not in flags:
        for key in KEYS:
            do('Action(%s)' % key, 180)
            on = xbmc.getCondVisibility(shown)
            now = focus()
            keys.append(now)
            lost += on and not now
            left += not on
        for press in range(1, 5):
            if not xbmc.getCondVisibility(shown):
                back = back or press - 1
                break
            if 'stay' in flags:
                break
            do('Action(Back)', 900)
        else:
            back = 0 if xbmc.getCondVisibility(shown) else 4
        if back == 0 and not xbmc.getCondVisibility(shown):
            back = 1
    say(skin=skin, step=name, open=opened, focus=before, keys=keys, lost=lost, left=left, back=back)
    if skin == 'skin.hades' and window == 'subtitlesearch':
        if not opened or not before or lost or left or len(keys) != len(KEYS) or back != 1:
            say(error=skin + ': subtitle search must keep focus and close with one Back')
    if window == 'playercontrols':
        closed = 'Player.HasVideo + Window.IsActive(home) + !Window.IsActive(playercontrols)'
        if (not opened or not before or lost or left or len(keys) != len(KEYS) or back != 1
                or not xbmc.getCondVisibility(closed)):
            say(error=skin + ': player controls must keep focus and return to Home with video playing')
    if thread:
        do('Dialog.Close(all,true)', 300)
        thread.join(5)


try:
    if ONLY:
        STEPS = [s for s in STEPS if s[0] in ONLY]
    say(plan=[s[0] for s in STEPS], draw=[s[0] for s in STEPS if 'draw' in s[3]], stay=[s[0] for s in STEPS if 'stay' in s[3]])
    xbmc.sleep(1000)
    # (a dimmed picture says nothing of a window, and the mode of the screen is not what is looked at)
    rpc('Settings.SetSettingValue', setting='screensaver.mode', value='')
    rpc('Settings.SetSettingValue', setting='videoplayer.adjustrefreshrate', value=0)
    home()
    library()
    for skin in SKINS:
        os.makedirs('/storage/shots/' + skin, exist_ok=True)
        xbmc.log('hades-walk-phase: %s <changing>' % skin, xbmc.LOGINFO)
        try:
            if not change(skin):
                continue
            for step in STEPS:
                walk(skin, *step)
        finally:
            xbmc.log('hades-walk-phase: %s <after>' % skin, xbmc.LOGINFO)
        do('Dialog.Close(all,true)', 300)
        do('PlayerControl(Stop)', 2500)
        home()
        wait('!Window.IsVisible(notification)', 60)
except Exception as error:
    say(error=repr(error))
say(done=True)
out.close()
