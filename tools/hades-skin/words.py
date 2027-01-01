# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The texts of the add-on: those of Estuary that it uses, and those that Kodi has only in LibreELEC Hades, with
numbers of a skin. In all the languages that they have."""
import re

SKIN = range(31000, 32000)
LOCALIZE = re.compile(r"\$(?:LOCALIZE\[(\d+)\]|ADDON\[skin\.estuary (\d+)\])")
SELECT = re.compile(r"Skin\.SelectBool\((.*)\)", re.S)
HEAD = """# Texts of the add-on. Made by tools/hades-skin of LibreELEC Hades, from the translations of Kodi and of its skin
msgid ""
msgstr ""
"Project-Id-Version: {name}\\n"
"MIME-Version: 1.0\\n"
"Content-Type: text/plain; charset=UTF-8\\n"
"Content-Transfer-Encoding: 8bit\\n"
"Language: {language}\\n"
"""


# what is written as a number alone, and is the text with that number
PLAIN = {("viewtype", "label"), ("label", "fallback"), ("label2", "fallback")}


def catalog(text):
    """number: (msgid, msgstr), as they are written"""
    out, number, field, now = {}, None, None, {}

    def close():
        if number is not None and "msgid" in now:
            out[number] = (now["msgid"], now.get("msgstr", ""))
    for line in text.splitlines():
        match = re.match(r'(msgctxt|msgid|msgid_plural|msgstr)(\[\d\])? "(.*)"$', line.strip())
        if match:
            if match[1] == "msgctxt":
                close()
                now, number = {}, int(match[3][1:]) if re.fullmatch(r"#\d+", match[3]) else None
            field = match[1] + (match[2] or "")
            now[field] = match[3]
        elif line.strip().startswith('"') and field:
            now[field] += line.strip()[1:-1]
        elif not line.strip():
            field = None
    close()
    return out


def numbers_of(files):
    """Every number of a text that the skin asks for, and where"""
    out = {}
    for name, root in files.items():
        for node in root.iter():
            for key, text in [(None, node.text or ""), *node.attrib.items()]:
                for match in LOCALIZE.finditer(text):
                    out.setdefault(int(match[1] or match[2]), name)
                match = SELECT.search(text)
                if match:
                    for part in match[1].split(","):
                        found = re.match(r"\s*(\d+)", part)
                        if found:
                            out.setdefault(int(found[1]), name)
                if text.strip().isdigit() and (key is None and node.tag in ("label", "label2", "altlabel", "hinttext") or
                                               (node.tag, key) in PLAIN):
                    out.setdefault(int(text), name)
    return out


def renumber(files, change):
    def localize(match):
        number = int(match[1] or match[2])
        return f"$LOCALIZE[{change.get(number, number)}]"

    def select(match):
        parts = [re.sub(r"^\s*\d+", lambda one: " " * (len(one[0]) - len(one[0].lstrip())) +
                        str(change.get(int(one[0]), int(one[0]))), part) for part in match[1].split(",")]
        return f"Skin.SelectBool({','.join(parts)})"

    def all_of(text):
        return SELECT.sub(select, LOCALIZE.sub(localize, text))
    for root in files.values():
        for node in root.iter():
            if node.text and "$" in node.text or node.text and "SelectBool" in node.text:
                node.text = all_of(node.text)
            for key, value in node.attrib.items():
                if "$" in value or "SelectBool" in value:
                    node.set(key, all_of(value))


def texts(files, skin, core, official, name, notes=None):
    """The catalogues of the add-on. `skin` and `core`: language: catalogue, of Hades; `official`: that of Kodi in English.
    `notes`: number: what is said beside it. Changes the numbers in `files`"""
    asked = numbers_of(files)
    english_skin, english_core = skin["en_gb"], core["en_gb"]
    change, take = {}, {}
    for number in sorted(asked):
        if number in SKIN:
            if number not in english_skin:
                raise ValueError(f"{asked[number]} asks for the text {number}, that the skin does not have")
            take[number] = (number, skin)
        elif number in official and (number not in english_core or official[number][0] == english_core[number][0]):
            continue
        elif number in english_core or number in english_skin:
            change[number] = None
        else:
            raise ValueError(f"{asked[number]} asks for the text {number}, that nobody has")
    free = iter(sorted(set(SKIN) - set(english_skin)))
    for number in change:
        change[number] = next(free)
        take[change[number]] = (number, core if number in english_core else skin)
    renumber(files, change)
    out = {}
    for language in sorted(skin):
        lines = [HEAD.format(name=name, language=language)]
        for number in sorted(take):
            old, where = take[number]
            english = where["en_gb"][old][0]
            found = where.get(language, {}).get(old)
            other = "" if language == "en_gb" or not found or found[0] != english else found[1]
            note = f"# {notes[number]}\n" if number in (notes or {}) else ""
            lines.append(f'{note}msgctxt "#{number}"\nmsgid "{english}"\nmsgstr "{other}"\n')
        out[language] = "\n".join(lines)
    return out, change
