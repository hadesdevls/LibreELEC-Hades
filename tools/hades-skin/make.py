#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The skin of LibreELEC Hades as an add-on for Kodi as Team Kodi publishes it.

    make.py <kodi> <base> <output>

<kodi> is the source of Kodi of LibreELEC Hades, <base> the commit of Team Kodi that it is made from, that has to be in
the same repository, and <output> a folder that does not exist: the add-on goes there, and beside it as a zip.

There is one source, that of the image: Estuary as Kodi in Hades has it, and packages/mediacenter/kodi-theme-Hades over
it, put together by the same functions. From there on: what only Kodi in Hades has is taken away (rules.py, reduce.py),
what is otherwise is changed (edits.py), and what the add-on has of its own is put over it (overlay, home.py). Colours,
movement, letters and texts that Kodi in Hades works out while it runs are worked out here (colours.py, look.py,
moves.py, font.py, words.py), and what nothing asks for any more is left out (prune.py). README.md says more.
"""
import argparse
import importlib.util
import io
import re
import subprocess
import sys
import zipfile
import zlib
from fractions import Fraction
from pathlib import Path
from xml.etree import ElementTree as ET

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import colours  # noqa: E402
import edits  # noqa: E402
import font  # noqa: E402
import home  # noqa: E402
import lines  # noqa: E402
import kodi_words  # noqa: E402
import look  # noqa: E402
import moves  # noqa: E402
import names  # noqa: E402
import prune  # noqa: E402
import reduce  # noqa: E402
import rules  # noqa: E402
import skin_tree  # noqa: E402
import wide  # noqa: E402
import words  # noqa: E402

THEME = HERE.parents[1] / "packages/mediacenter/kodi-theme-Hades"
BRAND = HERE.parents[1] / "packages/mediacenter/kodi/brand"
WHEN = (2026, 1, 1, 0, 0, 0)  # of every file of the zip: the same sources make the same bytes
PICTURE = re.compile(r"[^\"'<>|,=]*\.(?:png|jpg|gif)", re.I)
LEFT = re.compile(r"\$(?:INFO|VAR|ESCINFO|ESCVAR|PARAM|LOCALIZE|NUMBER)\[")
JOST, NOTO, OURS = "fonts/Jost-VariableFont_wght.ttf", "fonts/NotoSans-Regular.ttf", "fonts/HadesSans-"


def git(kodi, *arguments):
    return subprocess.run(["git", "-C", str(kodi), *arguments], capture_output=True, check=True).stdout


def stage_module():
    spec = importlib.util.spec_from_file_location("hades_stage", THEME / "stage.py")
    module = importlib.util.module_from_spec(spec)
    sys.dont_write_bytecode = True
    spec.loader.exec_module(module)
    return module


def sources(kodi):
    """The files of the skin of the image, with its pictures loose"""
    stage = stage_module()
    files = stage.read_tree(kodi / "addons/skin.estuary")
    listed = dict(reversed(line.split("  ", 1)) for line in (THEME / "estuary.sha256").read_text().splitlines()
                  if line and not line.startswith("#"))
    sums = dict(reversed(line.split("  ", 1)) for line in stage.inventory(files).splitlines() if line)
    wrong = [name for name, value in listed.items() if name in sums and sums[name] != value]
    if wrong:
        raise ValueError(f"this is not the Estuary that the image is made from: {wrong[:5]}")
    changes = stage.overlay(BRAND)
    stage.verify(changes, "overlay")
    stage.descriptor(files["addon.xml"], changes["addon.xml"])
    files.update(changes)
    return files


def catalogues(kodi, files):
    skin, core = {}, {}
    for name, data in files.items():
        match = re.fullmatch(r"language/resource\.language\.(\w+)/strings\.po", name)
        if match:
            skin[match[1]] = words.catalog(data.decode("utf-8"))
    for path in sorted((kodi / "system/language-overlay").glob("resource.language.*/strings.po")):
        core[path.parent.name.split(".")[-1]] = words.catalog(path.read_text(encoding="utf-8"))
    core["en_gb"] = words.catalog((kodi / "addons/resource.language.en_gb/resources/strings.po").read_text(encoding="utf-8"))
    return skin, core


def merge(files, own):
    """What the add-on has of its own, in place of what has the same name in the skin"""
    for root in own.values():
        for node in root:
            for name, other in files.items():
                for old in other.findall(node.tag) if node.get("name") else ():
                    if old.get("name") == node.get("name"):
                        other.remove(old)
    files.update(own)


def windows(files, header, codecs, words_of, high):
    """The XML of the add-on, from that of the image"""
    edit = edits.Edits(files)
    edit.first()
    edit.codecs(codecs)
    own = {path.name: ET.parse(path).getroot() for path in sorted((HERE / "overlay/xml").glob("*.xml"))}
    for some in (files, own):
        lines.whole(some, files["Font.xml"], high)
    reducer = reduce.Reduce(files)
    reducer.run()
    merge(files, own)
    home.rows(files, "Includes_HadesHome.xml")
    edit.run()
    includes = files["Includes.xml"]
    first = moves.Moves(files)
    files.update(first.run())
    for at, node in enumerate(moves.calls()):
        includes.insert(at, node)
    tables = look.Tables(header)
    tones = colours.Colours(files, tables, look.Looks(tables))
    files["Includes_HadesColours.xml"] = tones.run()
    last = max(at for at, node in enumerate(includes) if node.tag == "include" and node.get("file"))
    for at, name in enumerate(("Includes_HadesHome.xml", "Includes_HadesGround.xml", "Includes_HadesColours.xml"), last + 1):
        includes.insert(at, ET.Element("include", file=name))
    for one in files["Font.xml"].iter("font"):  # (Kodi reads no weight: each one is a file)
        node, weight = one.find("filename"), one.find("weight")
        if weight is not None:
            one.remove(weight)
        if f"fonts/{node.text.strip()}" in (JOST, NOTO):
            node.text = f"HadesSans-{font.WEIGHTS[400 if weight is None else int(weight.text)]}.ttf"
    pruner = prune.Prune(files, words_of.constant_nodes, words_of.constant_attributes)
    for root in files.values():  # what is given to an include that does not take it
        for call in root.iter("include"):
            taken = [one for other in files.values() for one in other.findall("include") if one.get("name") == call.get("content")]
            if not call.get("content") or "$" in call.get("content"):
                continue
            if not taken:
                raise ValueError(f"nothing makes the include {call.get('content')}: where it is asked for is an edit to write")
            for param in call.findall("param"):
                if not any(one.get("name") == param.get("name") for one in taken[0].findall("param")) and \
                        f"$PARAM[{param.get('name')}]" not in ET.tostring(taken[0], "unicode"):
                    call.remove(param)
    while True:
        while pruner.run():
            pass
        # what is asked for by a name that has a parameter in it is only known with the windows as Kodi has them
        reached = skin_tree.Skin(files, words_of.constant_nodes, words_of.constant_attributes).reach()
        spare = [(root, node) for root in files.values() if root.tag == "includes" for node in list(root)
                 if node.tag in ("include", "variable", "expression") and node.get("name") and
                 (node.tag, node.get("name")) not in reached]
        if not spare:
            break
        for root, node in spare:
            root.remove(node)
            pruner.gone.append((node.tag, node.get("name")))
    wide.middle(files)
    for name in [name for name, root in files.items() if root.tag == "includes" and not len(root) and name != "Includes.xml"]:
        del files[name]
    for node in list(includes):
        if node.tag == "include" and node.get("file") and node.get("file") not in files:
            includes.remove(node)
    return reducer, pruner, tables


# pictures


def wanted_pictures(files):
    """What the windows ask for: a name, or a pattern where a part of it is only known by Kodi"""
    out = {}
    for name, root in files.items():
        for node in root.iter():
            for text in [node.text or "", *node.attrib.values()]:
                if not re.search(r"\.(png|jpg|gif)", text, re.I):
                    continue
                plain, at = "", 0
                while (match := LEFT.search(text, at)):
                    plain += text[at:match.start()] + "\0"
                    at = reduce.closing(text, match.end() - 1) + 1
                for found in PICTURE.findall(plain + text[at:]):
                    found = found.strip().removeprefix("special://skin/media/")
                    if not found.startswith("."):  # (what the name of a file ends in)
                        out.setdefault(found, name)
    return out


def asked_by_kodi(kodi):
    """The pictures that Kodi itself asks for by name"""
    found = git(kodi, "grep", "-hoE", r'"[A-Za-z0-9_/-]+\.(png|jpg|gif)"', "--", "xbmc").decode()
    return {one.strip('"') for one in found.split()}


def pictures(files, media, by_kodi):
    """The pictures that somebody asks for. An error if one that a window names is not there"""
    kept, missing = {name for name in media if name in by_kodi or name.startswith("Default")}, []
    for asked, where in wanted_pictures(files).items():
        if asked.startswith(("special://", "resource://")):
            continue
        if "\0" in asked:
            pattern = re.compile(".*".join(re.escape(part) for part in asked.split("\0")))
            found = {name for name in media if pattern.fullmatch(name)}
            if len(asked.replace("\0", "")) <= 4:
                found = set()  # all of the name is known by Kodi alone
        else:
            found = {asked} & set(media)
            if not found:
                missing.append(f"{where} asks for {asked}")
        kept |= found
    if missing:
        raise ValueError("; ".join(missing))
    return kept


# to write


def written(root, notice):
    ET.indent(root, "\t")
    body = ET.tostring(root, "unicode", short_empty_elements=True)
    return ('<?xml version="1.0" encoding="UTF-8"?>\n' + notice + body + "\n").encode("utf-8")


NOTICE = """<!-- Made by tools/hades-skin of LibreELEC Hades from the skin of its image: a change goes there. -->
<!-- SPDX-License-Identifier: GPL-2.0-only. Copyright (C) Team Kodi, and (C) 2026 LibreELEC Hades. See LICENSE.txt -->
"""


def descriptor(own, image):
    """addon.xml, with the screens of that of the image"""
    root = ET.fromstring(own)
    skin = next(one for one in root.findall("extension") if one.get("point") == "xbmc.gui.skin")
    for node in ET.fromstring(image).iter("res"):
        # the one of its size, and not the name that its screens have: Kodi writes the letters wider by what they differ
        shape = Fraction(int(node.get("width")), int(node.get("height")))
        node.set("aspect", f"{shape.numerator}:{shape.denominator}")
        skin.append(node)
    assets = root.find(".//assets")
    for path in sorted((HERE / "overlay/resources").glob("screenshot-*.jpg")):
        ET.SubElement(assets, "screenshot").text = f"resources/{path.name}"
    ET.indent(root, "\t")
    return ('<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(root, "unicode") + "\n").encode("utf-8"), root


def make(kodi, base):
    """Everything in the add-on: name, data"""
    source = sources(kodi)
    header = (kodi / "xbmc/guilib/HadesPalette.h").read_text()
    codecs = (kodi / "xbmc/utils/CodecNames.h").read_text(encoding="utf-8")
    official = kodi_words.Kodi(kodi, base)
    files = {name[4:]: ET.fromstring(data) for name, data in source.items()
             if re.fullmatch(r"xml/[^/]+\.xml", name) and not rules.GONE.fullmatch(name[4:])}
    for old, new in rules.RENAMED.items():
        files[new] = files.pop(old)
    high = lines.tall(font.Font(source[JOST]))
    reducer, pruner, tables = windows(files, header, codecs, official, high)
    addon, descriptor_root = descriptor((HERE / "overlay/addon.xml").read_bytes(), source["addon.xml"])
    skin, core = catalogues(kodi, source)
    english = words.catalog(git(kodi, "show", f"{base}:addons/resource.language.en_gb/resources/strings.po").decode())
    fonts = {called: font.join(source[JOST], source[NOTO], weight) for weight, called in font.WEIGHTS.items()}
    ways = names.fit(files, skin, core, kodi, english, names.Letters(font.Font(fonts["Medium"]), font.Font(
        git(kodi, "show", f"{base}:media/Fonts/arial.ttf"))), lines.Lines(files["Font.xml"], high))
    texts, change = words.texts(files, skin, core, english, descriptor_root.get("name"), dict.fromkeys(ways, names.NOTE))
    out = {f"xml/{name}": written(root, NOTICE) for name, root in files.items()}
    out["addon.xml"] = addon
    for language, text in texts.items():
        out[f"language/resource.language.{language}/strings.po"] = text.encode("utf-8")
    # pictures
    media = {name[6:]: data for name, data in source.items() if name.startswith("media/") and not name.endswith(".xbt")}
    media.update({path.relative_to(HERE / "overlay/media").as_posix(): path.read_bytes()
                  for path in sorted((HERE / "overlay/media").rglob("*")) if path.is_file()})
    kept = pictures(files, media, asked_by_kodi(kodi))
    out.update({f"media/{name}": media[name] for name in kept})
    asked = " ".join(ET.tostring(root, "unicode") for root in files.values())
    for name, data in source.items():
        if name.startswith("extras/") and f"special://skin/{name}" in asked or name.startswith("playlists/") and \
                f"special://skin/{name}" in asked:
            out[name] = data
    # letters
    out.update({f"{OURS}{called}.ttf": data for called, data in fonts.items()})
    licence = source["fonts/Jost-OFL.txt"].decode("utf-8").split("\n", 1)
    if not licence[0].startswith("Copyright 2020 The Jost Project Authors"):
        raise ValueError("the licence of Jost begins in another way")
    out[f"{OURS}OFL.txt"] = (
        f"{font.NAME} is made of two fonts, by tools/hades-skin/font.py of LibreELEC Hades:\n{licence[0].strip()}\n"
        f"Noto Sans, Copyright 2015 Google Inc.\nNoto Mono, beside it, Copyright 2007 Google Inc.\n{licence[1]}").encode()
    out["fonts/Roboto-LICENSE.txt"] = source["fonts/roboto_license.txt"]
    for node in {node.text.strip() for node in files["Font.xml"].iter("filename")}:
        if f"fonts/{node}" in source:
            out[f"fonts/{node}"] = source[f"fonts/{node}"]
    out["colors/defaults.xml"] = source["colors/defaults.xml"]
    for path in sorted((HERE / "overlay").rglob("*")):
        name = path.relative_to(HERE / "overlay").as_posix()
        if path.is_file() and name != "addon.xml" and not name.startswith(("xml/", "media/")):
            out[name] = path.read_bytes()
    return out, reducer, pruner, change


def packed(files, folder):
    """The zip: the names in order, one date and the same way to write each"""
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as archive:
        for name in sorted(files):
            info = zipfile.ZipInfo(f"{folder}/{name}", WHEN)
            info.create_system, info.external_attr = 3, 0o100644 << 16
            info.compress_type = zipfile.ZIP_STORED if name.endswith((".png", ".jpg")) else zipfile.ZIP_DEFLATED
            archive.writestr(info, files[name], compresslevel=None if info.compress_type == zipfile.ZIP_STORED else 9)
    return out.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("kodi", type=Path)
    parser.add_argument("base")
    parser.add_argument("output", type=Path)
    parser.add_argument("--told", action="store_true", help="say what was left out, and why")
    args = parser.parse_args()
    if args.output.exists():
        parser.error(f"{args.output} is there already")
    files, reducer, pruner, change = make(args.kodi.resolve(), args.base)
    root = ET.fromstring(files["addon.xml"])
    folder = root.get("id")
    for name, data in files.items():
        path = args.output / folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    archive = packed(files, folder)
    target = args.output / f"{folder}-{root.get('version')}.zip"
    target.write_bytes(archive)
    if args.told:
        print("\n".join(reducer.told))
        print(f"{len(pruner.gone)} includes, variables and constants that nothing asks for; {len(change)} texts with another number")
    print(f"{target}: {len(files)} files, {len(archive)} bytes, crc {zlib.crc32(archive):08x}")


if __name__ == "__main__":
    main()
