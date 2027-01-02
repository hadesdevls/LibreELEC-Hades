# The languages of Kodi in the image

Since 3.1.1 LibreELEC Hades brings the languages of Kodi with it. You choose one on the first page of the first start, and everything speaks it from the next page on, with or without a network.

## What is there

- **79 languages besides English:** every one that Kodi publishes for this version, each as complete as Kodi's translators have it. They take 4.2 MiB of the image.
- **What LibreELEC Hades adds** to Kodi, and many of the texts that a language of Kodi leaves untranslated, come translated for 72 of them, as before (`system/language-overlay` of Kodi). A text that nobody has translated is shown in English.
- **The letters:** the fonts of LibreELEC Hades have the letters of every one of them.

They are not add-ons that fill your lists. Kodi knows of the one that it speaks, and shows the others only where it lets you choose a language: *Settings > Interface > Regional > Language* and the languages of *Get more*.

## A newer one from Kodi's repository

Nothing changes there. When Kodi's repository has a newer version of your language, Kodi installs it as always, and the newest of the two is the one that it uses: yours until an update of LibreELEC Hades brings one that is newer still, and the one of the image again if you take yours away. A language that an older LibreELEC Hades had downloaded stays where it is.

If you go back to LibreELEC Hades 3.1 or older, which does not have them, Kodi starts in English until you choose your language again, with a network.

## Where they come from

From [xbmc/repo-resources](https://github.com/xbmc/repo-resources), Kodi's own repository of its language add-ons, in one exact version of it. The package is `packages/mediacenter/hades-languages`: its `package.mk` names the commit and the SHA-256 of the archive, and `languages.py` copies them while the image is built.

They are texts, and the build makes sure that they are nothing else. It stops if a language goes missing, if a folder has a file that is not one of the four of a language, or if an `addon.xml` names a program, asks for another add-on or is of another language. What Kodi never reads is left out (the notes of the translators' tool, and the texts without a translation), which halves their size. No translation is changed.

Kodi 22 uses the languages of Kodi 21, so the branch is `omega`; `piers` has none. Two of them, Asturian and Kannada, come without the file that says how their dates and times are written, and Kodi could not load them; LibreELEC Hades has that file for both (`system/language-overlay`).

## A newer version of them, in each release

1. Look at the newest commit of the branch `omega` (of the branch of the series, once Kodi's repository has languages in it), and download its archive: `https://github.com/xbmc/repo-resources/archive/<commit>.tar.gz`.
2. Ask what would change. Nothing is unpacked to the disk, and nothing of it runs:

   ```
   python3 -I packages/mediacenter/hades-languages/update.py <archive of today> <the newer one> <the tree of Kodi>
   ```

   It says, for each language, the two versions and how many of Kodi's texts it has, and which languages came or went. It also names each text that would turn English: Kodi's translators follow the newest English, and where that has changed after this version of Kodi, the newer add-on no longer has the translation that this Kodi needs.
3. With `--write` at the end, those translations go to `system/language-overlay` of the tree of Kodi, which keeps them.
4. Put the two lines that it prints at the end in `package.mk`, and the number of languages in `PKG_HADES_LANGUAGES` if it has changed.
5. Run the tests: `tools/regress/kodi-host/run-kodi-host.sh buildlang lang`.
