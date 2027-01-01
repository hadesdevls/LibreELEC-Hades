# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Match the checks affected by an omitted settings patch against its complete sibling run."""

from pathlib import Path
import re
import sys


# Keep these independent of the log being checked. A new assertion on the
# affected path needs an explicit decision here when its patch is left out.
CLIENT = (
    "update_policy: the policy without its signature: not taken, said so, the trust as it was",
    "update_policy: the signature without its policy: not taken, said so, the trust as it was",
    "list: the list without its signature, not \"none published\"",
    "list: the signature without its list, not \"none published\"",
    "list: its serial kept with the SHA-256 of its bytes",
    "list: another list with the serial of the one taken, not taken",
    "list: a serial kept without its SHA-256 (by a client of before): the list taken, and its SHA-256 kept now",
    "list: a newer list whose serial cannot be kept, not used",
    "list: the serial kept as it was",
    "serial: a manifest taken, and the same bytes again",
    "serial: another manifest with the serial taken is refused",
    "serial: a newer serial is taken",
    "serial: refused also when a restore took state.json back",
    "serial: one kept without its SHA-256 gets it from the next manifest",
    "trust folder: a link in its place, the policy behind it not read",
    "trust folder: a link in its place, no trust taken from it",
    "trust folder: a link in its place, the serial behind it not read",
    "trust folder: a link in its place, nothing kept through it",
    "trust folder: a link in its place, no hold written through it",
    "trust folder: what the link points at as it was",
    "trust folder: a file in its place is not read",
)
UNKEPT = (
    "policy not kept: nothing taken from the channel by itself, and nothing on the screen",
    "policy not kept: Available Versions says why, and offers none",
)
NOTES = (
    "phone: and what is new in it, as its signed manifest says",
    "phone: then it waits for the next start",
)
LOCALES = ("en_gb", "es_es", "es_ar", "es_mx")
UI = tuple(f"{lang}: the strings of the update channel of 2.0, once each" for lang in LOCALES)
RESTORE = tuple(f"{lang}: the strings of undoing a restore, once each" for lang in LOCALES) + (
    "the client has the copy before a restore",
    "the copy before a restore keeps the state of the updates, not the thumbnails",
    "a copy of the settings of before is kept",
    "what it came to is kept for Kodi, outside what the restore removes",
    "docker: the client leaves its data out",
    "System > Backup: Undo the last restore, after Restore",
)
KEPT = (
    "the restore puts the settings of the copy in place",
    "and restarts, its copy taken away",
    "the key slot is as it was",
)


def need(ok, reason):
    if not ok:
        raise ValueError(reason)


def lines(path, status):
    text = path.read_bytes().decode("utf-8")
    rows = text.splitlines()
    need(rows and text.endswith("\n"), "missing or truncated log")
    need(re.fullmatch(rf"== exit {status} after [0-9]+ s", rows[-1]), "unexpected exit")
    need(not any(row.startswith(("== exit", "Traceback ", "REGRESS-")) or "Sanitizer" in row
                 or "runtime error:" in row for row in rows[:-1]), "interrupted test or repeated result")
    return rows[:-1]


def check(path):
    group, variant = path.stem.split("-")
    totals = {"client": 219, "ui": 122, "restore": 73}
    need(group in totals and path.suffix == ".log", "unknown test")
    good = lines(path.with_name(group + "-with.log"), 0)
    names = [row[4:] for row in good if row.startswith("ok: ")]
    need(good[-1:] == ["ALL PASSED"] and len(names) == len(set(names)) == totals[group]
         and not any(row.startswith("FAIL") for row in good), "incomplete reference run")
    cause = None
    if group == "client" and variant == "alone":
        # (3.1: the version before and the newest app, whose patches are made on top of the one left out)
        order, missing = [name for name in names if not name.startswith(("back: ", "app: "))], CLIENT
    elif group == "ui" and variant == "alone":
        order, missing = names, UNKEPT
    elif group == "ui" and variant == "notes":
        order, missing = names, NOTES
    elif group == "restore" and variant == "alone":
        missing = RESTORE[8:9]
        order = [name for name in names if name in missing or not name.startswith("docker: ")]
    elif variant != "without":
        raise ValueError("unknown omission")
    elif group == "client":
        cause = "missing roots field"
        order = missing = ("channel: root keys of the image read from roots/",)
    elif group == "ui":
        cause = "missing BackupBeforeUpdate setting"
        order = missing = UI + ("setting: on by default",)
    else:
        order = RESTORE[:6] + KEPT[:2] + RESTORE[6:8] + KEPT[2:] + RESTORE[8:]
        missing = RESTORE
    need(set(missing) <= set(order) <= set(names), "missing named assertion in reference")
    actual = lines(path, 1)
    need(actual[-1:] == [f"FAILED: {len(missing)} checks"], "wrong failure summary")
    if cause:
        need(actual[-2:-1] == [f"FAIL: {order[-1]}: {cause}"], "unexpected reason")
    # backup-restore also prints progress messages between assertions.
    results = [line for line in actual[:-1] if group != "restore"
               or line.startswith(("ok", "FAIL", "ALL PASSED", "ERROR"))]
    need(len(results) == len(order), "missing or repeated assertion")
    for label, line in zip(order, results):
        if label in missing:
            need(line.startswith(f"FAIL: {label}: "), f"expected failure of {label}")
        else:
            need(line == f"ok: {label}", f"expected success of {label}")
    return len(missing)


if __name__ == "__main__":
    try:
        count = check(Path(sys.argv[1]))
    except (OSError, ValueError, IndexError) as exc:
        sys.exit(f"FAILED {exc}")
    print(f"PASSED {count} expected failures, exit 1")
