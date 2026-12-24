#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""How the two TMDb scrapers that come with Kodi end a search: as failed where TMDb did not answer, so that a scan does
not take the video for one that TMDb does not have, and as done where it answered, with something or with nothing. The
add-ons themselves, with the network and the interface of Kodi made here.

usage: scrapers_test.py <tree>"""

from pathlib import Path
import io
import json
import subprocess
import sys

CASES = ('found', 'nothing', 'refused', 'http500', 'timeout', 'id-found', 'id-404', 'id-refused')
WANT = {  # (ended as done, items listed)
    'found': (True, 1), 'nothing': (True, 0), 'refused': (False, 0), 'http500': (False, 0),
    'timeout': (False, 0), 'id-found': (True, 1), 'id-404': (True, 0), 'id-refused': (False, 0)}


def child(tree, kind, case):
    """One search of one scraper, as Kodi runs it: prints how it ended"""
    import types
    import urllib.request
    from urllib.error import HTTPError, URLError
    from unittest.mock import MagicMock
    ended, items = [], []
    for name in ('xbmc', 'xbmcaddon', 'xbmcgui', 'xbmcplugin', 'xbmcvfs'):
        sys.modules[name] = MagicMock(name=name)
    plugin = types.ModuleType('xbmcplugin')
    plugin.endOfDirectory = lambda handle, succeeded=True, *a, **k: ended.append(succeeded)
    plugin.addDirectoryItem = lambda **k: items.append(k['url'])
    plugin.setResolvedUrl = lambda *a, **k: ended.append(None)
    sys.modules['xbmcplugin'] = plugin
    settings = {'language': 'en-US', 'searchlanguage': 'en-US', 'tmdbcertcountry': 'us'}
    addon = sys.modules['xbmcaddon'].Addon.return_value
    addon.getSettingString.side_effect = lambda n: settings.get(n, '')
    addon.getSetting.side_effect = lambda n: settings.get(n, '')
    addon.getSettingBool.side_effect = lambda n: False
    addon.getSettingInt.side_effect = lambda n: 5
    addon.getAddonInfo.side_effect = lambda n: {'version': '1', 'id': 'metadata.test'}.get(n, str(tree))
    sys.modules['xbmcvfs'].translatePath.side_effect = lambda p: '/nonexistent/' + p.split('//')[-1]
    sys.modules['xbmcvfs'].exists.return_value = False
    sys.modules['xbmcvfs'].listdir.return_value = ([], [])

    film = {'id': 7, 'title': 'Film', 'name': 'Film', 'original_name': 'Film', 'release_date': '2001-01-01',
            'first_air_date': '2001-01-01', 'popularity': 9, 'genre_ids': [], 'origin_country': ['US'], 'overview': '', 'poster_path': None, 'backdrop_path': None}

    class Answer(io.BytesIO):
        headers = {}

    def urlopen(request, *a, **k):
        url = request if isinstance(request, str) else request.full_url
        if '/configuration' in url and case not in ('refused', 'id-refused'):
            return Answer(json.dumps({'images': {'base_url': 'http://i/', 'secure_base_url': 'https://i/',
                                                 'poster_sizes': ['w500'], 'preview_sizes': ['w780']}}).encode())
        if case in ('refused', 'id-refused'):
            raise URLError('Connection refused')
        if case == 'timeout':
            raise TimeoutError('timed out')
        if case in ('http500', 'id-404'):
            code = 500 if case == 'http500' else 404
            raise HTTPError(url, code, 'Error' if code == 500 else 'Not Found', {}, None)
        if '/search/' in url:
            return Answer(json.dumps({'results': [film] if case == 'found' else [], 'total_pages': 1}).encode())
        return Answer(json.dumps(dict(film, images={}, credits={}, releases={'countries': []}, trailers={},
                                      seasons=[], external_ids={}, videos={'results': []})).encode())

    urllib.request.urlopen = urlopen
    title = 'tmdb/7' if case.startswith('id-') else 'Film'
    if kind == 'films':
        folder = tree / 'addons/metadata.themoviedb.org.python/python'
        sys.path.insert(0, str(folder))
        sys.argv = ['plugin://x/', '1', '?action=find&title=%s&year=2001' % title]
        import scraper
        try:
            scraper.run()
        except TimeoutError:  # (the interpreter ends without a listing, which Kodi takes for a failure)
            ended.append(False)
    else:
        folder = tree / 'addons/metadata.tvshows.themoviedb.org.python'
        sys.path.insert(0, str(folder))
        from lib import scraper
        scraper.art_cache.check_and_clear = lambda: None
        scraper.run_action(1, 'find', {'title': title, 'year': '2001'})
    print('END', json.dumps([ended, items]))


def main():
    tree = Path(sys.argv[1]).resolve()
    if len(sys.argv) > 2:
        return child(tree, sys.argv[2], sys.argv[3])
    failed = 0
    for kind in ('films', 'shows'):
        for case in CASES:
            run = subprocess.run([sys.executable, '-B', __file__, str(tree), kind, case], capture_output=True, text=True,
                                 timeout=30)
            line = [l for l in run.stdout.splitlines() if l.startswith('END ')]
            got = json.loads(line[0][4:]) if line else [[run.stderr[-400:]], []]
            done, items = WANT[case]
            if got[0] != [done] or len(got[1]) != items:
                failed += 1
                print('FAIL: %s, %s: %s' % (kind, case, got))
    print('SCRAPERS PASSED' if not failed else 'SCRAPERS FAILED (%d)' % failed)
    return failed != 0


if __name__ == '__main__':
    sys.exit(main())
