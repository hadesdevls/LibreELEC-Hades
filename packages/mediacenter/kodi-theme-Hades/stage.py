# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Assemble a standalone skin from a reviewed, staged copy of Estuary."""

import argparse
import hashlib
import re
import tempfile
from pathlib import Path
from xml.etree import ElementTree as ET

PACKAGE = Path(__file__).resolve().parent
BRAND = {
    "fonts/Jost-VariableFont_wght.ttf": "src/Jost-VariableFont_wght.ttf",
    "fonts/Jost-OFL.txt": "src/OFL.txt",
    "resources/hades.png": "icon256x256.png",
}
LAYOUT = re.compile(r"addon\.xml|(?:colors|xml)/[\w.-]+\.xml|playlists/[\w.-]+\.xsp|"
                    r"media/(?:hades/(?:large/)?[\w.-]+|OverlaySpoiler)\.png", re.ASCII)
LOCAL = re.compile(rb'^msgctxt "#(31[0-9]{3})"\r?$', re.MULTILINE)


def read_tree(directory):
    if not directory.is_dir() or directory.is_symlink():
        raise ValueError(f"missing or linked directory {directory}")
    files = {}
    for entry in sorted(directory.rglob("*")):
        if entry.is_symlink() or not (entry.is_file() or entry.is_dir()):
            raise ValueError(f"unexpected entry {entry}")
        if entry.is_file():
            name = entry.relative_to(directory).as_posix()
            if not re.fullmatch(r"[\w.@/-]+", name, re.ASCII):
                raise ValueError(f"unexpected file name {entry}")
            files[name] = entry.read_bytes()
    return files


def overlay(brand):
    files = read_tree(PACKAGE / "overlay")
    for name in files:
        if not LAYOUT.fullmatch(name):
            raise ValueError(f"unexpected overlay path {name}")
    for name, source in BRAND.items():
        path = brand / source
        if not path.is_file() or path.resolve() != brand.resolve() / source:
            raise ValueError(f"missing or linked brand file {source}")
        files[name] = path.read_bytes()
    return files


def inventory(files):
    return "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n"
                   for name, data in sorted(files.items()))


def verify(files, label):
    expected = (PACKAGE / f"{label}.sha256").read_bytes()
    if expected != inventory(files).encode("ascii"):
        raise ValueError(f"{label} changed, review the inventory before updating it")


def catalog(data):
    # Kodi resolves 31000..31999 against the active skin. Hades uses explicit
    # skin.estuary references for shared messages, loaded by Kodi in every skin.
    header, *blocks = re.split(rb"\r?\n[ \t]*\r?\n", data.strip(b"\r\n"))
    kept = []
    for block in blocks:
        if LOCAL.search(block):
            if len(re.findall(rb"^msgctxt ", block, re.MULTILINE)) != 1:
                raise ValueError("ambiguous skin translation block")
            kept.append(block)
    result = b"\n\n".join([header, *kept]) + b"\n"
    if not kept or LOCAL.findall(result) != LOCAL.findall(data):
        raise ValueError("incomplete skin translations")
    return result


def descriptor(original, updated):
    base = ET.fromstring(original)
    skin = ET.fromstring(updated)
    if base.get("id") != "skin.estuary" or skin.get("id") != "skin.hades":
        raise ValueError("unexpected skin ID")
    if [ext.get("point") for ext in skin.findall("extension")] != [
            "xbmc.gui.skin", "xbmc.addon.metadata"]:
        raise ValueError("unexpected Hades skin extensions")
    for path in ("requires/import", "extension[@point='xbmc.gui.skin']/res"):
        expected = [item.attrib for item in base.findall(path)]
        if not expected or expected != [item.attrib for item in skin.findall(path)]:
            raise ValueError("skin requirements or resolutions changed")


CHOOSES = {"button", "radiobutton", "togglebutton", "colorbutton", "slider", "sliderex", "spincontrol",
           "spincontrolex", "edit", "list", "fixedlist", "wraplist", "panel"}
PAGES = 9000


def settings(files):
    """What the search of Home finds of the settings of the skin (windows/HomeSettings.h of Kodi): their
    pages and what is chosen in each one, with the numbers of their texts. One that cannot be told stops
    the build: it would be a setting that is not found."""
    trees = {name: ET.fromstring(data) for name, data in files.items() if re.fullmatch(r"xml/[^/]+\.xml", name)}
    window = trees["xml/SkinSettings.xml"]
    includes = {node.get("name"): node for name, tree in trees.items() if tree.tag == "includes"
                for node in tree.findall("include[@name]")}
    variable = next(node for tree in trees.values() for node in tree.iter("variable")
                    if node.get("name") == "SkinSettingsHelpTextVar")
    number = lambda text: int(match[1]) if (match := re.search(r"\$LOCALIZE\[(\d+)\]", text or "")) else 0
    helps = {int(control): number(value.text) for value in reversed(variable.findall("value"))
             for control in re.findall(r"Control\.HasFocus\((\d+)\)", value.get("condition", ""))}
    root = ET.Element("settings", list=str(PAGES))
    pages, known = {}, set()
    for position, item in enumerate(window.find(f".//control[@id='{PAGES}']/content").findall("item")):
        if item.find("visible") is not None:
            raise ValueError("a page of the settings of the skin that is not always there has no position")
        pages[int(item.get("id"))] = ET.SubElement(root, "page", position=str(position),
                                                   label=str(number(item.findtext("label"))))

    def filled(text, given):
        return re.sub(r"\$PARAM\[([^]]+)\]", lambda match: given.get(match[1], ""), text or "")

    def walk(node, given, page, heading):
        for child in node:
            if child.tag == "include":
                name = child.get("content") or (child.text or "").strip()
                values = {param.get("name"): filled(param.get("value") or param.text, given)
                          for param in child.findall("param")}
                if name == "HadesLookHead":
                    heading = number(values["label"])
                elif name in includes:
                    walk(includes[name], values, page, heading)
            elif child.tag == "definition":
                walk(child, given, page, heading)
            elif child.tag == "control":
                shown = [filled(visible.text, given) for visible in child.findall("visible")]
                control = filled(child.get("id"), given)
                here = re.fullmatch(rf"Container\({PAGES}\)\.HasFocus\((\d+)\)", shown[0]) if shown else None
                if child.get("type") in CHOOSES and control and page is not None:
                    label = number(filled(child.findtext("label"), given)) or heading
                    if not label or control in known:
                        raise ValueError(f"the setting {control} of the skin has no name, or is twice")
                    known.add(control)
                    told = ET.SubElement(page, "setting", id=control, label=str(label))
                    if helps.get(int(control)):
                        told.set("help", str(helps[int(control)]))
                    if shown:
                        told.set("visible", " + ".join(f"[{condition}]" for condition in shown))
                else:
                    walk(child, given, pages[int(here[1])] if here else page, heading)

    walk(window.find("controls"), {}, None, 0)
    if not all(len(page) and page.get("label") != "0" for page in pages.values()):
        raise ValueError("a page of the settings of the skin has no name, or nothing in it")
    # "Choose the categories", of films or of series: the one before it that has a name of its own says which
    for page in pages.values():
        names = [setting.get("label") for setting in page]
        for at, name in enumerate(names):
            own = [other for other in names[:at] if names.count(other) == 1]
            if names.count(name) > 1 and own:
                page[at].set("of", own[-1])
    ET.indent(root, "\t")
    return ET.tostring(root, encoding="utf-8", xml_declaration=True) + b"\n"


def install(estuary, brand, target):
    if target.name != "skin.hades" or target.exists() or target.is_symlink():
        raise ValueError(f"expected a fresh skin.hades directory at {target}")
    for root in (estuary, brand, PACKAGE):
        if root.resolve() in target.resolve().parents:
            raise ValueError("output overlaps the source")
    files = read_tree(estuary)
    verify(files, "estuary")
    changes = overlay(brand)
    verify(changes, "overlay")
    descriptor(files["addon.xml"], changes["addon.xml"])
    for name, data in files.items():
        if name.startswith("language/") and name.endswith("/strings.po"):
            files[name] = catalog(data)
    files.update(changes)
    files["HADES-LICENSE.txt"] = (PACKAGE / "HADES-LICENSE.txt").read_bytes()
    files["extras/settings.xml"] = settings(files)
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        output = Path(tmp) / "skin.hades"
        for name, data in files.items():
            path = output / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            path.chmod(0o644)
        for path in output.rglob("*"):
            if path.is_dir():
                path.chmod(0o755)
        output.chmod(0o755)
        output.rename(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    stage = commands.add_parser("install")
    stage.add_argument("estuary", type=Path)
    stage.add_argument("brand", type=Path)
    stage.add_argument("target", type=Path)
    review = commands.add_parser("inventory")
    review.add_argument("source", choices=("estuary", "overlay"))
    review.add_argument("path", type=Path)
    args = parser.parse_args()
    if args.action == "inventory":
        reader = read_tree if args.source == "estuary" else overlay
        print(inventory(reader(args.path)), end="")
    else:
        install(args.estuary, args.brand, args.target)
