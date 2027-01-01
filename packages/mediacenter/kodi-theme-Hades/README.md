# Hades skin for Kodi

Generic offers Hades alongside Estuary. Select it in Kodi under **Settings >
Interface > Skin**. The default remains Estuary. The optional entry in Kodi's
add-on manifest lets a newly installed Hades skin appear in the selector.
The package writes no settings, profiles or files in the Estuary directory.

Under **Skin settings > Artwork**, select **Size of the fanart preview**
to switch between **Default** and **Small**. Small leaves more of the background
visible and makes room for the plot below the picture. It uses the plot
Kodi can show for that item and keeps the usual fallback when it is empty.
Select the same control again to restore the original layout.

For a quieter background, turn on **Dim the fanart** under **Artwork**.
This halves the opacity of the background art on Home and in the library.
Posters, previews and the video itself keep their original brightness.
Under **General**, turn off **Clock on Home and in the library** to hide
the clock on Home and when browsing videos, music or pictures. The player keeps
its time displays. Both options start with the original appearance.

Turn on **Menu at the bottom** under **General** to move the main menu
below the cards. Press Up to browse the selected section or Down for
search, settings and power. On Home, press Down from the last pinned
row to return to the menu. Turn this option off to put the menu back
at the top.

Turn on **Menu on the left** for a vertical list. Press Up or Down to choose
a section, Right to browse it or Left for search, settings and power.
The list folds away while you browse. To open it again, return to the
menu with the remote or tap the menu button next to the logo. The tools
and logo stay at the top or bottom as selected. Switching the left menu
off restores the horizontal menu in the same position.

To put a folder such as Downloads on Home, add it as a video source
in **Videos > Files**. In the skin settings, open **Video folders on Home**,
select **Add a folder**, choose the source and give the tab a name.
Each profile can have up to four tabs for local, SMB or NFS folders.
Use **Reorder Home categories** to move them. To rename a tab or remove
it without deleting the source, select it in **Video folders on Home**.
Home only opens the folder when you select it.

For longer descriptions, turn on **Wide plot on Home** in **General**. This
gives the plot more space on Home and uses a smaller heading above the
title. To avoid spoilers, turn off **Plot on Home** under **General**. The title
and details move down together, while the progress bar and buttons stay
in place. This setting only affects Home. Turn it back on to restore the
original layout.

Under **Colours**, **Background** and **Shape and size**, choose how all of
Hades looks: one of five themes, a color of your own or that of the film,
what is behind the menus, the corners, the size of posters and text, and how
much things move. Each choice is seen at once, and each page has a way back.
**Share this look** has a short code with all of it. The phone page has the
same choices and takes the colors of the TV.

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
| `xml/Constants_Hades*.xml` | the times that things take to move, and the sizes of the cards |
| `xml/Includes_HadesLook.xml`, `xml/Custom_1125_HadesColour.xml` | the pages where the look is chosen, and its window |
| `xml/Font.xml` | the letters, in Jost with a real weight for each |
| `xml/Includes_HadesSettings.xml` | rows, switches, buttons, groups, titles, sheets and shadows |
| `xml/Includes_Home.xml` | `HadesCard`, the card of every shelf and wall |
| `xml/View_50_List.xml` | the list with a panel at its side |
| `xml/Includes_HadesInfo.xml`, `xml/Includes_HadesPlayback.xml` | the page of a title and the player |

A focused row, button or card is always the light `focus` color with
`on_focus` letters. A list that is not in use keeps its place in
`rest_strong`. `warm` is for progress and for what is switched on.

Kodi changes the look as a whole (`guilib/HadesLook.h`): the XML names the
colors, the pictures and the times of the look as it comes, and Kodi puts in
their place those that the user chose. So a window needs no condition for a
theme, a background, a shape or less movement, with three rules:

- a color of the look goes by its name. `=FFFFDEB3` is that color in every
  look, for what is measured or has a meaning of its own.
- a corner is one of the pictures `hades/r<radius>.png`, `ring`, `sheet` or
  `badge`, which have a very rounded and a straight one beside them.
- an animation takes one of the times of `Constants_Hades.xml`. `motion.py`
  tells those that are written by hand, and `--fix` gives them their name.

The shapes and the line icons are drawn by two scripts, and a third makes the
landscape of *Eclipse OLED* out of the other one. Run them after a change
instead of editing the PNG files:

```sh
python3 -I shapes.py overlay/media/hades
python3 -I icons.py overlay/media/hades
python3 -I unlit.py overlay/media/hades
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
