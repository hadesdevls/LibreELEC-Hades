#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026-present Hades

"""jar-of-classes.py <folder> <output> <YYYY-MM-DD> <highest class file version> <which>

Write a jar with the class files of a folder, so that two builds of the same classes give the same
bytes, on any build host:

- every entry has the given date, at 00:00:00;
- META-INF/ and META-INF/MANIFEST.MF are first, and the others follow by name, folders included;
- every file is stored uncompressed (ZIP_STORED), so that the bytes do not depend on the version of
  zlib that would compress them; the image's file system compresses the jar anyway;
- their attributes are Unix ones: 0644 for a file and 0755 for a folder, no extra fields, no
  comments.

<which> says which classes go in. libbluray's own build.xml makes two jars of its classes, with the
same rules as here:

- bdj: all but java/awt and sun;
- awt: only java/awt and sun, without the two classes that are there only to compile the others
  (sun/awt/CausedFocusEvent and java/awt/event/FocusEvent, and their inner classes);
- module: all of them, and no manifest (the module of hades-bdj).

Only class files are expected in the folder. Every one of them is checked to be of a version up to
the given one (52 is Java 8, 65 Java 21, 71 Java 27). Before the jar is kept, it is read back and
compared with the files, entry by entry.
"""

import os
import sys
import zipfile

BUILD_ONLY = ("sun/awt/CausedFocusEvent", "java/awt/event/FocusEvent")


def wanted(name, which):
    if which == "module":
        return True
    platform = name.startswith(("java/awt/", "sun/"))
    if which == "bdj":
        return not platform
    return platform and not name.startswith(BUILD_ONLY)


def main():
    if len(sys.argv) != 6 or sys.argv[5] not in ("bdj", "awt", "module"):
        sys.exit(__doc__.strip().splitlines()[0])
    src, dst, date, highest, which = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5]
    year, month, day = (int(part) for part in date.split("-"))
    stamp = (year, month, day, 0, 0, 0)

    contents, versions = {}, {}
    for folder, _, files in os.walk(src):
        for file in files:
            path = os.path.join(folder, file)
            name = os.path.relpath(path, src).replace(os.sep, "/")
            if not name.endswith(".class"):
                sys.exit(f"{path}: not a class file")
            if not wanted(name, which):
                continue
            with open(path, "rb") as f:
                data = f.read()
            if len(data) < 8 or data[:4] != b"\xca\xfe\xba\xbe":
                sys.exit(f"{path}: not a class file")
            version = int.from_bytes(data[6:8], "big")
            if version > highest:
                sys.exit(f"{path}: a class file of version {version}, newer than {highest}")
            versions[version] = versions.get(version, 0) + 1
            contents[name] = data
    if not contents:
        sys.exit(f"{src}: no class files")

    for name in list(contents):
        parts = name.split("/")[:-1]
        for n in range(1, len(parts) + 1):
            contents["/".join(parts[:n]) + "/"] = b""
    names = sorted(contents)
    if which != "module":
        contents["META-INF/"] = b""
        contents["META-INF/MANIFEST.MF"] = b"Manifest-Version: 1.0\r\n\r\n"
        names = ["META-INF/", "META-INF/MANIFEST.MF"] + names

    tmp = dst + ".tmp"
    with zipfile.ZipFile(tmp, "w", compression=zipfile.ZIP_STORED) as zout:
        for name in names:
            out = zipfile.ZipInfo(name, date_time=stamp)
            out.create_system = 3  # Unix, for the permissions below
            out.compress_type = zipfile.ZIP_STORED
            out.external_attr = ((0o40755 << 16) | 0x10) if name.endswith("/") else (0o100644 << 16)
            zout.writestr(out, contents[name])

    with zipfile.ZipFile(tmp) as check:
        if check.testzip() is not None:
            sys.exit(f"{tmp}: written damaged")
        if check.namelist() != names:
            sys.exit(f"{tmp}: not the entries of {src}")
        for name in names:
            if check.read(name) != contents[name]:
                sys.exit(f"{tmp}: {name} differs from {src}")
    os.replace(tmp, dst)
    print(f"{os.path.basename(dst)}: {len(names)} entries, class file versions "
          + ", ".join(f"{v} ({n})" for v, n in sorted(versions.items())))


if __name__ == "__main__":
    main()
