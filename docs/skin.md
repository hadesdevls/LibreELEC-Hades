# The Hades skin in another Kodi

The look of LibreELEC Hades, as an add-on for Kodi 22 as Team Kodi publishes it: on Windows, macOS, Linux, Android, LibreELEC or wherever Kodi 22 runs. It is one zip with pictures, texts and layouts, and no program: nothing in it runs, and it asks nothing of the network.

In LibreELEC Hades there is nothing to install. The skin is already there, it is the one that you see, and it does more, because part of it is done by the Kodi of Hades ([below](#what-only-libreelec-hades-has)).

## Installing it

1. Download `skin.hades.addon-<version>.zip` from the [releases](https://github.com/hadesdevls/LibreELEC-Hades/releases). Do not unpack it. Its SHA-256 is in the same page.
2. In Kodi, go to *Settings > Add-ons* and turn on *Unknown sources*. Kodi asks for it before it installs anything that does not come from its own repository.
3. In the same page choose *Install from zip file* and pick the zip.
4. Kodi asks whether to change to the skin. Answer yes, and yes again when it asks whether to keep it: if nobody answers, it goes back by itself after ten seconds.

If you said no, it waits in *Settings > Interface > Skin*, with the name *Hades Skin*. To go back to the skin you had, choose it in the same place.

It needs Kodi 22 ("Piers"). An earlier Kodi says that a dependency is missing and installs nothing.

## The first minutes

- **Colours.** *Settings > Interface > Skin > Configure skin* has five themes (Hades, Lunar, Solar, Eclipse OLED and Aurora), twelve tones and fifteen backgrounds. The screen takes each one while you pass over it, so you choose by looking.
- **Home.** The first page has what you left half way, your series in progress, the films and episodes that came last, your favourites, what is still to watch and a handful of titles to discover. Each row appears when it has something, and you can hide it. With a library that is empty, the page says where to begin.
- **Your folders on Home.** Open a folder of a video or music add-on, of your library or of your files, go left to the menu and choose *Show on Home*. The folder becomes a row of the first page, with what it has at each moment. There is room for four, and the same menu takes them away.
- **The menu of Home** can be at the top, at the bottom or at the side. At the side, search, settings and power follow the last entry.
- **Pause and stop from Home.** While something plays, the menu has a button that goes back to it. Go to that button and a card opens beside it: press the arrow toward the card to pause, go on or stop. It needs no more keys than the arrows and OK.
- **Large posters, and less movement.** The walls of posters can have larger ones. Movement can be soft, with fades alone, or none at all, for whoever is bothered by it or for a slow box.
- **4K, Dolby Vision and Atmos on the posters.** If you want it, *General* has a switch that says in a corner of each poster what stands out in the video. An ordinary video shows nothing, and neither does a title from an add-on that is not in your library: its format is not known until it plays.
- **What is playing.** Under the title, three buttons say what you see and hear, and each opens its own: the picture its settings, the sound its tracks and subtitles, and the frames the technical details. Press `O` during a video or a song for a panel with the picture, the sound and the system, with the figures that Kodi gives.
- **Wide screens.** On a 21:9 screen or a projector, the pictures and the rows of cards go on to the edge, and the menus, the texts and the lists stay in the middle.

It speaks the 74 languages of Kodi's own skin. Your settings are those of this skin alone, and stay when you change to another and come back.

## What only LibreELEC Hades has

The skin draws; what follows is done by the Kodi of LibreELEC Hades, so it is not in the add-on. There is no button for it that leads nowhere: what cannot be done is not shown.

| In LibreELEC Hades | In the add-on |
| --- | --- |
| Any color, with two sliders, and a code to share a look | Twelve tones for each theme |
| The color of the film on screen, as the tone of the interface | A tone that you choose |
| Rounder or straighter corners, and larger text | The rounded corners and the text size of Hades |
| Rows of add-ons on Home and in each section, chosen from a list | Up to four folders of your choice, from their own menu |
| A search in several add-ons at once | The search in the library, and that of each add-on |
| The page of the film that plays, and the scopes of its picture | The panel of what is playing |
| The pages of the system: updates, the projector, the television, the phone as a remote | The settings that your Kodi has |
| On the page of a film, what else you have with its actors or its director, and what is like it | Its collection, and what else its director made |
| A card for the next episode, and to go past an introduction | *Play next video automatically*, in the settings of the player of Kodi |
| The other episodes of a series, while one plays | Not in it |
| What a paused film tells you: its plot, its actors, its chapter | How far it is, and when it ends |
| The views of a list, all together, each with its drawing | One after the other, with *Viewtype* in the menu of the list |
| The lyrics that a song carries | The add-on for lyrics that you choose |
| The queue, the artist and the album beside the cover of the song that plays | The window of the playlist |
| A long list by its letters, with its bar | The bar by pages, and the letter in large while the list moves |
| A long text that does not fit ends in "…" | It ends in its last whole line. With *Enable auto scrolling for plot & review*, in the settings of the skin, the rest of it goes by |
| A picture on a second screen | Not in it |

What LibreELEC Hades does with the picture and the sound belongs to the system, not to its skin. Your Kodi plays each video exactly as it did with any other skin.

## Updating it

Kodi does not look for new versions of an add-on that came from a zip. When there is one it is in the [releases](https://github.com/hadesdevls/LibreELEC-Hades/releases): install it over the one that you have, in the same way. Your settings stay.

## If you install it in LibreELEC Hades

Nothing breaks, and nothing is replaced. The add-on has a name of its own for Kodi (`skin.hades.addon`; that of the image is `skin.hades`), so it is one more in the list of skins, with its own settings, and the one of the image goes on as it was. There is no reason to do it, other than seeing what other people see.

## If something looks wrong

Say so in the [issues](https://github.com/hadesdevls/LibreELEC-Hades/issues), with a photo or a screenshot, the system and the exact version of Kodi (*Settings > System information*), the resolution of the screen, and whether it also happens with Estuary, the skin that Kodi brings.

## What it is made from

It is made from Estuary, the skin of Kodi, by phil65 and Ichabod Fletchman, and keeps its licenses: GPL-2.0 for the layouts and CC BY-SA 4.0 for its pictures. The letters are Hades Sans, made from Jost and Noto Sans, and Noto Mono (SIL Open Font License 1.1), and Roboto Thin (Apache 2.0). The whole of it is in `LICENSE.txt`, inside the zip.

There is no second skin to look after. The add-on is built from the very sources of the image by a tool of this repository, that takes away what only the Kodi of Hades understands, puts something in its place, and then compares every condition, label, order, window, tag and text with the source of Kodi. To build it yourself, and to know how it is checked, read [tools/hades-skin](../tools/hades-skin/README.md).
