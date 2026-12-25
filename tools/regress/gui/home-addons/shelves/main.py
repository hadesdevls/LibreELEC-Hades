# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""A made-up video add-on with the catalogues that such add-ons have: films and series by several names, genres, lists
with the next page at the end, lists that say nothing of what they hold, and folders that are slow, fail, ask for
something or do something by themselves.

It opens no connection. Each run leaves a line in special://temp/<its id>.log. The file special://temp/shelves.mode,
if there is one, changes how every folder behaves: 'fail' or 'slow', or 'other', for other titles than before.
"""

import os
import sys
from urllib.parse import parse_qsl, urlencode

import xbmc
import xbmcaddon
import xbmcgui
import xbmcplugin
import xbmcvfs

BASE = sys.argv[0].split('?')[0]
HANDLE = int(sys.argv[1])
QUERY = dict(parse_qsl(sys.argv[2].lstrip('?')))
ID = BASE.split('/')[2]
HERE = os.path.dirname(os.path.abspath(__file__))

FILMS = ('The Quiet Harbour', 'North of Midnight', 'Paper Lanterns', 'A Winter Orchard', 'The Last Cartographer',
         'Salt and Iron', 'Hollow Moon', 'The Glass Orchestra', 'Seven Miles of Rain', 'Ember Street',
         'The Beekeeper’s Letter', 'Blue Hour', 'Tomorrow, the Sea', 'The Clockmaker of Vell', 'Stray Signals',
         'Under a Copper Sky', 'The Long Descent', 'Marigold', 'What the River Took', 'Second Sun',
         'An Extraordinarily Long Title for a Film About a Lighthouse', 'Nightjar', 'Fault Lines', 'The Understudy')
SHOWS = ('Harbour Lights', 'The Eleventh Floor', 'Cold Orbit', 'Lanternwood', 'Small Hours', 'The Vanishing Line',
         'Kingdom of Dust', 'Signal Hill', 'Afterglow', 'The Botanist', 'Deep Field', 'Ferry Road',
         'Ninth Winter', 'Parallel', 'The Weathermen', 'Low Tide')
GENRES = ('Action', 'Adventure', 'Animation', 'Comedy', 'Crime', 'Documentary', 'Drama', 'Family', 'Fantasy',
          'History', 'Horror', 'Music', 'Mystery', 'Romance', 'Science fiction', 'Thriller', 'War', 'Western')
FILM_LISTS = (('Trending', 'trending'), ('Most popular', 'popular'), ('Recently added', 'recent'),
              ('Top rated', 'top'), ('Continue watching', 'resume'))
SHOW_LISTS = (('Latest added', 'recent'), ('Most popular', 'popular'), ('Airing today', 'today'))


def temp(name):
    return xbmcvfs.translatePath(f'special://temp/{name}')


def log(text):
    with open(temp(f'{ID}.log'), 'a', encoding='utf-8') as file:
        file.write(f'{text}\n')


def mode():
    try:
        with open(temp('shelves.mode'), encoding='utf-8') as file:
            return file.read().strip()
    except FileNotFoundError:
        return ''


def url(go, **more):
    return f'{BASE}?{urlencode({"go": go, **more})}'


def art(name):
    return os.path.join(HERE, 'art', name)


def folder(label, address, is_folder=True):
    item = xbmcgui.ListItem(label)
    item.setArt({'icon': art('../icon.png')})
    xbmcplugin.addDirectoryItem(HANDLE, address, item, is_folder)


def film(number, plain=False, resume=False):
    title = FILMS[number % len(FILMS)]
    item = xbmcgui.ListItem(title)
    picture = f'film-{number % len(FILMS):02}'
    if plain:  # an old add-on: a picture, and not a word about what it is
        item.setArt({'thumb': art(f'{picture}-poster.jpg'), 'icon': art(f'{picture}-poster.jpg')})
    else:
        item.setArt({'poster': art(f'{picture}-poster.jpg'), 'fanart': art(f'{picture}-fanart.jpg'),
                     'thumb': art(f'{picture}-poster.jpg')})
        tag = item.getVideoInfoTag()
        tag.setMediaType('movie')
        tag.setTitle(title)
        tag.setYear(2026 - number % 9)
        tag.setRating(6.1 + number % 7 * 0.4, 1200)
        tag.setGenres([GENRES[number % len(GENRES)]])
        tag.setDuration(5400 + number * 97)
        tag.setPlot('A film that does not exist, about people who do not either.')
        if resume or number % 7 == 3:
            tag.setResumePoint(1500 + number * 60, 5400 + number * 97)
        elif number % 5 == 4:
            tag.setPlaycount(1)
    item.setProperty('IsPlayable', 'true')
    xbmcplugin.addDirectoryItem(HANDLE, url('play', film=number), item, False)


def show(number):
    title = SHOWS[number % len(SHOWS)]
    item = xbmcgui.ListItem(title)
    picture = f'show-{number % len(SHOWS):02}'
    item.setArt({'poster': art(f'{picture}-poster.jpg'), 'fanart': art(f'{picture}-fanart.jpg')})
    tag = item.getVideoInfoTag()
    tag.setMediaType('tvshow')
    tag.setTitle(title)
    tag.setYear(2025 - number % 6)
    tag.setRating(7.0 + number % 5 * 0.4, 800)
    tag.setPlot('A series that does not exist.')
    xbmcplugin.addDirectoryItem(HANDLE, url('episodes', show=number), item, True)


def episode(number, of_show):
    title = f'Chapter {number + 1}'
    item = xbmcgui.ListItem(title)
    item.setArt({'thumb': art(f'show-{of_show % len(SHOWS):02}-fanart.jpg'),
                 'fanart': art(f'show-{of_show % len(SHOWS):02}-fanart.jpg')})
    tag = item.getVideoInfoTag()
    tag.setMediaType('episode')
    tag.setTitle(title)
    tag.setTvShowTitle(SHOWS[of_show % len(SHOWS)])
    tag.setSeason(1 + of_show % 4)
    tag.setEpisode(number + 1)
    tag.setDuration(2700)
    item.setProperty('IsPlayable', 'true')
    xbmcplugin.addDirectoryItem(HANDLE, url('play', show=of_show, episode=number), item, False)


def next_page(go, **more):
    """As they do it: one more folder, that says nothing of itself."""
    folder('Next page (2)', url(go, page=2, **more))


def films(first=0, count=22, **more):
    first += 7 if mode() == 'other' else 0
    for number in range(first, first + count):
        film(number, **more)
    xbmcplugin.setContent(HANDLE, 'movies')


def shows(first=0, count=16):
    for number in range(first, first + count):
        show(number)
    xbmcplugin.setContent(HANDLE, 'tvshows')


def root():
    folder('Movies', url('movies'))
    folder('TV shows', url('shows'))
    folder('Everything new', url('mixed'))
    folder('Old list', url('old'))
    folder('Search', url('search'))
    folder('Slow list', url('slow'))
    folder('Broken list', url('broken'))
    folder('Empty list', url('empty'))
    folder('Only for members', url('members'))
    folder('Sign out', url('signout'))
    folder('Tools', url('tools'), False)


def members():
    """Everything that an add-on can put on the screen while it only had to fill a list."""
    xbmc.executebuiltin('ActivateWindow(busydialognocancel)')
    progress = xbmcgui.DialogProgress()
    progress.create('Night Cinema', 'Looking for your account')
    progress.update(50, 'Looking for your account')
    log(f'progress {progress.iscanceled()}')
    progress.close()
    log(f'yesno {xbmcgui.Dialog().yesno("Night Cinema", "Sign in now?")}')
    log(f'ok {xbmcgui.Dialog().ok("Night Cinema", "You have to sign in first.")}')
    log(f'select {xbmcgui.Dialog().select("Night Cinema", ["One", "Two"])}')
    xbmcgui.Dialog().notification('Night Cinema', 'You have to sign in first')
    xbmcaddon.Addon().openSettings()
    xbmcgui.WindowDialog().doModal()
    xbmc.executebuiltin('Dialog.Close(busydialognocancel)')
    log('members end')


def main():
    go = QUERY.get('go', '')
    log(f'run {" ".join([go or "root", *(value for name, value in QUERY.items() if name != "go")])}')
    ok = True
    if go and mode() == 'fail':
        raise RuntimeError('made to fail')
    if go and mode() == 'slow':
        xbmc.sleep(9000)
    if not go:
        root()
    elif go == 'movies':
        for label, name in FILM_LISTS:
            folder(label, url('films', list=name))
        folder('Genres', url('genres', of='films'))
    elif go == 'shows':
        for label, name in SHOW_LISTS:
            folder(label, url('series', list=name))
        folder('New episodes', url('new'))
        folder('Genres', url('genres', of='series'))
    elif go == 'films':
        name = QUERY.get('list', '')
        first = {'trending': 0, 'popular': 5, 'recent': 11, 'top': 16, 'resume': 2}.get(name, 3)
        films(first, 4 if name == 'resume' else 22, resume=name == 'resume')
        if name != 'resume':
            next_page('films', list=name)
    elif go == 'series':
        shows({'recent': 0, 'popular': 6, 'today': 10}.get(QUERY.get('list', ''), 2))
        next_page('series', list=QUERY.get('list', ''))
    elif go == 'episodes':
        for number in range(8):
            episode(number, int(QUERY['show']))
        xbmcplugin.setContent(HANDLE, 'episodes')
    elif go == 'new':
        for number in range(14):
            episode(number % 9, number)
        xbmcplugin.setContent(HANDLE, 'episodes')
    elif go == 'genres':
        for genre in GENRES:
            folder(genre, url(QUERY['of'], list=genre))
    elif go == 'mixed':
        for number in range(8):
            film(number)
            show(number)
        xbmcplugin.setContent(HANDLE, 'videos')
    elif go == 'old':
        for number in range(12):
            film(number, plain=True)
        next_page('old')
    elif go == 'search':
        words = xbmcgui.Dialog().input('What are you looking for?')
        log(f'words {words!r}')
        ok = bool(words)
        if words:
            films(4, 6)
    elif go == 'slow':
        xbmc.sleep(12000)
        films(9, 8)
    elif go == 'broken':
        raise RuntimeError('made to fail')
    elif go == 'members':
        members()
        ok = False
    elif go == 'signout':
        log('SIGNED OUT')
    elif go == 'play':
        clip = xbmcgui.ListItem(path=os.path.join(HERE, 'clip.avi'))
        xbmcplugin.setResolvedUrl(HANDLE, True, clip)
        return
    xbmcplugin.endOfDirectory(HANDLE, ok, cacheToDisc=False)


main()
