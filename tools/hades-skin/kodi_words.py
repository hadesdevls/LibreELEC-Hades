# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What a Kodi understands of a skin, read from its own source: conditions and labels, orders, windows, tags and texts.

Kodi says nothing about most of what it does not know: a condition that does not exist is false, a label is empty, a tag
is passed over. So the skin that goes to other people is checked against the source of the Kodi that they have.

  Kodi(folder)              a tree of the source of Kodi
  Kodi(repository, commit)  the same, out of git

The tables are those of the C++ (GUIInfoManager.cpp and the others); how they are put together is written here again,
after TranslateSingleString(), whose text is remembered (READ): when Kodi changes it, this says so instead of guessing.
"""
import hashlib
import io
import re
import subprocess
import tarfile
from pathlib import Path

# the functions that this file repeats, and the text that they had when that was done
READ = {
    "int CGUIInfoManager::TranslateSingleString(const std::string& strCondition, bool& listItemDependent)":
        "852c980858e8682a0de9792e30785581213f57410ab34e4afcd717cfbf488660",
    "int CGUIInfoManager::TranslateListItem(const Property& cat,":
        "0668a1fe64fdc505e65929caa6d56cdd0b8ab9d90018dc750e3465138a3d1ee4",
    "bool InfoExpression::Parse(const std::string &expression)":
        "d93670f576accb2d2dae2a35284f9dcf1e2b8aa99728a20d8becf6bed4632da8",
}
TAGS = ("guilib/GUIControlFactory.cpp", "guilib/GUIWindow.cpp", "guilib/GUIIncludes.cpp", "guilib/GUIListItemLayout.cpp",
        "guilib/VisibleEffect.cpp", "guilib/GUIBaseContainer.cpp", "guilib/GUIFontManager.cpp", "guilib/GUIAction.cpp",
        "listproviders/StaticProvider.cpp", "listproviders/DirectoryProvider.cpp", "listproviders/MultiProvider.cpp",
        "listproviders/IListProvider.cpp", "utils/XMLUtils.cpp", "addons/Skin.cpp", "guilib/guiinfo/SkinGUIInfo.cpp",
        "addons/gui/skin/SkinTimers.cpp", "addons/gui/skin/SkinTimerManager.cpp", "guilib/GUIStaticItem.cpp",
        "guilib/GUIColorManager.cpp", "guilib/GUIAudioManager.cpp", "pvr/windows/GUIEPGGridContainer.cpp",
        "games/controllers/guicontrols/GUIGameControllerList.cpp")
ATTRIBUTES = {"include": {"file", "content", "condition", "name"}, "param": {"name", "value", "default"}}


KINDS = {"player", "musicplayer", "videoplayer", "retroplayer", "listitem", "listitemposition", "listitemnowrap",
         "listitemabsolute", "container", "system", "skin", "window", "control", "weather", "network", "library", "addon",
         "pvr", "playlist", "slideshow", "visualisation", "fanart", "rds", "musicpartymode", "string", "integer"}
LOCALIZE = re.compile(r"\$LOCALIZE\[(\d+)\]")


class Unknown(Exception):
    """Something that this Kodi does not have"""


def split_params(text):
    """CUtil::SplitParams(): by commas, but those within quotes, parentheses or brackets"""
    out, depth, quoted, last, word = [], 0, False, "", ""
    for char in text:
        if char == '"' and last != "\\":
            quoted = not quoted
        elif not quoted:
            if char in "([":
                depth += 1
            elif char in ")]":
                depth = max(0, depth - 1)
            elif char == "," and not depth:
                out.append(word.strip())
                word, last = "", char
                continue
        word += char
        last = char
    if word.strip() or out:
        out.append(word.strip())
    return [w[1:-1] if len(w) > 1 and w[0] == w[-1] == '"' else w for w in out]


def pieces(text):
    """CGUIInfoManager::SplitInfoString(): category(params).info(params) as [(name, [params])]"""
    out, depth, name, param = [], 0, "", ""
    for char in text.strip():
        if char == "(":
            depth += 1
            if depth == 1:
                continue
        elif char == ")":
            if not depth:
                raise Unknown(f"parentheses of {text}")
            depth -= 1
            if not depth:
                continue
        elif char == "." and not depth:
            if name:
                out.append((name.lower(), split_params(param)))
            name = param = ""
            continue
        if depth:
            param += char
        else:
            name += char
    if depth:
        raise Unknown(f"parentheses of {text}")
    if name:
        out.append((name.lower(), split_params(param)))
    return out


def tokens(expression):
    """The operands of a condition and what is between them, as InfoExpression::Parse() reads it"""
    out, operand = [], ""
    for char in expression:
        if char in "[]!+|":
            if operand.strip():
                out.append(("atom", operand.strip()))
            operand = ""
            out.append(("op", char))
        else:
            operand += char
    if operand.strip():
        out.append(("atom", operand.strip()))
    return out


class Kodi:
    def __init__(self, where, commit=None):
        self.where, self.commit = Path(where), commit
        info = self.read("xbmc/GUIInfoManager.cpp")
        self.tables = {}
        for name, body in re.findall(r"constexpr std::array<InfoMap, \d+> (\w+) = \{\{(.*?)\}\};", info, re.S):
            self.tables[name] = set(re.findall(r'^\s*\{\s*"([^"]+)"', body, re.M))
        self.formats = set(re.findall(r'\{"([^"]+)"', re.search(r"timemap = \{\{(.*?)\}\};", info, re.S)[1])) \
            if re.search(r"timemap = \{\{(.*?)\}\};", info, re.S) else set()
        expression = self.read("xbmc/interfaces/info/InfoExpression.cpp")
        self.remembered = {}
        for head in READ:
            body = self.function(expression if head.startswith("bool Info") else info, head)
            self.remembered[head] = hashlib.sha256(re.sub(r"\s+|//[^\n]*", "", body).encode()).hexdigest()
        self.content = set(re.findall(r'content == "(\w+)"', info))
        # orders and actions
        self.orders = {}
        for name in self.names("xbmc/interfaces/builtins", "Builtins.cpp"):
            text = self.read(name)
            for order, least in re.findall(r'\{"([\w.-]+)",\s*\{\s*(?:"(?:[^"\\]|\\.)*"\s*)+,\s*(\d+),', text):
                self.orders[order] = int(least)
        self.actions = set(re.findall(r'\{"([\w./ -]+)",', self.read("xbmc/input/actions/ActionTranslator.cpp")))
        player = self.read("xbmc/interfaces/builtins/PlayerBuiltins.cpp")
        self.player = {word.lower() for word in re.findall(r'"(\w+)"', self.function(player, "static int PlayerControl(") +
                                                           player[player.index("GetOperations"):])}
        self.player |= {word.lower() for word in re.findall(r'\{"(\w+)",', player)}
        # windows
        windows = self.read("xbmc/input/WindowTranslator.cpp")
        self.windows = set(re.findall(r'\{"(\w+)", WINDOW_', windows))
        ids = self.read("xbmc/guilib/WindowIDs.h") if self.has("xbmc/guilib/WindowIDs.h") else ""
        self.window_ids = {int(n) for n in re.findall(r"WINDOW_\w+\s+=?\s*(\d{5})", ids)}
        self.files = set()
        for name in self.names("xbmc", ".cpp"):
            if "/test/" not in name:
                self.files |= {f for f in re.findall(r'"(\w+\.xml)"', self.read(name))}
        self.windows_files = {name.rsplit("/", 1)[1] for name in self.names("addons/skin.estuary/xml", ".xml")} & self.files
        # tags, attributes and the values that are words
        self.tags = set()
        for name in TAGS:
            if self.has("xbmc/" + name):
                self.tags |= set(re.findall(r'"([\w.-]+)"', self.read("xbmc/" + name)))
        # what it reads of a font, and how it can be drawn
        fonts = self.read("xbmc/guilib/GUIFontManager.cpp")
        of_font, of_style = (re.search(r"^void GUIFontManager::%s\(const TiXmlNode\* fontNode.*?^}" % name, fonts, re.S | re.M)[0]
                             for name in ("LoadFonts", "GetStyle"))
        self.font_tags = set(re.findall(r'\(fontNode, "(\w+)"', of_font + of_style))
        self.font_styles = set(re.findall(r'i == "(\w+)"', of_style)) | {"normal"}
        factory = self.read("xbmc/guilib/GUIControlFactory.cpp")
        self.controls = set(re.findall(r'\{"(\w+)", CGUIControl::', factory))
        self.effects = set(re.findall(r'effectType == "(\w+)"|EqualsNoCase\((?:effectType|effect), "(\w+)"', "")) or \
            {"fade", "slide", "rotate", "rotatex", "rotatey", "zoom"}
        includes = self.read("xbmc/guilib/GUIIncludes.cpp")
        self.constant_nodes, self.constant_attributes = (
            set(re.findall(r'"(\w+)"', re.search(r"CONSTANT_%s = make_set<std::string_view>\(\{(.*?)\}\)" % kind, includes, re.S)[1]))
            for kind in ("NODES", "ATTRIBUTES"))
        self.pages = {}  # of the settings: the names of the categories of each
        for section, body in re.findall(r'<section id="(\w+)".*?>(.*?)</section>', self.read("system/settings/settings.xml"), re.S):
            self.pages[section] = {int(number) for number in re.findall(r'<category id="\w+" label="(\d+)"', body)}
        self.settings = {name.lower() for file in self.names("system/settings", ".xml")
                         for name in re.findall(r'\bid="([\w.-]+)"', self.read(file))}
        # every word that is written in the program: the names of properties and of art are among them
        self.words = set()
        for name in self.names("xbmc", ".cpp") + self.names("xbmc", ".h"):
            if "/test/" not in name:
                self.words |= {word.lower() for word in re.findall(r'"([^"\\\n]{1,60})"', self.read(name))}
        self.strings = {}
        text = self.read("addons/resource.language.en_gb/resources/strings.po")
        for number, english in re.findall(r'^msgctxt "#(\d+)"\r?\nmsgid ((?:"(?:[^"\\]|\\.)*"\r?\n)+)', text, re.M):
            self.strings[int(number)] = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', english))

    # the files

    def read(self, name):
        if self.commit:
            if not hasattr(self, "_all"):
                self._load()
            return self._all[name]
        return (self.where / name).read_text(encoding="utf-8", errors="replace")

    def has(self, name, anything=False):
        if self.commit and anything:  # also what is not text
            if not hasattr(self, "_files"):
                self._files = set(subprocess.run(["git", "-C", str(self.where), "ls-tree", "-r", "--name-only", self.commit,
                                                  "media", "addons/skin.estuary"], check=True, capture_output=True,
                                                 text=True).stdout.splitlines())
            return name in self._files or any(one.startswith(name) for one in self._files) and name.endswith("/")
        if self.commit:
            if not hasattr(self, "_all"):
                self._load()
            return name in self._all
        return (self.where / name).is_file()

    def estuary(self, folder):
        """The skin of this Kodi, written in a folder"""
        data = subprocess.run(["git", "-C", str(self.where), "archive", self.commit, "addons/skin.estuary"], check=True,
                              stdout=subprocess.PIPE).stdout
        with tarfile.open(fileobj=io.BytesIO(data)) as tar:
            tar.extractall(folder, filter="data")
        return Path(folder) / "addons/skin.estuary"

    def estuary_names(self, pattern):
        """The properties and the art that the skin of this Kodi asks for: the weather and other add-ons give them"""
        return {(kind.lower(), re.sub(r"\d+", "#", name.strip().lower()))
                for file in self.names("addons/skin.estuary/xml", ".xml") for kind, name in pattern.findall(self.read(file))}

    def names(self, folder, end):
        if self.commit:
            if not hasattr(self, "_all"):
                self._load()
            return sorted(n for n in self._all if n.startswith(folder + "/") and n.endswith(end))
        return sorted(p.relative_to(self.where).as_posix() for p in (self.where / folder).rglob("*" + end))

    def _load(self):
        """The text of the source out of git, in one go"""
        data = subprocess.run(["git", "-C", str(self.where), "archive", self.commit, "xbmc",
                               "addons/resource.language.en_gb", "addons/skin.estuary/xml", "system/settings"],
                              check=True, stdout=subprocess.PIPE).stdout
        self._all = {}
        with tarfile.open(fileobj=io.BytesIO(data)) as tar:
            for entry in tar:
                if entry.isfile() and entry.name.endswith((".cpp", ".h", ".po", ".xml")):
                    self._all[entry.name] = tar.extractfile(entry).read().decode("utf-8", "replace")

    @staticmethod
    def function(text, head):
        at = text.find(head)
        if at < 0:
            raise Unknown(f"no {head} in the source")
        return text[at:text.index("\n}\n", at) + 3]

    # conditions and labels

    def info(self, text):
        """What a condition or a label asks for, or Unknown. TranslateSingleString()"""
        parts = pieces(text)
        if not parts:
            raise Unknown(text)
        name, params = parts[0]
        t = self.tables

        def no():
            raise Unknown(text)

        if len(parts) == 1:
            if name in ("true", "false", "yes", "no"):
                return "always"
            no()
        prop, args = parts[1]
        one = args[0] if args else ""
        if len(parts) == 2:
            if name == "string":
                if prop == "isempty":
                    return self.info(one)
                if len(args) == 2 and prop in t["string_bools"]:
                    self.info(one)
                    # (a text that is no label is compared as it is)
                    first = pieces(args[1])[:2] if "." in args[1] else []
                    if len(first) == 2 and first[0][0] in KINDS:
                        self.info(args[1])
                    return "string"
                no()
            if name == "integer":
                if prop == "valueof":
                    return "integer"
                if prop in t["integer_bools"] and len(args) == 2:
                    for arg in args:
                        if not re.match(r"-?\d", arg):
                            self.info(arg)
                    return "integer"
                no()
            if name == "player":
                if prop in t["player_labels"] or prop in t["player_times"]:
                    return "player"
                if prop == "process" and one.lower() in {p.lower() for p in t["player_process"]}:
                    return "player"
                if len(args) == 1 and prop in t["player_param"]:
                    return "player"
                no()
            if name == "addon":
                return "addon" if prop in t["addons"] and len(args) == 2 else no()
            if name == "weather":
                return "weather" if not args and prop in t["weather"] or prop == "data" and len(args) == 1 else no()
            if name in ("network", "musicpartymode", "visualisation", "slideshow", "rds"):
                table = t["network_labels" if name == "network" else name]
                return name if prop in table or name == "rds" and prop == "getline" else no()
            if name == "fanart":
                return name if prop in t["fanart_labels"] else no()
            if name == "system":
                if prop in t["system_labels"]:
                    return name
                if len(args) == 1:
                    if prop == "memory":
                        return name if one in ("free", "free.percent", "used", "used.percent", "total") else no()
                    if prop == "locale":
                        return name if one in ("region", "iso") else no()
                    if prop == "getbool" and "$" not in one and one.lower() not in self.settings:
                        no()
                    if prop in t["system_param"] or prop in ("getbool", "addontitle", "addonicon", "addonversion", "idletime"):
                        return name
                if prop == "alarmlessorequal" and len(args) == 2 or prop in ("date", "time"):
                    return name
                no()
            if name == "library":
                if prop in ("isscanning", "isscanningvideo", "isscanningmusic") or prop == "hasnode" and args:
                    return name
                if prop == "hascontent" and one.lower() in self.content | {"role"}:
                    return name
                no()
            if name == "musicplayer":
                if prop in t["player_times"] or prop in t["musicplayer"]:
                    return name
                if prop in ("content", "genre", "property", "channels") and args:
                    return name
                no()
            if name == "videoplayer":
                if prop in t["videoplayer"] or prop != "starttime" and prop in t["player_times"]:
                    return name
                if args and prop in ("content", "uniqueid", "art", "cast", "castandrole", "writer", "director", "genre",
                                     "nextgenre", "audiochannels"):
                    return name
                no()
            if name == "retroplayer":
                return name if prop in t["retroplayer"] else no()
            if name == "container":
                if any(prop in t[k] for k in ("mediacontainer", "container_bools", "container_ints", "container_str")) or \
                        prop == "sortdirection":
                    return name
                no()
            if name in ("listitem", "listitemposition", "listitemnowrap", "listitemabsolute"):
                return self.item(prop, args, text)
            if name == "skin":
                if prop in t["skin_labels"] or args and prop in ("string", "numeric", "hassetting", "hastheme", "timerisrunning",
                                                                 "timerelapsedsecs"):
                    return name
                no()
            if name == "window":
                if params and not self.window(params[0]):
                    no()
                if prop == "property" and len(args) == 1:
                    return name
                if prop in t["window_bools"]:
                    if one and "xml" not in one and not self.window(one):
                        no()
                    return name
                no()
            if name == "control":
                return name if prop in t["control_labels"] and re.match(r"-?\d", one) else no()
            if name == "controlgroup":
                return name if prop == "hasfocus" and params else no()
            if name == "playlist":
                return name if prop in t["playlist"] else no()
            if name == "pvr":
                return name if prop in t["pvr"] or prop in t["pvr_times"] else no()
            no()
        last = parts[2][0]
        if name == "system" and prop == "platform":
            return name if last in ("linux", "windows", "uwp", "darwin", "osx", "ios", "tvos", "android", "webos") else no()
        if prop in ("position", "offset"):
            table = {"musicplayer": "musicplayer", "videoplayer": "videoplayer", "player": "player_labels"}.get(name)
            return name if table and last in t[table] else no()
        if name == "container" and prop in ("listitem", "listitemposition", "listitemabsolute", "listitemnowrap"):
            return self.item(last, parts[2][1], text)
        if name == "control" and prop in t["control_labels"]:
            return name
        no()

    def item(self, prop, args, text):
        if prop in self.tables["listitem_labels"] or len(args) == 1 and prop == "property":
            return "listitem"
        raise Unknown(text)

    def window(self, name):
        name = name.lower()
        if re.fullmatch(r"\d+", name):
            number = int(name) if int(name) >= 10000 else int(name) + 10000
            return number in self.window_ids or 11100 <= number < 12000
        return name in self.windows or name.endswith(".xml")

    def condition(self, text):
        """The operands of a condition that this Kodi does not have"""
        text = LOCALIZE.sub(r"text \1", text)
        wrong, state = [], True
        depth = 0
        for kind, value in tokens(text):
            if kind == "atom":
                if not state:
                    wrong.append(f"two operands together in {text}")
                state = False
                try:
                    self.info(value)
                except Unknown as error:
                    wrong.append(str(error))
            elif value in "+|":
                if state:
                    wrong.append(f"misplaced {value} in {text}")
                state = True
            elif value == "[" or value == "!":
                if not state:
                    wrong.append(f"misplaced {value} in {text}")
                depth += value == "["
            else:
                depth -= 1
                if state or depth < 0:
                    wrong.append(f"misplaced ] in {text}")
        if state or depth:
            wrong.append(f"unfinished {text}")
        return wrong

    def order(self, text):
        """An order of a control (<onclick>), or Unknown. Builtins, actions of the keys and names of windows"""
        match = re.fullmatch(r"\s*([\w.-]+)\s*(?:\((.*)\))?\s*", text, re.S)
        if not match:
            raise Unknown(text)
        name, args = match[1].lower(), split_params(match[2] or "")
        if name.startswith("xbmc."):
            name = name[5:]
        if name in self.orders and not (len(args) < self.orders[name] and not args and name in self.actions):
            if len(args) < self.orders[name]:
                raise Unknown(f"{text}: it needs {self.orders[name]} parameters")
            if name in ("activatewindow", "replacewindow", "activatewindowandfocus", "replacewindowandfocus", "dialog.close",
                        "setproperty", "clearproperty", "sendclick", "action", "takescreenshot"):
                at = {"setproperty": 2, "clearproperty": 1, "action": 1}.get(name, 0)
                if len(args) > at and not (name == "sendclick" and len(args) == 1) and name != "takescreenshot":
                    window = args[at].lower()
                    if "$" not in window and window not in ("all", "") and not self.window(window):
                        raise Unknown(f"{text}: window {window}")
            if name in ("activatewindow", "replacewindow") and args[0].lower().endswith("settings") and len(args) > 1 and \
                    "$" not in args[1] and args[1].lower() not in self.settings | {"return"}:
                raise Unknown(f"{text}: no settings {args[1]}")
            if name in ("action",) and "$" not in args[0] and args[0].lower() not in self.actions:
                raise Unknown(f"{text}: action {args[0]}")
            if name == "playercontrol" and re.match(r"\w+", args[0])[0].lower() not in self.player:
                raise Unknown(f"{text}: control {args[0]}")
            return name
        if name in self.actions:
            return name
        raise Unknown(text)
