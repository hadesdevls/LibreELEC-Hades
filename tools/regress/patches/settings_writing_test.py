#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# settings_writing_test.py <source>: the download of an update says when it writes the file to the drive and checks
# it (1.3.1, NTM-3D: an update "sat at 0.0% left for like a minute" on a slow USB drive before the restart). In the
# source of LibreELEC-settings with the tree's patches (<source>):
#  - hades_update.download() with a fetch that gives every byte at once (no network): writing() is called once, after
#    the bytes came and before the file is flushed, synced and read back, and the file is moved into place whole;
#  - modules/updates.py gives its progress dialog that callback, which shows string 34042;
#  - 34042 in en_gb (untranslated) and es_es, es_ar, es_mx (translated), once each.
# Prints a FAIL line for each failed check, then "SETTINGS-WRITING PASSED|FAILED (<n> failed)"; exit 1 when one failed.
import hashlib
import importlib.util
import os
import sys
import tempfile

sys.dont_write_bytecode = True  # (nothing written into the source under test)
failures = 0


def check(ok, what):
    global failures
    if not ok or os.environ.get('SETTINGS_WRITING_VERBOSE'):
        print(f'{"ok" if ok else "FAIL"}: {what}')
    if not ok:
        failures += 1


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def download_order(src):
    spec = importlib.util.spec_from_file_location('hades_update', os.path.join(src, 'resources/lib/hades_update.py'))
    hu = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(hu)
    data = bytes(range(256)) * 4096  # 1 MiB
    release_file = {'name': 'LibreELEC-Generic.x86_64-test.tar', 'size': len(data),
                    'sha256': hashlib.sha256(data).hexdigest(), 'url': 'https://update.invalid/test.tar'}
    events = []

    def fetch(release_file, got, progress, cancelled, timeout, context):
        rest = data[got.out.tell():]
        got.out.write(rest)
        got.digest.update(rest)
        events.append('fetched')

    real_fsync, real_whole = os.fsync, hu._whole

    def fsync(fd):
        events.append('synced')
        real_fsync(fd)

    def whole(*args):
        events.append('read back')
        return real_whole(*args)

    hu._fetch_rest, hu._whole = fetch, whole
    hu.os.fsync = fsync
    try:
        with tempfile.TemporaryDirectory() as d:
            try:
                path = hu.download(release_file, os.path.join(d, 'temp'), os.path.join(d, 'update'),
                                   writing=lambda: events.append('writing'))
            except TypeError as e:
                return None, f'download() takes no writing callback ({e})'
            with open(path, 'rb') as f:
                kept = f.read() == data
    finally:
        os.fsync = real_fsync
    return events, kept


def main():
    src = sys.argv[1]
    events, kept = download_order(src)
    if events is None:
        check(False, kept)
    else:
        # (the info of the part is written and synced before the first byte is asked for: _write())
        after = events[events.index('fetched'):] if 'fetched' in events else events
        check(events.count('writing') == 1 and after == ['fetched', 'writing', 'synced', 'read back'],
              f'writing() once, after the bytes came and before they are synced and read back (got {events})')
        check(kept is True, 'the file is moved into place whole')

    updates = read(os.path.join(src, 'resources/lib/modules/updates.py'))
    check('removed=removed, retrying=retrying, writing=writing)' in updates and 'oe._(34042)' in updates,
          'the download dialog of the update channel says when it writes and checks the file (34042)')
    for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        po = read(os.path.join(src, f'resources/language/resource.language.{lang}/strings.po'))
        at = po.find('msgctxt "#34042"\nmsgid "Writing the update to the drive and checking it.')
        lines = po[at:].split('\n')[:3] if at >= 0 else []
        translated = len(lines) == 3 and lines[2].startswith('msgstr "') and lines[2] != 'msgstr ""'
        check(at >= 0 and po.count('msgctxt "#34042"') == 1 and translated == (lang != 'en_gb'),
              f'34042 in {lang}, once, {"untranslated" if lang == "en_gb" else "translated"}')
    print(f'SETTINGS-WRITING {"FAILED" if failures else "PASSED"} ({failures} failed)')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
