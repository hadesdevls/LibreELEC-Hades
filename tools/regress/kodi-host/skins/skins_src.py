# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# skins_src.py <Kodi tree>: how Kodi is wired to what a skin may ask for (3.0): the view that each content opens with,
# the first real item of a folder, the two columns of System information, the letters of the windows of Hades; and the
# mosaic of a folder of photos. Estuary asks for none of it
import re
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

root = Path(sys.argv[1])
fails = 0


def read(path):
    return (root / path).read_text(encoding='utf-8')


def body(source, start):
    first = source.index(start)
    return source[first:source.index('\n}\n', first)]


def need(good, what):
    global fails
    if not good:
        fails += 1
        print('FAIL: ' + what)


factory = read('xbmc/guilib/GUIControlFactory.cpp')
need('if (const char* const wanted = itemElement->Attribute("default"))\n      viewDefault = wanted;' in factory,
     'the condition of a view is read from its viewtype')
need('if (!viewDefault.empty() && control->IsContainer())' in factory, 'and given to a container only')
media = read('xbmc/windows/GUIMediaWindow.cpp')
need('m_skipParentItem = skipParent && StringUtils::EqualsNoCase(skipParent, "true");' in
     body(media, 'bool CGUIMediaWindow::Load('), 'each window reads skipparent, and forgets that of another skin')
need('  m_hideParentOf.clear();\n  if (hideParent)\n    m_hideParentOf = StringUtils::Split(hideParent, ",");' in
     body(media, 'bool CGUIMediaWindow::Load('), 'each window reads hideparent, and forgets that of another skin')
update = body(media, 'bool CGUIMediaWindow::Update(')
hidden = """  if (!m_vecItems->IsEmpty() && m_vecItems->Get(0)->IsParentFolder() &&
      std::ranges::find(m_hideParentOf, m_vecItems->GetContent()) != m_hideParentOf.end())
    m_vecItems->Remove(0);
"""
places = [update.find(x) for x in ('if (!GetDirectory(pathNoFilter, *m_vecItems))', hidden, 'm_unfilteredItems->Assign(*m_vecItems)',
                                   'OnFilterItems(GetProperty("filter").asString());')]
need(-1 not in places and places == sorted(places), '".." leaves a list once its content is known, and before it is kept')
need('if (m_vecItems->IsEmpty())\n  {\n    CFileItemPtr pItem(new CFileItem(".."));' in
     body(media, 'void CGUIMediaWindow::OnFilterItems('), 'a list with nothing else has ".."')

estuary = [ET.parse(p).getroot() for p in sorted((root / 'addons/skin.estuary/xml').glob('*.xml'))]
need(not any(v.get('default') for x in estuary for v in x.iter('viewtype')), 'Estuary names no view for a content')
need(not any(v.get('skipparent') for x in estuary for v in x.iter('views')), 'Estuary opens a folder on its first item')
need(not any(v.get('hideparent') for x in estuary for v in x.iter('views')), 'Estuary has ".." in every list')
info = ET.parse(root / 'addons/skin.estuary/xml/SettingsSystemInfo.xml').getroot()
need(not any(c.get('id', '').startswith('2') and len(c.get('id')) == 3 for c in info.iter('control')),
     'Estuary shows System information in one column')

system = read('xbmc/windows/GUIWindowSystemInfo.cpp')
need('m_columns = GetControl(CONTROL_TEXT_START + CONTROL_VALUE_OFFSET) != nullptr;' in
     body(system, 'bool CGUIWindowSystemInfo::OnMessage('), 'the two columns only with their controls')
need('m_shown = {};' in body(system, 'bool CGUIWindowSystemInfo::OnMessage('), 'a window that opens says all again')
need('if (!m_columns)\n  {\n    SET_CONTROL_LABEL(id, text);\n    return;' in
     body(system, 'void CGUIWindowSystemInfo::SetLine('), 'one column has the line as it was')
need('SET_CONTROL_LABEL(i++' not in body(system, 'void CGUIWindowSystemInfo::FrameMove()'),
     'every line of a page goes through SetLine()')
need('if (shown == line)\n    return;' in body(system, 'void CGUIWindowSystemInfo::SetColumns('),
     'a line that says the same is not drawn again')

need('CPicture::CreateMosaicThumb(imagesToTile)' in read('xbmc/pictures/PictureFolderImageFileLoader.cpp'),
     'a folder of photos has the mosaic')
need('CPicture::CreateTiledThumb(channelIcons)' in read('xbmc/pvr/PVRChannelGroupImageFileLoader.cpp'),
     'the logos of a group of channels stay whole')
need('if (items.Size() < 3 || pItem->IsCBR() || pItem->IsCBZ())' in read('xbmc/pictures/PictureThumbLoader.cpp'),
     'from three photos on')
mosaic = body(read('xbmc/pictures/Picture.cpp'), 'std::unique_ptr<CTexture> CPicture::CreateMosaicThumb(')
need('if (MOSAIC::IsOnItsSide(orientation))\n      std::swap(width, height);' in mosaic,
     'a photo on its side is cut for its place once turned')
need('const auto places = MOSAIC::Places(photos.size(), size, gap);' in mosaic,
     'a photo that can not be read leaves its place to the others')
need('MOSAIC::Middle(photo.GetWidth(), photo.GetHeight(), width, height)' in mosaic, 'the middle of each photo')

# the letters of the windows of Hades: Kodi makes them, all of them of the letter of Hades, in any skin that does not have
# its own; Estuary has none
manager = read('xbmc/guilib/GUIFontManager.cpp')
fonts = {}
for name, weight in re.findall(r'HadesFont\{"(Hades\w+)", \d+, FONT_STYLE_\w+(?:, (\d+))?', manager):
    fonts[name] = int(weight or 0)
need(len(fonts) == manager.count('HadesFont{"') and all(fonts.values()), 'each font of the windows of Hades says how heavy it is')
sets = ET.parse(root / 'addons/skin.estuary/xml/Font.xml').getroot().findall('fontset')
need(sets and not [f for one in sets for f in one.iter('font') if f.findtext('name').startswith('Hades')],
     'Estuary leaves them to Kodi')
used = set()
for path in [*(root / 'system/hades').glob('*.xml'), *(root / 'system/hades/scopes').glob('*.xml')]:
    used |= {f.text for f in ET.parse(path).getroot().iter('font') if f.text and not f.text.startswith('$')}
need({x for x in used if x.startswith('HadesPanel')} and {x for x in used if x.startswith('HadesScope')} and
     used <= fonts.keys(), f'the player information and the analyser ask for no other font: {sorted(used - fonts.keys())}')

print(f'SKINS-SRC FAILED ({fails})' if fails else 'SKINS-SRC PASSED')
sys.exit(fails != 0)
