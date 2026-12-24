# Hades skin for Kodi

Generic offers Hades alongside Estuary. Select it in Kodi under **Settings >
Interface > Skin**. The default remains Estuary. The optional entry in Kodi's
add-on manifest lets a newly installed Hades skin appear in the selector.
The package writes no settings, profiles or files in the Estuary directory.

The base is the complete Estuary installation staged by Kodi. Its texture
bundles, themes, fonts and notices stay intact. The `overlay` directory
contains the Hades changes, including the XML layouts, colors, playlists and
PNG artwork. Kodi reads these PNG files under `media/hades` when the active
theme and the default texture bundle have no entry for the requested name.
The brand directory of the Kodi package supplies Jost, its license and the
Hades icon. Kodi falls back to another font for
a script that Jost lacks. See `HADES-LICENSE.txt` and the [brand notes](../kodi/brand/README.md).

Kodi resolves string IDs 31000 through 31999 in the active skin. The build
keeps these entries in every language, with the original translations,
comments and header. The shared Hades controls use `$ADDON[skin.estuary ...]`.
Kodi loads Estuary's language files separately for those controls.

## The parts of a window

Every window is made of the same few parts, so a change in one of them reaches
all of the skin:

| File | What it holds |
| --- | --- |
| `colors/defaults.xml` | the colors by their use: `focus`, `on_focus`, `rest`, `group`, `warm` |
| `xml/Font.xml` | the letters, in Jost with a real weight for each |
| `xml/Includes_HadesSettings.xml` | rows, switches, buttons, groups, titles, sheets and shadows |
| `xml/Includes_Home.xml` | `HadesCard`, the card of every shelf and wall |
| `xml/View_50_List.xml` | the list with a panel at its side |
| `xml/Includes_HadesInfo.xml`, `xml/Includes_HadesPlayback.xml` | the page of a title and the player |

A focused row, button or card is always the light `focus` color with
`on_focus` letters. A list that is not in use keeps its place in
`rest_strong`. `warm` is for progress and for what is switched on.

The shapes and the line icons are drawn by two scripts. Run them after a
change instead of editing the PNG files:

```sh
python3 -I shapes.py overlay/media/hades
python3 -I icons.py overlay/media/hades
```

## Reviewing changes

Run these commands from the package directory. Set `ESTUARY` to Kodi's
staged `.noinstall/skin.estuary` directory. Each command prints a sorted
inventory, including the hashes of files hidden by the overlay.

```sh
python3 -I -B stage.py inventory estuary "$ESTUARY" | diff -u estuary.sha256 -
python3 -I -B stage.py inventory overlay ../kodi/brand | diff -u overlay.sha256 -
```

Review differences against the previous sources, including changes in Kodi
that have to be carried into the Hades XML. A texture bundle change also
requires checking the input artwork and the texture packer. Keep Hades
artwork names distinct from all bundled paths.

Update the relevant inventory only after reviewing the changed files. Check
that `addon.xml` and `package.mk` agree on the version. Review the license
of each new resource. Run the package test with Kodi's staged system
directory as the second argument.

```sh
python3 -I -B tests/check_skin.py "$ESTUARY" "$KODI_SYSTEM"
```

On a test installation, check the skin selector after an upgrade and with
a fresh profile. Switch back to Estuary, cancel a switch, restart Kodi and
check each profile's settings. Check both font sets and language changes,
including right-to-left text and CJK glyphs. Open LibreELEC settings and
the player information pages in both skins.
