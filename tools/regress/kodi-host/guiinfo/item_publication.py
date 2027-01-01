# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the artwork and lazy tag methods from the Kodi tree."""

from pathlib import Path
import sys


def between(text, start, end):
    first = text.index(start)
    return text[first:text.index(end, first + len(start))]


root, out = map(Path, sys.argv[1:])
gui = (root / 'guilib/GUIListItem.h').read_text(encoding='utf8')
art = (root / 'guilib/GUIListItem.cpp').read_text(encoding='utf8')
item = (root / 'FileItem.h').read_text(encoding='utf8')
file = (root / 'FileItem.cpp').read_text(encoding='utf8')

(out / 'art.inc').write_text(
    between(gui, '  void SetArt(', '  void SetSortLabel(')
    + between(gui, '  PropertyMap m_mapProperties;', '\n};').split('\n', 1)[1] + '\n')
(out / 'images.inc').write_text(
    between(art, 'void CGUIListItem::SetArt(', 'void CGUIListItem::SetOverlayImage(')
    + between(art, 'CGUIListItem& CGUIListItem::operator =(', 'void CGUIListItem::Serialize('))
(out / 'tag.inc').write_text(
    between(item, '  inline bool HasMusicInfoTag(', '  inline bool HasEPGInfoTag(')
    + between(item, '  inline bool HasPictureInfoTag(', '  bool HasAddonInfo(')
    + between(item, '  inline bool HasGameInfoTag(', '  CPictureInfoTag* GetPictureInfoTag();')
    + '  CPictureInfoTag* GetPictureInfoTag();\n'
    + '\n'.join(line for line in item.splitlines() if any(
        f' m_{kind}InfoTag{{' in line for kind in ('video', 'music', 'picture', 'game'))) + '\n')
(out / 'copy.inc').write_text(
    between(file, '  m_dwSize = item.m_dwSize;', '  m_epgInfoTag = item.m_epgInfoTag;').split('\n', 1)[1])
(out / 'tags.inc').write_text(
    between(file, 'namespace\n{\n// The GUI and an information loader', 'CFileItem& CFileItem::operator=')
    + between(file, 'bool CFileItem::HasVideoInfoTag()', 'bool CFileItem::HasPVRChannelInfoTag()'))
