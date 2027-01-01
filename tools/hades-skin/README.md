# tools/hades-skin

The skin of LibreELEC Hades as an add-on for Kodi as Team Kodi publishes it (`skin.hades.addon`). What it is for whoever installs it is in [docs/skin.md](../../docs/skin.md).

There is one source, that of the image: `addons/skin.estuary` as Kodi in Hades has it, and `packages/mediacenter/kodi-theme-Hades` over it, put together by the same functions (`stage.py`). Nothing of it is copied here. A change in the skin is made there, and it reaches both.

## Making it

    python3 tools/hades-skin/make.py <kodi> <base> <output>

`<kodi>` is a repository with the source of Kodi of LibreELEC Hades, `<base>` the commit of Team Kodi that it starts from (`PKG_VERSION` in `packages/mediacenter/kodi/package.mk`), and `<output>` a folder that does not exist yet. In it are left the add-on, in a folder, and its zip. It needs Python 3 and git alone (`pictures.py`, which is run by hand, also Pillow and NumPy), asks nothing of the network, and does not write outside `<output>`. The same sources make the same bytes: the names of the zip are in order and have one date (its compression is that of the zlib of the computer, so two computers with other versions of zlib may differ in it, and not in the files).

    python3 tools/hades-skin/check.py <output>/skin.hades.addon <kodi> <commit>...

compares it with each of those versions of Kodi. It reads from their source every condition, label, order, window, tag, attribute, animation and text that Kodi knows, and looks up in it whatever the add-on asks for. It also says when a button does nothing, when a list cannot be left with the keys, when a key leads to a control that is not there, when a color, font, picture or include is missing, and when something is in the add-on for nobody. Kodi itself is silent about nearly all of this: a condition that it does not know is false, and a label is empty.

## From the skin of the image to the add-on

| File | What it does |
| --- | --- |
| `rules.py`, `reduce.py`, `logic.py` | what only Kodi in Hades has is taken away: a label that is always empty, a condition that is never true, an order that does nothing, and all that hangs from them |
| `edits.py` | what is otherwise in the add-on, place by place. Each edit says how many times it finds what it looks for; if the skin changes so that it does not, the build stops |
| `overlay/`, `home.py` | what is only of the add-on: the first page of Home, made of ordinary lists of Kodi, the panel of what is playing, the drawn backgrounds, `addon.xml`, `LICENSE.txt` and its pictures |
| `colours.py`, `look.py` | the colors that Kodi in Hades works out while it runs, worked out here: five themes and twelve tones, as variables |
| `pictures.py` | the drawn backgrounds as pictures, made with the numbers of the shader. They are kept in `overlay/media`; `pictures.py <kodi> --check` says whether they are still the ones that it makes |
| `moves.py` | the movement of the skin in three ways: with all of it, only with what fades, with none |
| `font.py` | one font out of Jost and Noto Sans, since this Kodi does not look for a missing letter in another font, in a file for each weight, since it reads none out of a variable one |
| `words.py` | the texts that only Kodi in Hades has, with numbers of the skin, in all of their languages |
| `lines.py` | a text ends in a whole line: its box is as high as the lines that fit in it, since this Kodi would draw a slice of the next one |
| `names.py` | a name of a menu that is longer than its place is smaller, or in two lines: this Kodi would cut it. A text of the add-on says which in each language |
| `wide.py` | screens wider than 16:9: a page stays in the middle, and its pictures and its rows of cards go on to the edge |
| `prune.py` | what nothing asks for any more is left out |
| `skin_tree.py`, `kodi_words.py` | the skin as Kodi has it once it is loaded, and what a Kodi understands, read from its source |

## Its identifier

`skin.hades.addon`, and not `skin.hades`, that is the one of the image. With the same one, a zip installed in LibreELEC Hades would take the place of the skin of the image, that knows more, and an update of the image would not bring it back. With one of its own they are two skins, each with its settings.

## A new version

The number is that of `overlay/addon.xml`, with a line in `<news>`. The screenshots are `overlay/resources/screenshot-*.jpg`, with the open films of the pictures of the README: `LICENSE.txt` names their authors and licenses. When the recipe of Kodi goes to another commit, `check.py` with it says what has changed.

`tools/regress/hades-skin` tries all of this with no Kodi running.
