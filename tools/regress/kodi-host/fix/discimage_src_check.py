# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# discimage_src_check.py <Kodi tree>: in the source, a disc image that an address of the internet led to is opened by
# the stream factory as it opens an image on a disk. CDVDFactoryInputStream::CreateInputStream() is called once more
# with the item of where the address leads, without a second look for external audio, and its own branch of a disc
# image takes it there: that branch comes before the one of an internet stream (so the second call ends in it), opens a
# Blu-ray by the index of its BDMV folder, else a DVD, and returns on every path. The branch of an internet stream
# opens no disc itself, and the factory has one way to tell a Blu-ray image. Prints FAIL lines and DISCIMAGE-SRC
# PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def block(text, head):
    # the braces after head, with what they hold ('' where head is not there once)
    if text.count(head) != 1:
        return ''
    start = text.index('{', text.index(head))
    depth = 0
    for i in range(start, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return ''


factory = read('xbmc/cores/VideoPlayer/DVDInputStreams/DVDFactoryInputStream.cpp')
create = block(factory, 'std::shared_ptr<CDVDInputStream> CDVDFactoryInputStream::CreateInputStream(IVideoPlayer* '
                        'pPlayer, const CFileItem &fileitem, bool scanforextaudio)')
need(create, 'CDVDFactoryInputStream::CreateInputStream() of an item is not there')

OWN = '\n  if (fileitem.IsDiscImage())\n'
NET = '\n  if (NETWORK::IsInternetStream(finalFileitem))\n'
own, net = create.find(OWN), create.find(NET)
need(create.count(OWN) == 1 and create.count(NET) == 1 and 0 <= own < net,
     "the factory's own branch of a disc image, for any item, comes before the branch of an internet stream")
mine = block(create, OWN)
need(re.search(r'url\.SetFileName\("BDMV/index\.bdmv"\);\s*if \(CFileUtils::Exists\(url\.Get\(\)\)\)\s*'
               r'return std::make_shared<CDVDInputStreamBluray>\(pPlayer, fileitem\);', mine) and
     re.search(r'url\.SetFileName\("BDMV/INDEX\.BDM"\);\s*if \(CFileUtils::Exists\(url\.Get\(\)\)\)\s*'
               r'return std::make_shared<CDVDInputStreamBluray>\(pPlayer, fileitem\);', mine) and
     re.search(r'return std::make_shared<CDVDInputStreamNavigator>\(pPlayer, fileitem\);\s*\}$', mine),
     'its own branch opens a Blu-ray by BDMV/index.bdmv or BDMV/INDEX.BDM, else a DVD, and returns on every path')

internet = block(create, NET)
disc = block(internet, '\n    if (finalFileitem.IsDiscImage())\n')
need(re.search(r'\n\s*return CreateInputStream\(pPlayer, finalFileitem, false\);\s*\}$', disc),
     'an image that the address led to goes to the factory once more, with the item of where it leads and no second '
     'look for external audio, as its last word')
need(internet and not re.search(r'make_shared<CDVDInputStream(Bluray|Navigator)>', internet),
     'the branch of an internet stream opens no disc itself')
need('IsBlurayDiscImage' not in factory, 'the factory has one way to tell a Blu-ray image, its own branch')

if fails:
    print(f'DISCIMAGE-SRC FAILED ({len(fails)})')
    sys.exit(1)
print('DISCIMAGE-SRC PASSED')
