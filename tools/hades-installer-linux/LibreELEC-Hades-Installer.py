#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
# This file is part of LibreELEC Hades.

'''LibreELEC Hades installer for Linux: writes an image of LibreELEC Hades to a USB drive or a memory card, updates
LibreELEC Hades on a drive with the update file of a release (.tar), keeping its settings, and downloads a release.

  sudo python3 LibreELEC-Hades-Installer.py write  [IMAGE] [--to DEVICE] [--diagnostics] [--secure-boot]
  sudo python3 LibreELEC-Hades-Installer.py update [FILE.tar] [--to DEVICE] [--secure-boot]
       python3 LibreELEC-Hades-Installer.py download [--version VERSION] [--update-file] [--folder FOLDER] [--list]
       python3 LibreELEC-Hades-Installer.py verify FILE
       python3 LibreELEC-Hades-Installer.py list
       python3 LibreELEC-Hades-Installer.py --selftest FOLDER
       python3 LibreELEC-Hades-Installer.py --drive-secret DISK.img --efivars FOLDER   (tests: see command_drive_secret)
       python3 LibreELEC-Hades-Installer.py write [IMAGE] --to-file DISK.img [--efivars FOLDER] [--secure-boot]
                                                                                       (tests: see write_to_file)

Every command takes --language LANGUAGE: en, es, de, fr, it, pt_br, pt_pt, nl, pl, ru, tr, zh_cn, zh_tw, ja or ko (a
locale such as pt_BR.UTF-8 too). Without it the program speaks the language of the system, as gettext reads it
(LANGUAGE, unless the locale is C; then LC_ALL, LC_MESSAGES, LANG), and English where it has no translation of a text.
What it did is written to LibreELEC-Hades-Installer.log, next to the program (in the current folder where it cannot
write there): what it was asked, the file and the drive, and how it ended.

Only Python 3.8 or newer and its standard library; the programs mount, umount and (for an update) the file systems
ext4, vfat and squashfs of the kernel; and, for --secure-boot of write, the program openssl of the system, which makes
the key (without it, that option says so and nothing is written; everything else works). Nothing runs in the
background and nothing is installed: the program does what it is asked, says it, and ends. It goes to the network
only for "download", and only to the release page of LibreELEC Hades on GitHub (over HTTPS, following redirects only
to GitHub's hosts of the files of a release; through the HTTPS proxy that the environment names, https_proxy, when it
names one).

What it checks:
  - an image or an update file against the signed list of its release (SHA256SUMS and SHA256SUMS.sig next to it, as
    every release since 1.2.3 has them), or against the signed list of releases (hades-releases.json and its .sig) or
    the signed manifest (hades-manifest.json and its .sig) that "download" keeps next to what it downloads. The
    signatures are Ed25519 (RFC 8032), checked with the public keys of LibreELEC Hades written below, the same that
    the system and the installer for Windows have, or with those of the signed policy of the root keys
    (hades-policy.json), when one is there and a root key below signs it. Something that nothing signed vouches for is
    written only after a question that needs a word typed. A release that LibreELEC Hades has withdrawn (its signed
    list says so) is not written;
  - the drive: only a USB drive or a memory card is written. Never the disk that this Linux system runs from (any
    disk that holds a mounted file system, a swap or a device of the system, other than a drive mounted under /media,
    /run/media, /mnt or /var/media, which is unmounted first), never the disk of the image or of this program, never a disk inside
    the PC (an image written as it is to an internal disk hides that disk from itself at the start: the installer for
    Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, installs to an internal disk). The drive is
    opened exclusively (the kernel refuses it when anything still uses it), its name has to be typed, the first MiB is
    written last (a write cut short leaves no partition table), and everything written is read back and compared.
    Each drive gets identifiers of its own: the serial number of its boot partition, the UUID of its storage and the
    GUIDs of its partition table, put also where the boot menus name them, so that two drives written with the same
    image are never taken one for the other when the PC starts;
  - an update: the file is copied to the storage of LibreELEC Hades on the drive (.update), where the system
    installs it at its next start, as it does with one put there over the network. The proof that the system needs to
    install it by itself (the signed manifest or list of releases that names the file) is copied next to it; without
    one, LibreELEC Hades asks on its screen before it installs it (and does not install it with Secure Boot);
  - Secure Boot (--secure-boot), as the installer for Windows does it: write makes a key of this PC (RSA 2048, by
    openssl, to its output: never to a file) and keeps it only in the key slot of the storage of the drive, makes its
    certificate (HADES-SB.CER on the drive), signs GRUB and the kernel with it (Authenticode, the bytes that sbsign
    writes) and makes shim the boot loader, all as changes of what is written; once the drive is written and read back,
    it asks shim to offer the key at the first start (MokNew, MokAuth and MokTimeout of shim, through efivarfs) and
    gives the drive a secret of this PC (its place in /.hades-secureboot/drive, then its entry in HadesDrives), as the
    kernel of LibreELEC Hades does. It writes no other EFI variable, and takes the immutable flag that efivarfs gives
    them off those only, for the write, and puts it back. update --secure-boot checks that the key in the slot of the
    drive is the one of its certificate, requires the signed proof, and gives the drive the secret of this PC; it does
    not turn Secure Boot on (the installer for Windows does that by writing the system partition again; here only
    write does).
'''

import array
import base64
import binascii
import calendar
import errno
import fcntl
import gzip
import hashlib
import http.client
import json
import math
import os
import re
import shutil
import socket
import ssl
import stat
import struct
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
import unicodedata
import uuid

PROGRAM_VERSION = '2.0'

# ------------------------------------------------------------------------------------------------------- language
# Every text that a person reads is written in English here, and that English is the key of its translation in TEXTS
# (at the end of this file), which tools/hades-installer/texts.py writes from the catalogs of both installers
# (tools/hades-installer/texts/*.po). A text with no translation, or whose translation was made from another English
# text, is said in English: it is never left out. A sentence is never made of pieces: what goes into it goes in by its
# markers ({0}, {1}...: F), and a number with a noun takes the plural forms of the language (P).

LANGUAGES = ('en', 'es', 'de', 'fr', 'it', 'pt_br', 'pt_pt', 'nl', 'pl', 'ru', 'tr', 'zh_cn', 'zh_tw', 'ja', 'ko')
NAMES = ('English', 'Español', 'Deutsch', 'Français', 'Italiano', 'Português (Brasil)', 'Português (Portugal)',
         'Nederlands', 'Polski', 'Русский', 'Türkçe', '简体中文', '繁體中文', '日本語', '한국어')
COMMA = ('es', 'de', 'fr', 'it', 'pt_br', 'pt_pt', 'nl', 'pl', 'ru', 'tr')   # the languages that write a decimal comma
LANGUAGE = 'en'


def T(en):
    '''The text in the language of the person.'''
    form = TEXTS.get(LANGUAGE, {}).get(en) if LANGUAGE != 'en' else None
    return form if isinstance(form, str) and form else en


def F(en, *args):
    '''A text with what goes into it by its markers ({0}, {1}...).'''
    return fill(T(en), *args, english=en)


def P(count, one, other, *more):
    '''A text with a number in it, {0}, in the plural form that the number takes in the language; more: what goes into
    {1}, {2}...'''
    english = one if count == 1 else other
    forms = TEXTS.get(LANGUAGE, {}).get((one, other)) if LANGUAGE != 'en' else None
    text = english
    if isinstance(forms, tuple) and len(forms) == plurals(LANGUAGE):
        text = forms[plural(LANGUAGE, count)] or english
    return fill(text, count, *more, english=english)


def fill(text, *args, english=None):
    '''text with args at its markers; a translation whose markers do not fit (which the checks of the catalogs do not let
    through) gives way to the English.'''
    try:
        return text.format(*args)
    except (IndexError, KeyError, ValueError):
        return (english or '{0}').format(*args) if english is not None else ' '.join(str(a) for a in args)


def listed(*items):
    '''The items of a list, each whole, as the language writes a list.'''
    items = [i for i in items if i]
    text = items[0] if items else ''
    for item in items[1:]:
        # Translators: how the language puts two items of a list one after the other (the first may already be a list)
        text = F('{0}, {1}', text, item)
    return text


def plurals(language):
    '''How many plural forms a language has, in the order of its catalog (the Plural-Forms of gettext).'''
    return 1 if language in ('zh_cn', 'zh_tw', 'ja', 'ko') else 3 if language in ('ru', 'pl') else 2


def plural(language, n):
    '''Which plural form a whole number n takes in a language.'''
    n = abs(n)
    if language in ('zh_cn', 'zh_tw', 'ja', 'ko'):
        return 0
    if language in ('fr', 'pt_br'):
        return 1 if n > 1 else 0
    few = n % 10 in (2, 3, 4) and not 12 <= n % 100 <= 14
    if language == 'ru':
        return 0 if n % 10 == 1 and n % 100 != 11 else 1 if few else 2
    if language == 'pl':
        return 0 if n == 1 else 1 if few else 2
    return 0 if n == 1 else 1


def sentences(*texts):
    '''Whole sentences one after the other (an empty one is left out), with a space between them but for the languages
    that write none.'''
    return ('' if LANGUAGE in ('zh_cn', 'zh_tw', 'ja') else ' ').join(t for t in texts if t)


def number(x, decimals=1):
    '''x with its decimals, with the decimal comma of the languages that write one.'''
    text = f'{x:.{decimals}f}'
    return text.replace('.', ',') if LANGUAGE in COMMA else text


def language_of(value):
    '''The language of a locale (pt_BR.UTF-8, zh_TW, de_DE@euro, es) or of a name of the list, or None.'''
    v = value.split('.')[0].split('@')[0].replace('-', '_').lower()
    if v in LANGUAGES:
        return v
    head = v.split('_')[0]
    if head == 'pt':
        return 'pt_br' if v == 'pt_br' else 'pt_pt'
    if head == 'zh':
        return 'zh_tw' if v in ('zh_tw', 'zh_hk', 'zh_mo') or 'hant' in v else 'zh_cn'
    return head if head in LANGUAGES else None


def set_language(choice=None):
    '''The language: the one asked for (--language), else that of the environment as gettext reads it (LANGUAGE, a list,
    unless the locale is C; then LC_ALL, LC_MESSAGES, LANG), else English.'''
    global LANGUAGE
    if choice:
        found = language_of(choice)
        if found is None:
            raise Stop(F('--language: one of {0}, not {1}', ', '.join(LANGUAGES), choice))
        LANGUAGE = found
        return
    locale = next((os.environ[n] for n in ('LC_ALL', 'LC_MESSAGES', 'LANG') if os.environ.get(n)), '')
    wanted = [] if locale in ('', 'C', 'POSIX') or locale.startswith('C.') else os.environ.get('LANGUAGE', '').split(':')
    for value in wanted + [locale]:
        found = language_of(value) if value else None
        if found:
            LANGUAGE = found
            return
    LANGUAGE = 'en'


class Stop(Exception):
    '''Something that ends what was asked, with what the person is told (already in their language).'''


def say(text=''):
    print(text, flush=True)


# The log, as the installer for Windows keeps it (Model.cs, Log): LibreELEC-Hades-Installer.log next to this program, or
# in the current folder where it cannot be written there; a line, with the time, for each thing done to a drive, each
# download and each check of a file (verify: the reasons of what it found), in English (it is for a report). Run by root
# for someone (sudo), a log that root makes is theirs. A name there that is a link, or a file that is not a plain one
# with one name, is not written: root would write where it leads.
LOG_NAME = 'LibreELEC-Hades-Installer.log'
_LOG = []
_LOG_PATH = []


def log_open(folders=None):
    '''Opens the log in the first of folders (None: the folder of this program, then the current one) where it can be:
    its path, or None.'''
    for folder in folders or (os.path.dirname(os.path.abspath(__file__)), os.getcwd()):
        path = os.path.join(folder, LOG_NAME)
        try:
            fd = os.open(path, os.O_WRONLY | os.O_APPEND | os.O_CREAT | os.O_NOFOLLOW | os.O_CLOEXEC, 0o644)
        except OSError:
            continue
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode) or st.st_nlink != 1:
            os.close(fd)
            continue
        user, group = os.environ.get('SUDO_UID', ''), os.environ.get('SUDO_GID', '')
        if os.geteuid() == 0 and st.st_uid == 0 and st.st_size == 0 and user.isdigit() and group.isdigit():
            try:
                os.fchown(fd, int(user), int(group))
            except OSError:
                pass
        for old in _LOG:
            os.close(old)
        _LOG[:], _LOG_PATH[:] = [fd], [path]
        return path
    return None


def log(text):
    '''A line in the log, with the time (nothing where no log is open).'''
    if _LOG:
        try:
            os.write(_LOG[0], (time.strftime('%Y-%m-%d %H:%M:%S') + '  ' + text + '\n').encode('utf-8', 'replace'))
        except OSError:
            pass


def log_says_why():
    '''That the log says why something cannot be done (the reason, in English, went there), in the language of the
    person; empty where no log is open.'''
    # Translators: {0} is the path of the log of the installer (a file LibreELEC-Hades-Installer.log)
    return F('The log, {0}, says why.', _LOG_PATH[0]) if _LOG and _LOG_PATH else ''


def ask(prompt):
    try:
        return input(prompt).strip()
    except EOFError:
        return ''


def plain(word):
    '''A word as it is compared with what the person types: without case, accents or extra spaces (a keyboard without
    them can type it).'''
    text = ''.join(c for c in unicodedata.normalize('NFKD', word.casefold()) if not unicodedata.combining(c))
    return ' '.join(text.split())


def ask_word(text, words):
    '''Whether the person types one of words (case and accents do not matter) after text.'''
    say(text)
    answer = plain(ask('> '))
    return answer != '' and answer in [plain(w) for w in words]


def ask_yes(text):
    '''Whether the person answers yes: yes or y, or the word of the language for it, or its first letter.'''
    # Translators: the word for yes that the person can type to answer, in small letters (one word)
    word = T('yes')
    return ask_word(text, ('yes', 'y', word, word[:1]))


def human(n):
    '''n bytes as a person reads them (decimal units, as drives are sold), with the decimal comma and the units of the
    language.'''
    if n >= 10 ** 12:
        return F('{0} TB', number(n / 10 ** 12))
    if n >= 10 ** 9:
        return F('{0} GB', number(n / 10 ** 9))
    if n >= 10 ** 6:
        return F('{0} MB', number(n / 10 ** 6))
    return F('{0} B', n)


# ------------------------------------------------------------------------------------------------------- Ed25519
# The verification of RFC 8032, section 5.1.7, written out with Python's integers as the reference code of its
# section 6 does: the same arithmetic as the installer for Windows (Signature.cs). It is not constant time, which a
# check of public data does not need.

_P = 2 ** 255 - 19
_L = 2 ** 252 + 27742317777372353535851937790883648493
_D = -121665 * pow(121666, _P - 2, _P) % _P
_SQRT_M1 = pow(2, (_P - 1) // 4, _P)


def _recover_x(y, sign):
    if y >= _P:
        return None
    x2 = (y * y - 1) * pow(_D * y * y + 1, _P - 2, _P) % _P
    if x2 == 0:
        return None if sign else 0
    x = pow(x2, (_P + 3) // 8, _P)
    if (x * x - x2) % _P:
        x = x * _SQRT_M1 % _P
    if (x * x - x2) % _P:
        return None
    if (x & 1) != sign:
        x = _P - x
    return x


def _point(y, sign):
    x = _recover_x(y, sign)
    return None if x is None else (x, y, 1, x * y % _P)


_B = _point(4 * pow(5, _P - 2, _P) % _P, 0)


def _decode(b):
    n = int.from_bytes(b, 'little')
    return _point(n & ((1 << 255) - 1), n >> 255)


def _add(p, q):
    a = (p[1] - p[0]) * (q[1] - q[0]) % _P
    b = (p[1] + p[0]) * (q[1] + q[0]) % _P
    c = 2 * p[3] * q[3] * _D % _P
    d = 2 * p[2] * q[2] % _P
    e, f, g, h = b - a, d - c, d + c, b + a
    return (e * f % _P, g * h % _P, f * g % _P, e * h % _P)


def _multiply(s, p):
    q = (0, 1, 1, 0)
    while s > 0:
        if s & 1:
            q = _add(q, p)
        p = _add(p, p)
        s >>= 1
    return q


def _same(p, q):
    return (p[0] * q[2] - q[0] * p[2]) % _P == 0 and (p[1] * q[2] - q[1] * p[2]) % _P == 0


def _hash_mod_l(*parts):
    return int.from_bytes(hashlib.sha512(b''.join(parts)).digest(), 'little') % _L


def ed25519_verify(key, message, signature):
    '''Whether the 64 bytes of signature are those of message by the key of those 32 bytes: [S]B = R + [k]A, with
    k = SHA-512(R || A || message) modulo L, S below L, and R and A points of the curve.'''
    if not isinstance(key, bytes) or not isinstance(signature, bytes) or len(key) != 32 or len(signature) != 64:
        return False
    a = _decode(key)
    r = _decode(signature[:32])
    if a is None or r is None:
        return False
    s = int.from_bytes(signature[32:], 'little')
    if s >= _L:
        return False
    k = _hash_mod_l(signature[:32], key, message)
    return _same(_multiply(s, _B), _add(r, _multiply(k, a)))


# ------------------------------------------------------------------------------------------------------- keys

# The public keys of LibreELEC Hades, as the update channel of the system has them
# (packages/sysutils/hades-update-channel): release key 1, the one in use (id 444378a0ca23e565), release key 2, kept
# apart for when the first has to be replaced (id da5e1e82124a210e), and root key 1, kept off line, which signs only the
# policy that may change the release keys and withdraw releases.
RELEASE_KEYS = ('xNiCz47zKLov6jSe9VicYhfNCA/v+rPBjEAzQsnwcww=', 'XPICry2F28eC7zSIT5rfVPhSCjBTBUE7Zeb0jnu9qzs=')
ROOT_KEYS = ('oH07oeTu4PCafAxC1Z2rc3T6QYyeR1Zz4LcRn9U2EgY=',)


def key_id(raw):
    '''The id that a signature file gives its key: the first 8 bytes of the SHA-256 of the key, in hexadecimal.'''
    return hashlib.sha256(raw).hexdigest()[:16]


def key_map(texts):
    keys = {}
    for text in texts:
        raw = base64.b64decode(text, validate=True)
        keys[key_id(raw)] = raw
    return keys


class Trust:
    '''The keys that may sign what a release publishes, the floor (the lowest release serial that may be installed)
    and the release serials revoked: those of a policy signed by a root key, or the keys written above.'''

    def __init__(self, keys, floor=0, revoked=frozenset(), policy=None):
        self.keys, self.floor, self.revoked, self.policy = keys, floor, revoked, policy

    def withdrawn(self, serial):
        return serial < self.floor or serial in self.revoked


def pinned_trust():
    return Trust(key_map(RELEASE_KEYS))


# ------------------------------------------------------------------------------------------------------- SHA256SUMS
# Each release since 1.2.3 has SHA256SUMS signed with a release key (SHA256SUMS.sig): what is signed is
# SUMS_LABEL and then SHA256SUMS, byte for byte, so that a signature of the list can never be taken for one of a
# manifest of the update channel, nor the other way round. The same check as the installer for Windows (Release.Check).

SUMS_LABEL = b'hades-sha256sums-1\n'
SUMS_FORMAT = 'hades-sha256sums-signature-1'
SUMS_NAME, SUMS_SIGNATURE_NAME = 'SHA256SUMS', 'SHA256SUMS.sig'
SUMS_MAX, SIGNATURE_MAX = 1 << 20, 4096
# (the names that a browser gives a second download of a file with the same name: "SHA256SUMS (1)" or "SHA256SUMS(1)",
# and "SHA256SUMS (1).sig"; an old list or signature of another release can be left in the folder of the downloads
# under the plain name, and the new ones then get these)
OTHER_SUMS = re.compile(r'SHA256SUMS ?\([0-9]{1,3}\)', re.IGNORECASE)
OTHER_SIGNATURE = re.compile(r'SHA256SUMS ?\([0-9]{1,3}\)\.sig', re.IGNORECASE)
OTHER_MAX = 8
SUMS_SIGNATURE_FILE = re.compile(
    r'\{\s*"format"\s*:\s*"' + SUMS_FORMAT + r'"\s*,\s*"key"\s*:\s*"([0-9a-f]{16})"\s*,\s*"signature"\s*:\s*'
    r'"([A-Za-z0-9+/]{86}==)"\s*\}\s*')
SUMS_LINE = re.compile(r'([0-9a-f]{64}) [ *](.+)')

VERIFIED, NOT_SIGNED, NO_MATCH = 'verified', 'not-signed', 'no-match'


class Origin:
    '''What the check of a file against the signed list of its release found: result (VERIFIED, NOT_SIGNED: nothing
    signed says anything of it, NO_MATCH: something signed is there and does not hold), what (Listed, NoSignature,
    NoList, NotListed, NotASignature, OtherKey, Changed, OtherHash, Unreadable), the key that signed (1, 2, ...), the
    name that the list gives the file, why (in English, for the tests and the log: the person reads origin_text), the
    list and signature that verified when they are copies of a second download, and whether there were other copies.'''

    def __init__(self, result, what, why, key=0, line=''):
        self.result, self.what, self.why, self.key, self.line = result, what, why, key, line
        self.files, self.other_copies = '', False


def origin_text(o):
    '''What the check of a file against SHA256SUMS found (o, an Origin that did not verify it), as the person is told it: a
    whole sentence for each kind of finding, in their language, as the installer for Windows says it (OriginWhat in
    Window.cs), of "this file" (here it is an update file too). The reason itself, in English (why), is for the log.'''
    texts = {'NoSignature': T('There is no SHA256SUMS.sig next to this file.'),
             'NoList': T('There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.'),
             'NotListed': T('The signed SHA256SUMS next to this file does not list it.'),
             'NotASignature': T('SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the '
                                'release again.'),
             'OtherKey': T('SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the '
                           'release again.'),
             'Changed': T("SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them "
                          "was changed. Put the two of this file's release next to it (download them again, into a "
                          "folder of their own) and run the command again."),
             'OtherHash': T('The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download '
                            'it again.')}
    text = texts.get(o.what) or T('SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.')
    if o.other_copies:
        text = sentences(text, T('The other copies of them there (such as SHA256SUMS (1)) are not of this file either.'))
    return text


def _read_at_most(path, limit):
    with open(path, 'rb') as f:
        data = f.read(limit + 1)
    return None if len(data) > limit else data


def _copy_names(folder, plain, copy):
    names = [plain] if os.path.isfile(os.path.join(folder, plain)) else []
    copies = sorted(n for n in os.listdir(folder) if copy.fullmatch(n) and os.path.isfile(os.path.join(folder, n)))
    return names + copies[:OTHER_MAX]


def _check_pair(name, file_hash, keys, sig_path, sums_path):
    sig_name, sums_name = os.path.basename(sig_path), os.path.basename(sums_path)
    try:
        if not os.path.isfile(sig_path):
            return Origin(NOT_SIGNED, 'NoSignature', f'there is no {sig_name} next to the file')
        if not os.path.isfile(sums_path):
            return Origin(NOT_SIGNED, 'NoList', f'there is {sig_name} but no {sums_name} next to the file')
        sig = _read_at_most(sig_path, SIGNATURE_MAX)
        m = SUMS_SIGNATURE_FILE.fullmatch(sig.decode('ascii', 'replace')) if sig is not None else None
        if m is None:
            return Origin(NO_MATCH, 'NotASignature', f'{sig_name} is not a signature of a list of LibreELEC Hades')
        key = next((i for i, k in enumerate(keys) if key_id(k) == m.group(1)), -1)
        if key < 0:
            return Origin(NO_MATCH, 'OtherKey', f'{sig_name} names the key {m.group(1)}, which is not one of LibreELEC '
                                                'Hades')
        sums = _read_at_most(sums_path, SUMS_MAX)
        if sums is None:
            return Origin(NO_MATCH, 'Unreadable', f'{sums_name} is larger than a list of a release')
        if not ed25519_verify(keys[key], SUMS_LABEL + sums, base64.b64decode(m.group(2))):
            return Origin(NO_MATCH, 'Changed', f'the signature in {sig_name} does not hold for {sums_name}: one of the '
                                               'two was changed after it was signed')
        named = None
        for raw in sums.decode('utf-8', 'replace').split('\n'):
            line = SUMS_LINE.fullmatch(raw.rstrip('\r'))
            if not line:
                continue
            if line.group(1) == file_hash:
                return Origin(VERIFIED, 'Listed', f'the signature holds for key {key + 1} ({m.group(1)}), and '
                                                  f'{sums_name} lists the file as {line.group(2)}', key + 1, line.group(2))
            if line.group(2).lower() == name.lower():
                named = line.group(1)
        if named is not None:
            return Origin(NO_MATCH, 'OtherHash', f'the signed {sums_name} gives {name} another SHA-256 ({named[:16]}...): '
                                                 'the file changed after it was signed')
        return Origin(NOT_SIGNED, 'NotListed', f'the signed {sums_name} next to the file does not list it')
    except (OSError, ValueError) as e:
        return Origin(NO_MATCH, 'Unreadable', f'the files of the signature could not be read: {e}')


def check_sums(path, file_hash, keys):
    '''The file at path (its SHA-256: file_hash) against SHA256SUMS and SHA256SUMS.sig in its folder, with keys (a
    list of raw keys, in their order). When those two do not verify it, the copies of a second download next to it are
    tried too, every list with every signature: a pair whose signature holds and whose list has the SHA-256 of the
    file verifies it. Never raises.'''
    folder = os.path.dirname(os.path.abspath(path))
    name = os.path.basename(path)
    plain = _check_pair(name, file_hash, keys, os.path.join(folder, SUMS_SIGNATURE_NAME), os.path.join(folder, SUMS_NAME))
    if plain.result == VERIFIED:
        return plain
    try:
        signatures = _copy_names(folder, SUMS_SIGNATURE_NAME, OTHER_SIGNATURE)
        lists = _copy_names(folder, SUMS_NAME, OTHER_SUMS)
    except OSError:
        return plain
    copies = False
    for signature in signatures:
        for listed in lists:
            if signature == SUMS_SIGNATURE_NAME and listed == SUMS_NAME:
                continue
            copies = True
            c = _check_pair(name, file_hash, keys, os.path.join(folder, signature), os.path.join(folder, listed))
            if c.result != VERIFIED:
                continue
            c.files = f'{listed}, {signature}'
            c.why += f' ({listed} with {signature}; {SUMS_NAME} with {SUMS_SIGNATURE_NAME}: {plain.why})'
            return c
    plain.other_copies = copies
    return plain


# ------------------------------------------------------------------------------------------------------- the channel
# The formats of the update channel, as the client of the system reads them (hades_update.py of the settings add-on of
# LibreELEC Hades): the same fields, limits and checks.

BASE_URL = 'https://github.com/hadesdevls/LibreELEC-Hades/releases/latest/download/'
CHANNEL = 'stable'
ARCH = 'Generic.x86_64'
MANIFEST_NAME, MANIFEST_PREFIX = 'hades-manifest.json', b'hades-update-manifest-1\n'
MANIFEST_FORMAT, MANIFEST_SIGNATURE_FORMAT = 'hades-update-manifest-1', 'hades-update-signature-1'
POLICY_NAME, POLICY_PREFIX = 'hades-policy.json', b'hades-update-policy-1\n'
POLICY_FORMAT, POLICY_SIGNATURE_FORMAT = 'hades-update-policy-1', 'hades-update-policy-signature-1'
RELEASES_NAME, RELEASES_PREFIX = 'hades-releases.json', b'hades-update-releases-1\n'
RELEASES_FORMAT, RELEASES_SIGNATURE_FORMAT = 'hades-update-releases-1', 'hades-update-releases-signature-1'
MANIFEST_MAX, POLICY_MAX, RELEASES_MAX = 64 * 1024, 64 * 1024, 256 * 1024
RELEASES_COUNT, REVOKED_MAX = 200, 1000
FILE_MAX, IMAGE_MAX = 2 * 1024 ** 3, 4 * 1024 ** 3
TIME_FORMAT = '%Y-%m-%dT%H:%M:%SZ'
FILE_NAME = re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]{0,199}\.tar')
IMAGE_NAME = re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]{0,199}\.img\.gz')
MANIFEST_FIELDS = frozenset(('format', 'channel', 'serial', 'issued', 'expires', 'release'))
RELEASE_FIELDS = frozenset(('version', 'serial', 'min_serial', 'arch', 'notes', 'file'))
FILE_FIELDS = frozenset(('name', 'url', 'size', 'sha256'))
SIGNATURE_FIELDS = frozenset(('format', 'key', 'signature'))
POLICY_FIELDS = frozenset(('format', 'serial', 'issued', 'root_keys', 'release_keys', 'floor', 'revoked'))
POLICY_SIGNATURE_FIELDS = frozenset(('format', 'signatures'))
SIGNATURE_ENTRY_FIELDS = frozenset(('key', 'signature'))
RELEASES_FIELDS = frozenset(('format', 'channel', 'serial', 'issued', 'releases'))
ENTRY_FIELDS = frozenset(('version', 'serial', 'min_serial', 'arch', 'notes', 'file', 'image'))
OPTIONAL = frozenset(('notes',))
ASSET_HOSTS = frozenset(('github.com', 'release-assets.githubusercontent.com', 'objects.githubusercontent.com'))
MAX_REDIRECTS = 4
USER_AGENT = 'LibreELEC-Hades-installer'


class Untrusted(Exception):
    '''Something of the channel that is not taken (in English: what was wrong).'''


class Missing(Exception):
    '''An address that the server says is not there (HTTP 404).'''


class NetError(Exception):
    '''A request that failed (in English).'''


def _object(pairs):
    obj = {}
    for k, v in pairs:
        if k in obj:
            raise ValueError(f'the field {k!r} twice')
        obj[k] = v
    return obj


def _constant(name):
    raise ValueError(f'{name} is not a value of the channel')


def strict_json(data):
    '''The JSON of data (UTF-8, no field twice in an object, no NaN or infinity). Raises ValueError.'''
    try:
        return json.loads(data.decode('utf-8'), object_pairs_hook=_object, parse_constant=_constant)
    except RecursionError:
        raise ValueError('nested deeper than any file of the channel') from None


def fields(obj, names, optional=frozenset(), what='the file'):
    if not isinstance(obj, dict):
        raise ValueError(f'{what} is not an object')
    more, missing = set(obj) - names, names - optional - set(obj)
    if more:
        raise ValueError(f'{what} has fields that it may not have: {sorted(more)}')
    if missing:
        raise ValueError(f'{what} lacks {sorted(missing)}')


def whole(value, low, high):
    return isinstance(value, int) and not isinstance(value, bool) and low <= value <= high


def parse_time(text):
    if not isinstance(text, str):
        raise ValueError('time')
    return calendar.timegm(time.strptime(text, TIME_FORMAT))


def https_url(url):
    if not isinstance(url, str) or len(url) > 2048 or any(c.isspace() or ord(c) < 32 for c in url):
        return False
    parts = urllib.parse.urlsplit(url)
    try:
        parts.port
    except ValueError:
        return False
    return parts.scheme == 'https' and bool(parts.hostname)


def redirect_allowed(current, new):
    '''A redirect is followed only to HTTPS, naming no user, on the host and port of current or to one of GitHub's
    hosts of the files of a release on the HTTPS port.'''
    if not https_url(new):
        return False
    p, c = urllib.parse.urlsplit(new), urllib.parse.urlsplit(current)
    if p.username is not None or p.password is not None:
        return False
    port, current_port = p.port or 443, c.port or 443
    return (p.hostname, port) == (c.hostname, current_port) or (p.hostname in ASSET_HOSTS and port == 443)


def verify_one(data, signature, keys, prefix, signature_format, limit, what):
    '''Raises Untrusted unless signature (a signature file of signature_format) holds for prefix + data by one of keys
    ({key_id: raw}).'''
    if len(data) > limit or len(signature) > SIGNATURE_MAX:
        raise Untrusted(f'a {what} or a signature larger than any that the channel sends')
    try:
        sig = strict_json(signature)
        if not isinstance(sig, dict) or sig.get('format') != signature_format:
            raise ValueError('format')
        fields(sig, SIGNATURE_FIELDS, what='the signature file')
        name, value = sig['key'], base64.b64decode(sig['signature'], validate=True)
        if not isinstance(name, str) or len(value) != 64:
            raise ValueError('fields')
    except (ValueError, KeyError, TypeError, UnicodeDecodeError, binascii.Error) as e:
        raise Untrusted(f'the signature file is not one: {e}') from None
    raw = keys.get(name)
    if raw is None:
        raise Untrusted(f'signed by key {name!r}, which is not one of LibreELEC Hades')
    if not ed25519_verify(raw, prefix + data, value):
        raise Untrusted(f'the signature does not match the {what}')


def _key_list(value, low, high, what):
    if not isinstance(value, list) or not low <= len(value) <= high:
        raise ValueError(f'{what}: from {low} to {high} keys')
    keys = {}
    for text in value:
        if not isinstance(text, str) or len(text) != 44:
            raise ValueError(f'{what}: not an Ed25519 key')
        raw = base64.b64decode(text, validate=True)
        if len(raw) != 32:
            raise ValueError(f'{what}: not an Ed25519 key')
        if key_id(raw) in keys:
            raise ValueError(f'{what}: a key twice')
        keys[key_id(raw)] = raw
    return keys


def parse_policy(data):
    '''(serial, root keys, release keys, floor, revoked) of a policy. Raises Untrusted.'''
    if len(data) > POLICY_MAX:
        raise Untrusted('a policy larger than any that the channel sends')
    try:
        p = strict_json(data)
        if not isinstance(p, dict) or p.get('format') != POLICY_FORMAT:
            raise ValueError('not a policy of this format')
        fields(p, POLICY_FIELDS, what='the policy')
        if not whole(p['serial'], 1, 2 ** 53):
            raise ValueError('serial')
        parse_time(p['issued'])
        roots = _key_list(p['root_keys'], 1, 4, 'root_keys')
        keys = _key_list(p['release_keys'], 1, 8, 'release_keys')
        if set(roots) & set(keys):
            raise ValueError('a key that is a root key and a release key')
        if not whole(p['floor'], 0, 2 ** 53):
            raise ValueError('floor')
        revoked = p['revoked']
        if (not isinstance(revoked, list) or len(revoked) > REVOKED_MAX
                or not all(whole(s, 1, 2 ** 53) for s in revoked) or len(set(revoked)) != len(revoked)):
            raise ValueError('revoked')
    except (ValueError, UnicodeDecodeError, OverflowError, binascii.Error) as e:
        raise Untrusted(f'the policy is not a valid one: {e}') from None
    return p['serial'], roots, keys, p['floor'], frozenset(revoked)


def policy_signers(data, signature, keys):
    '''The key ids of those of keys that sign data in the signature file of a policy.'''
    if len(data) > POLICY_MAX or len(signature) > SIGNATURE_MAX:
        raise Untrusted('a policy or a signature file larger than any that the channel sends')
    try:
        s = strict_json(signature)
        if not isinstance(s, dict) or s.get('format') != POLICY_SIGNATURE_FORMAT:
            raise ValueError('format')
        fields(s, POLICY_SIGNATURE_FIELDS, what='the signature file')
        listed = s['signatures']
        if not isinstance(listed, list) or not 1 <= len(listed) <= 8:
            raise ValueError('from 1 to 8 signatures')
        pairs = {}
        for e in listed:
            fields(e, SIGNATURE_ENTRY_FIELDS, what='a signature')
            value = base64.b64decode(e['signature'], validate=True)
            if not isinstance(e['key'], str) or len(value) != 64 or e['key'] in pairs:
                raise ValueError('a signature')
            pairs[e['key']] = value
    except (ValueError, TypeError, UnicodeDecodeError, binascii.Error) as e:
        raise Untrusted(f'the signature file of the policy is not one: {e}') from None
    return {k for k, v in pairs.items() if k in keys and ed25519_verify(keys[k], POLICY_PREFIX + data, v)}


def accept_policy(data, signature, roots):
    '''The Trust of a policy signed by one of roots (the root keys written above) and by one of its own root keys.
    Raises Untrusted. (This program keeps nothing between runs: it starts from the root keys written in it each time.)'''
    if not policy_signers(data, signature, roots):
        raise Untrusted('the policy is not signed by a root key of LibreELEC Hades')
    serial, own_roots, keys, floor, revoked = parse_policy(data)
    if not policy_signers(data, signature, own_roots):
        raise Untrusted('the policy is not signed by one of its own root keys')
    return Trust(keys, floor, revoked, serial)


def _check_file(f, name, limit, what):
    fields(f, FILE_FIELDS, what=what)
    if not isinstance(f.get('name'), str) or not name.fullmatch(f['name']):
        raise ValueError(f'{what}: name')
    if not https_url(f.get('url')):
        raise ValueError(f'{what}: address')
    if not whole(f.get('size'), 1, limit):
        raise ValueError(f'{what}: size')
    if not isinstance(f.get('sha256'), str) or not re.fullmatch(r'[0-9a-f]{64}', f['sha256']):
        raise ValueError(f'{what}: SHA-256')


def parse_releases(data, channel=CHANNEL):
    '''The list of releases of data, whose signature has been checked. Raises Untrusted.'''
    if len(data) > RELEASES_MAX:
        raise Untrusted('a list of releases larger than any that the channel sends')
    try:
        c = strict_json(data)
        if not isinstance(c, dict) or c.get('format') != RELEASES_FORMAT:
            raise ValueError('not a list of releases of this format')
        fields(c, RELEASES_FIELDS, what='the list of releases')
        if c['channel'] != channel:
            raise ValueError(f'for channel {c["channel"]!r}, not {channel!r}')
        if not whole(c['serial'], 1, 2 ** 53):
            raise ValueError('serial')
        parse_time(c['issued'])
        listed = c['releases']
        if not isinstance(listed, list) or not 1 <= len(listed) <= RELEASES_COUNT:
            raise ValueError(f'from 1 to {RELEASES_COUNT} releases')
        seen, names = set(), set()
        for r in listed:
            fields(r, ENTRY_FIELDS, OPTIONAL, 'a release of the list')
            version, arch = r['version'], r['arch']
            if not isinstance(version, str) or not 0 < len(version) <= 64 or not version.isprintable():
                raise ValueError('version')
            if not isinstance(arch, str) or not 0 < len(arch) <= 64 or not arch.isprintable():
                raise ValueError(f'arch of {version}')
            if not whole(r['serial'], 1, 2 ** 53):
                raise ValueError(f'serial of {version}')
            if not whole(r['min_serial'], 1, r['serial']):
                raise ValueError(f'min_serial of {version} (a whole number, at most the serial of the release)')
            if 'notes' in r and not https_url(r['notes']):
                raise ValueError(f'notes of {version}')
            _check_file(r['file'], FILE_NAME, FILE_MAX, f'the file of {version}')
            _check_file(r['image'], IMAGE_NAME, IMAGE_MAX, f'the image of {version}')
            if (r['serial'], arch) in seen or r['file']['name'] in names or r['image']['name'] in names:
                raise ValueError(f'release {version} twice')
            seen.add((r['serial'], arch))
            names.update((r['file']['name'], r['image']['name']))
    except (ValueError, UnicodeDecodeError, OverflowError) as e:
        raise Untrusted(f'the list of releases is not a valid one: {e}') from None
    return c


def parse_manifest(data, channel=CHANNEL, arch=ARCH):
    '''The fields of a manifest whose signature has been checked. Raises Untrusted.'''
    try:
        m = strict_json(data)
        if not isinstance(m, dict) or m.get('format') != MANIFEST_FORMAT:
            raise ValueError('not a manifest of this format')
        fields(m, MANIFEST_FIELDS, what='the manifest')
        if m['channel'] != channel:
            raise ValueError(f'for channel {m["channel"]!r}, not {channel!r}')
        if not whole(m['serial'], 1, 2 ** 53):
            raise ValueError('serial')
        if parse_time(m['expires']) <= parse_time(m['issued']):
            raise ValueError('expires before it is issued')
        r = m['release']
        fields(r, RELEASE_FIELDS, OPTIONAL, 'its release')
        if r['arch'] != arch:
            raise ValueError(f'for {r["arch"]!r}, not {arch!r}')
        if not isinstance(r['version'], str) or not 0 < len(r['version']) <= 64 or not r['version'].isprintable():
            raise ValueError('version')
        if not whole(r['serial'], 1, 2 ** 53):
            raise ValueError('release serial')
        if not whole(r['min_serial'], 1, r['serial']):
            raise ValueError('min_serial')
        if 'notes' in r and not https_url(r['notes']):
            raise ValueError('notes')
        _check_file(r['file'], FILE_NAME, FILE_MAX, 'its file')
    except (ValueError, UnicodeDecodeError, OverflowError) as e:
        raise Untrusted(f'the manifest is not a valid one: {e}') from None
    return m


def choices(catalog, trust, arch=ARCH):
    '''The releases of catalog that may be installed (of arch, not withdrawn by the policy), newest first.'''
    return sorted((r for r in catalog['releases'] if r['arch'] == arch and not trust.withdrawn(r['serial'])),
                  key=lambda r: -r['serial'])


# ------------------------------------------------------------------------------------------------------- local proofs

def _read_pair(folder, name, limit):
    '''(data, signature) of name and name.sig in folder, or None when either is not there.'''
    try:
        data = _read_at_most(os.path.join(folder, name), limit)
        signature = _read_at_most(os.path.join(folder, name + '.sig'), SIGNATURE_MAX)
    except FileNotFoundError:
        return None
    if data is None or signature is None:
        raise Untrusted(f'{name} or its signature is larger than any that the channel sends')
    return data, signature


def local_trust(folder, roots=None):
    '''(Trust, note) for the files in folder: that of the policy next to them (hades-policy.json and its .sig, which
    "download" keeps) when a root key signs it, else the keys written above. note: what was used, or why a policy there
    was not taken (then nothing next to it is trusted more than the keys written above), as (in English, for the log; in
    the language of the person), or None.'''
    roots = key_map(ROOT_KEYS) if roots is None else roots
    try:
        pair = _read_pair(folder, POLICY_NAME, POLICY_MAX)
        if pair is None:
            return pinned_trust(), None
        t = accept_policy(pair[0], pair[1], roots)
        return t, (f'policy {t.policy} of the root keys (next to it)',
                   # Translators: {0} is the file of the policy (hades-policy.json); {1}, the number of the policy
                   F('{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are '
                     'used.', POLICY_NAME, t.policy))
    except (OSError, Untrusted) as e:
        return pinned_trust(), (f'the policy next to it was not taken: {e}',
                                # Translators: {0} is a signed file next to the file that is checked (hades-manifest.json, hades-releases.json or hades-policy.json)
                                sentences(F('{0} next to this file is not taken: it cannot be read, or it does not hold '
                                            'its signature of LibreELEC Hades.', POLICY_NAME),
                                          T('Only the keys written in this program are used.')))


class Proof:
    '''What vouches for a file: how ('manifest', 'releases' or 'sums'), the release entry (manifest or list), the
    files next to it that say so, and its pair of bytes for an update (to be copied next to it).'''

    def __init__(self, how, entry=None, names=(), pair=None, kind=None):
        self.how, self.entry, self.names, self.pair, self.kind = how, entry, names, pair, kind


def file_proofs(path, file_hash, size, trust):
    '''The signed manifest and list of releases next to the file at path that name a file with its SHA-256 and size:
    [(Proof, problem)] with problem None for one that holds. kind: 'file' (an update file) or 'image'.'''
    folder = os.path.dirname(os.path.abspath(path))
    out = []
    try:
        pair = _read_pair(folder, MANIFEST_NAME, MANIFEST_MAX)
        if pair is not None:
            verify_one(pair[0], pair[1], trust.keys, MANIFEST_PREFIX, MANIFEST_SIGNATURE_FORMAT, MANIFEST_MAX, 'manifest')
            r = parse_manifest(pair[0])['release']
            if r['file']['sha256'] == file_hash and r['file']['size'] == size:
                out.append((Proof('manifest', r, (MANIFEST_NAME, MANIFEST_NAME + '.sig'), pair, 'file'), None))
    except (OSError, Untrusted) as e:
        out.append((Proof('manifest'), str(e)))
    try:
        pair = _read_pair(folder, RELEASES_NAME, RELEASES_MAX)
        if pair is not None:
            verify_one(pair[0], pair[1], trust.keys, RELEASES_PREFIX, RELEASES_SIGNATURE_FORMAT, RELEASES_MAX,
                       'list of releases')
            for r in parse_releases(pair[0])['releases']:
                for kind in ('file', 'image'):
                    if r['arch'] == ARCH and r[kind]['sha256'] == file_hash and r[kind]['size'] == size:
                        out.append((Proof('releases', r, (RELEASES_NAME, RELEASES_NAME + '.sig'), pair, kind), None))
    except (OSError, Untrusted) as e:
        out.append((Proof('releases'), str(e)))
    return out


def sha256_file(path, progress=None):
    digest, n = hashlib.sha256(), 0
    size = os.path.getsize(path)
    with open(path, 'rb') as f:
        for piece in iter(lambda: f.read(4 * 1024 * 1024), b''):
            digest.update(piece)
            n += len(piece)
            if progress:
                progress(n, size)
    return digest.hexdigest(), n


class Vouch:
    '''Everything that was found of a file: sums (Origin), proofs ([(Proof, problem)]), trust note, and the release
    when something signed names it (entry), withdrawn when the policy withdraws that release.'''

    def __init__(self, path, file_hash, size, sums, proofs, trust, note):
        self.path, self.hash, self.size, self.sums, self.proofs, self.trust, self.note = (
            path, file_hash, size, sums, proofs, trust, note)
        good = [p for p, problem in proofs if problem is None]
        self.entry = good[0].entry if good else None
        self.signed = sums.result == VERIFIED or bool(good)
        self.withdrawn = self.entry is not None and trust.withdrawn(self.entry['serial'])
        self.bad = sums.result == NO_MATCH or any(problem for _, problem in proofs)

    def proof_for_update(self):
        '''The proof to copy next to an update file: the manifest when it names it (every system since 1.2 reads it),
        else the list of releases (a system since 2.0 reads it).'''
        good = [p for p, problem in self.proofs if problem is None and p.kind == 'file']
        for how in ('manifest', 'releases'):
            for p in good:
                if p.how == how:
                    return p
        return None


def vouch(path, roots=None, progress=None):
    file_hash, size = sha256_file(path, progress)
    trust, note = local_trust(os.path.dirname(os.path.abspath(path)), roots)
    keys = list(trust.keys.values())
    sums = check_sums(path, file_hash, keys)
    proofs = file_proofs(path, file_hash, size, trust)
    return Vouch(path, file_hash, size, sums, proofs, trust, note)


def vouch_text(v):
    '''What the person is told of a file (in their language), as lines.'''
    lines = []
    if v.sums.result == VERIFIED:
        lines.append(F('Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).', v.sums.line, v.sums.key))
    for p, problem in v.proofs:
        if problem is None:
            name = p.entry[p.kind]['name']
            lines.append(F('Signed by LibreELEC Hades: {0} names it ({1}, {2}).', p.names[0], p.entry["version"], name))
    # (what was found, in a sentence of each kind; the reason itself, in English, goes to the log)
    checked = os.path.basename(v.path)
    if not v.signed:
        log(f'{checked}: SHA256SUMS: {v.sums.result}, {v.sums.what}: {v.sums.why}')
        if v.sums.result == NO_MATCH:
            lines.append(origin_text(v.sums))
        else:
            lines.append(sentences(T('Nothing signed by LibreELEC Hades vouches for this file.'), origin_text(v.sums)))
    for p, problem in v.proofs:
        if problem is not None:
            signed = MANIFEST_NAME if p.how == 'manifest' else RELEASES_NAME
            log(f'{checked}: {signed} next to it is not taken: {problem}')
            # Translators: {0} is a signed file next to the file that is checked (hades-manifest.json, hades-releases.json or hades-policy.json)
            lines.append(F('{0} next to this file is not taken: it cannot be read, or it does not hold its signature of '
                           'LibreELEC Hades.', signed))
    if v.note:
        log(f'{checked}: {v.note[0]}')
        lines.append(v.note[1])
    if v.withdrawn:
        lines.append(F('LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be '
                       'installed (a security problem, most likely). Use a newer one.', v.entry["version"]))
    return lines


# ------------------------------------------------------------------------------------------------------- network

class _Redirects(urllib.request.HTTPRedirectHandler):
    max_redirections = MAX_REDIRECTS

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not redirect_allowed(req.full_url, newurl):
            raise NetError(f'a redirect that is not followed: from {shown(req.full_url)} to {shown(newurl)}')
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def shown(url):
    try:
        parts = urllib.parse.urlsplit(str(url))
        return urllib.parse.urlunsplit((parts.scheme, parts.netloc.rpartition('@')[2], parts.path, '', ''))
    except ValueError:
        return '(an address that cannot be read)'


def https_proxy():
    '''{'https': address} of the HTTPS proxy that the environment names (https_proxy or HTTPS_PROXY, as curl, wget and
    pip take it; no_proxy is honoured by urllib), else {}. Only for HTTPS: nothing goes out in plain HTTP. Through the
    proxy the connection is a tunnel (CONNECT): TLS is checked against GitHub itself, end to end, and what comes is
    checked by signature, size and SHA-256 anyway.'''
    address = urllib.request.getproxies().get('https')
    return {'https': address} if address else {}


def opener():
    '''The opener of every GET: the HTTPS proxy of the environment (https_proxy()), redirects only as redirect_allowed()
    says, and TLS checked with the certificates of the system.'''
    return urllib.request.build_opener(urllib.request.ProxyHandler(https_proxy()), _Redirects(),
                                       urllib.request.HTTPSHandler(context=ssl.create_default_context()))


def http_open(url, headers=None, timeout=30):
    '''A GET of url over HTTPS, with a fixed user agent and nothing else of this PC, through opener(). Raises Missing
    (404) or NetError.'''
    if not https_url(url):
        raise NetError(f'not an HTTPS address: {shown(url)}')
    try:
        return opener().open(urllib.request.Request(url, headers={'User-Agent': USER_AGENT, **(headers or {})}),
                             timeout=timeout)
    except NetError:
        raise
    except urllib.error.HTTPError as e:
        if e.code == 404:
            raise Missing(shown(url)) from None
        raise NetError(f'{shown(url)}: HTTP {e.code} {e.reason}') from None
    except (urllib.error.URLError, http.client.HTTPException, OSError, ValueError) as e:
        raise NetError(f'{shown(url)}: {getattr(e, "reason", e)}') from None


def fetch(url, limit):
    '''The bytes at url, at most limit of them.'''
    data = bytearray()
    with http_open(url) as response:
        while len(data) <= limit:
            try:
                piece = response.read(min(65536, limit + 1 - len(data)))
            except (OSError, http.client.HTTPException) as e:
                raise NetError(f'{shown(url)}: {e}') from None
            if not piece:
                break
            data += piece
    if len(data) > limit:
        raise Untrusted(f'{shown(url)}: more than the {limit} bytes that it may have')
    return bytes(data)


def fetch_pair(base, name, limit):
    return fetch(urllib.parse.urljoin(base, name), limit), fetch(urllib.parse.urljoin(base, name + '.sig'), SIGNATURE_MAX)


def http_range(url, start):
    '''A response for url from byte start (a Range when start > 0) and whether it starts there.'''
    response = http_open(url, {'Range': f'bytes={start}-'} if start else None, timeout=60)
    if start and response.status != 206:
        return response, False
    return response, True


def download_file(url, size, sha256, dest, opener=http_range, progress=None, tries=5):
    '''The file at url into dest, only when it has size bytes and that SHA-256: it comes into dest + ".part" (a part
    left by an earlier run, no larger than size, is continued with a Range), is written to the drive, read back and
    checked, and only then renamed to dest. A connection that is lost is tried again from where it stopped, up to tries
    requests; a file made of pieces that does not match is downloaded once more from its first byte. Raises NetError,
    Missing or Untrusted.'''
    part = dest + '.part'
    whole_again = False
    for attempt in range(tries):
        have = os.path.getsize(part) if os.path.isfile(part) else 0
        if have > size or whole_again:
            os.remove(part)
            have, whole_again = 0, False
        if have < size:
            try:
                response, ranged = opener(url, have)
                with response:
                    mode = 'ab' if ranged and have else 'wb'
                    if not ranged:
                        have = 0
                    with open(part, mode) as f:
                        while have < size:
                            piece = response.read(min(1024 * 1024, size - have))
                            if not piece:
                                break
                            f.write(piece)
                            have += len(piece)
                            if progress:
                                progress(have, size)
                        f.flush()
                        os.fsync(f.fileno())
                        if have == size and response.read(1):
                            f.close()
                            os.remove(part)
                            raise Untrusted(f'{shown(url)}: more than the {size} bytes of the list')
            except (NetError, OSError, http.client.HTTPException) as e:
                if isinstance(e, NetError) and attempt + 1 < tries:
                    time.sleep(min(30, 2 ** attempt))
                    continue
                if isinstance(e, NetError):
                    raise
                raise NetError(f'{shown(url)}: {e}') from None
            if have < size:
                if attempt + 1 < tries:
                    continue
                raise NetError(f'{shown(url)}: the connection ended {size - have} bytes before the end')
        got, n = sha256_file(part)
        if n == size and got == sha256:
            os.replace(part, dest)
            return dest
        whole_again = True
    if os.path.exists(part):
        os.remove(part)
    raise Untrusted(f'{shown(url)}: what came is not the file of the signed list (its SHA-256 differs)')


# ------------------------------------------------------------------------------------------------------- drives

SYS = '/sys'
LINUX_TYPE = '0fc63daf-8483-4772-8e79-3d69d8477de4'
HADES_LABEL = 'LIBREELEC'
# (where a drive that is plugged in is mounted: by the desktop, by hand, and by LibreELEC and CoreELEC)
REMOVABLE_MOUNTS = ('/media/', '/run/media/', '/mnt/', '/var/media/')
SKIPPED = re.compile(r'(loop|ram|zram|dm-|md|sr|nbd|fd|mtdblock|ubiblock)')
SECTOR = 512
HEAD = 1024 * 1024

# The buses of a disk as the person reads them: names that are the same in every language. A disk on another bus (the
# kernel says "other", or nothing) is said without one.
TRANSPORT_NAMES = {'usb': 'USB', 'mmc': 'MMC', 'nvme': 'NVMe', 'sata': 'SATA', 'virtio': 'virtio'}


class Disk:
    def __init__(self, name):
        self.name, self.path = name, '/dev/' + name
        self.size = 0
        self.dev = ''
        self.removable = self.readonly = False
        self.transport = self.mmc_type = ''
        self.model = self.serial = ''
        self.partitions = []    # [Part]
        self.mounts = []        # [(mount point, device)] of the disk and its partitions
        self.system = []        # why it is a disk of this system (texts in English)
        self.keep = []          # what of this program it holds

    def title(self):
        bits = [self.path, human(self.size)]
        if self.model:
            bits.append(self.model)
        if self.serial:
            bits.append(F('serial {0}', self.serial))
        if self.transport in TRANSPORT_NAMES:
            bits.append(TRANSPORT_NAMES[self.transport])
        return listed(*bits)


class Part:
    def __init__(self, name, number, start, size, dev):
        self.name, self.path, self.number, self.start, self.size, self.dev = name, '/dev/' + name, number, start, size, dev


def _read(path, default=''):
    try:
        with open(path, encoding='utf-8', errors='replace') as f:
            return f.read().strip()
    except OSError:
        return default


def _udev(dev):
    '''The properties that udev keeps of a device (its database, read only), {} when there is none.'''
    out = {}
    for line in _read(f'/run/udev/data/b{dev}').splitlines():
        if line.startswith('E:') and '=' in line:
            k, _, v = line[2:].partition('=')
            out[k] = v
    return out


def _disks_of(dev, sys_root=SYS, seen=None):
    '''The names of the disks that hold the block device dev ("major:minor"): its disk when it is a partition, itself
    when it is a disk, and for a device of the device mapper, md or a loop, the disks under it (slaves, and the file of
    a loop).'''
    seen = set() if seen is None else seen
    if dev in seen:
        return set()
    seen.add(dev)
    link = os.path.join(sys_root, 'dev/block', dev)
    try:
        real = os.path.realpath(link)
    except OSError:
        return set()
    if not os.path.exists(real):
        return set()
    if os.path.exists(os.path.join(real, 'partition')):
        parent = os.path.dirname(real)
        if not SKIPPED.match(os.path.basename(parent)):
            return {os.path.basename(parent)}
        # (a partition of a loop or the like: what that stands on)
        return _disks_of(_read(os.path.join(parent, 'dev')), sys_root, seen)
    name = os.path.basename(real)
    out = set()
    slaves = os.path.join(real, 'slaves')
    if os.path.isdir(slaves):
        for s in os.listdir(slaves):
            out |= _disks_of(_read(os.path.join(slaves, s, 'dev')), sys_root, seen)
    backing = _read(os.path.join(real, 'loop', 'backing_file'))
    if backing:
        try:
            out |= _disks_of(_devnum(os.stat(backing).st_dev), sys_root, seen)
        except OSError:
            pass
    if not out and not SKIPPED.match(name):
        out.add(name)
    return out


def _devnum(n):
    return f'{os.major(n)}:{os.minor(n)}'


def _unescape(text):
    return re.sub(r'\\([0-7]{3})', lambda m: chr(int(m.group(1), 8)), text)


def mounts(mountinfo='/proc/self/mountinfo'):
    '''[(device "major:minor" or None, source, mount point, fstype, options)] of every mount.'''
    out = []
    for line in _read(mountinfo).splitlines():
        left, sep, right = line.partition(' - ')
        a, b = left.split(), right.split()
        if not sep or len(a) < 6 or len(b) < 2:
            continue
        major = a[2].split(':')[0]
        out.append((a[2] if major != '0' else None, _unescape(b[1]), _unescape(a[4]), b[0], a[5]))
    return out


def system_uses(sys_root=SYS):
    '''{disk name: [why]} of the disks that this Linux system uses: a mounted file system (any mount point but those
    of REMOVABLE_MOUNTS, which a drive plugged in gets, and which are unmounted before it is written),
    a swap, the disks of a btrfs that is mounted, and what a device mapper, md or loop of these stands on.'''
    uses = {}

    def add(dev, why):
        for d in _disks_of(dev, sys_root):
            uses.setdefault(d, []).append(why)

    for dev, source, point, fstype, opts in mounts():
        devs = {dev} if dev else set()
        if source.startswith('/dev/'):
            try:
                st = os.stat(source)
                if stat.S_ISBLK(st.st_mode):
                    devs.add(_devnum(st.st_rdev))
            except OSError:
                pass
        if not devs:
            continue
        if not point.startswith(REMOVABLE_MOUNTS):
            for d in devs:
                add(d, f'{point} ({fstype})')
    for line in _read('/proc/swaps').splitlines()[1:]:
        path = _unescape(line.split()[0]) if line.split() else ''
        try:
            st = os.stat(path)
            add(_devnum(st.st_rdev if stat.S_ISBLK(st.st_mode) else st.st_dev), f'swap {path}')
        except OSError:
            pass
    btrfs = os.path.join(sys_root, 'fs/btrfs')
    if os.path.isdir(btrfs):
        for fs in os.listdir(btrfs):
            devices = os.path.join(btrfs, fs, 'devices')
            if os.path.isdir(devices):
                for name in os.listdir(devices):
                    add(_read(os.path.join(devices, name, 'dev')), f'btrfs {fs}')
    return uses


def holders_of(path, sys_root=SYS):
    '''The disks that hold the file at path.'''
    try:
        return _disks_of(_devnum(os.stat(path).st_dev), sys_root)
    except OSError:
        return set()


def list_disks(keep_paths=(), sys_root=SYS):
    '''Every disk of this PC (/sys/block, without loops, RAM disks, optical drives and the like), with what it is and
    what of it this system uses. keep_paths: files that this program needs (the image, itself).'''
    uses = system_uses(sys_root)
    keep = {}
    for p in keep_paths:
        for d in holders_of(p, sys_root):
            keep.setdefault(d, []).append(p)
    all_mounts = mounts()
    disks = []
    block = os.path.join(sys_root, 'block')
    for name in sorted(os.listdir(block)):
        if SKIPPED.match(name):
            continue
        base = os.path.join(block, name)
        d = Disk(name)
        d.size = int(_read(os.path.join(base, 'size'), '0') or 0) * SECTOR
        d.dev = _read(os.path.join(base, 'dev'))
        d.removable = _read(os.path.join(base, 'removable')) == '1'
        d.readonly = _read(os.path.join(base, 'ro')) == '1'
        device = os.path.realpath(os.path.join(base, 'device')) if os.path.exists(os.path.join(base, 'device')) else ''
        if '/usb' in device:
            d.transport = 'usb'
        elif name.startswith('mmcblk'):
            d.transport = 'mmc'
        elif name.startswith('nvme'):
            d.transport = 'nvme'
        elif '/ata' in device:
            d.transport = 'sata'
        elif 'virtio' in device:
            d.transport = 'virtio'
        elif device:
            d.transport = 'other'
        info = _udev(d.dev)
        vendor = _read(os.path.join(base, 'device/vendor'))
        model = info.get('ID_MODEL', '').replace('_', ' ') or _read(os.path.join(base, 'device/model'))
        d.model = f'{vendor} {model}'.strip() if vendor and vendor not in model else model
        d.mmc_type = _read(os.path.join(base, 'device/type'))
        d.serial = info.get('ID_SERIAL_SHORT', '') or _read(os.path.join(base, 'device/serial'))
        for entry in sorted(os.listdir(base)):
            pbase = os.path.join(base, entry)
            if os.path.isfile(os.path.join(pbase, 'partition')):
                d.partitions.append(Part(entry, int(_read(os.path.join(pbase, 'partition'), '0') or 0),
                                         int(_read(os.path.join(pbase, 'start'), '0') or 0) * SECTOR,
                                         int(_read(os.path.join(pbase, 'size'), '0') or 0) * SECTOR,
                                         _read(os.path.join(pbase, 'dev'))))
        d.partitions.sort(key=lambda p: p.start)
        devs = {d.dev} | {p.dev for p in d.partitions}
        for dev, source, point, fstype, opts in all_mounts:
            if dev in devs:
                d.mounts.append((point, source))
        d.system = uses.get(name, [])
        d.keep = keep.get(name, [])
        disks.append(d)
    return disks


def writable_problem(d, need):
    '''Why the disk d may not be written with an image of need bytes (in the language of the person, a sentence of its own),
    or None.'''
    if d.system:
        return F('This Linux system uses it ({0}).', listed(*d.system[:3]))
    if d.keep:
        return F('It holds {0}.', listed(*d.keep))
    # (a memory card: an SD card in a reader of the PC; the eMMC of a laptop is the memory "MMC" soldered inside it)
    if d.transport not in ('usb', 'mmc') or (d.transport == 'mmc' and d.mmc_type != 'SD'):
        if d.transport in TRANSPORT_NAMES:
            return F('It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive '
                     'of LibreELEC Hades, to install there.', TRANSPORT_NAMES[d.transport])
        return T('It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of '
                 'LibreELEC Hades, to install there.')
    if re.fullmatch(r'mmcblk[0-9]+boot[0-9]+|mmcblk[0-9]+rpmb', d.name):
        return T('It is a boot area of a memory chip.')
    if d.readonly:
        return T('It is read only.')
    if d.size < need:
        return F('It is too small ({0}; the image needs {1}).',
                 human(d.size), human(need))
    return None


def update_problem(d):
    '''Why LibreELEC Hades on the disk d may not be updated from here, or None (a sentence of its own).'''
    if d.system:
        return F('This Linux system uses it ({0}).', listed(*d.system[:3]))
    if d.readonly:
        return T('It is read only.')
    return None


# ------------------------------------------------------------------------------------------------------- GPT, Hades

def _guid(b):
    return str(uuid.UUID(bytes_le=bytes(b)))


def read_gpt(read):
    '''[(type guid, first byte, size in bytes, partition number)] of the GPT that read(offset, length) gives, or None.'''
    head = read(SECTOR, SECTOR)
    if len(head) != SECTOR or head[:8] != b'EFI PART':
        return None
    entries_lba, count, entry_size = struct.unpack_from('<QII', head, 72)
    if not 128 <= entry_size <= 1024 or count > 1024 or entries_lba < 2:
        return None
    table = read(entries_lba * SECTOR, count * entry_size)
    if len(table) != count * entry_size:
        return None
    out = []
    for i in range(count):
        e = table[i * entry_size:(i + 1) * entry_size]
        if e[:16] == bytes(16):
            continue
        first, last = struct.unpack_from('<QQ', e, 32)
        if last >= first:
            out.append((_guid(e[:16]), first * SECTOR, (last - first + 1) * SECTOR, i + 1))
    return sorted(out, key=lambda p: p[1])


def is_hades_system(boot_sector, size):
    '''Whether a partition of size bytes, starting with boot_sector, is the system partition of LibreELEC Hades (FAT,
    with the label LIBREELEC, at least 512 MiB): the test of the installer for Windows.'''
    if size < 512 * 1024 * 1024 or len(boot_sector) < SECTOR or boot_sector[510:512] != b'\x55\xaa':
        return False
    return (boot_sector[71:82].decode('ascii', 'replace').rstrip() == HADES_LABEL or
            boot_sector[43:54].decode('ascii', 'replace').rstrip() == HADES_LABEL)


def find_hades(read):
    '''((system offset, size, number), (storage offset, size, number)) of LibreELEC Hades on a disk (read(offset,
    length)): a system partition and, right after it (within 16 MiB), a Linux partition; or None.'''
    gpt = read_gpt(read)
    if not gpt:
        return None
    for a, b in zip(gpt, gpt[1:]):
        if b[0] != LINUX_TYPE or b[1] < a[1] + a[2] or b[1] - (a[1] + a[2]) > 16 * 1024 * 1024:
            continue
        if is_hades_system(read(a[1], SECTOR), a[2]):
            return (a[1], a[2], a[3]), (b[1], b[2], b[3])
    return None


def gpt_partuuid(read, number):
    '''The PARTUUID (lower case) of the partition number of the GPT that read(offset, length) gives, or None.'''
    head = read(SECTOR, SECTOR)
    if len(head) != SECTOR or head[:8] != b'EFI PART':
        return None
    entries_lba, count, entry_size = struct.unpack_from('<QII', head, 72)
    if not 128 <= entry_size <= 1024 or not 1 <= number <= min(count, 1024) or entries_lba < 2:
        return None
    e = read(entries_lba * SECTOR + (number - 1) * entry_size, entry_size)
    if len(e) != entry_size or e[16:32] == bytes(16):
        return None
    return _guid(e[16:32])


def disk_reader(path):
    fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC)

    def read(offset, length):
        return os.pread(fd, length, offset)

    return fd, read


# ------------------------------------------------------------------------------------------------------- writing

BLKFLSBUF = 0x1261
BLKRRPART = 0x125F
BLKGETSIZE64 = 0x80081272
CHUNK = 4 * 1024 * 1024


class Image:
    '''An image file (.img.gz or .img): its size once unpacked (from the end of the gzip file: modulo 4 GiB, and the
    write stops at anything else), its first MiB, unpacked.'''

    def __init__(self, path):
        self.path = path
        self.gz = path.lower().endswith('.gz')
        if self.gz:
            with open(path, 'rb') as f:
                f.seek(-4, os.SEEK_END)
                self.size = struct.unpack('<I', f.read(4))[0]
        else:
            self.size = os.path.getsize(path)
        with self.open() as f:
            self.head = f.read(HEAD)

    def open(self):
        return gzip.open(self.path, 'rb') if self.gz else open(self.path, 'rb')

    def problem(self):
        if self.size < HEAD or self.size % SECTOR or len(self.head) < HEAD:
            return T('It is not an image of a disk (its size).')
        if self.head[510:512] != b'\x55\xaa' or self.head[512:520] != b'EFI PART':
            return T('It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.')
        if read_gpt(lambda o, n: self.head[o:o + n]) is None:
            return T('Its partition table cannot be read.')
        return None


# ------------------------------------------------------------- the switch of the diagnostics (write --diagnostics)
# As the installer for Windows does it (Image.cs: ReadSwitch, DiagnosticsOn, DiagnosticsKernelLine; BootMenus.cs:
# DiagWords). The switch is the name of a file at the top of the system partition, which an image carries as
# DIAG-OFF.TXT (packages/sysutils/hades-diag); on is any file whose name starts with DIAG-ON, as LibreELEC Hades itself
# takes it. The names as the directory of a FAT keeps them: eight characters and three, upper case, no dot.
SWITCH_OFF, SWITCH_ON, SWITCH_START = b'DIAG-OFFTXT', b'DIAG-ON TXT', 'DIAG-ON'
# The kernel line of the diagnostics (scripts/mkimage, DIAG_KERNEL_LINE): on each of the four entries of the two boot
# menus, the installer's too, initcall_debug=0|1 and log_buf_len=0M|1M, each a word of its own, its value one byte;
# with the diagnostics on, both 1, so that the very first start has the kernel note each driver as it starts it, with
# room in its log for that (the system sets them itself only from the start after the switch was turned by hand)
DIAG_WORDS = ((b' initcall_debug=', b''), (b' log_buf_len=', b'M'))
DIAG_ENTRIES = 8
# (a word that the end of a piece cuts comes whole with the next one: what is kept of the piece before, more than the
# longest word looked for with its value, the line of GRUB that looks for the boot partition: 57 and 9)
SCAN_OVERLAP = 80


def _short_name(root, e):
    name = bytes(root[e:e + 8]).decode('ascii', 'replace').rstrip(' ')
    ending = bytes(root[e + 8:e + 11]).decode('ascii', 'replace').rstrip(' ')
    return name + '.' + ending if ending else name


def _short_sum(root, e):
    '''What the entries of a long name carry of the short name that they belong to.'''
    s = 0
    for i in range(11):
        s = (((s & 1) << 7) + (s >> 1) + root[e + i]) & 0xFF
    return s


def _long_part(root, e):
    '''The (up to 13) letters that one entry of a long name holds.'''
    out = []
    for at in (1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30):
        c = struct.unpack_from('<H', root, e + at)[0]
        if c == 0:
            break
        if c != 0xFFFF:
            out.append(chr(c))
    return ''.join(out)


def fat_root(boot, size):
    '''(where the root directory starts in a partition of size bytes whose first sector is boot, its length), for a FAT
    with a root directory of a fixed size (FAT12 and FAT16, which is what the images have); None for anything else.'''
    if size < SECTOR or len(boot) < SECTOR or boot[510:512] != b'\x55\xaa':
        return None
    per_sector, reserved = struct.unpack_from('<HH', boot, 11)[0], struct.unpack_from('<H', boot, 14)[0]
    fats, entries, fat_sectors = boot[16], struct.unpack_from('<H', boot, 17)[0], struct.unpack_from('<H', boot, 22)[0]
    if (per_sector != SECTOR or reserved < 1 or not 1 <= fats <= 2 or fat_sectors < 1 or not 16 <= entries <= 4096 or
            entries % 16):
        return None
    at = (reserved + fats * fat_sectors) * SECTOR
    return (at, entries * 32) if at + entries * 32 <= size else None


def read_switch(root):
    '''('off' | 'on' | None, where its entry is in root): the switch in a root directory (its bytes). Off is the file
    as an image has it, by its whole short name and with no long name of its own: that is what gets changed. On is any
    file whose name starts with DIAG-ON; the name of a file is its long name when it has one, as Linux shows it (the
    short name of DIAG-ON.TXT.TXT is DIAG-O~1.TXT). A long name that is not whole, or not of the entry after it, is
    nobody's.'''
    found, at = None, -1
    long_name, nxt, chk = None, 0, 0
    for e in range(0, len(root) - 31, 32):
        if root[e] == 0:
            break
        if root[e] == 0xE5:
            long_name = None
            continue
        if root[e + 11] & 0x3F == 0x0F:
            order = root[e] & 0x3F
            if root[e] & 0x40:
                long_name, nxt, chk = '', order, root[e + 13]
            if long_name is None or order < 1 or order != nxt or root[e + 13] != chk:
                long_name = None
                continue
            long_name = _long_part(root, e) + long_name
            nxt = order - 1
            continue
        spelled = long_name if long_name is not None and nxt == 0 and chk == _short_sum(root, e) else None
        long_name = None
        if root[e + 11] & 0x18:
            continue
        on = (spelled if spelled is not None else _short_name(root, e)).upper().startswith(SWITCH_START)
        if on or (found is None and spelled is None and bytes(root[e:e + 11]) == SWITCH_OFF):
            found, at = ('on' if on else 'off'), e
            if on:
                break
    return found, at


class DiagPlan:
    '''What an image has of the diagnostics: the switch ('off', 'on' or None, and where its name is in the image) and
    where the values (0 or 1) of the kernel line of the diagnostics are, in its system partition.'''

    def __init__(self):
        self.switch, self.switch_at, self.line, self.buffer = None, -1, set(), set()

    def kernel_line(self):
        '''Whether the kernel line is changed too: only where the image has both words on its eight entries, each once
        (an image from before them has none; menus that have them elsewhere are left as they are).'''
        return len(self.line) == DIAG_ENTRIES and len(self.buffer) == DIAG_ENTRIES

    def patches(self):
        '''[(offset in the image, bytes)]: the diagnostics on in what is written (DIAG-OFF.TXT is DIAG-ON.TXT on the
        drive), and their kernel line with them where kernel_line().'''
        if self.switch != 'off':
            return []
        out = [(self.switch_at, SWITCH_ON)]
        if self.kernel_line():
            out += [(at, b'1') for at in sorted(self.line | self.buffer)]
        return out


# ------------------------------------------------------------------------ the identifiers of each drive (write)
# As the installer for Windows does it (Ids.cs; Image.cs: Table, KeepStorage). An image names its two partitions by
# identifiers that are the same on every drive written from it: the GUID of the drive and of each partition in its GPT,
# the serial number of the FAT of its system partition (which its boot menus name, boot=UUID=XXXX-XXXX, and GRUB looks
# for, search --fs-uuid) and the UUID of the ext4 file system of its storage (disk=UUID=). Two drives written from one
# image could not be told apart: the system that starts takes its partitions by those identifiers, and where two
# partitions carry the one it looks for, it stops unless the firmware says which one the PC started from
# (busybox/scripts/init, hades_flash_choose); the seal is refused while another partition has the PARTUUID of /flash or
# /storage (linux-9829). So each drive written gets identifiers of its own:
#   - new GUIDs for the drive and its two partitions, in both copies of the GPT (their checksums made again; the
#     protective MBR is not touched);
#   - a new serial number for the boot partition, in its boot sector (and in the copy of it that a FAT32 has), and
#     wherever the menus name it (8 entries, and the 4 lines of GRUB that look for it);
#   - a new UUID for the file system of the storage, in each of its superblocks (with their checksums), and in the 4
#     entries of the menus that name it.
# What this installer does not know in an image (menus that name the boot partition in other places, a file system whose
# UUID is not changed by its superblocks alone) is left as the image has it, as everything was before. The system keeps
# them from then on: its updates copy files to the boot partition and leave its boot sector, and write the menus naming
# the partition it started from (usr/share/bootloader/update.sh); its first start keeps the UUID of the storage when it
# makes it as large as the drive (fs-resize).
BOOT_NAME = b'boot=UUID='
GRUB_SEARCH = b'search --no-floppy --fs-uuid --set=root --hint="${root}" '
STORAGE_NAME = b'disk=UUID='
SERIAL_TEXT, UUID_TEXT, SUPER = 9, 36, 1024
# (the last bytes of the image that are kept: the backup copy of the GPT is at its very end)
TAIL = 64 * 1024
UUID_RE = re.compile(r'[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}')


def serial_text(serial):
    '''The serial number of a FAT as Linux and the boot menus write it: XXXX-XXXX.'''
    return f'{serial >> 16:04X}-{serial & 0xFFFF:04X}'


def serial_offset(boot):
    '''(where a FAT boot sector keeps its serial number, from the start of the partition, the sector of the copy of the
    boot sector or 0), or (-1, 0) when it is not one: a FAT12 or FAT16 at 39, a FAT32 at 67 (and in its copy); with the
    signature of the extended boot record (0x29) before it.'''
    if len(boot) < SECTOR or boot[510:512] != b'\x55\xaa' or struct.unpack_from('<H', boot, 11)[0] != SECTOR:
        return -1, 0
    if struct.unpack_from('<H', boot, 22)[0]:
        return (39 if boot[38] == 0x29 else -1), 0
    backup = struct.unpack_from('<H', boot, 50)[0]
    return (67 if boot[66] == 0x29 else -1), (0 if backup == 0xFFFF else backup)


def _crc32c_table():
    out = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
        out.append(c)
    return out


_CRC32C = _crc32c_table()


def crc32c(data, crc=0xFFFFFFFF):
    '''CRC-32C (Castagnoli) as ext4 makes it: from crc, and no inversion at the end.'''
    for b in data:
        crc = _CRC32C[(crc ^ b) & 0xFF] ^ (crc >> 8)
    return crc


def _u32(b, at):
    return struct.unpack_from('<I', b, at)[0]


def super_ok(sb):
    '''Whether an ext4 superblock is one whose UUID can be changed by itself: its checksum covers it, and nothing else
    does (metadata_csum with metadata_csum_seed: the checksums of everything else start from a seed of their own, which
    tune2fs sets in scripts/mkimage); and its checksum is the one it says.'''
    if len(sb) < SUPER or sb[0x38:0x3A] != b'\x53\xef':
        return False
    if not _u32(sb, 0x64) & 0x400 or not _u32(sb, 0x60) & 0x2000 or sb[0x175] != 1:
        return False
    return crc32c(sb[:0x3FC]) == _u32(sb, 0x3FC)


def _power(n, base):
    while n > 1 and n % base == 0:
        n //= base
    return n == 1


def super_backups(sb, size):
    '''Where the copies of a superblock are, from the start of its partition (size bytes): the first block of groups 1, 3,
    5, 7, 9, 25, 27, 49... (sparse_super), the two that sparse_super2 names, or every group; 64 at most.'''
    if not super_ok(sb):
        return []
    first, log, per_group = _u32(sb, 0x14), _u32(sb, 0x18), _u32(sb, 0x20)
    if log > 6 or not per_group:
        return []
    block = 1024 << log
    blocks = _u32(sb, 4) | ((_u32(sb, 0x150) << 32) if _u32(sb, 0x60) & 0x80 else 0)
    out, g = [], 1
    while len(out) < 64 and first + g * per_group < blocks:
        at = (g * per_group + first) * block
        if at + SUPER > size:
            break
        if _u32(sb, 0x5C) & 0x200:
            has = g in (_u32(sb, 0x24C), _u32(sb, 0x250))
        elif _u32(sb, 0x64) & 1:
            has = g == 1 or _power(g, 3) or _power(g, 5) or _power(g, 7)
        else:
            has = True
        if has:
            out.append(at)
        g += 1
    return out


def _gpt_header(buf, at):
    '''(the header, a bytearray of one sector; where its entries are, in bytes; how many) of the GPT header at buf[at:],
    when it is one and its checksum is right; None otherwise.'''
    h = bytearray(buf[at:at + SECTOR])
    if len(h) != SECTOR or h[:8] != b'EFI PART':
        return None
    size = _u32(h, 12)
    if not 92 <= size <= SECTOR or binascii.crc32(bytes(h[:16]) + bytes(4) + bytes(h[20:size])) != _u32(h, 16):
        return None
    entries, count, entry_size = struct.unpack_from('<QII', h, 72)
    if entry_size != 128 or not 2 <= count <= 256:
        return None
    return h, entries * SECTOR, count


class _Grab:
    '''The bytes of an image from offset at, length long, gathered from the pieces of a read as they come.'''

    def __init__(self, at, length):
        self.at, self.length, self.data = at, length, bytearray()

    def take(self, piece, done):
        lo, hi = max(self.at + len(self.data), done), min(self.at + self.length, done + len(piece))
        if lo < hi:
            self.data += piece[lo - done:hi - done]

    def whole(self):
        return len(self.data) == self.length


class IdScan:
    '''What an image has of the identifiers of its two partitions (scan_image).'''

    def __init__(self):
        self.system = self.storage = None  # (first byte, size, number) of each, as read_gpt() gives them
        self.boot = None                   # the boot sector of the system partition
        self.boot_names, self.searches, self.storage_names = {}, {}, {}  # where the menus name them: {offset: value}
        self.supers = []                   # [_Grab] the superblocks of the storage, the first the main one
        self.head, self.tail, self.size = b'', b'', 0  # the first MiB of the image, its last TAIL bytes, its size

    def serial(self):
        '''(the serial number of the boot partition, [where its boot sector (and the copy) holds it]), or (None, []).'''
        if self.boot is None:
            return None, []
        at, backup = serial_offset(self.boot)
        if at < 0:
            return None, []
        first = self.system[0]
        return _u32(self.boot, at), [first + at] + ([first + backup * SECTOR + at] if backup else [])

    def knows_serial(self):
        '''The image names its boot partition as this installer knows it: its 8 entries (4 in each menu) and, in a GRUB
        menu of 1.2 or later, the 4 lines that look for it, each with the serial number of its FAT (either case).'''
        serial = self.serial()[0]
        if serial is None or len(self.boot_names) != 8 or len(self.searches) not in (0, 4):
            return False
        return all(v.upper() == serial_text(serial) for v in list(self.boot_names.values()) + list(self.searches.values()))

    def storage_fs(self):
        '''The UUID of the file system of the storage (its main superblock), as text, or None.'''
        if not self.supers or not self.supers[0].whole() or self.supers[0].data[0x38:0x3A] != b'\x53\xef':
            return None
        return str(uuid.UUID(bytes=bytes(self.supers[0].data[0x68:0x78])))

    def knows_storage(self):
        '''The storage can be given a UUID of its own: every superblock read whole and as super_ok() says, all with the
        UUID of the main one, and the menus naming that UUID in their 4 entries.'''
        fs = self.storage_fs()
        if fs is None or len(self.storage_names) != 4 or set(self.storage_names.values()) != {fs}:
            return False
        return all(g.whole() and super_ok(g.data) and g.data[0x68:0x78] == self.supers[0].data[0x68:0x78]
                   for g in self.supers)

    def table(self):
        '''(the main GPT header, its entries, where they are; the backup header, where it is, where its entries are):
        both copies of the GPT whole, with their checksums right, the backup at the very end of the image and with the
        same entries; None otherwise.'''
        main = _gpt_header(self.head, SECTOR)
        if main is None:
            return None
        h, entries_at, count = main
        entries = bytes(self.head[entries_at:entries_at + count * 128])
        backup_at = struct.unpack_from('<Q', h, 32)[0] * SECTOR
        tail_at = self.size - len(self.tail)
        if (len(entries) != count * 128 or binascii.crc32(entries) != _u32(h, 88) or
                backup_at + SECTOR != self.size or backup_at < tail_at):
            return None
        back = _gpt_header(self.tail, backup_at - tail_at)
        if back is None or back[2] != count or not tail_at <= back[1] <= back[1] + len(entries) <= backup_at:
            return None
        if self.tail[back[1] - tail_at:back[1] - tail_at + len(entries)] != entries:
            return None
        return h, entries, entries_at, back[0], backup_at, back[1]


class ImageScan:
    '''What write needs to know of an image, read through once (scan_image): its diagnostics (DiagPlan) and the
    identifiers of its partitions (IdScan).'''

    def __init__(self):
        self.diag, self.ids = DiagPlan(), IdScan()
        self.sb = None     # SbSystem, where Secure Boot was asked for


def scan_image(image, progress=None, secure=False):
    '''ImageScan of an image (Image), read through once, whole. Its system partition is the first partition of its GPT
    that has a Linux partition right after it (within 16 MiB), and its storage that one. The diagnostics where the system
    partition is a FAT with the label of LibreELEC Hades (is_hades_system()): the switch in the root directory, and the
    two words of the kernel line of the diagnostics. The identifiers: the boot sector, where the menus name the boot
    partition and the storage, the superblocks of the storage, the two copies of the GPT. Raises Stop for an image that
    is not as long as it says. secure: what Secure Boot needs is collected too (SbCollector: plan.sb).'''
    plan = ImageScan()
    diag, ids = plan.diag, plan.ids
    gpt = read_gpt(lambda o, n: image.head[o:o + n]) or []
    pair = next(((a, b) for a, b in zip(gpt, gpt[1:]) if b[0] == LINUX_TYPE and b[1] >= a[1] + a[2] and
                 b[1] - (a[1] + a[2]) <= 16 * 1024 * 1024), None)
    if pair is None:
        return plan
    ids.system, ids.storage = pair[0][1:], pair[1][1:]
    collector = SbCollector(ids.system, ids.storage) if secure else None
    start, size = ids.system[0], ids.system[1]
    end = start + size
    boot, root = _Grab(start, SECTOR), None
    ids.supers = [_Grab(ids.storage[0] + 1024, SUPER)]
    backups, keep, done, tail = False, b'', 0, b''
    names = ((BOOT_NAME, ids.boot_names, SERIAL_TEXT), (GRUB_SEARCH, ids.searches, SERIAL_TEXT),
             (STORAGE_NAME, ids.storage_names, UUID_TEXT))
    with image.open() as src:
        while True:
            piece = src.read(CHUNK)
            if not piece:
                break
            boot.take(piece, done)
            if root is None and boot.whole() and is_hades_system(boot.data, size):
                r = fat_root(boot.data, size)
                root = _Grab(start + r[0], r[1]) if r else _Grab(0, 0)
            if root:
                root.take(piece, done)
            for g in ids.supers:
                g.take(piece, done)
            if collector:
                collector.feed(piece, done)
            # (once the main superblock is whole: where its copies are, which come later in the image, or in this piece)
            if not backups and ids.supers[0].whole():
                backups = True
                for at in super_backups(ids.supers[0].data, ids.storage[1]):
                    ids.supers.append(_Grab(ids.storage[0] + at, SUPER))
                    ids.supers[-1].take(piece, done)
            buf, buf_at = keep + piece, done - len(keep)
            # (only where the buffer has some of the system partition: that is where the boot menus are)
            if buf_at < end and done + len(piece) > start:
                for (word, unit), into in zip(DIAG_WORDS, (diag.line, diag.buffer)):
                    i = buf.find(word)
                    while i >= 0:
                        value = i + len(word)
                        where = buf_at + value
                        if (value + len(unit) + 2 <= len(buf) and start <= where < end and buf[value] in b'01' and
                                buf[value + 1:value + 1 + len(unit)] == unit and buf[value + 1 + len(unit)] in b' \n'):
                            into.add(where)
                        i = buf.find(word, i + 1)
                for word, into, length in names:
                    i = buf.find(word)
                    while i >= 0:
                        value = i + len(word)
                        where = buf_at + value
                        if value + length <= len(buf) and buf_at + i >= start and where + length <= end:
                            text = buf[value:value + length].decode('ascii', 'replace')
                            if word != STORAGE_NAME or UUID_RE.fullmatch(text):
                                into[where] = text
                        i = buf.find(word, i + 1)
            keep = buf[-SCAN_OVERLAP:]
            tail = piece[-TAIL:] if len(piece) >= TAIL else (tail + piece)[-TAIL:]
            done += len(piece)
            if progress:
                progress(T('Reading: {0}% ({1} / {2})'), done, image.size)
    if done != image.size:
        raise Stop(F('The image ended after {0} bytes, not {1}: it is not whole.', done, image.size))
    if boot.whole():
        ids.boot = bytes(boot.data)
    ids.head, ids.tail, ids.size = image.head, tail, done
    if root and root.length and root.whole():
        diag.switch, at = read_switch(root.data)
        diag.switch_at = root.at + at if diag.switch else -1
    if collector:
        plan.sb = collector.finish(image)
    return plan


def diag_plan(image, progress=None):
    '''DiagPlan of an image (Image): scan_image().diag.'''
    return scan_image(image, progress).diag


class DriveIds:
    '''The identifiers that a drive written from an image (IdScan) gets: new ones for what this installer knows of it;
    None for what is written as the image has it.'''

    def __init__(self, scan):
        self.disk = self.system = self.storage = self.serial = self.storage_fs = None
        if scan.system is None:
            return
        if scan.table() is None:
            raise Stop(T('Its partition table cannot be read.'))
        self.disk, self.system, self.storage = uuid.uuid4(), uuid.uuid4(), uuid.uuid4()
        if scan.knows_serial():
            image = scan.serial()[0]
            while self.serial in (None, 0, image):
                self.serial = _u32(os.urandom(4), 0)
        if scan.knows_storage():
            while self.storage_fs in (None, scan.storage_fs()):
                self.storage_fs = str(uuid.uuid4())

    def summary(self, scan):
        '''What the drive gets, for the log.'''
        serial = scan.serial()[0]
        return (f'disk {self.disk}, partitions {self.system} and {self.storage}' if self.disk else
                'partition table as it is') + \
            f'; boot partition {serial_text(self.serial) if self.serial is not None else "as the image has it"}' + \
            f' (the image: {serial_text(serial) if serial is not None else "?"})' + \
            f'; storage {self.storage_fs or "as the image has it"} (the image: {scan.storage_fs() or "?"})'


def id_patches(scan, ids):
    '''[(offset in the image, bytes)]: the identifiers ids (DriveIds) in what is written of the image (IdScan).'''
    out = []
    if ids.storage_fs:
        out += [(at, ids.storage_fs.encode()) for at in sorted(scan.storage_names)]
        new = uuid.UUID(ids.storage_fs).bytes
        for g in scan.supers:
            sb = bytearray(g.data)
            sb[0x68:0x78] = new
            struct.pack_into('<I', sb, 0x3FC, crc32c(sb[:0x3FC]))
            out.append((g.at, bytes(sb)))
    if ids.serial is not None:
        out += [(at, struct.pack('<I', ids.serial)) for at in scan.serial()[1]]
        text = serial_text(ids.serial).encode()
        out += [(at, text) for at in sorted(scan.boot_names) + sorted(scan.searches)]
    if ids.disk:
        h, entries, entries_at, back, back_at, back_entries_at = scan.table()
        entries = bytearray(entries)
        entries[(scan.system[2] - 1) * 128 + 16:(scan.system[2] - 1) * 128 + 32] = ids.system.bytes_le
        entries[(scan.storage[2] - 1) * 128 + 16:(scan.storage[2] - 1) * 128 + 32] = ids.storage.bytes_le
        for header in (h, back):
            header[56:72] = ids.disk.bytes_le
            struct.pack_into('<I', header, 88, binascii.crc32(entries))
            header[16:20] = bytes(4)
            struct.pack_into('<I', header, 16, binascii.crc32(bytes(header[:_u32(header, 12)])))
        out += [(entries_at, bytes(entries)), (SECTOR, bytes(h)), (back_entries_at, bytes(entries)), (back_at, bytes(back))]
    return out


def patched(piece, at, patches):
    '''piece (bytes at offset at of the image) with the patches [(offset, bytes)] that fall in it applied.'''
    out = None
    for offset, data in patches:
        lo, hi = max(offset, at), min(offset + len(data), at + len(piece))
        if lo < hi:
            if out is None:
                out = bytearray(piece)
            out[lo - at:hi - at] = data[lo - offset:hi - offset]
    return bytes(out) if out is not None else piece


class Cancelled(Exception):
    pass


def write_image(image, fd, capacity, progress=None, cancelled=None, patches=()):
    '''image (Image) onto the drive open at fd (capacity bytes): the first MiB and the last MiB of the drive erased
    first (no partition table of before is left, also not the copy at its end), then the image from its second MiB on,
    then its first MiB (a write cut short leaves a drive without a partition table, which nothing mounts), each
    written out to the drive; then everything read back and compared. patches: [(offset, bytes)] changed in what is
    written (write --diagnostics); what is read back is compared with what was written. Returns (SHA-256 written,
    SHA-256 read back, bytes). Raises OSError, Stop or Cancelled.'''
    if image.size > capacity:
        raise Stop(T('The image does not fit on the drive.'))
    zeros = bytes(HEAD)
    os.pwrite(fd, zeros, 0)
    if capacity >= 2 * HEAD:
        tail = capacity - HEAD
        tail -= tail % SECTOR
        os.pwrite(fd, zeros[:capacity - tail], tail)
    os.fsync(fd)
    digest, done, first = hashlib.sha256(), 0, None
    with image.open() as src:
        while True:
            if cancelled and cancelled():
                raise Cancelled()
            piece = src.read(CHUNK)
            if not piece:
                break
            if done + len(piece) > capacity or done + len(piece) > image.size:
                raise Stop(T('The image is larger than it says, or than the drive.'))
            piece = patched(piece, done, patches)
            digest.update(piece)
            at = 0
            if done < HEAD:
                keep = min(len(piece), HEAD - done)
                first = (first or b'') + piece[:keep]
                at = keep
            if at < len(piece):
                view = memoryview(piece)[at:]
                offset = done + at
                while view:
                    n = os.pwrite(fd, view, offset)
                    view, offset = view[n:], offset + n
            done += len(piece)
            if progress:
                progress(T('Writing: {0}% ({1} / {2})'), done, image.size)
    if done != image.size:
        raise Stop(F('The image ended after {0} bytes, not {1}: it is not whole.', done, image.size))
    os.fsync(fd)
    os.pwrite(fd, first, 0)
    os.fsync(fd)
    written = digest.hexdigest()
    # (what the drive gives back, not what is still in memory: the buffers of the drive are written out and dropped)
    try:
        fcntl.ioctl(fd, BLKFLSBUF)
    except OSError:
        pass
    try:
        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
    except (OSError, AttributeError):
        pass
    back, n = hashlib.sha256(), 0
    while n < image.size:
        piece = os.pread(fd, min(CHUNK, image.size - n), n)
        if not piece:
            break
        back.update(piece)
        n += len(piece)
        if progress:
            progress(T('Checking: {0}% ({1} / {2})'), n, image.size)
    return written, back.hexdigest() if n == image.size else 'short', done


class Progress:
    def __init__(self):
        self.last, self.tty = 0, sys.stdout.isatty()
        self.stage = None

    def __call__(self, stage, done, total):
        '''stage: what is being done, with its markers for the percentage, what is done and the whole ({0}, {1}, {2}), in
        the language of the person (T).'''
        now = time.monotonic()
        if stage != self.stage or done >= total or now - self.last >= (1 if self.tty else 15):
            self.last = now
            pct = 100 * done // total if total else 100
            line = fill(stage, pct, human(done), human(total))
            if self.tty:
                sys.stdout.write('\r' + line.ljust(60) + ('\n' if done >= total else ''))
                sys.stdout.flush()
            else:
                say(line)
            self.stage = stage


def unmount_all(d):
    '''Unmounts every file system of the disk d (each under REMOVABLE_MOUNTS: anything else made it a disk of this
    system), the deepest first.'''
    for point, source in sorted(d.mounts, key=lambda m: -len(m[0])):
        if not point.startswith(REMOVABLE_MOUNTS):
            raise Stop(F('{0} is mounted from it: unmount it first.', point))
        r = subprocess.run(['umount', point], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        if r.returncode != 0:
            raise Stop(F('{0} cannot be unmounted: {1}', point, r.stdout.strip()))
        say(F('Unmounted {0}.', point))


def same_disk(a, b):
    return (a.name, a.size, a.dev, a.model, a.serial, a.transport) == (b.name, b.size, b.dev, b.model, b.serial, b.transport)


def need_root():
    if os.geteuid() != 0:
        raise Stop(T('This needs the rights of root to write to a drive: run it with sudo.'))


def choose_disk(disks, problem_of, wanted, refused):
    '''The disk named wanted (/dev/sdX or sdX), or the one the person picks from those that problem_of allows. refused: what
    is said of a disk that was named and cannot be used, from its path and why (problem_of).'''
    if wanted:
        name = os.path.basename(os.path.realpath(wanted)) if wanted.startswith('/dev/') else wanted
        for d in disks:
            if d.name == name:
                p = problem_of(d)
                if p:
                    raise Stop(refused(d.path, p))
                return d
        raise Stop(F('There is no drive {0}.', wanted))
    usable = [d for d in disks if not problem_of(d)]
    say(T('Drives of this PC:'))
    for d in disks:
        p = problem_of(d)
        mark = f'  [{usable.index(d) + 1}]' if d in usable else '   - '
        say(f'{mark} {d.title()}' + ('\n        ' + F('Not offered: {0}', p) if p else ''))
    if not usable:
        raise Stop(T('No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this '
                     'again.'))
    answer = ask(T('Number of the drive (Enter: cancel):') + ' ')
    if not answer.isdigit() or not 1 <= int(answer) <= len(usable):
        raise Stop(T('Cancelled. Nothing was written.'))
    return usable[int(answer) - 1]


def show_disk(d):
    say(d.title())
    for p in d.partitions:
        mounted = [m for m, s in d.mounts if s == p.path]
        say(f'    {p.path}  {human(p.size)}' + ('  (' + listed(*mounted) + ')' if mounted else ''))


def find_file(arg, patterns, missing):
    '''The file named arg, or the newest file that one of patterns matches in the current folder, the folder of this
    program or ~/Downloads (asked before it is taken). missing: what is said when none is found.'''
    if arg:
        if not os.path.isfile(arg):
            raise Stop(F('There is no file {0}.', arg))
        return os.path.abspath(arg)
    found = []
    folders = [os.getcwd(), os.path.dirname(os.path.abspath(__file__))]
    user = os.environ.get('SUDO_USER')
    home = os.path.expanduser('~' + user) if user else os.path.expanduser('~')
    folders += [os.path.join(home, 'Downloads'), os.path.join(home, 'Descargas')]
    for folder in dict.fromkeys(folders):
        try:
            for name in os.listdir(folder):
                if any(re.fullmatch(p, name) for p in patterns) and os.path.isfile(os.path.join(folder, name)):
                    found.append(os.path.join(folder, name))
        except OSError:
            pass
    if not found:
        raise Stop(missing)
    path = max(found, key=os.path.getmtime)
    if not ask_yes(F('Use {0}? (yes/no)', path)):
        raise Stop(T('Cancelled: give the path of the file.'))
    return path


def check_file(path, roots=None):
    '''Vouch of the image, said; a release that LibreELEC Hades has withdrawn is not written (as the installer for
    Windows, and as the update of the system would not install it), and where nothing signed vouches for it, the person
    is asked. roots: the root keys (None: those written in this program).'''
    say(F('Checking {0}...', os.path.basename(path)))
    v = vouch(path, roots, progress=None)
    for line in vouch_text(v):
        say('  ' + line)
    if v.withdrawn:
        raise Stop(T('A release that LibreELEC Hades has withdrawn: it is not written'))
    if v.signed:
        return v
    if v.bad and not v.signed:
        raise Stop(T('It is not written: what is signed next to it does not match it.'))
    # Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
    word = T('CONTINUE')
    if not ask_word(F('Only continue if you know where it comes from (your own build, for one). Type {0} to go on:', word),
                    ('CONTINUE', word)):
        raise Stop(T('Cancelled. Nothing was written.'))
    return v


def command_write(args):
    image_arg, to, secure = args.get('file'), args.get('to'), bool(args.get('secure_boot'))
    # (for the tests alone, test_place: a file of a disk, and a folder of EFI variables; never a drive, never this PC's)
    to_file = test_place(args['to-file']) if args.get('to-file') else None
    if args.get('efivars') and not to_file:
        raise Stop('--efivars FOLDER: only with --to-file (the tests)')
    test_efi = test_efivars(args['efivars']) if args.get('efivars') else None
    if not to_file:
        need_root()
    if secure and not openssl_path():
        raise Stop(T('Secure Boot needs the program openssl, which this system does not have: install it (the package '
                     'openssl) and run this again, or write without --secure-boot. Nothing was written.'))
    path = find_file(image_arg, [r'LibreELEC-Hades-.*\.img\.gz', r'LibreELEC-Hades-.*\.img'],
                     T('No image was found here: give its path, or download one first ("download").'))
    try:
        image = Image(path)
    except (OSError, EOFError, struct.error) as e:
        raise Stop(F('{0} cannot be read as an image: {1}', path, e))
    p = image.problem()
    if p:
        raise Stop(F('{0}: {1}', path, p))
    v = check_file(path)
    log(f'write: image {path}, {image.size} bytes unpacked; ' +
        ('signed by LibreELEC Hades' if v.signed else 'nothing signed vouches for it (the person went on)'))
    plan = scan_image(image, Progress(), secure=secure)
    try:
        ids = DriveIds(plan.ids)
    except Stop as e:
        raise Stop(F('{0}: {1}', path, e))
    patches = id_patches(plan.ids, ids)
    diag_on = False
    if args.get('diagnostics'):
        diag = plan.diag
        if diag.switch is None:
            raise Stop(T('This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing '
                         'was written.'))
        if diag.switch == 'on':
            say(T('This image has its diagnostics on already: what is written from it has them on.'))
        else:
            patches += diag.patches()
            diag_on = True
            say(T('With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries '
                  '(initcall_debug=1 log_buf_len=1M), from the very first start.') if diag.kernel_line() else
                F('With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it '
                  '({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.',
                  len(diag.line), len(diag.buffer)))
    job = sb_prepare_write(plan, patches) if secure else None
    if job:
        patches = patches + job.build.system + job.build.storage
    if to_file:
        return write_to_file(to_file, test_efi, image, plan, ids, patches, diag_on, job)
    disks = list_disks((path, os.path.abspath(__file__)))
    d = choose_disk(disks, lambda d: writable_problem(d, image.size), to,
                    lambda path, p: F('{0} cannot be written. {1}', path, p))
    say()
    say(T('This drive will be ERASED, whole, and left for LibreELEC Hades alone:'))
    show_disk(d)
    if job:
        sb_say_plan(firmware_look(efi_of_this_pc()))
        say()
    if not ask_word(F('Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:', d.name),
                    (d.name,)):
        raise Stop(T('Cancelled. Nothing was written.'))
    unmount_all(d)
    # (the drive is the same one that was shown, and nothing of this system came to use it in between)
    again = [x for x in list_disks((path, os.path.abspath(__file__))) if x.name == d.name]
    if not again or not same_disk(again[0], d) or writable_problem(again[0], image.size):
        raise Stop(T('The drive changed while it was being prepared. Nothing was written: start again.'))
    try:
        fd = os.open(d.path, os.O_RDWR | os.O_EXCL | os.O_CLOEXEC)
    except OSError as e:
        raise Stop(F('{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was '
                     'written.', d.path, e.strerror))
    try:
        capacity = struct.unpack('<Q', fcntl.ioctl(fd, BLKGETSIZE64, b'\0' * 8))[0]
        if capacity != d.size:
            raise Stop(T('The drive gives another size than before. Nothing was written.'))
        say(T('Writing. Do not unplug the drive until this says it is done.'))
        log(f'write: {d.path} ({d.size} bytes, {d.model or "no model"}, serial {d.serial or "none"}, '
            f'{d.transport or "no transport"}): {ids.summary(plan.ids)}' +
            (f'; diagnostics on ({len(diag.line)} and {len(diag.buffer)} places of their kernel line)' if diag_on else '') +
            (f'; Secure Boot with the key {job.key.short()}' if job else ''))
        try:
            written, back, n = write_image(image, fd, capacity, Progress(), patches=patches)
        except (KeyboardInterrupt, Cancelled):
            raise Stop(T('Stopped. The drive is left without a valid system: write it again.'))
        except OSError as e:
            raise Stop(F('Writing failed: {0}. The drive is left without a valid system.', e))
        if job and written == back:
            sb_finish_write(fd, plan, job, efi_of_this_pc())
    finally:
        os.close(fd)
    log(f'write: {n} bytes written, SHA-256 {written}; read back {back}')
    reread(d.path)
    if written != back:
        raise Stop(T('What was read back does NOT match the image: the drive may be failing. Do not use it; write it '
                     'again, or use another drive.'))
    write_done(n, written, diag_on, job)
    return 0


def write_to_file(path, efi, image, plan, ids, patches, diag_on, job):
    '''For the tests: write [IMAGE] --to-file DISK.img [--efivars FOLDER] [--secure-boot]. The image, as onto a drive,
    into a file of a disk that is there already (path, from test_place; as large as the drive: it is not made larger),
    and what Secure Boot writes in the firmware into a folder of EFI variables in the form of efivarfs (efi, from
    test_efivars; None: nothing is written there); never a drive, never the EFI variables of this PC.'''
    if job:
        sb_say_plan(firmware_look(efi))
        say()
    fd = test_open(path)
    try:
        capacity = os.fstat(fd).st_size
        log(f'write: into the file {path} ({capacity} bytes, for the tests): {ids.summary(plan.ids)}' +
            (f'; Secure Boot with the key {job.key.short()}' if job else ''))
        written, back, n = write_image(image, fd, capacity, Progress(), patches=patches)
        if job and written == back:
            sb_finish_write(fd, plan, job, efi)
    finally:
        os.close(fd)
    log(f'write: {n} bytes written, SHA-256 {written}; read back {back}')
    if written != back:
        raise Stop(T('What was read back does NOT match the image: the drive may be failing. Do not use it; write it '
                     'again, or use another drive.'))
    write_done(n, written, diag_on, job)
    return 0


def write_done(n, written, diag_on, job):
    '''What the person reads once the drive is written and read back.'''
    say(F('Done: {0} written and read back, identical (SHA-256 {1}...).', human(n), written[:16]))
    if diag_on:
        say(T('The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the '
              'drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there '
              'DIAG-OFF.TXT again.'))
    if job:
        sb_say_done(job)
        say()
    say(T('Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the '
          'maker). The first start makes the storage as large as the drive.'))
    return 0


def reread(path):
    '''The kernel reads the partition table of the drive again (and says so when it cannot: then at the next plug).'''
    try:
        fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC)
        try:
            fcntl.ioctl(fd, BLKRRPART)
        finally:
            os.close(fd)
    except OSError as e:
        say(F('(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again '
              'to see them.)', e.strerror))


# ------------------------------------------------------------------------------------------------- Secure Boot: DER
# Secure Boot, as the installer for Windows does it (SecureBoot.cs, SecureJob.cs, Fat.cs, Ext4.cs): the key of the PC
# (RSA 2048, made by the program openssl of this system and kept only in the key slot of the storage), its X.509
# certificate, the Authenticode signature of GRUB and of the kernel (the bytes that sbsign 0.9.4 writes for the same
# file, key, certificate and signing time), the request to shim to enrol the key (MokNew, MokAuth, MokTimeout), and the
# secret of the drive. Everything but the making of the key is here, in Python.

def der_len(n):
    if n < 0x80:
        return bytes((n,))
    b = n.to_bytes((n.bit_length() + 7) // 8, 'big')
    return bytes((0x80 | len(b),)) + b


def tlv(tag, content):
    return bytes((tag,)) + der_len(len(content)) + bytes(content)


def der_seq(*parts):
    return tlv(0x30, b''.join(parts))


def der_set(*parts):
    return tlv(0x31, b''.join(parts))


DER_NULL = b'\x05\x00'


def der_oid(dotted):
    n = [int(x) for x in dotted.split('.')]
    body = bytearray((40 * n[0] + n[1],))
    for v in n[2:]:
        chunk = [v & 0x7F]
        v >>= 7
        while v:
            chunk.append(0x80 | (v & 0x7F))
            v >>= 7
        body += bytes(reversed(chunk))
    return tlv(6, bytes(body))


def der_int(v):
    '''INTEGER of a number that is not negative.'''
    b = v.to_bytes(max(1, (v.bit_length() + 7) // 8), 'big')
    return tlv(2, (b'\0' + b) if b[0] & 0x80 else b)


def der_read(buf, at, limit):
    '''(tag, where the element starts, where its content starts, where it ends). Raises ValueError.'''
    if at + 2 > limit:
        raise ValueError('DER: truncated')
    tag, n, first = buf[at], buf[at + 1], at
    at += 2
    if n & 0x80:
        k = n & 0x7F
        if k == 0 or k > 4 or at + k > limit:
            raise ValueError('DER: bad length')
        n = int.from_bytes(buf[at:at + k], 'big')
        at += k
    if at + n > limit:
        raise ValueError('DER: element longer than its container')
    return tag, first, at, at + n


def der_kids(buf, node):
    out, at = [], node[2]
    while at < node[3]:
        k = der_read(buf, at, node[3])
        out.append(k)
        at = k[3]
    return out


def der_whole(buf, node):
    return bytes(buf[node[1]:node[3]])


def der_content(buf, node):
    return bytes(buf[node[2]:node[3]])


def der_unsigned(buf, node):
    if node[0] != 2:
        raise ValueError('DER: not an INTEGER')
    return int.from_bytes(der_content(buf, node), 'big')


OID_RSA = '1.2.840.113549.1.1.1'
OID_SHA256_RSA = '1.2.840.113549.1.1.11'
OID_SHA256 = '2.16.840.1.101.3.4.2.1'
SHA256_INFO = bytes.fromhex('3031300d060960864801650304020105000420')


# ------------------------------------------------------------------------------------------------- Secure Boot: the key

class SbError(Exception):
    '''Secure Boot cannot be done: why (for the person where it was said with T, else in English for the log).'''


def openssl_path():
    '''The program openssl of this system, or None.'''
    return shutil.which('openssl')


class SbKey:
    '''An RSA key of 2048 bits with the public exponent 65537 (SbKey of the installer for Windows). Its one lasting copy
    is the PEM that goes into the key slot of the storage. Signatures are PKCS#1 v1.5 with SHA-256, made with blinding
    and checked with the public key before they are given.'''

    def __init__(self, n, e, d, p, q, dp, dq, qinv):
        if p * q != n or n.bit_length() < 2048 or e != 65537:
            raise ValueError('not an RSA key of 2048 bits or more with the exponent 65537')
        if dp != d % (p - 1) or dq != d % (q - 1) or (qinv * q) % p != 1 or pow(pow(2, e, n), d, n) != 2:
            raise ValueError('the numbers of the key do not go together')
        self.n, self.e, self.d, self.p, self.q, self.dp, self.dq, self.qinv = n, e, d, p, q, dp, dq, qinv
        self.size = (n.bit_length() + 7) // 8

    @classmethod
    def generate(cls):
        '''A new key, made by openssl (genpkey, PKCS#8 to its output: never to a file). Raises SbError.'''
        program = openssl_path()
        if not program:
            raise SbError('no openssl')
        env = {'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LC_ALL': 'C'}
        try:
            r = subprocess.run([program, 'genpkey', '-algorithm', 'RSA', '-pkeyopt', 'rsa_keygen_bits:2048',
                                '-pkeyopt', 'rsa_keygen_pubexp:65537'], stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, timeout=300)
        except (OSError, subprocess.SubprocessError) as e:
            raise SbError(f'openssl could not be run: {e}')
        if r.returncode != 0:
            raise SbError('openssl did not make a key: ' + r.stderr.decode('utf-8', 'replace').strip()[:300])
        try:
            key = cls.from_pem(r.stdout.decode('ascii'))
        except (ValueError, UnicodeDecodeError) as e:
            raise SbError(f'openssl gave something that is not a key of 2048 bits: {e}')
        if key.n.bit_length() != 2048:
            raise SbError(f'openssl gave a key of {key.n.bit_length()} bits')
        return key

    @classmethod
    def from_pem(cls, pem):
        '''The key of a PKCS#8 PEM (the key slot). Raises ValueError.'''
        head, tail = '-----BEGIN PRIVATE KEY-----', '-----END PRIVATE KEY-----'
        a, b = pem.find(head), pem.find(tail)
        if a < 0 or b < a:
            raise ValueError('the key is not a PKCS#8 PEM')
        try:
            der = base64.b64decode(''.join(pem[a + len(head):b].split()), validate=True)
        except (binascii.Error, ValueError):
            raise ValueError('the key is not valid base64')
        top = der_read(der, 0, len(der))
        if top[0] != 0x30 or top[3] != len(der):
            raise ValueError('the key is not a DER sequence')
        k = der_kids(der, top)
        if len(k) < 3 or k[0][0] != 2 or k[1][0] != 0x30 or k[2][0] != 4:
            raise ValueError('the key is not a PrivateKeyInfo')
        if der_whole(der, der_kids(der, k[1])[0]) != der_oid(OID_RSA):
            raise ValueError('the key is not an RSA key')
        inner = der_read(der, k[2][2], k[2][3])
        f = der_kids(der, inner)
        if inner[0] != 0x30 or len(f) < 9:
            raise ValueError('the key is not an RSAPrivateKey')
        return cls(*(der_unsigned(der, f[i]) for i in range(1, 9)))

    def pkcs8(self):
        rsa = der_seq(der_int(0), *(der_int(v) for v in (self.n, self.e, self.d, self.p, self.q, self.dp, self.dq,
                                                          self.qinv)))
        return der_seq(der_int(0), der_seq(der_oid(OID_RSA), DER_NULL), tlv(4, rsa))

    def pem(self):
        '''"-----BEGIN PRIVATE KEY-----", the base64 in lines of 64, "-----END PRIVATE KEY-----", each line ending in
        LF.'''
        b64 = base64.b64encode(self.pkcs8()).decode('ascii')
        return ('-----BEGIN PRIVATE KEY-----\n' + ''.join(b64[i:i + 64] + '\n' for i in range(0, len(b64), 64)) +
                '-----END PRIVATE KEY-----\n')

    def spki(self):
        return spki_of(self.n, self.e)

    def short(self):
        '''The first 4 bytes of the SHA-256 of its SubjectPublicKeyInfo, as 8 hex digits: what its certificate says in
        its name.'''
        return hashlib.sha256(self.spki()).hexdigest()[:8]

    def sign(self, digest):
        '''PKCS#1 v1.5 signature of a SHA-256 (32 bytes).'''
        k = self.size
        em = b'\x00\x01' + b'\xff' * (k - len(SHA256_INFO) - 32 - 3) + b'\x00' + SHA256_INFO + bytes(digest)
        m = int.from_bytes(em, 'big')
        # (blinding: what is raised to the private exponent is not the message, but the message times r^e)
        while True:
            r = int.from_bytes(os.urandom(k), 'big') % self.n
            if r > 1 and math.gcd(r, self.n) == 1:
                break
        c = m * pow(r, self.e, self.n) % self.n
        s1, s2 = pow(c % self.p, self.dp, self.p), pow(c % self.q, self.dq, self.q)
        s = (s2 + self.q * ((self.qinv * (s1 - s2)) % self.p)) * pow(r, -1, self.n) % self.n
        if pow(s, self.e, self.n) != m:
            raise SbError('a signature that was made does not check')
        return s.to_bytes(k, 'big')


def spki_of(n, e):
    '''SubjectPublicKeyInfo of an RSA public key.'''
    return der_seq(der_seq(der_oid(OID_RSA), DER_NULL), tlv(3, b'\0' + der_seq(der_int(n), der_int(e))))


def rsa_public(spki):
    '''(n, e) of a SubjectPublicKeyInfo of RSA. Raises ValueError.'''
    top = der_read(spki, 0, len(spki))
    k = der_kids(spki, top)
    if len(k) != 2 or der_whole(spki, der_kids(spki, k[0])[0]) != der_oid(OID_RSA) or k[1][0] != 3:
        raise ValueError('not an RSA public key')
    bits = der_content(spki, k[1])
    if not bits or bits[0] != 0:
        raise ValueError('not an RSA public key')
    inner = der_read(bits, 1, len(bits))
    f = der_kids(bits, inner)
    if len(f) != 2:
        raise ValueError('not an RSA public key')
    return der_unsigned(bits, f[0]), der_unsigned(bits, f[1])


def rsa_verify(n, e, digest, signature):
    '''Whether signature is the PKCS#1 v1.5 signature with SHA-256 of digest, by the key (n, e).'''
    k = (n.bit_length() + 7) // 8
    if len(signature) != k:
        return False
    s = int.from_bytes(signature, 'big')
    if s >= n:
        return False
    em = pow(s, e, n).to_bytes(k, 'big')
    return em == b'\x00\x01' + b'\xff' * (k - len(SHA256_INFO) - 32 - 3) + b'\x00' + SHA256_INFO + bytes(digest)


# ------------------------------------------------------------------------------------------------- Secure Boot: the certificate

SB_NAME_START = 'LibreELEC Hades Secure Boot '
# The mark of a key of LibreELEC Hades 2.0: an extension that is not critical, the last of the certificate, with the
# OID 2.25.34302950247156877496004037119261977073 (the UUID 19ce8206-23bb-420c-8598-a7748366a9f1) and the INTEGER 2
# (the installer for Windows writes the same 28 bytes)
SB_KEY_MARK = bytes.fromhex('301a061369b3cec181c4bbda889985cca9eec89b9ad3710403020102')
OID_CODE_SIGNING = '1.3.6.1.5.5.7.3.3'


def _ext(oid, critical, value):
    return der_seq(der_oid(oid), tlv(1, b'\xff'), tlv(4, value)) if critical else der_seq(der_oid(oid), tlv(4, value))


def sb_cert_make(key, now, serial=None, mark=True):
    '''A self-signed X.509 v3 certificate of the key (SbCert.Make): serial of 16 random bytes (not negative; serial: the
    16 bytes, for the tests), SHA-256 with RSA, issuer and subject "CN=LibreELEC Hades Secure Boot <YYYY-MM-DD> <8
    hex>", valid from now (UTCTime, now: a time.struct_time in UTC) to 9999-12-31 23:59:59 (GeneralizedTime);
    basicConstraints CA:FALSE (critical), keyUsage digitalSignature (critical), extendedKeyUsage codeSigning,
    subjectKeyIdentifier, and the mark of a key of 2.0 (every key that this program makes has it; mark=False: the
    certificate of the installer for Windows for a key that it did not make, for the tests).'''
    serial = bytearray(os.urandom(16) if serial is None else serial)
    if len(serial) != 16:
        raise ValueError('the serial is 16 bytes')
    serial[0] = (serial[0] & 0x7F) | 0x40
    cn = SB_NAME_START + time.strftime('%Y-%m-%d', now) + ' ' + key.short()
    name = der_seq(der_set(der_seq(der_oid('2.5.4.3'), tlv(0x0C, cn.encode('utf-8')))))
    alg = der_seq(der_oid(OID_SHA256_RSA), DER_NULL)
    spki = key.spki()
    bits = der_kids(spki, der_read(spki, 0, len(spki)))[1]
    ski = hashlib.sha1(spki[bits[2] + 1:]).digest()
    validity = der_seq(tlv(0x17, time.strftime('%y%m%d%H%M%SZ', now).encode('ascii')), tlv(0x18, b'99991231235959Z'))
    extensions = der_seq(_ext('2.5.29.19', True, der_seq()),
                         _ext('2.5.29.15', True, b'\x03\x02\x07\x80'),
                         _ext('2.5.29.37', False, der_seq(der_oid(OID_CODE_SIGNING))),
                         _ext('2.5.29.14', False, tlv(4, ski)),
                         SB_KEY_MARK if mark else b'')
    tbs = der_seq(tlv(0xA0, der_int(2)), tlv(2, bytes(serial)), alg, name, validity, name, spki, tlv(0xA3, extensions))
    return der_seq(tbs, alg, tlv(3, b'\0' + key.sign(hashlib.sha256(tbs).digest())))


def sb_cert_parts(cert):
    '''{tbs, serial, issuer, subject, spki, algorithm, signature, validity, extensions}: the parts of a certificate
    (each as its whole DER element; extensions: the elements of its list, or None). Raises ValueError.'''
    top = der_read(cert, 0, len(cert))
    if top[0] != 0x30 or top[3] != len(cert):
        raise ValueError('not one X.509 certificate')
    k = der_kids(cert, top)
    if len(k) != 3 or k[0][0] != 0x30 or k[2][0] != 3:
        raise ValueError('not an X.509 certificate')
    t = der_kids(cert, k[0])
    i = 1 if t and t[0][0] == 0xA0 else 0
    if len(t) < i + 6:
        raise ValueError('a certificate with too few fields')
    bits = der_content(cert, k[2])
    exts = None
    for x in t[i + 6:]:
        if x[0] == 0xA3:
            inner = der_kids(cert, x)
            if len(inner) != 1 or inner[0][0] != 0x30:
                raise ValueError('a list of extensions that is not one')
            exts = [der_whole(cert, e) for e in der_kids(cert, inner[0])]
    return {'tbs': der_whole(cert, k[0]), 'version': der_whole(cert, t[0]) if i else None,
            'serial': der_whole(cert, t[i]), 'issuer': der_whole(cert, t[i + 2]),
            'validity': der_whole(cert, t[i + 3]), 'subject': der_whole(cert, t[i + 4]),
            'spki': der_whole(cert, t[i + 5]), 'tbs_algorithm': der_whole(cert, t[i + 1]),
            'algorithm': der_whole(cert, k[1]), 'signature': bits[1:] if bits[:1] == b'\0' else b'', 'extensions': exts}


def sb_cert_check(cert, key, now=None):
    '''None where the certificate is one that this program, or the installer for Windows, made for that key: its name,
    its public key, its signature, its validity and its extensions (the mark of 2.0, or none: a key made before 2.0).
    Else what is wrong.'''
    try:
        p = sb_cert_parts(cert)
        if p['spki'] != key.spki():
            return 'its public key is not the key\'s'
        if p['issuer'] != p['subject']:
            return 'it is not self-signed (issuer and subject differ)'
        s = p['subject']
        node = der_read(s, 0, len(s))
        rdn = der_kids(s, node)
        atv = der_kids(s, rdn[0]) if len(rdn) == 1 else []
        pair = der_kids(s, atv[0]) if len(atv) == 1 else []
        if len(pair) != 2 or der_whole(s, pair[0]) != der_oid('2.5.4.3') or pair[1][0] != 0x0C:
            return 'its subject is not one common name'
        cn = der_content(s, pair[1]).decode('utf-8', 'replace')
        if not cn.startswith(SB_NAME_START) or not cn.endswith(' ' + key.short()):
            return 'its subject is ' + cn
        v = p['validity']
        times = der_kids(v, der_read(v, 0, len(v)))
        if len(times) != 2 or times[0][0] != 0x17 or times[1][0] != 0x18 or der_content(v, times[1])[:4] != b'9999':
            return 'it does not last to the year 9999'
        start = der_content(v, times[0]).decode('ascii', 'replace')
        if not re.fullmatch(r'\d{12}Z', start):
            return 'its start is not a UTCTime'
        year = int(start[:2])
        begins = calendar.timegm(time.strptime(('19' if year >= 50 else '20') + start[:12], '%Y%m%d%H%M%S'))
        if begins > (time.time() if now is None else now) + 300:
            return 'it starts in the future'
        if len(p['serial']) != 2 + 16:
            return 'its serial is not 16 bytes'
        if p['algorithm'] != der_seq(der_oid(OID_SHA256_RSA), DER_NULL) or p['tbs_algorithm'] != p['algorithm']:
            return 'its signature is not SHA-256 with RSA'
        if p['version'] != tlv(0xA0, der_int(2)):
            return 'it is not an X.509 v3 certificate'
        spki = key.spki()
        bits = der_kids(spki, der_read(spki, 0, len(spki)))[1]
        meant = [_ext('2.5.29.19', True, der_seq()), _ext('2.5.29.15', True, b'\x03\x02\x07\x80'),
                 _ext('2.5.29.37', False, der_seq(der_oid(OID_CODE_SIGNING))),
                 _ext('2.5.29.14', False, tlv(4, hashlib.sha1(spki[bits[2] + 1:]).digest()))]
        if p['extensions'] not in (meant, meant + [SB_KEY_MARK]):
            return 'its extensions are not the ones that were meant'
        if not rsa_verify(key.n, key.e, hashlib.sha256(p['tbs']).digest(), p['signature']):
            return 'its signature does not verify'
        return None
    except (ValueError, IndexError) as e:
        return str(e) or type(e).__name__


def sb_cert_marked(cert):
    '''Whether the certificate carries the mark of a key of 2.0.'''
    try:
        return SB_KEY_MARK in (sb_cert_parts(cert)['extensions'] or [])
    except ValueError:
        return False


# ------------------------------------------------------------------------------------------------- Secure Boot: Authenticode

class PeFile:
    '''A PE file whose signature is made or read (sbsigntools, src/image.c: the same regions, the same padding, the
    same "endjunk", the same checksum). data is not changed: a file whose regions end past its size is padded in a
    copy.'''

    def __init__(self, data):
        self.buf = bytes(data)
        self._parse()
        self._regions()
        # (an image whose regions end past its size, rounded to 8, is padded with zeros and read again, and the padding
        # is hashed: sbsign's image_load(), "reparse")
        if self.data_size > len(self.buf):
            self.buf += bytes(self.data_size - len(self.buf))
            self._parse()
            self._regions()

    def _parse(self):
        b = self.buf
        if len(b) < 64 or b[:2] != b'MZ':
            raise ValueError('not a PE file (no MZ header)')
        pe = _u32(b, 0x3C)
        if pe + 24 > len(b) or b[pe:pe + 4] != b'PE\0\0':
            raise ValueError('not a PE file (no PE header)')
        machine, self.sections = _u16(b, pe + 4), _u16(b, pe + 6)
        opt_size, opt = _u16(b, pe + 20), pe + 24
        magic = _u16(b, opt)
        if machine in (0x8664, 0xAA64):
            if magic != 0x20B:
                raise ValueError('invalid a.out machine type')
            dd, least = opt + 112, 112
        elif machine in (0x14C, 0x1C2):
            if magic != 0x10B:
                raise ValueError('invalid a.out machine type')
            dd, least = opt + 96, 96
        else:
            raise ValueError('invalid PE header magic')
        if opt_size < least + 8 * 5:
            raise ValueError('PE optional header too small for the certificate table entry')
        self.checksum_at = opt + 64
        self.header_size = _u32(b, opt + 60)
        self.sigdir_at = dd + 8 * 4
        self.cert_addr, self.cert_size = _u32(b, self.sigdir_at), _u32(b, self.sigdir_at + 4)
        self.scn_at = opt + opt_size
        if self.scn_at + 40 * self.sections > len(b):
            raise ValueError('section table past the end of the file')

    def _regions(self):
        b = self.buf
        regions = [(0, self.checksum_at), (self.checksum_at + 4, self.sigdir_at - (self.checksum_at + 4)),
                   (self.sigdir_at + 8, self.header_size - (self.sigdir_at + 8))]
        nbytes = self.checksum_at + 4 + self.sigdir_at - (self.checksum_at + 4) + 8 + self.header_size - (self.sigdir_at + 8)
        for i in range(self.sections):
            s = self.scn_at + 40 * i
            size, offset = _u32(b, s + 16), _u32(b, s + 20)
            if size == 0:
                continue
            regions.append((offset, size))
            nbytes += size
        regions.sort(key=lambda r: r[0])
        if nbytes + self.cert_size < len(b):
            # (sbsign starts the region of what is left at the sum of the sizes, not at the end of the last region)
            regions.append((nbytes, len(b) - nbytes - self.cert_size))
        last = regions[-1]
        self.regions = regions
        self.data_size = (last[0] + last[1] + 7) & ~7
        for at, n in regions:
            if at < 0 or n < 0 or at + n > max(len(b), self.data_size):
                raise ValueError('a region of the file is past its end')

    def digest(self):
        h, view = hashlib.sha256(), memoryview(self.buf)
        for at, n in self.regions:
            h.update(view[at:at + n])
        return h.digest()

    def signatures(self):
        '''The PKCS#7 of each WIN_CERTIFICATE (revision 2.0, type 2) of the certificate table.'''
        out = []
        if self.cert_size == 0:
            return out
        at, end = self.cert_addr, self.cert_addr + self.cert_size
        if end > len(self.buf):
            raise ValueError('the certificate table is past the end of the file')
        while at + 8 <= end:
            length, revision, kind = _u32(self.buf, at), _u16(self.buf, at + 4), _u16(self.buf, at + 6)
            if length < 8 or at + length > end:
                break
            if revision == 0x200 and kind == 2:
                out.append(self.buf[at + 8:at + length])
            at += (length + 7) & ~7
        return out

    def signed_bytes(self, pkcs7):
        '''The file with the signature appended, as sbsign's image_add_signature() and image_write() do.'''
        if self.cert_size:
            raise ValueError('the file is signed already')
        total = len(pkcs7) + 8
        sig = struct.pack('<IHH', total, 0x200, 2) + pkcs7 + bytes(((total + 7) & ~7) - total)
        data = self.data_size
        out = bytearray(self.buf[:data] + sig)
        struct.pack_into('<II', out, self.sigdir_at, data, len(sig))
        c = _pe_sum(0, out, 0, self.checksum_at)
        c = _pe_sum(c, out, self.checksum_at + 4, data - (self.checksum_at + 4))
        c = _pe_sum(c, out, data, len(sig))
        struct.pack_into('<I', out, self.checksum_at, (c + data + len(sig)) & 0xFFFFFFFF)
        return bytes(out)


def _pe_sum(csum, data, at, count):
    '''The PE checksum over a piece of the file (image_pecoff_update_checksum()): 16-bit words, little endian, each
    added with its carry folded back; an odd last byte alone. (The folded sum of all of them at once is the same
    number: 0 only where everything is 0, else what the sum is modulo 0xFFFF, with 0xFFFF for 0.)'''
    words = array.array('H', bytes(data[at:at + count - (count & 1)]))
    if sys.byteorder != 'little':
        words.byteswap()
    total = csum + sum(words) + (data[at + count - 1] if count & 1 else 0)
    return 0 if total == 0 else (total - 1) % 0xFFFF + 1


OID_SIGNED_DATA, OID_CONTENT_TYPE = '1.2.840.113549.1.7.2', '1.2.840.113549.1.9.3'
OID_MESSAGE_DIGEST, OID_SIGNING_TIME, OID_SMIME_CAPS = '1.2.840.113549.1.9.4', '1.2.840.113549.1.9.5', '1.2.840.113549.1.9.15'
OID_SPC_INDIRECT, OID_SPC_PE_IMAGE = '1.3.6.1.4.1.311.2.1.4', '1.3.6.1.4.1.311.2.1.15'


def _smime_caps():
    '''The SMIMECapabilities that OpenSSL 3 puts in a signature made by PKCS7_sign_add_signer() without
    PKCS7_NOSMIMECAP (what sbsign does): AES-256, -192 and -128 in CBC, 3DES, RC2 with 128, 64 and 40 bits, DES.'''
    rc2 = der_oid('1.2.840.113549.3.2')
    return der_seq(der_seq(der_oid('2.16.840.1.101.3.4.1.42')), der_seq(der_oid('2.16.840.1.101.3.4.1.22')),
                   der_seq(der_oid('2.16.840.1.101.3.4.1.2')), der_seq(der_oid('1.2.840.113549.3.7')),
                   der_seq(rc2, der_int(128)), der_seq(rc2, der_int(64)), der_seq(der_oid('1.3.14.3.2.7')),
                   der_seq(rc2, der_int(40)))


def _spc_indirect(pe_digest):
    # ("<<<Obsolete>>>" in UTF-16BE, as sbsigntools writes it: idc.c, obsolete[])
    image = der_seq(tlv(3, b'\0'), tlv(0xA0, tlv(0xA2, tlv(0x80, '<<<Obsolete>>>'.encode('utf-16-be')))))
    return der_seq(der_seq(der_oid(OID_SPC_PE_IMAGE), image),
                   der_seq(der_seq(der_oid(OID_SHA256), DER_NULL), tlv(4, pe_digest)))


def _signed_attributes(idc, signing_time):
    # (the messageDigest is the hash of the SEQUENCE without its tag and length: sbsign's idc.c writes buf+2, len-2)
    content = der_content(idc, der_read(idc, 0, len(idc)))
    attrs = [der_seq(der_oid(OID_CONTENT_TYPE), der_set(der_oid(OID_SPC_INDIRECT))),
             der_seq(der_oid(OID_SIGNING_TIME), der_set(tlv(0x17, signing_time.encode('ascii')))),
             der_seq(der_oid(OID_MESSAGE_DIGEST), der_set(tlv(4, hashlib.sha256(content).digest()))),
             der_seq(der_oid(OID_SMIME_CAPS), der_set(_smime_caps()))]
    # (DER: the elements of a SET OF in the order of their encodings)
    return b''.join(sorted(attrs))


def _pkcs7(pe_digest, cert, key, signing_time):
    idc = _spc_indirect(pe_digest)
    attrs = _signed_attributes(idc, signing_time)
    sig = key.sign(hashlib.sha256(der_set(attrs)).digest())
    parts = sb_cert_parts(cert)
    sha = der_seq(der_oid(OID_SHA256), DER_NULL)
    signer = der_seq(der_int(1), der_seq(parts['issuer'], parts['serial']), sha, tlv(0xA0, attrs),
                     der_seq(der_oid(OID_RSA), DER_NULL), tlv(4, sig))
    signed = der_seq(der_int(1), der_set(sha), der_seq(der_oid(OID_SPC_INDIRECT), tlv(0xA0, idc)), tlv(0xA0, cert),
                     der_set(signer))
    return der_seq(der_oid(OID_SIGNED_DATA), tlv(0xA0, signed))


def authenticode_parse(p7):
    '''(the hash of the image, the signed attributes as a SET, the signature, the certificate) of a signature. Raises
    ValueError.'''
    top = der_read(p7, 0, len(p7))
    t = der_kids(p7, top)
    if len(t) != 2 or der_whole(p7, t[0]) != der_oid(OID_SIGNED_DATA) or t[1][0] != 0xA0:
        raise ValueError('not a PKCS#7 signedData')
    sd = der_kids(p7, der_kids(p7, t[1])[0])
    # (version, digest algorithms, content, [0] certificates, signer infos)
    if len(sd) != 5 or sd[3][0] != 0xA0:
        raise ValueError('a signedData with an unexpected shape')
    ci = der_kids(p7, sd[2])
    if der_whole(p7, ci[0]) != der_oid(OID_SPC_INDIRECT):
        raise ValueError('not Authenticode content')
    idc_node = der_kids(p7, ci[1])[0]
    dig = der_kids(p7, der_kids(p7, idc_node)[1])
    if der_whole(p7, der_kids(p7, dig[0])[0]) != der_oid(OID_SHA256):
        raise ValueError('the image hash is not SHA-256')
    pe_digest = der_content(p7, dig[1])
    cert = der_whole(p7, der_kids(p7, sd[3])[0])
    signers = der_kids(p7, sd[4])
    if len(signers) != 1:
        raise ValueError('not one signer')
    si = der_kids(p7, signers[0])
    if len(si) != 6 or si[3][0] != 0xA0 or si[5][0] != 4:
        raise ValueError('a signer with an unexpected shape')
    attributes = b'\x31' + der_len(si[3][3] - si[3][2]) + der_content(p7, si[3])
    md = ctype = None
    for a in der_kids(p7, si[3]):
        parts = der_kids(p7, a)
        name, value = der_whole(p7, parts[0]), der_kids(p7, parts[1])[0]
        if name == der_oid(OID_MESSAGE_DIGEST):
            md = der_content(p7, value)
        if name == der_oid(OID_CONTENT_TYPE):
            ctype = der_whole(p7, value)
    if ctype != der_oid(OID_SPC_INDIRECT):
        raise ValueError('the contentType attribute is not Authenticode')
    if md != hashlib.sha256(der_content(p7, idc_node)).digest():
        raise ValueError('the messageDigest attribute is not the hash of the content')
    return pe_digest, attributes, der_content(p7, si[5]), cert


def authenticode_verify(data, cert):
    '''None where the file has exactly one signature, made with this certificate, over this very file; else what is
    wrong.'''
    try:
        pe = PeFile(data)
        sigs = pe.signatures()
        if len(sigs) != 1:
            return f'{len(sigs)} signatures, one expected'
        pe_digest, attributes, signature, signer = authenticode_parse(sigs[0])
        if pe_digest != pe.digest():
            return 'the signature is not of this file'
        if signer != cert:
            return 'signed with another certificate'
        n, e = rsa_public(sb_cert_parts(cert)['spki'])
        if not rsa_verify(n, e, hashlib.sha256(attributes).digest(), signature):
            return 'the signature does not verify with the certificate'
        return None
    except (ValueError, IndexError, struct.error) as e:
        return str(e) or type(e).__name__


def signing_time_now():
    return time.strftime('%y%m%d%H%M%SZ', time.gmtime())


def authenticode_sign(data, key, cert, signing_time):
    '''The file, signed (Authenticode.Sign). It is not signed already; the signature is checked (its hash, and its RSA
    signature with the public key of the certificate) before it is given. signing_time: YYMMDDHHMMSSZ.'''
    if not re.fullmatch(r'\d{12}Z', signing_time or ''):
        raise ValueError('signing time: YYMMDDHHMMSSZ')
    pe = PeFile(data)
    if pe.cert_size:
        raise ValueError('the file is signed already')
    signed = pe.signed_bytes(_pkcs7(pe.digest(), cert, key, signing_time))
    wrong = authenticode_verify(signed, cert)
    if wrong is not None:
        raise ValueError('the signature that was made does not check: ' + wrong)
    return signed


# ------------------------------------------------------------------------------------------------- Secure Boot: shim's variables

X509_GUID = 'a5c059a1-94e4-4aa7-87b5-ab155c2bf072'
DB_GUID = 'd719b2cb-3d3a-4596-a3bc-dad00e67656f'
GLOBAL_GUID = '8be4df61-93ca-11d2-aa0d-00e098032b8c'
# (the SHA-256 of the certificates of Microsoft that shim is signed by: Microsoft Corporation UEFI CA 2011, Microsoft
# UEFI CA 2023)
MICROSOFT_THIRD_PARTY = ('48e99b991f57fc52f76149599bff0a58c47154229b9f8d603ac40d3500248507',
                         'f6124e34125bee3fe6d79a574eaa7b91c0e7bd9d929c1a321178efd611dad901')


def mok_new(cert):
    '''An EFI_SIGNATURE_LIST of one X.509 certificate: the type, the sizes (28 + 16 + the certificate; no header; 16 +
    the certificate), the owner of the signature (shim's GUID, as mokutil writes it) and the certificate.'''
    size = 16 + len(cert)
    return (uuid.UUID(X509_GUID).bytes_le + struct.pack('<III', 28 + size, 0, size) + uuid.UUID(SHIM_GUID).bytes_le +
            bytes(cert))


def mok_auth(new, code):
    '''SHA-256 of MokNew and the password in UTF-16LE, with no terminator (MokManager: compute_pw_hash).'''
    return hashlib.sha256(bytes(new) + code.encode('utf-16-le')).digest()


def mok_timeout():
    '''INT32 -1: MokManager goes to its menu with no countdown to lose.'''
    return struct.pack('<i', -1)


def mok_code():
    '''A code of four digits, from the digits of the top row, which read the same with any layout of the keyboard of
    the firmware.'''
    while True:
        v = _u32(os.urandom(4), 0)
        if v < 4294960000:
            return f'{v % 10000:04d}'


def cert_hashes(database):
    '''The SHA-256 of each certificate of each list of type X.509 of a signature database (db).'''
    found, at = [], 0
    while at + 28 <= len(database):
        size, header, each = struct.unpack_from('<iii', database, at + 16)
        if size < 28 or at + size > len(database) or header < 0 or each < 16 or 28 + header > size:
            break
        if bytes(database[at:at + 16]) == uuid.UUID(X509_GUID).bytes_le:
            s = at + 28 + header
            while s + each <= at + size:
                found.append(hashlib.sha256(database[s + 16:s + each]).hexdigest())
                s += each
        at += size
    return found


def mok_pending(efi):
    '''Whether a request of LibreELEC Hades to enrol a key is waiting in the firmware (its MokNew).'''
    try:
        v = efi.get('MokNew', SHIM_GUID)
    except OSError:
        return False
    return v is not None and SB_NAME_START.encode() in v[1]


def mok_request(efi, cert, code):
    '''(written, what happened for the log, the steps): MokNew, MokAuth and MokTimeout written one after the other
    and read back (Enroll.Write); if any of them fails, those that were written are deleted and nothing is left. A
    MokNew that is there and is not LibreELEC Hades's (somebody else's pending request) is left alone.'''
    steps = []
    try:
        pending = efi.get('MokNew', SHIM_GUID)
    except OSError as e:
        return False, f'MokNew cannot be read ({e})', steps
    if pending is not None and SB_NAME_START.encode() not in pending[1]:
        return False, f'a MokNew that is not LibreELEC Hades\'s is pending ({len(pending[1])} bytes): left as it is', steps
    new = mok_new(cert)
    values = (('MokNew', new), ('MokAuth', mok_auth(new, code)), ('MokTimeout', mok_timeout()))
    written = []
    try:
        for name, value in values:
            efi.set(name, SHIM_GUID, EFI_NV_BS_RT, value)
            written.append(name)
            back = efi.get(name, SHIM_GUID)
            same = back is not None and back[1] == value and back[0] & EFI_NV_BS_RT == EFI_NV_BS_RT
            steps.append(f'{name}: {len(value)} bytes, ' + ('read back the same' if same else 'NOT the same when read back'))
            if not same:
                raise OSError(errno.EIO, f'{name} is not what was written when it is read back')
        return True, 'MokNew, MokAuth and MokTimeout written and read back', steps
    except OSError as e:
        for name in written:
            try:
                efi.delete(name, SHIM_GUID)
                steps.append(f'{name}: deleted')
            except OSError as again:
                steps.append(f'{name}: could not be deleted ({again})')
        return False, f'the request to enrol the key failed ({e})', steps


# ------------------------------------------------------------------------------------------------- Secure Boot: the system partition
# The changes that Secure Boot makes to the system partition of an image (a FAT16), as the installer for Windows makes
# them (Fat.cs), on what the scan of the image collected, as patches: the boot loader becomes shim, GRUB and the kernel
# go in signed with the key of the PC, and the certificate goes in beside them. Nothing is changed in place: the new
# contents go into free clusters, the old chains are freed, and both FATs are written alike.
SB_CERT_NAME = 'HADES-SB.CER'


class Fat16:
    '''A FAT16 file system, read through read(offset, length) of its partition (size bytes): its two FATs, its root
    directory, the clusters that are asked for. Raises ValueError where it is not a FAT16 that this program knows.'''

    def __init__(self, read, size):
        self.read = read
        boot = read(0, SECTOR)
        if len(boot) < SECTOR or boot[510:512] != b'\x55\xaa':
            raise ValueError('it has no boot sector')
        per_sector, spc, self.reserved, self.fats = _u16(boot, 11), boot[13], _u16(boot, 14), boot[16]
        self.root_entries, total, self.fat_sectors = _u16(boot, 17), _u16(boot, 19), _u16(boot, 22)
        total = total or _u32(boot, 32)
        if (per_sector != SECTOR or not 1 <= spc <= 128 or spc & (spc - 1) or self.reserved < 1 or
                not 1 <= self.fats <= 2 or self.root_entries < 16 or self.root_entries % 16 or self.fat_sectors < 1 or
                total * SECTOR > size):
            raise ValueError('its file system is not a FAT that this program knows')
        self.cluster_bytes = spc * SECTOR
        self.fat_at = self.reserved * SECTOR
        self.root_at = self.fat_at + self.fats * self.fat_sectors * SECTOR
        self.data_at = self.root_at + self.root_entries * 32
        clusters = (total * SECTOR - self.data_at) // self.cluster_bytes
        # (the kinds of FAT are told apart by how many clusters they have, and by nothing else)
        if not 4085 <= clusters < 65525:
            raise ValueError('its file system is not FAT16')
        self.clusters = clusters
        if self.fat_sectors * SECTOR < 2 * (clusters + 2):
            raise ValueError('its FAT is too small for its clusters')
        fat = read(self.fat_at, self.fat_sectors * SECTOR)
        self.table = list(struct.unpack_from(f'<{clusters + 2}H', fat))
        self.same_fats = self.fats == 1 or read(self.fat_at + self.fat_sectors * SECTOR, self.fat_sectors * SECTOR) == fat
        self.root = read(self.root_at, self.root_entries * 32)

    def cluster_at(self, c):
        return self.data_at + (c - 2) * self.cluster_bytes

    def cluster(self, c):
        return self.read(self.cluster_at(c), self.cluster_bytes)

    def chain(self, first, most):
        '''The clusters of a chain from first, when it is a whole one of at most most clusters; None where it is not
        (it leaves the partition, reaches a free, reserved or bad cluster, comes back to itself, or is longer).'''
        out, seen, c = [], set(), first
        while True:
            if c < 2 or c > self.clusters + 1 or len(out) >= most or c in seen:
                return None
            seen.add(c)
            out.append(c)
            nxt = self.table[c]
            if nxt >= 0xFFF8:
                return out
            if nxt < 2 or nxt == 0xFFF7:
                return None
            c = nxt


class DirEnt:
    def __init__(self, offset, long_at, name, attr, first, size):
        self.offset, self.long_at, self.name, self.attr, self.first, self.size = offset, long_at, name, attr, first, size

    @property
    def folder(self):
        return bool(self.attr & 0x10)


def dir_list(d):
    '''The entries of a directory (its bytes), in its order, up to the first that is the end of it. ".", "..", the
    label of the volume and deleted entries are left out. A long name counts only when it is whole and belongs to the
    entry after it (SbDir.List).'''
    out, long_name, nxt, chk, first_long = [], None, 0, 0, -1
    for e in range(0, len(d) - 31, 32):
        if d[e] == 0:
            break
        if d[e] == 0xE5:
            long_name = None
            continue
        if d[e + 11] & 0x3F == 0x0F:
            order = d[e] & 0x3F
            if d[e] & 0x40:
                long_name, nxt, chk, first_long = '', order, d[e + 13], e
            if long_name is None or order < 1 or order != nxt or d[e + 13] != chk:
                long_name = None
                continue
            long_name = _long_part(d, e) + long_name
            nxt = order - 1
            continue
        whole = long_name is not None and nxt == 0 and chk == _short_sum(d, e)
        spelled, start_long, long_name = (long_name if whole else None), (first_long if whole else -1), None
        if d[e + 11] & 0x08:
            continue
        if d[e] == ord('.') and spelled is None:
            continue
        out.append(DirEnt(e, start_long, spelled if spelled is not None else _short_name(d, e), d[e + 11],
                          _u16(d, e + 26), _u32(d, e + 28)))
    return out


def dir_find(entries, name):
    return next((x for x in entries if x.name.lower() == name.lower()), None)


def dir_free_slot(d, *taken):
    '''The entry that a new file takes: the first that is free or deleted; -1: none.'''
    return next((e for e in range(0, len(d) - 31, 32) if d[e] in (0, 0xE5) and e not in taken), -1)


def dir_new_entry(name11, lower_case, times_of, first, size):
    '''A short entry for a new file: the name as 11 bytes ("GRUBX64 EFI"), the flags that say its parts are lower case
    (0x18: both), the times of another entry, its first cluster and its size.'''
    e = bytearray(32)
    e[0:11] = name11.encode('ascii')
    e[11] = 0x20
    e[12] = lower_case
    # (creation time, its tenths and date, the last access date, [the high word of the cluster], the write time and date)
    e[13:26] = times_of[13:26]
    e[20] = e[21] = 0
    struct.pack_into('<HI', e, 26, first, size)
    return bytes(e)


class SbSystem:
    '''What the scan of an image collected of it for Secure Boot (SbCollector): the metadata of its system partition
    (boot sector, FATs, root directory), /EFI/BOOT, bootx64.efi (GRUB), KERNEL, shimx64.efi and mmx64.efi of
    /secureboot, and the storage partition whole (its key slot). known: everything was found as it has to be; why:
    else, why not (in English, for the log: the person reads sb_cannot); kind: 'changed' (it was made to start with
    Secure Boot before: name, the file that says so) or 'old' (it has not the programs of Secure Boot), else None.'''

    def __init__(self):
        self.known, self.why = False, 'not read'
        self.kind, self.name = None, ''
        self.fat = self.kernel = self.grub = None
        self.meta = b''
        self.boot_dir, self.boot_dir_chain = b'', []
        self.grub_bytes = self.kernel_bytes = self.shim_bytes = self.mm_bytes = b''
        self.grub_chain = self.kernel_chain = []
        self.storage = None
        self.rereads = self.passes = 0


class SbCollector:
    '''Collects, as the scan of the image goes by (forward only: the image may be compressed), what the change needs:
    the metadata of the system partition, the directories /secureboot, /EFI and /EFI/BOOT, the contents of bootx64.efi,
    KERNEL and the two files of /secureboot, and the storage (at most 64 MiB). A cluster that came by before the entry
    that names it was read is read again in a pass of its own, at the end (at most eight passes).'''

    def __init__(self, system, storage):
        self.sys_start, self.sys_size = system[0], system[1]
        self.st_start, self.st_size = storage[0], storage[1]
        self.s = SbSystem()
        self.failed = False
        self.meta, self.data_at = bytearray(), None
        self.fat = None
        self.have, self.missed = {}, set()
        self.root_done = self.sec_done = self.efi_done = self.boot_done = False
        self.sec_chain = self.efi_chain = self.boot_chain = self.shim_chain = self.mm_chain = None
        self.shim = self.mm = None
        self.storage = bytearray() if storage[1] <= 64 * 1024 * 1024 else None
        self.cur = (0, b'')

    def fail(self, why, kind=None, name=''):
        self.failed, self.s.known, self.s.why, self.s.kind, self.s.name = True, False, why, kind, name

    def feed(self, piece, done):
        '''A piece of the image, from its offset done.'''
        if self.failed:
            return
        try:
            a, b = done, done + len(piece)
            lo, hi = max(a, self.sys_start), min(b, self.sys_start + self.sys_size)
            if lo < hi:
                self._feed_system(lo - self.sys_start, memoryview(piece)[lo - a:hi - a])
            if self.storage is not None:
                lo, hi = max(a, self.st_start), min(b, self.st_start + self.st_size)
                # (the storage in one piece, from its start: what is missing is read again at the end)
                if lo < hi and lo - self.st_start == len(self.storage):
                    self.storage += piece[lo - a:hi - a]
        except (ValueError, IndexError, struct.error) as e:
            self.fail(str(e))

    def _feed_system(self, at, view):
        self.cur = (at, view)
        if self.data_at is None or len(self.meta) < self.data_at:
            if at <= len(self.meta) < at + len(view):
                self.meta += view[len(self.meta) - at:min(len(view), 4 * 1024 * 1024 - at)]
        if self.fat is not None:
            cb = self.fat.cluster_bytes
            first, last = max(at, self.fat.data_at), at + len(view)
            if first < last:
                for c in range((first - self.fat.data_at) // cb + 2, (last - 1 - self.fat.data_at) // cb + 3):
                    if c in self.have and len(self.have[c]) < cb:
                        self._copy(c)
        self._advance()

    def _copy(self, c):
        '''What of the cluster c is in the piece that is being fed (in order: a cluster is taken from its start).'''
        at, view = self.cur
        cs = self.fat.cluster_at(c)
        got = self.have[c]
        lo, hi = cs + len(got), min(cs + self.fat.cluster_bytes, at + len(view))
        if at <= lo < hi:
            got += view[lo - at:hi - at]

    def _want(self, c):
        '''A cluster is wanted: where what the stream gave before this piece had part of it, it is read again.'''
        cb = self.fat.cluster_bytes
        if c in self.have and len(self.have[c]) >= cb:
            return
        if self.fat.cluster_at(c) < self.cur[0]:
            self.missed.add(c)
            return
        self.have.setdefault(c, bytearray())
        self._copy(c)

    def _complete(self, chain):
        cb = self.fat.cluster_bytes
        return all(c in self.have and len(self.have[c]) >= cb for c in chain)

    def _join(self, chain, size=None):
        whole = b''.join(bytes(self.have[c]) for c in chain)
        return whole if size is None else whole[:size]

    def _chain_of(self, d, file):
        '''The chain of a file or folder; None where it is not whole, or not as long as its size says (a folder: at most
        64 clusters).'''
        if d.first < 2:
            return None
        need = (d.size + self.fat.cluster_bytes - 1) // self.fat.cluster_bytes if file else 64
        if file and (d.size == 0 or need > self.fat.clusters):
            return None
        chain = self.fat.chain(d.first, need)
        return None if chain is None or (file and len(chain) != need) else chain

    def _try_meta(self):
        if self.data_at is None:
            if len(self.meta) < SECTOR:
                return False
            m = self.meta
            per_sector, spc, reserved, fats = _u16(m, 11), m[13], _u16(m, 14), m[16]
            entries, fat_sectors = _u16(m, 17), _u16(m, 22)
            if (m[510:512] != b'\x55\xaa' or per_sector != SECTOR or spc < 1 or spc & (spc - 1) or not 1 <= fats <= 2 or
                    fat_sectors < 1 or reserved < 1 or entries < 16 or entries % 16):
                self.fail('the system partition is not a FAT16 that this program knows')
                return False
            self.data_at = (reserved + fats * fat_sectors) * SECTOR + entries * 32
            if self.data_at > 4 * 1024 * 1024:
                self.fail('the metadata of its file system is larger than expected')
                return False
        if len(self.meta) < self.data_at:
            return False
        meta = bytes(self.meta[:self.data_at])
        try:
            f = Fat16(lambda o, n: meta[o:o + n], self.sys_size)
        except ValueError as e:
            self.fail(f'the system partition is not a FAT16 that this program knows ({e})')
            return False
        if not f.same_fats:
            self.fail('the two FATs of the system partition differ')
            return False
        self.fat = self.s.fat = f
        self.s.meta = meta
        return True

    def _advance(self):
        if self.failed or (self.fat is None and not self._try_meta()):
            return
        progress = True
        while progress and not self.failed:
            progress = False
            if not self.root_done:
                self._root()
                progress = True
            elif self.sec_chain and not self.sec_done and self._complete(self.sec_chain):
                self._secure()
                progress = True
            elif self.efi_chain and not self.efi_done and self._complete(self.efi_chain):
                self._efi()
                progress = True
            elif self.boot_chain and not self.boot_done and self._complete(self.boot_chain):
                self._boot()
                progress = True

    def _root(self):
        self.root_done = True
        root = dir_list(self.fat.root)
        sec = dir_find(root, 'secureboot')
        if sec is None or not sec.folder:
            self.fail('the image has no /secureboot folder', 'old')
            return
        efi, kernel = dir_find(root, 'EFI'), dir_find(root, 'KERNEL')
        if efi is None or not efi.folder:
            return self.fail('the image has no /EFI folder')
        if kernel is None or kernel.folder:
            return self.fail('the image has no /KERNEL file')
        if dir_find(root, SB_CERT_NAME) is not None:
            return self.fail(f'the image has a {SB_CERT_NAME} already', 'changed', SB_CERT_NAME)
        self.sec_chain, self.efi_chain = self._chain_of(sec, False), self._chain_of(efi, False)
        self.s.kernel_chain = self._chain_of(kernel, True)
        if not self.sec_chain or not self.efi_chain or not self.s.kernel_chain:
            return self.fail('the chain of /secureboot, of /EFI or of /KERNEL is broken')
        self.s.kernel = kernel
        for c in self.sec_chain + self.efi_chain + self.s.kernel_chain:
            self._want(c)

    def _secure(self):
        self.sec_done = True
        entries = dir_list(self._join(self.sec_chain))
        self.shim, self.mm = dir_find(entries, 'shimx64.efi'), dir_find(entries, 'mmx64.efi')
        if any(x is None or x.folder or x.size < 4096 for x in (self.shim, self.mm)):
            return self.fail('/secureboot does not have shimx64.efi and mmx64.efi', 'old')
        self.shim_chain, self.mm_chain = self._chain_of(self.shim, True), self._chain_of(self.mm, True)
        if not self.shim_chain or not self.mm_chain:
            return self.fail('the chain of shimx64.efi or of mmx64.efi is broken')
        for c in self.shim_chain + self.mm_chain:
            self._want(c)

    def _efi(self):
        self.efi_done = True
        boot = dir_find(dir_list(self._join(self.efi_chain)), 'BOOT')
        if boot is None or not boot.folder:
            return self.fail('the image has no /EFI/BOOT folder')
        self.boot_chain = self._chain_of(boot, False)
        if not self.boot_chain:
            return self.fail('the chain of /EFI/BOOT is broken')
        self.s.boot_dir_chain = self.boot_chain
        for c in self.boot_chain:
            self._want(c)

    def _boot(self):
        self.boot_done = True
        self.s.boot_dir = self._join(self.boot_chain)
        entries = dir_list(self.s.boot_dir)
        grub = dir_find(entries, 'bootx64.efi')
        if grub is None or grub.folder:
            return self.fail('the image has no /EFI/BOOT/bootx64.efi')
        for n in ('grubx64.efi', 'mmx64.efi', 'fbx64.efi'):
            if dir_find(entries, n) is not None:
                return self.fail(f'the image has /EFI/BOOT/{n} already', 'changed', f'/EFI/BOOT/{n}')
        self.s.grub, self.s.grub_chain = grub, self._chain_of(grub, True)
        if not self.s.grub_chain:
            return self.fail('the chain of bootx64.efi is broken')
        for c in self.s.grub_chain:
            self._want(c)

    def finish(self, image):
        '''At the end of the scan: what came by too soon is read again (the clusters in order, a pass at a time, for as
        long as each pass finds something new, at most eight), the storage if it was not all collected, and the files
        are put together.'''
        if self.failed:
            return self.s
        try:
            if self.fat is None:
                self.fail('the system partition was not read to its metadata')
                return self.s
            rounds = 0
            while self.missed and not self.failed and rounds < 8:
                rounds += 1
                self._read_again(image)
            if self.failed:
                return self.s
            if self.storage is not None and len(self.storage) < self.st_size:
                with image.open() as src:
                    src.seek(self.st_start)
                    self.storage = bytearray(src.read(self.st_size))
            if not (self.root_done and self.sec_done and self.efi_done and self.boot_done):
                self.fail('its folders could not be read')
                return self.s
            chains = (self.s.kernel_chain, self.s.grub_chain, self.shim_chain, self.mm_chain)
            if any(not ch or not self._complete(ch) for ch in chains):
                self.fail('a file of the image could not be read whole')
                return self.s
            self.s.grub_bytes = self._join(self.s.grub_chain, self.s.grub.size)
            self.s.kernel_bytes = self._join(self.s.kernel_chain, self.s.kernel.size)
            self.s.shim_bytes = self._join(self.shim_chain, self.shim.size)
            self.s.mm_bytes = self._join(self.mm_chain, self.mm.size)
            self.have.clear()
            if self.storage is None or len(self.storage) != self.st_size:
                self.fail('the storage partition of the image could not be read')
                return self.s
            self.s.storage = bytes(self.storage)
            self.storage = None
            self.s.known, self.s.why = True, None
        except (OSError, EOFError, ValueError, struct.error) as e:
            self.fail(str(e))
        return self.s

    def _read_again(self, image):
        wanted = sorted(self.missed)
        self.missed = set()
        self.s.rereads += len(wanted)
        self.s.passes += 1
        cb = self.fat.cluster_bytes
        for c in wanted:
            self.have[c] = bytearray()
        with image.open() as src:
            for c in wanted:
                at = self.sys_start + self.fat.cluster_at(c)
                src.seek(at)
                data = src.read(cb)
                if len(data) != cb:
                    raise EOFError('the image ended while a cluster was read again')
                self._feed_system(self.fat.cluster_at(c), memoryview(data))
                if self.failed:
                    return
        # (what this pass found wanting further on in the image is read in the next one: nothing feeds it now)
        for c, got in self.have.items():
            if len(got) < cb:
                self.missed.add(c)


def _take(table, clusters, n):
    '''n clusters in a row, the first free run that is long enough; else the lowest free ones (a file in pieces); None:
    no room. Marked as a chain in table.'''
    out, run, start = [], 0, 0
    for c in range(2, clusters + 2):
        if table[c] == 0:
            if run == 0:
                start = c
            run += 1
            if run == n:
                out = list(range(start, start + n))
                break
        else:
            run = 0
    if not out:
        out = [c for c in range(2, clusters + 2) if table[c] == 0][:n]
        if len(out) < n:
            return None
    for i, c in enumerate(out):
        table[c] = out[i + 1] if i + 1 < len(out) else 0xFFFF
    return out


def _put(patches, s, start, chain, data):
    '''The patches for a file that goes into those clusters: each run of clusters in a row is one patch.'''
    cb = s.fat.cluster_bytes
    padded = bytes(data) + bytes(len(chain) * cb - len(data))
    i = 0
    while i < len(chain):
        j = i
        while j + 1 < len(chain) and chain[j + 1] == chain[j] + 1:
            j += 1
        patches.append((start + s.fat.cluster_at(chain[i]), padded[i * cb:(j + 1) * cb]))
        i = j + 1


class SbBuild:
    def __init__(self):
        self.system, self.storage = [], []   # [(offset in the image, bytes)]
        self.grub = self.kernel = self.cert = None
        self.summary = ''


def sb_cannot(s=None, why=None):
    '''What the person is told when an image cannot start with Secure Boot (s: the SbSystem of its scan; why: another
    reason, in English): a whole sentence where the reason is one they can act on, else that it cannot and that the log
    says why. The reason, in English, goes to the log.'''
    kind = s.kind if s is not None and why is None else None
    reason = why or (s.why if s is not None else '')
    if reason:
        log(f'secure boot: the image cannot start with it: {reason}')
    if kind == 'changed':
        # Translators: {0} is a file of the image (HADES-SB.CER, /EFI/BOOT/mmx64.efi...)
        return F('This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot '
                 'before. Use the image as it was downloaded.', s.name)
    if kind == 'old':
        return T('This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs '
                 '(shimx64.efi and mmx64.efi, in the folder /secureboot).')
    return sentences(T('This image cannot start with Secure Boot.'), log_says_why() if reason else '')


def sb_build(system, storage, s, key, cert, write_slot, signing_time):
    '''The patches that make an image start with Secure Boot (SecureBoot.Build): system and storage, (first byte, size)
    of the two partitions in the image; s, the SbSystem of the scan; key and cert, those of the PC. write_slot: the key
    goes into the key slot of the image's storage. Raises SbError (why, in the language of the person) or ValueError.'''
    if s is None or not s.known:
        raise SbError(sb_cannot(s))
    wrong = sb_cert_check(cert, key)
    if wrong is not None:
        raise ValueError('the certificate is not the key\'s: ' + wrong)
    fat, start = s.fat, system[0]
    cb, clusters = fat.cluster_bytes, fat.clusters
    b = SbBuild()
    b.cert = cert
    b.grub = authenticode_sign(s.grub_bytes, key, cert, signing_time)
    b.kernel = authenticode_sign(s.kernel_bytes, key, cert, signing_time)
    table = list(fat.table)
    for c in s.grub_chain + s.kernel_chain:
        table[c] = 0

    def need(n):
        return (n + cb - 1) // cb

    to_grubx = _take(table, clusters, need(len(b.grub)))
    to_mm = _take(table, clusters, need(len(s.mm_bytes))) if to_grubx else None
    to_boot = _take(table, clusters, need(len(s.shim_bytes))) if to_mm else None
    to_kernel = _take(table, clusters, need(len(b.kernel))) if to_boot else None
    to_cert = _take(table, clusters, need(len(cert))) if to_kernel else None
    if not to_cert:
        raise SbError(T('There is not enough room in the system partition of the image for Secure Boot.'))
    root, boot_dir = bytearray(fat.root), bytearray(s.boot_dir)
    struct.pack_into('<HI', root, s.kernel.offset + 26, to_kernel[0], len(b.kernel))
    struct.pack_into('<HI', boot_dir, s.grub.offset + 26, to_boot[0], len(s.shim_bytes))
    times = s.boot_dir[s.grub.offset:s.grub.offset + 32]
    slot_grub = dir_free_slot(boot_dir)
    slot_mm, slot_cer = dir_free_slot(boot_dir, slot_grub), dir_free_slot(root)
    if slot_grub < 0 or slot_mm < 0 or slot_cer < 0:
        raise SbError(T('There is no room for three more entries in the folders of the image.'))
    boot_dir[slot_grub:slot_grub + 32] = dir_new_entry('GRUBX64 EFI', 0x18, times, to_grubx[0], len(b.grub))
    boot_dir[slot_mm:slot_mm + 32] = dir_new_entry('MMX64   EFI', 0x18, times, to_mm[0], len(s.mm_bytes))
    root[slot_cer:slot_cer + 32] = dir_new_entry('HADES-SBCER', 0x00, times, to_cert[0], len(cert))
    changed = [c for c in range(len(table)) if table[c] != fat.table[c]]
    low, high = changed[0], changed[-1]
    span = struct.pack(f'<{high - low + 1}H', *table[low:high + 1])
    for copy in range(fat.fats):
        b.system.append((start + fat.fat_at + copy * fat.fat_sectors * SECTOR + 2 * low, span))
    for at in (s.kernel.offset, slot_cer):
        b.system.append((start + fat.root_at + at, bytes(root[at:at + 32])))
    for at in (s.grub.offset, slot_grub, slot_mm):
        b.system.append((start + fat.cluster_at(s.boot_dir_chain[at // cb]) + at % cb, bytes(boot_dir[at:at + 32])))
    _put(b.system, s, start, to_boot, s.shim_bytes)
    _put(b.system, s, start, to_grubx, b.grub)
    _put(b.system, s, start, to_mm, s.mm_bytes)
    _put(b.system, s, start, to_kernel, b.kernel)
    _put(b.system, s, start, to_cert, cert)
    if write_slot:
        try:
            fs = Ext4(lambda o, n: s.storage[o:o + n], len(s.storage))
            runs = fs.find(SLOT_PATH, SLOT_BYTES)
            slot = slot_state(fs.read_runs(runs))
        except ValueError as e:
            raise SbError(F('The key slot of this image cannot be used ({0}).', str(e)))
        if slot != '':
            raise SbError(F('The key slot of this image cannot be used ({0}).', 'it is not empty'))
        content, at = slot_fill(key.pem()), 0
        for offset, length in runs:
            b.storage.append((storage[0] + offset, content[at:at + length]))
            at += length
    bad = sb_build_check(system, b, s, table, (to_grubx, to_mm, to_boot, to_kernel, to_cert),
                         (b.grub, s.mm_bytes, s.shim_bytes, b.kernel, cert))
    if bad is not None:
        raise ValueError('the changes for Secure Boot do not check: ' + bad)
    b.summary = (f'bootx64.efi = shim ({len(s.shim_bytes)} bytes, clusters from {to_boot[0]}), grubx64.efi = GRUB signed '
                 f'({len(b.grub)}, from {to_grubx[0]}), mmx64.efi ({len(s.mm_bytes)}, from {to_mm[0]}), KERNEL signed '
                 f'({len(b.kernel)}, from {to_kernel[0]}), {SB_CERT_NAME} ({len(cert)}); {len(b.system)} patches in the '
                 f'system partition, {len(b.storage)} in the storage; key {key.short()}')
    return b


def sb_build_check(system, b, s, table, chains, contents):
    '''The partition as the patches make it, read back (SecureBoot.Check): the two FATs alike, no chain crossed or
    broken, every file put in reads as what it has to be, the entries of the directories are the ones meant, and
    nothing that was in use changed but the two files whose chains were replaced. None, or what is wrong.'''
    fat, start, cb = s.fat, system[0], s.fat.cluster_bytes
    after, data = bytearray(s.meta), {}
    for offset, piece in b.system:
        at = offset - start
        if at + len(piece) <= fat.data_at:
            after[at:at + len(piece)] = piece
            continue
        if at < fat.data_at:
            return 'a patch crosses the end of the metadata'
        k = (at - fat.data_at) // cb
        while k * cb < at - fat.data_at + len(piece):
            c = k + 2
            cluster = data.setdefault(c, bytearray(cb))
            lo, hi = max(at, fat.cluster_at(c)), min(at + len(piece), fat.cluster_at(c) + cb)
            cluster[lo - fat.cluster_at(c):hi - fat.cluster_at(c)] = piece[lo - at:hi - at]
            k += 1
    made = bytes(after)
    try:
        f = Fat16(lambda o, n: made[o:o + n], system[1])
    except ValueError as e:
        return 'what the patches make is not a FAT16: ' + str(e)
    if not f.same_fats:
        return 'the two FATs differ in what the patches make'
    if made[:SECTOR] != s.meta[:SECTOR]:
        return 'the boot sector changes'
    if any(f.table[c] != table[c] for c in range(2, len(table))):
        return 'the FAT is not the one that was meant'
    gone, came = set(s.grub_chain) | set(s.kernel_chain), set()
    for ch in chains:
        for c in ch:
            if c in came:
                return 'a cluster is given twice'
            came.add(c)
    for c in range(2, len(table)):
        used = fat.table[c] != 0
        if c in came and used and c not in gone:
            return 'a cluster that was in use is taken'
        if c not in came and c not in gone and f.table[c] != fat.table[c]:
            return 'a cluster changes that was not meant to'
        if c in gone and c not in came and f.table[c] != 0:
            return 'a cluster that was freed is not free'
    pointed = set()
    for c in range(2, len(table)):
        n = f.table[c]
        if 2 <= n < 0xFFF0:
            if n in pointed:
                return f'cluster {n} is the next of two clusters'
            pointed.add(n)
    root = dir_list(f.root)
    kernel, cer = dir_find(root, 'KERNEL'), dir_find(root, SB_CERT_NAME)
    if kernel is None or cer is None:
        return f'KERNEL or {SB_CERT_NAME} is not in the root directory'
    if len(root) != len(dir_list(fat.root)) + 1:
        return 'the root directory does not have one entry more'
    boot_bytes = bytearray()
    for i, c in enumerate(s.boot_dir_chain):
        was = bytearray(s.boot_dir[i * cb:(i + 1) * cb])
        for offset, piece in b.system:
            at = offset - start - fat.cluster_at(c)
            if 0 <= at and at + len(piece) <= cb and len(piece) == 32:
                was[at:at + 32] = piece
        boot_bytes += was
    boot = dir_list(boot_bytes)
    bx, gx, mx = dir_find(boot, 'bootx64.efi'), dir_find(boot, 'grubx64.efi'), dir_find(boot, 'mmx64.efi')
    if bx is None or gx is None or mx is None:
        return 'bootx64.efi, grubx64.efi or mmx64.efi is not in /EFI/BOOT'
    if len(boot) != len(dir_list(s.boot_dir)) + 2:
        return '/EFI/BOOT does not have two entries more'
    for ent, ch, content in zip((gx, mx, bx, kernel, cer), chains, contents):
        if ent.size != len(content):
            return f'{ent.name} has a size that is not its content\'s'
        got = f.chain(ent.first, (len(content) + cb - 1) // cb)
        if got != list(ch):
            return f'{ent.name}: its chain is not the one that was allocated'
        if any(c not in data for c in got):
            return f'{ent.name}: a cluster of it is not written'
        read = b''.join(bytes(data[c]) for c in got)
        if read[:len(content)] != content:
            return f'{ent.name} does not read back as its content'
        if any(read[len(content):]):
            return f'{ent.name} has something after its end in its last cluster'

    def moved(a, bb, but):
        for x in a:
            if x.name.lower() in but:
                continue
            y = dir_find(bb, x.name)
            if y is None or (y.first, y.size, y.attr) != (x.first, x.size, x.attr):
                return x.name
        return None

    m = moved(dir_list(fat.root), root, ('kernel',)) or moved(dir_list(s.boot_dir), boot, ('bootx64.efi',))
    if m is not None:
        return f'the entry {m} changes and was not meant to'
    if authenticode_verify(b.grub, b.cert) is not None or authenticode_verify(b.kernel, b.cert) is not None:
        return 'a signature does not verify'
    return None


def sb_disk_cert(read, size):
    '''HADES-SB.CER of the root directory of a system partition of LibreELEC Hades (read(offset, length) of the
    partition, size bytes), or None (it has none, or it is not one DER certificate) (SbDisk.Cert).'''
    try:
        f = Fat16(read, size)
        e = dir_find(dir_list(f.root), SB_CERT_NAME)
        if e is None or e.folder or not 100 <= e.size <= 16384:
            return None
        need = (e.size + f.cluster_bytes - 1) // f.cluster_bytes
        chain = f.chain(e.first, need)
        if chain is None or len(chain) != need:
            return None
        data = b''.join(f.cluster(c) for c in chain)[:e.size]
        top = der_read(data, 0, len(data))
        return data if top[0] == 0x30 and top[3] == len(data) else None
    except (ValueError, struct.error, IndexError):
        return None


# ------------------------------------------------------------------------------------------------- Secure Boot: the key slot
# The slot for the private key of Secure Boot, in the storage: /.hades-secureboot/key, 4096 bytes (SbSlot). Its first
# line is "hades-secureboot-slot 1"; empty, the rest is LF; with a key, the key as PKCS#8 PEM and LF to fill it up.
SLOT_PATH = '.hades-secureboot/key'
SLOT_BYTES = 4096
SLOT_FIRST = 'hades-secureboot-slot 1\n'


def slot_state(content):
    ''''' for an empty slot, the PEM of the key for one with a key. Raises ValueError for anything else.'''
    if len(content) != SLOT_BYTES or any(c >= 0x80 for c in content):
        raise ValueError('the slot has bytes that are not text')
    text = content.decode('ascii')
    if not text.startswith(SLOT_FIRST):
        raise ValueError('the slot does not start with its first line')
    body = text[len(SLOT_FIRST):].rstrip('\n')
    if not body:
        return ''
    if not body.startswith('-----BEGIN PRIVATE KEY-----\n') or not body.endswith('-----END PRIVATE KEY-----'):
        raise ValueError('the slot holds something that is not a PKCS#8 key and is not empty')
    return body + '\n'


def slot_fill(pem):
    '''The 4096 bytes of a slot with this key.'''
    text = (SLOT_FIRST + pem).encode('ascii')
    if len(text) > SLOT_BYTES:
        raise ValueError('the key does not fit in its slot')
    return text + b'\n' * (SLOT_BYTES - len(text))


# ------------------------------------------------------------------------------------------------- ext4, read only

def _u16(b, at):
    return struct.unpack_from('<H', b, at)[0]


class Ext4:
    '''A read-only look at an ext4 file system, the reader of the installer for Windows (Ext4.cs): enough to find one file
    by its path and to say which stretches of the partition hold it. read(offset, length): bytes of the partition, size:
    its size in bytes. Raises ValueError, with why, where it is not an ext4 that this reader knows.'''

    def __init__(self, read, size):
        self.read, self.size = read, size
        if size < 8192:
            raise ValueError('too small')
        sb = read(1024, 1024)
        if len(sb) != 1024 or _u16(sb, 0x38) != 0xEF53:
            raise ValueError('no ext superblock')
        log_block = _u32(sb, 0x18)
        if log_block > 6:
            raise ValueError('a block size that is not known')
        self.block = 1024 << log_block
        self.first_data_block = _u32(sb, 0x14)
        self.inodes_per_group = _u32(sb, 0x28)
        self.state = _u16(sb, 0x3A)
        rev = _u32(sb, 0x4C)
        self.inode_bytes = 128 if rev == 0 else _u16(sb, 0x58)
        self.incompat = 0 if rev == 0 else _u32(sb, 0x60)
        self.desc_bytes = _u16(sb, 0xFE) if self.incompat & 0x80 else 32
        if (self.inodes_per_group <= 0 or not 128 <= self.inode_bytes <= self.block or
                not 32 <= self.desc_bytes <= 1024 or self.incompat & 0x80 and self.desc_bytes < 64):
            raise ValueError('a superblock with values that are not sane')
        # (meta_bg puts the descriptors of the groups elsewhere: not read here)
        if self.incompat & 0x10:
            raise ValueError('descriptors of the groups in meta_bg')

    @property
    def clean(self):
        '''Nothing to replay: unmounted cleanly, no errors, no journal to recover.'''
        return bool(self.state & 1) and not self.state & 2 and not self.incompat & 0x4

    def _block(self, number):
        at = number * self.block
        if number < 0 or at + self.block > self.size:
            raise ValueError('a block past the end of the partition')
        return self.read(at, self.block)

    def _inode(self, number):
        '''(mode, size, flags, the 60 bytes of i_block) of the inode number.'''
        if number == 0:
            raise ValueError('inode 0')
        group, index = divmod(number - 1, self.inodes_per_group)
        gd = self.read((self.first_data_block + 1) * self.block + group * self.desc_bytes, self.desc_bytes)
        table = _u32(gd, 0x08) | (_u32(gd, 0x28) << 32 if self.desc_bytes >= 64 else 0)
        raw = self.read(table * self.block + index * self.inode_bytes, self.inode_bytes)
        if len(raw) < 128:
            raise ValueError('an inode that cannot be read')
        return _u16(raw, 0), _u32(raw, 4) | _u32(raw, 0x6C) << 32, _u32(raw, 0x20), raw[0x28:0x28 + 60]

    def _extents(self, node):
        '''[(logical block, first physical block, count)] of a file. One that is not initialized, or a file with no
        extents (its data in the inode, or the old map of blocks), is refused.'''
        if node[2] & 0x10000000:
            raise ValueError('the data is in the inode')
        if not node[2] & 0x80000:
            raise ValueError('the file has no extents')
        out = []
        self._walk(node[3], 0, out)
        return out

    def _walk(self, node, depth_seen, out):
        if depth_seen > 5:
            raise ValueError('an extent tree that is too deep')
        if _u16(node, 0) != 0xF30A:
            raise ValueError('an extent node with no magic')
        entries, depth = _u16(node, 2), _u16(node, 6)
        if 12 + entries * 12 > len(node):
            raise ValueError('an extent node with more entries than it can hold')
        for i in range(entries):
            e = 12 + 12 * i
            if depth == 0:
                first, count = _u32(node, e), _u16(node, e + 4)
                if count > 32768:
                    raise ValueError('an extent that is not initialized')
                out.append((first, _u16(node, e + 6) << 32 | _u32(node, e + 8), count))
            else:
                self._walk(self._block(_u16(node, e + 8) << 32 | _u32(node, e + 4)), depth_seen + 1, out)

    def _lookup(self, node, name):
        '''The inode that the directory node gives to name, 0 where there is none. Its entries are read in a line: the
        blocks of an index look like an empty entry (inode 0), and so does the tail of the checksum of a block.'''
        if node[0] & 0xF000 != 0x4000:
            raise ValueError('not a directory')
        blocks = (node[1] + self.block - 1) // self.block
        if blocks > 4096:
            raise ValueError('a directory that is too big')
        data = bytearray(blocks * self.block)
        for first, start, count in self._extents(node):
            for b in range(count):
                if first + b < blocks:
                    data[(first + b) * self.block:(first + b + 1) * self.block] = self._block(start + b)
        want = name.encode()
        for block in range(0, len(data), self.block):
            at = block
            while at + 8 <= block + self.block:
                inode, rec, length = _u32(data, at), _u16(data, at + 4), data[at + 6]
                if rec == 0 and self.block == 65536:
                    rec = 65536
                if rec < 8 or rec & 3 or at + rec > block + self.block or 8 + length > rec:
                    raise ValueError('a directory entry that is not valid')
                if inode and data[at + 8:at + 8 + length] == want:
                    return inode
                at += rec
        return 0

    def find(self, path, expected):
        '''[[offset in the partition, length]] of the regular file path ("a/b") of exactly expected bytes, mapped whole
        to blocks, in the order of the file (stretches that follow each other on the disk joined). Raises ValueError.'''
        node = self._inode(2)
        parts = path.split('/')
        for i, part in enumerate(parts):
            number = self._lookup(node, part)
            if not number:
                raise ValueError(f'{part} is not there')
            node = self._inode(number)
            last = i == len(parts) - 1
            if not last and node[0] & 0xF000 != 0x4000:
                raise ValueError(f'{part} is not a directory')
            if last and node[0] & 0xF000 != 0x8000:
                raise ValueError(f'{part} is not a regular file')
        if node[1] != expected:
            raise ValueError(f'it is {node[1]} bytes long, {expected} were expected')
        extents = self._extents(node)
        runs = []
        for b in range((expected + self.block - 1) // self.block):
            physical = None
            for first, start, count in extents:
                if first <= b < first + count:
                    physical = start + (b - first)
            if physical is None:
                raise ValueError(f'block {b} of the file is not mapped')
            # (block 0 is no block of a file: the kernel's bmap() says 0 for a hole)
            if physical == 0:
                raise ValueError(f'block {b} of the file is at block 0')
            at = physical * self.block
            if at + self.block > self.size:
                raise ValueError('the file is past the end of the partition')
            length = min(self.block, expected - b * self.block)
            if runs and runs[-1][0] + runs[-1][1] == at:
                runs[-1][1] += length
            else:
                runs.append([at, length])
        return runs

    def read_runs(self, runs):
        return b''.join(self.read(at, length) for at, length in runs)


# ------------------------------------------------------------------------------------------------- EFI variables

EFIVARS = '/sys/firmware/efi/efivars'
SHIM_GUID = '605dab50-e046-4300-abb6-3dd810dd8b23'
HADES_GUID = '950551e4-7795-4444-a31d-91365264cad8'
# (non-volatile, boot services, runtime: the attributes of every variable that this program writes)
EFI_NV_BS_RT = 7
FS_IOC_GETFLAGS, FS_IOC_SETFLAGS, FS_IMMUTABLE_FL = 0x80086601, 0x40086602, 0x10
# (the only variables that this program writes, as the installer for Windows: the request of a key to shim, and the
# list of the drives that this PC starts LibreELEC Hades from)
EFI_WRITABLE = frozenset((('MokNew', SHIM_GUID), ('MokAuth', SHIM_GUID), ('MokTimeout', SHIM_GUID),
                          ('HadesDrives', HADES_GUID)))


class EfiVars:
    '''The EFI variables through efivarfs (root: where it is mounted), or a folder of files in the same form for the
    tests: a file <name>-<guid>, the 4 bytes of the attributes (little endian), then the data. efivarfs makes a
    variable that it does not know immutable (chattr +i): it is taken off before a write or a delete, and put back
    after, on those of EFI_WRITABLE only. warnings: what could not be put back.'''

    def __init__(self, root=EFIVARS):
        self.root = os.path.realpath(root)
        self.efivarfs = any(point == self.root and fstype == 'efivarfs' for _, _, point, fstype, _ in mounts())
        self.warnings = []

    def usable(self):
        return os.path.isdir(self.root) and os.access(self.root, os.W_OK)

    def path(self, name, guid):
        return os.path.join(self.root, f'{name}-{guid}')

    def get(self, name, guid):
        '''(attributes, data) of the variable, None where there is none.'''
        try:
            with open(self.path(name, guid), 'rb') as f:
                raw = f.read(1024 * 1024 + 1)
        except FileNotFoundError:
            return None
        if len(raw) < 4 or len(raw) > 1024 * 1024:
            raise OSError(errno.EIO, f'{name}: {len(raw)} bytes')
        return _u32(raw, 0), raw[4:]

    def flags(self, path):
        fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW)
        try:
            return _u32(fcntl.ioctl(fd, FS_IOC_GETFLAGS, bytes(8)), 0)
        finally:
            os.close(fd)

    def set_flags(self, path, flags):
        fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW)
        try:
            fcntl.ioctl(fd, FS_IOC_SETFLAGS, struct.pack('<Q', flags))
        finally:
            os.close(fd)

    def _unlock(self, name, guid):
        '''The flags of the file of the variable before its immutable flag was taken off; None where nothing was taken
        off (no file, or not immutable).'''
        if (name, guid) not in EFI_WRITABLE:
            raise PermissionError(errno.EPERM, f'{name}-{guid} is not written by this program')
        path = self.path(name, guid)
        if not os.path.lexists(path):
            return None
        try:
            old = self.flags(path)
        except OSError as e:
            if e.errno in (errno.ENOTTY, errno.EOPNOTSUPP, errno.EINVAL):
                return None
            raise
        if not old & FS_IMMUTABLE_FL:
            return None
        self.set_flags(path, old & ~FS_IMMUTABLE_FL)
        return old

    def _relock(self, name, guid, old):
        if old is None:
            return
        path = self.path(name, guid)
        try:
            if os.path.lexists(path):
                self.set_flags(path, old)
        except OSError as e:
            self.warnings.append(f'{name}: the immutable flag could not be put back ({e.strerror})')

    def _write(self, path, raw):
        # (efivarfs replaces the variable with each write, and does not take O_TRUNC; a folder of the tests does)
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_CLOEXEC | os.O_NOFOLLOW |
                     (0 if self.efivarfs else os.O_TRUNC), 0o644)
        try:
            if os.write(fd, raw) != len(raw):
                raise OSError(errno.EIO, f'{os.path.basename(path)}: a short write')
        finally:
            os.close(fd)

    def _remove(self, path):
        os.unlink(path)

    def set(self, name, guid, attrs, data):
        '''The variable written whole (efivarfs: one write, the attributes and the data). Raises OSError.'''
        old = self._unlock(name, guid)
        try:
            self._write(self.path(name, guid), struct.pack('<I', attrs) + bytes(data))
        finally:
            self._relock(name, guid, old)

    def delete(self, name, guid):
        '''The variable taken away (nothing where there is none). Raises OSError.'''
        old = self._unlock(name, guid)
        try:
            self._remove(self.path(name, guid))
        except FileNotFoundError:
            pass
        except OSError:
            self._relock(name, guid, old)
            raise


# ------------------------------------------------------------------------------------------------- the secret of the drive

# The secret of the drive (linux-9930): the storage of LibreELEC Hades holds /.hades-secureboot/drive, a map and a place
# of 4096 bytes for each of up to 16 PCs that start the drive, and the EFI variable HadesDrives of each PC lists the
# SHA-256 of the secret of each drive that it starts, the PARTUUID of its storage and where its place is. Its first
# start with Secure Boot then proves the drive without asking. What the kernel does for "make" (drive_make), with its
# rules (hades_seal_rules.h), in the same order: the secret in its place, read back; its entry in the list; the place
# taken in the map.
DRIVE_PATH = '.hades-secureboot/drive'
DRIVE_PLACE = 4096
DRIVE_PLACES = 16
DRIVE_FILE = (DRIVE_PLACES + 1) * DRIVE_PLACE
DRIVE_RUNS = 3
DRIVE_SECTORS = 8
DRIVE_LABEL = b'hades-drive 1'
DRIVES_NAME = 'HadesDrives'
DRIVES_HEAD, DRIVES_ENTRY, DRIVES_MAX = 16, 88, 16
MAP_NUMBERS = 16


def drives_count(data):
    '''The number of entries of the list data (the bytes of HadesDrives), or -1 where it is not one
    (hades_seal_drives_count).'''
    if data is None or len(data) < DRIVES_HEAD or data[:8] != b'HadesDrv' or data[8] != 1:
        return -1
    n = data[9]
    if n > DRIVES_MAX or len(data) != DRIVES_HEAD + n * DRIVES_ENTRY:
        return -1
    return n


def drive_entry(data, i):
    return data[DRIVES_HEAD + i * DRIVES_ENTRY:DRIVES_HEAD + (i + 1) * DRIVES_ENTRY]


def drive_serial(data, i):
    return _u32(drive_entry(data, i), 84)


def uuid_is(field, want):
    '''The PARTUUID field of an entry (zeros after it) names want (lower case), any letter case (hades_seal_uuid_is).'''
    w = want.encode('ascii') if want else b''
    return bool(w) and len(field) > len(w) and field[:len(w)].lower() == w and field[len(w)] == 0


def drives_find(data, n, partuuid):
    for i in range(n):
        if uuid_is(drive_entry(data, i)[32:72], partuuid):
            return i
    return -1


def drives_index(data, n, partuuid):
    '''The entry that a new secret of the storage partuuid takes: its own, else a new one, else the one written first
    (the lowest number) (hades_seal_drives_index).'''
    i = drives_find(data, n, partuuid)
    if i >= 0:
        return i
    if n < DRIVES_MAX:
        return n
    oldest = 0
    for i in range(1, n):
        if drive_serial(data, i) < drive_serial(data, oldest):
            oldest = i
    return oldest


def drive_hash(secret):
    '''SHA-256 of "hades-drive 1" and the 4096 bytes of the secret.'''
    h = hashlib.sha256(DRIVE_LABEL)
    h.update(secret)
    return h.digest()


def drives_with(data, n, partuuid, digest, start):
    '''The list data (n entries; n = 0 where it is not one) with the entry of a new secret of the storage partuuid: its
    hash digest, at the sector start of the partition, numbered after every other. (entry index, the new list)'''
    at = drives_index(data, n, partuuid)
    serial = max((drive_serial(data, i) for i in range(n)), default=0)
    out = bytearray(data[:DRIVES_HEAD + n * DRIVES_ENTRY]) if n else bytearray(DRIVES_HEAD)
    if at == n:
        n += 1
        out += bytes(DRIVES_ENTRY)
    out[:DRIVES_HEAD] = b'HadesDrv' + bytes((1, n)) + bytes(6)
    e = DRIVES_HEAD + at * DRIVES_ENTRY
    name = partuuid.encode('ascii')
    out[e:e + DRIVES_ENTRY] = (digest + name + bytes(40 - len(name)) +
                               struct.pack('<QII', start, DRIVE_SECTORS, (serial + 1) & 0xFFFFFFFF))
    return at, bytes(out)


def map_number(m, k):
    return _u32(m, MAP_NUMBERS + 4 * k)


def map_ok(m):
    '''The map m (4096 bytes) is one in which a place may be taken: its head, and a number left (hades_seal_map_ok).'''
    return (len(m) == DRIVE_PLACE and m[:8] == b'HadesMap' and m[8] == 1 and
            all(map_number(m, k) != 0xFFFFFFFF for k in range(DRIVE_PLACES)))


def map_fresh():
    m = bytearray(DRIVE_PLACE)
    m[:9] = b'HadesMap\x01'
    return m


def map_pick(m, mine):
    '''The place that a PC takes: mine (the one where its list says that its secret is; -1: none of this file), else
    the one taken first, a free one before any (hades_seal_map_pick, hades_seal_map_oldest).'''
    if 0 <= mine < DRIVE_PLACES:
        return mine
    oldest = 0
    for k in range(1, DRIVE_PLACES):
        if map_number(m, k) < map_number(m, oldest):
            oldest = k
    return oldest


def map_take(m, k):
    '''The place k of the map m taken: a number higher than those of the others (hades_seal_map_take).'''
    top = max(map_number(m, i) for i in range(DRIVE_PLACES))
    struct.pack_into('<I', m, MAP_NUMBERS + 4 * k, (top + 1) & 0xFFFFFFFF)


def drive_place(runs, at):
    '''Where the 4096 bytes at the offset at of the file are in its partition (bytes), or None where they are not
    together in one stretch (drive_at).'''
    done = 0
    for offset, length in runs:
        if done <= at and at + DRIVE_PLACE <= done + length:
            return offset + (at - done)
        done += length
    return None


def _uncached(fd):
    '''What is read next from fd comes from the drive, not from memory (nothing where fd is a file).'''
    try:
        fcntl.ioctl(fd, BLKFLSBUF)
    except OSError:
        pass
    try:
        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
    except (OSError, AttributeError):
        pass


class DriveProblem(Exception):
    '''The drive cannot get a secret: why, in English, for the log (nothing was written to the drive, or what was
    written proves nothing).'''


def drive_secret(fd, at, size, partuuid, efi, steps=None):
    '''Gives the drive a secret of this PC, as the kernel's "make" does: fd, the disk (or a file of one) open to read
    and write; at, size: where its storage is, in bytes; partuuid: the PARTUUID of the storage, lower case; efi:
    EfiVars. The storage has to be an ext4 that is not mounted and is clean, with the file DRIVE_PATH as the kernel
    can keep it (DRIVE_FILE bytes, no hole, DRIVE_RUNS stretches or fewer, each place in one). steps: a list that gets
    the name of each step as it is done (the tests). Returns (place, entry, entries, sector of the place, a warning or
    None). Raises DriveProblem.'''
    steps = [] if steps is None else steps

    def read(offset, length):
        return os.pread(fd, length, at + offset)

    try:
        fs = Ext4(read, size)
        if not fs.clean:
            raise ValueError('its file system was not shut down cleanly')
        if fs.block > DRIVE_PLACE:
            raise ValueError(f'blocks of {fs.block} bytes')
        runs = fs.find(DRIVE_PATH, DRIVE_FILE)
    except ValueError as e:
        raise DriveProblem(f'the file of the drive\'s secrets cannot be used: {e}')
    if len(runs) > DRIVE_RUNS:
        raise DriveProblem(f'the file of the drive\'s secrets is in {len(runs)} stretches, more than {DRIVE_RUNS}')
    try:
        var = efi.get(DRIVES_NAME, HADES_GUID)
    except OSError as e:
        raise DriveProblem(f'the list of drives cannot be read: {e}')
    data, n = b'', 0
    if var is not None:
        n = drives_count(var[1]) if var[0] & EFI_NV_BS_RT == EFI_NV_BS_RT else -1
        # (not a list: written again, with this one, as the kernel does)
        data, n = (var[1], n) if n >= 0 else (b'', 0)
    map_at = drive_place(runs, 0)
    if map_at is None or map_at % SECTOR or not DRIVE_SECTORS <= map_at // SECTOR <= size // SECTOR - DRIVE_SECTORS:
        raise DriveProblem('the map of the file of the drive\'s secrets is not in one stretch')
    m = bytearray(read(map_at, DRIVE_PLACE))
    if not map_ok(m):
        m = map_fresh()
    mine, had = -1, drives_find(data, n, partuuid)
    if had >= 0:
        mine_start = struct.unpack_from('<Q', drive_entry(data, had), 72)[0]
        for k in range(DRIVE_PLACES):
            p = drive_place(runs, (k + 1) * DRIVE_PLACE)
            if p is not None and p == mine_start * SECTOR:
                mine = k
                break
    k = map_pick(m, mine)
    place = drive_place(runs, (k + 1) * DRIVE_PLACE)
    if place is None or place % SECTOR:
        raise DriveProblem(f'the place {k + 1} of the file of the drive\'s secrets is not in one stretch')
    start = place // SECTOR
    # (hades_seal_drive_read_ok: inside the partition, past its first 8 sectors)
    if start < DRIVE_SECTORS or start + DRIVE_SECTORS > size // SECTOR:
        raise DriveProblem(f'the place {k + 1} of the file of the drive\'s secrets is where the kernel reads none')
    secret, back = bytearray(DRIVE_PLACE), bytearray(DRIVE_PLACE)
    try:
        with open('/dev/urandom', 'rb', buffering=0) as r:
            if r.readinto(secret) != DRIVE_PLACE:
                raise DriveProblem('no random numbers')
        try:
            if os.pwrite(fd, secret, at + place) != DRIVE_PLACE:
                raise OSError(errno.EIO, 'a short write')
            os.fsync(fd)
            _uncached(fd)
            if os.preadv(fd, [back], at + place) != DRIVE_PLACE or back != secret:
                raise DriveProblem('the secret does not read back as it was written')
        except OSError as e:
            raise DriveProblem(f'the secret could not be written: {e}')
        steps.append('secret')
        digest = drive_hash(back)
    finally:
        for b in (secret, back):
            b[:] = bytes(DRIVE_PLACE)
        _uncached(fd)
    entry, data = drives_with(data, n, partuuid, digest, start)
    try:
        efi.set(DRIVES_NAME, HADES_GUID, EFI_NV_BS_RT, data)
        again = efi.get(DRIVES_NAME, HADES_GUID)
    except OSError as e:
        raise DriveProblem(f'the list of drives could not be written: {e}')
    if again is None or again[1] != data:
        raise DriveProblem('the list of drives does not read back as it was written')
    steps.append('list')
    # (the place taken in the map, last: where the list could not be written, the map is as it was)
    map_take(m, k)
    warning = None
    try:
        if os.pwrite(fd, m, at + map_at) != DRIVE_PLACE:
            raise OSError(errno.EIO, 'a short write')
        os.fsync(fd)
        steps.append('map')
    except OSError as e:
        warning = f'the map of the places could not be written ({e}): another PC may take the place of this one'
    _uncached(fd)
    return k, entry, drives_count(data), start, warning


# (the file systems of the kernel: never a file of a disk or a folder of EFI variables of the tests, wherever mounted)
TEST_REFUSED_FS = frozenset(('sysfs', 'proc', 'devtmpfs', 'devpts', 'efivarfs', 'securityfs', 'debugfs', 'tracefs',
                             'configfs', 'cgroup', 'cgroup2', 'bpf', 'pstore', 'fusectl', 'hugetlbfs', 'mqueue',
                             'binfmt_misc'))


def test_place(path, folder=False, mountinfo='/proc/self/mountinfo'):
    '''The real path of a file of a disk (folder: of a folder of EFI variables) of the tests (--to-file, --drive-secret,
    --efivars): a regular file (a folder), nothing under /dev, /proc or /sys, and on none of TEST_REFUSED_FS wherever it
    is mounted. Raises Stop.'''
    real = os.path.realpath(path)
    point, fstype = '', ''
    for _, _, p, f, _ in mounts(mountinfo):
        if (real == p or real.startswith(p.rstrip('/') + '/')) and len(p) >= len(point):
            point, fstype = p, f
    if (any(real == top or real.startswith(top + '/') for top in ('/dev', '/proc', '/sys')) or
            fstype in TEST_REFUSED_FS or not (os.path.isdir(real) if folder else os.path.isfile(real))):
        raise Stop(f'{path}: not a folder for the tests (never the EFI variables of this PC)' if folder else
                   f'{path}: not a file (only a file of a disk, for the tests)')
    return real


def test_efivars(folder):
    '''EfiVars of a folder of the tests (--efivars): test_place. Raises Stop.'''
    return EfiVars(test_place(folder, folder=True))


def test_open(path):
    '''The descriptor of a file of a disk of the tests (test_place gave path), opened for writing: a regular file still.'''
    fd = os.open(path, os.O_RDWR | os.O_CLOEXEC | os.O_NOFOLLOW)
    if not stat.S_ISREG(os.fstat(fd).st_mode):
        os.close(fd)
        raise Stop(f'{path}: not a file (only a file of a disk, for the tests)')
    return fd


def command_drive_secret(args):
    '''For the tests: --drive-secret DISK --efivars FOLDER. What write --secure-boot does for the drive once its image is
    written (drive_secret), on a file of a disk and on a folder of EFI variables in the form of efivarfs; never on a
    drive, and never on the EFI variables of this PC.'''
    path, folder = args.get('drive-secret'), args.get('efivars')
    if not path or not folder:
        raise Stop('--drive-secret DISK --efivars FOLDER')
    real = test_place(path)
    efi = test_efivars(folder)
    fd = test_open(real)
    try:
        def read(offset, length):
            return os.pread(fd, length, offset)

        found = find_hades(read)
        if not found:
            raise Stop(f'{path}: no LibreELEC Hades on it')
        number = found[1][2]
        partuuid = gpt_partuuid(read, number)
        if not partuuid:
            raise Stop(f'{path}: the storage has no PARTUUID')
        try:
            k, entry, n, start, warning = drive_secret(fd, found[1][0], found[1][1], partuuid, efi)
        except DriveProblem as e:
            raise Stop(f'{path}: {e}')
    finally:
        os.close(fd)
    say(f'made {partuuid}: place {k + 1} of the file (sectors {start} to {start + DRIVE_SECTORS - 1} of the partition), '
        f'entry {entry + 1} of {n} in {efi.path(DRIVES_NAME, HADES_GUID)}')
    for w in [warning] + efi.warnings:
        if w:
            say('warning: ' + w)
    return 0


# ------------------------------------------------------------------------------------------------- Secure Boot: write, update
# write --secure-boot: a new key of this PC, its certificate, GRUB and the kernel signed with it and shim as the boot
# loader (patches of what is written), the key in the slot of the storage; once the drive is written and read back,
# the request to shim (MokNew, MokAuth, MokTimeout) and the secret of the drive, in the EFI variables of this PC.
# update --secure-boot: the key of the drive (its slot) has to be the one of its certificate (HADES-SB.CER), the update
# needs its signed proof (with Secure Boot, LibreELEC Hades installs nothing else by itself; it signs the new GRUB and
# kernel with the key of its slot as it installs them), and the drive gets the secret of this PC. An update does not
# turn Secure Boot on: the installer for Windows does it by writing the whole system partition again, which this
# installer does only with write (it erases the drive); copying the update file is all that an update does here.

def efi_of_this_pc():
    '''The EFI variables of this PC (EfiVars), or None where it did not start by UEFI or efivarfs is not mounted.'''
    if not os.path.isdir('/sys/firmware/efi'):
        return None
    efi = EfiVars(EFIVARS)
    return efi if efi.efivarfs else None


def firmware_look(efi):
    '''(Secure Boot: 1 on, 0 off, -1 not known; Microsoft's CA for third parties in db: 1 yes, 0 no, -1 not known),
    reading only.'''
    state = ca = -1
    if efi is None:
        return state, ca
    try:
        v = efi.get('SecureBoot', GLOBAL_GUID)
        if v is not None and v[1]:
            state = 1 if v[1][0] == 1 else 0
    except OSError:
        pass
    try:
        v = efi.get('db', DB_GUID)
        if v is not None:
            ca = 1 if any(h in MICROSOFT_THIRD_PARTY for h in cert_hashes(v[1])) else 0
    except OSError:
        pass
    return state, ca


class SbWrite:
    '''The Secure Boot of a write: the key, its certificate, the code of the blue screen, the patches (SbBuild), and
    what came of the request and of the secret of the drive.'''

    def __init__(self, key, cert, code, build):
        self.key, self.cert, self.code, self.build = key, cert, code, build
        self.enrolled, self.drive, self.drive_why = False, False, None


def overlapping(a, b):
    '''Whether a patch of a covers bytes of a patch of b.'''
    return any(o1 < o2 + len(d2) and o2 < o1 + len(d1) for o1, d1 in a for o2, d2 in b)


def sb_prepare_write(plan, others):
    '''SbWrite for an image (ImageScan, scanned with secure): a new key, made here. others: the patches of the write
    without Secure Boot (no patch of Secure Boot may cover one of them). Raises Stop, having written nothing.'''
    s = plan.sb
    if s is None or not s.known:
        raise Stop(sb_cannot(s))
    try:
        key = SbKey.generate()
    except SbError as e:
        raise Stop(F('The key of Secure Boot could not be made ({0}). Nothing was written.', e))
    cert = sb_cert_make(key, time.gmtime())
    try:
        build = sb_build(plan.ids.system, plan.ids.storage, s, key, cert, True, signing_time_now())
    except SbError as e:
        raise Stop(str(e))
    except ValueError as e:
        raise Stop(sb_cannot(why=str(e)))
    if overlapping(build.system + build.storage, others):
        raise Stop(sb_cannot(why='another change of the write covers it'))
    log(f'secure boot, new key {key.short()}: {build.summary}' +
        (f'; {s.rereads} clusters read again in {s.passes} passes' if s.passes else ''))
    return SbWrite(key, cert, mok_code(), build)


def sb_say_plan(look):
    '''What a write with Secure Boot does, before the drive is erased (the points of the installer for Windows).'''
    state, ca = look
    say()
    say(T('Start with Secure Boot'))
    if state == 0:
        say('  ' + T('Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.'))
    points = [T('The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.'),
              T('What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot '
                'program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the '
                'list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first '
                'start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot '
                'order or the start of another system, and nothing of it stays running.'),
              T('The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, '
                '“Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is '
                'done once; after that Hades starts with no questions.'),
              T('When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the '
                'firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If '
                'this PC has another Linux with Secure Boot that has not been updated since then, update it first. '
                'Windows is not affected.')]
    if ca == 0:
        points.append(T('The firmware of this PC does not have the Microsoft certificate that Linux boot programs use '
                        '(“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look '
                        'for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.'))
    for i, p in enumerate(points, 1):
        say(f'  {i}. {p}')


def sb_finish_write(fd, plan, job, efi):
    '''After the drive was written and read back: the request to shim and the secret of the drive, in the EFI
    variables of this PC (efi: None where it has none to write). Never raises: what does not happen is said.'''
    if efi is None:
        log('secure boot: this PC did not start by UEFI, or its EFI variables are not mounted: nothing written in them')
        job.drive_why = 'no EFI variables'
        return
    try:
        job.enrolled, note, steps = mok_request(efi, job.cert, job.code)
    except OSError as e:
        job.enrolled, note, steps = False, f'the request to enrol the key could not be made ({e})', []
    log(f'secure boot: {note}' + (f' ({"; ".join(steps)})' if steps else '') +
        (f'; code {job.code}' if job.enrolled else ''))

    def read(offset, length):
        return os.pread(fd, length, offset)

    storage = plan.ids.storage
    partuuid = gpt_partuuid(read, storage[2])
    try:
        if not partuuid:
            raise DriveProblem('the storage has no PARTUUID')
        k, entry, n, start, warning = drive_secret(fd, storage[0], storage[1], partuuid, efi)
        job.drive = True
        log(f'secure boot: the drive has a secret of this PC: PARTUUID {partuuid}, place {k + 1} (sector {start}), '
            f'entry {entry + 1} of {n} of HadesDrives' + (f'; {warning}' if warning else ''))
    except DriveProblem as e:
        job.drive_why = str(e)
        log(f'secure boot: the drive was not given a secret of this PC: {e}')
    for w in efi.warnings:
        log('secure boot: ' + w)


def sb_say_done(job):
    '''What the person does at the first start, with the code; and whether this PC knows the drive.'''
    say()
    if job.enrolled:
        say(T('Secure Boot: one step the first time'))
        say('    ' + ' '.join(job.code))
        say('  ' + T('The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type '
                     'this code and choose “Reboot”. It is asked only once. Keep the code until then.'))
    else:
        say(T('Secure Boot: accept the key on the first start'))
        say('  ' + T('This PC did not take the request that makes the blue screen offer the key by itself. On the first '
                     'start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, '
                     '“Yes” and “Reboot”. No code is asked for.'))
    say('  ' + (T('This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.')
                if job.drive else
                T('This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer '
                  'before it goes on.')))


def sb_check_update(disk_read, system, storage, store_path):
    '''For update --secure-boot, before anything is changed: (key, certificate) of the LibreELEC Hades of a drive,
    read only (disk_read(offset, length) of the disk; system, storage: (first byte, size, number) of its partitions;
    store_path: the device of its storage, which is not mounted). Raises Stop, having changed nothing.'''
    cert = sb_disk_cert(lambda o, n: disk_read(system[0] + o, n), system[1])
    if cert is None:
        raise Stop(T('This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that '
                     'needs its system partition written again). Write the image with --secure-boot (it erases the '
                     'drive), or use the installer for Windows. Nothing was changed.'))
    try:
        fd = os.open(store_path, os.O_RDONLY | os.O_CLOEXEC)
    except OSError as e:
        raise Stop(F('{0} cannot be read: {1}', store_path, e.strerror))
    try:
        def read(offset, length):
            return os.pread(fd, length, offset)

        try:
            fs = Ext4(read, storage[1])
            pem = slot_state(fs.read_runs(fs.find(SLOT_PATH, SLOT_BYTES)))
        except ValueError as e:
            raise Stop(sentences(T('The storage of this Hades does not have its key slot yet. Start Hades once with this '
                                   'version, shut it down, and come back to update with Secure Boot. Nothing was '
                                   'changed.'), F('({0})', str(e))))
        if not fs.clean:
            raise Stop(T('The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update '
                         'again. Nothing was changed.'))
    finally:
        os.close(fd)
    if not pem:
        raise Stop(T('The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its '
                     'storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the '
                     'drive), or use the installer for Windows, which can make it a new key. Nothing was changed.'))
    try:
        key = SbKey.from_pem(pem)
        wrong = sb_cert_check(cert, key)
    except ValueError as e:
        wrong = str(e)
    if wrong is not None:
        raise Stop(F('The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was '
                     'changed. Update it from inside LibreELEC Hades.', wrong))
    log(f'secure boot, update: the key of the drive ({key.short()}) is the one of its certificate'
        f'{" (a key of 2.0)" if sb_cert_marked(cert) else " (a key made before 2.0)"}')
    return key, cert


def sb_update_drive(d, storage, store_part, efi):
    '''update --secure-boot, once the person said yes: the secret of this PC in the storage of the drive d (store_part,
    opened for this program alone; storage: (first byte, size, number) on d), and its entry in HadesDrives. What does
    not happen is said, and the update goes on.'''
    why = None
    if efi is None:
        why = 'no EFI variables'
    else:
        fd, read = disk_reader(d.path)
        try:
            partuuid = gpt_partuuid(read, storage[2])
        finally:
            os.close(fd)
        try:
            fd = os.open(store_part.path, os.O_RDWR | os.O_EXCL | os.O_CLOEXEC)
        except OSError as e:
            fd, why = None, f'the storage cannot be opened for this program alone ({e.strerror})'
        if fd is not None:
            try:
                if not partuuid:
                    raise DriveProblem('the storage has no PARTUUID')
                k, entry, n, start, warning = drive_secret(fd, 0, storage[1], partuuid, efi)
                log(f'secure boot, update: the drive has a secret of this PC: PARTUUID {partuuid}, place {k + 1} '
                    f'(sector {start}), entry {entry + 1} of {n} of HadesDrives' + (f'; {warning}' if warning else ''))
            except DriveProblem as e:
                why = str(e)
            finally:
                os.close(fd)
        for w in efi.warnings:
            log('secure boot, update: ' + w)
    if why:
        log(f'secure boot, update: the drive was not given a secret of this PC: {why}')
    say(T('This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.') if not why
        else T('This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer '
               'before it goes on.'))


# ------------------------------------------------------------------------------------------------------- update

UPDATE_FOLDER = '.update'
ROOM_MARGIN = 128 * 1024 ** 2
COPY_MARGIN = 16 * 1024 ** 2


def other_updates(folder, keep):
    '''The names in folder, other than keep, that the system takes as an update at its next start (the first *.tar by
    name, else an *.img.gz or *.img, else KERNEL and SYSTEM; names that start with a dot are not taken).'''
    try:
        names = os.listdir(folder)
    except FileNotFoundError:
        return []
    return sorted(n for n in names if n != keep and not n.startswith('.')
                  and (n.endswith(('.tar', '.img', '.img.gz')) or n in ('KERNEL', 'SYSTEM')))


def room_needed(size, running):
    '''The free space that an update of size bytes needs in the storage (as the client of the system counts it): the
    file; at the next start what the system unpacks from it next to it; once the file is gone, the copy of the system
    that runs (running bytes); and a margin.'''
    return size + max(size, running + COPY_MARGIN) + ROOM_MARGIN


def _copy_checked(src, dest, size, sha256):
    '''src into dest + ".part", written out, read back and checked (size, SHA-256), then renamed to dest.'''
    part = dest + '.part'
    if os.path.lexists(part):
        os.remove(part)
    digest = hashlib.sha256()
    with open(src, 'rb') as f, open(part, 'xb') as out:
        for piece in iter(lambda: f.read(CHUNK), b''):
            digest.update(piece)
            out.write(piece)
        out.flush()
        os.fsync(out.fileno())
    if digest.hexdigest() != sha256:
        os.remove(part)
        raise Stop(T('The file changed while it was being copied. Nothing was left.'))
    fd = os.open(part, os.O_RDONLY)
    try:
        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
    except (OSError, AttributeError):
        pass
    finally:
        os.close(fd)
    got, n = sha256_file(part)
    if n != size or got != sha256:
        os.remove(part)
        raise Stop(T('What was read back from the drive does NOT match the file: the drive may be failing. Nothing was '
                     'left.'))
    os.replace(part, dest)


def _write_small(path, data):
    part = path + '.part'
    if os.path.lexists(part):
        os.remove(part)
    with open(part, 'xb') as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(part, path)


def place_update(storage, tar, v, remove_others):
    '''The update file tar (Vouch v) into storage/.update under the name that its proof gives it (else its own name),
    with that proof next to it (and the other kind of proof removed, as the client of the system keeps one); every
    other update there is removed when remove_others(names) says yes. Returns the path. Raises Stop.'''
    folder = os.path.join(storage, UPDATE_FOLDER)
    proof = v.proof_for_update()
    name = proof.entry['file']['name'] if proof else os.path.basename(tar)
    if not FILE_NAME.fullmatch(name):
        raise Stop(F('{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).', name))
    if os.path.lexists(folder) and (os.path.islink(folder) or not os.path.isdir(folder)):
        raise Stop(F('{0} is not a folder.', folder))
    os.makedirs(folder, mode=0o755, exist_ok=True)
    others = other_updates(folder, name)
    if others:
        if not remove_others(others):
            raise Stop(T('Nothing was copied: the system would install one of those in place of this one.'))
        for n in others:
            p = os.path.join(folder, n)
            if os.path.isdir(p) and not os.path.islink(p):
                raise Stop(F('{0} is a folder: remove it by hand.', p))
            os.remove(p)
    dest = os.path.join(folder, name)
    _copy_checked(tar, dest, v.size, v.hash)
    kinds = ((MANIFEST_NAME, MANIFEST_NAME + '.sig'), (RELEASES_NAME, RELEASES_NAME + '.sig'))
    for names in kinds:
        if proof is None or names != proof.names:
            for n in names:
                if os.path.lexists(os.path.join(folder, n)):
                    os.remove(os.path.join(folder, n))
    if proof is not None:
        for n, data in zip(proof.names, proof.pair):
            _write_small(os.path.join(folder, n), data)
    fd = os.open(folder, os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)
    return dest


class Mounted:
    '''A partition mounted for this program: the mount point that it has already (when it is mounted with those
    options), or one of its own under a folder of its own, which it unmounts and removes again.'''

    def __init__(self, device, dev, fstype, readonly):
        self.device, self.dev, self.fstype, self.readonly = device, dev, fstype, readonly
        self.point, self.own = None, False

    def __enter__(self):
        for dev, source, point, fstype, opts in mounts():
            if dev == self.dev and (self.readonly or 'rw' in opts.split(',')):
                self.point = point
                return self
        self.point = tempfile.mkdtemp(prefix='hades-installer-')
        opts = 'ro,nosuid,nodev,noexec' if self.readonly else 'nosuid,nodev,noexec'
        r = subprocess.run(['mount', '-t', self.fstype, '-o', opts, self.device, self.point],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        if r.returncode != 0:
            os.rmdir(self.point)
            raise Stop(F('{0} cannot be mounted: {1}', self.device, r.stdout.strip()))
        self.own = True
        return self

    def __exit__(self, *exc):
        if self.own:
            # (no sync of the whole system: what was written is written out file by file, and umount writes out the
            # rest of this file system before it lets go of it)
            r = subprocess.run(['umount', self.point], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               universal_newlines=True)
            if r.returncode == 0:
                os.rmdir(self.point)
            else:
                say(F('{0} could not be unmounted: {1}. Unmount it before unplugging the drive.', self.point, r.stdout.strip()))
        return False


def installed_release(system_device, system_dev):
    '''(version, release serial, bytes of KERNEL and SYSTEM) of LibreELEC Hades on its system partition, read only;
    (None, None, None) when it cannot be read (the squashfs of SYSTEM needs the kernel's squashfs and a loop device).'''
    try:
        with Mounted(system_device, system_dev, 'vfat', True) as flash:
            running = sum(os.path.getsize(os.path.join(flash.point, n)) for n in ('KERNEL', 'SYSTEM'))
            system = os.path.join(flash.point, 'SYSTEM')
            point = tempfile.mkdtemp(prefix='hades-installer-')
            r = subprocess.run(['mount', '-t', 'squashfs', '-o', 'ro,loop,nosuid,nodev,noexec', system, point],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
            if r.returncode != 0:
                os.rmdir(point)
                return None, None, running
            try:
                version = None
                for line in _read(os.path.join(point, 'etc/os-release')).splitlines():
                    k, _, value = line.partition('=')
                    if k == 'VERSION':
                        version = value.strip().strip('"')
                serial = _read(os.path.join(point, 'usr/share/hades/update/release-serial'))
                return version, int(serial) if serial.isdigit() else None, running
            finally:
                subprocess.run(['umount', point], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                os.rmdir(point)
                # (the kernel lets go of the loop device, and so of SYSTEM, a moment after the umount: until then the
                # partition that holds SYSTEM is busy and cannot be unmounted)
                loop_released(system)
    except (Stop, OSError):
        return None, None, None


def loop_released(path, wait=10.0):
    '''Whether no loop device stands on the file path any more, waiting for that at most wait seconds.'''
    names = {path, os.path.realpath(path)}
    end = time.monotonic() + wait
    while True:
        try:
            loops = [os.path.join('/sys/block', n, 'loop', 'backing_file') for n in os.listdir('/sys/block')
                     if n.startswith('loop')]
        except OSError:
            return True
        if not any(_read(b) in names for b in loops):
            return True
        if time.monotonic() > end:
            return False
        time.sleep(0.1)


def command_update(args):
    tar_arg, to, secure = args.get('file'), args.get('to'), bool(args.get('secure_boot'))
    need_root()
    tar = find_file(tar_arg, [r'LibreELEC-Hades-.*\.tar'],
                    T('No update file was found here: give its path, or download one first ("download").'))
    if not tar.endswith('.tar'):
        raise Stop(T('An update is the .tar file of a release.'))
    say(F('Checking {0}...', os.path.basename(tar)))
    v = vouch(tar)
    for line in vouch_text(v):
        say('  ' + line)
    if v.bad and not v.signed:
        raise Stop(T('It is not used: what is signed next to it does not match it.'))
    proof = v.proof_for_update()
    if v.withdrawn:
        raise Stop(T('It is not copied: LibreELEC Hades would not install a release that has been withdrawn.'))
    if secure and not proof:
        raise Stop(T('With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and '
                     'its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs '
                     'nothing else by itself. Nothing was copied.'))
    disks = list_disks((tar, os.path.abspath(__file__)))
    hades = {}
    for d in disks:
        if update_problem(d):
            continue
        try:
            fd, read = disk_reader(d.path)
            try:
                found = find_hades(read)
            finally:
                os.close(fd)
        except OSError:
            found = None
        if found:
            hades[d.name] = found

    def problem(d):
        return update_problem(d) or (None if d.name in hades else T('It has no LibreELEC Hades.'))

    d = choose_disk(disks, problem, to,
                    lambda path, p: F('{0} cannot be updated. {1}', path, p))
    system, storage = hades[d.name]
    parts = {p.start: p for p in d.partitions}
    if system[0] not in parts or storage[0] not in parts:
        raise Stop(T('The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it '
                     'again.'))
    sys_part, store_part = parts[system[0]], parts[storage[0]]
    sb_key = None
    if secure:
        # (the storage is read and written as a partition: nothing may have it mounted)
        for point, source in sorted(d.mounts, key=lambda m: -len(m[0])):
            if source != store_part.path:
                continue
            if not point.startswith(REMOVABLE_MOUNTS):
                raise Stop(F('{0} is mounted from it: unmount it first.', point))
            r = subprocess.run(['umount', point], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
            if r.returncode != 0:
                raise Stop(F('{0} cannot be unmounted: {1}', point, r.stdout.strip()))
            say(F('Unmounted {0}.', point))
        fd, read = disk_reader(d.path)
        try:
            sb_key = sb_check_update(read, system, storage, store_part.path)
        finally:
            os.close(fd)
    version, serial, running = installed_release(sys_part.path, sys_part.dev)
    new = proof.entry if proof else None
    say()
    show_disk(d)
    say('  ' + (F('LibreELEC Hades on it: {0}', version) if version else
                T('LibreELEC Hades on it: its version cannot be read here')))
    if new and serial is not None and new['serial'] < serial:
        raise Stop(F('{0} is older than the LibreELEC Hades on the drive: an older release is not installed '
                     'from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in '
                     'LibreELEC Hades, or write the image of that release ("write": it erases the drive).', new["version"]))
    if new and serial is not None and serial < new['min_serial']:
        raise Stop(F('{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): '
                     'write its image instead ("write": it erases the drive).', new["version"]))
    if proof:
        say(F('It installs {0} at its next start, by itself: the signed {1} is copied next '
              'to the update file, and the system checks it.', new["version"], proof.names[0]))
        if proof.how == 'releases':
            say(T('(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)'))
    else:
        say(T('Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen '
              'before it installs it, and with Secure Boot it does not install it.'))
    # Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
    word = T('UPDATE')
    log(f'update: {tar} ({v.size} bytes; ' + (f'{new["version"]}, vouched for by {proof.how}' if proof else
                                                 'nothing signed that the system reads names it') +
        f') for {d.path} ({d.size} bytes, {d.model or "no model"}, serial {d.serial or "none"}), with '
        f'{version or "a release that cannot be read"} on it')
    if not ask_word(F('Your settings and add-ons are kept. Type {0} to copy the update to the drive:', word),
                    ('UPDATE', word)):
        raise Stop(T('Cancelled. Nothing was copied.'))
    if sb_key:
        sb_update_drive(d, storage, store_part, efi_of_this_pc())
    with Mounted(store_part.path, store_part.dev, 'ext4', False) as store:
        st = os.statvfs(store.point)
        free = st.f_bavail * st.f_frsize
        folder = os.path.join(store.point, UPDATE_FOLDER)
        already = sum(os.path.getsize(os.path.join(folder, n)) for n in other_updates(folder, ''))
        need = room_needed(v.size, running if running else v.size)
        if free + already < need:
            raise Stop(F('The storage of LibreELEC Hades on the drive has {0} free, and the update needs '
                         '{1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on '
                         'this drive if it has never started (its first start makes the storage as large as the drive), '
                         'or free some space in it.', human(free), human(need)))

        def remove(names):
            # Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            word = T('REMOVE')
            return ask_word(F('These other updates are in its folder of updates, and the system would install one of them in '
                              'place of this one: {0}. Type {1} to remove them:', listed(*names), word), ('REMOVE', word))

        say(T('Copying...'))
        dest = place_update(store.point, tar, v, remove)
        log(f'update: placed as {os.path.relpath(dest, store.point)} in the storage of {d.path}, written and read back')
    say(F('Done: {0} is in the folder of updates of the drive, written and read back. Start '
          'LibreELEC Hades from it: it installs the update and starts again.', os.path.basename(dest)))
    return 0


# ------------------------------------------------------------------------------------------------------- download

def channel_trust(base=BASE_URL, roots=None):
    '''(Trust, policy pair or None, note) of the channel: its policy when one is published and a root key written
    above signs it, else the keys written above. A policy that is there and is not taken stops everything (Untrusted).'''
    roots = key_map(ROOT_KEYS) if roots is None else roots
    try:
        pair = fetch_pair(base, POLICY_NAME, POLICY_MAX)
    except Missing:
        return pinned_trust(), None, T('No policy of the root keys is published yet: the keys written in this program are used.')
    t = accept_policy(pair[0], pair[1], roots)
    return t, pair, F('Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.',
                      t.policy, len(t.keys), t.floor, len(t.revoked))


def command_download(args):
    folder = os.path.abspath(args.get('folder') or os.getcwd())
    if not os.path.isdir(folder) or not os.access(folder, os.W_OK):
        raise Stop(F('{0} is not a folder that can be written.', folder))
    say(T('Asking GitHub for the releases of LibreELEC Hades...'))
    try:
        trust, policy_pair, note = channel_trust()
        say('  ' + note)
        try:
            catalog_pair = fetch_pair(BASE_URL, RELEASES_NAME, RELEASES_MAX)
        except Missing:
            catalog_pair = None
        manifest_pair = None
        try:
            manifest_pair = fetch_pair(BASE_URL, MANIFEST_NAME, MANIFEST_MAX)
        except Missing:
            pass
    except (NetError, Missing) as e:
        raise Stop(F('GitHub could not be asked: {0}', e))
    except Untrusted as e:
        raise Stop(F('What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}', e))
    manifest = None
    if manifest_pair:
        try:
            verify_one(manifest_pair[0], manifest_pair[1], trust.keys, MANIFEST_PREFIX, MANIFEST_SIGNATURE_FORMAT,
                       MANIFEST_MAX, 'manifest')
            manifest = parse_manifest(manifest_pair[0])
        except Untrusted as e:
            if catalog_pair is None:
                raise Stop(F('The manifest is NOT signed by LibreELEC Hades: {0}', e))
            manifest_pair = None
    if catalog_pair is not None:
        try:
            verify_one(catalog_pair[0], catalog_pair[1], trust.keys, RELEASES_PREFIX, RELEASES_SIGNATURE_FORMAT,
                       RELEASES_MAX, 'list of releases')
            catalog = parse_releases(catalog_pair[0])
        except Untrusted as e:
            raise Stop(F('The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}', e))
        releases = choices(catalog, trust)
        gone = len([r for r in catalog['releases'] if r['arch'] == ARCH]) - len(releases)
    elif manifest is not None and not trust.withdrawn(manifest['release']['serial']):
        # (a channel of before the list of releases: the newest release, its update file only)
        releases, gone = [dict(manifest['release'], image=None)], 0
    else:
        raise Stop(T('The channel has no release to offer.'))
    if not releases:
        raise Stop(T('Every release of the list has been withdrawn.'))
    newest = releases[0]['serial']
    say(T('Releases (newest first):'))
    for i, r in enumerate(releases):
        extra = ' ' + T('(the newest)') if r['serial'] == newest else ''
        if r.get('image') is None:
            extra += ' ' + T('(update file only)')
        say(f'  [{i + 1}] {r["version"]}{extra}' + (f'  {r["notes"]}' if r.get('notes') else ''))
    if gone:
        say('  ' + P(gone, '({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'))
    if args.get('list'):
        return 0
    wanted = args.get('version')
    if wanted:
        chosen = [r for r in releases if r['version'] == wanted]
        if not chosen:
            raise Stop(F('{0} is not one of the releases offered.', wanted))
        r = chosen[0]
    else:
        answer = ask(T('Number of the release (Enter: the newest):') + ' ')
        if answer and (not answer.isdigit() or not 1 <= int(answer) <= len(releases)):
            raise Stop(T('Cancelled.'))
        r = releases[int(answer) - 1] if answer else releases[0]
    kind = 'file' if args.get('update_file') or r.get('image') is None else 'image'
    f = r[kind]
    if r['serial'] != newest:
        say(F('{0} is not the newest release. Going back to it is not verified to keep everything that a newer '
              'release saved: settings that only a newer release knows may be lost or ignored.', r["version"]))
    dest = os.path.join(folder, f['name'])
    if os.path.exists(dest):
        got, n = sha256_file(dest)
        if n == f['size'] and got == f['sha256']:
            say(F('{0} is there already, whole.', dest))
        else:
            raise Stop(F('{0} is there already and is not that file: move it away first.', dest))
    else:
        say(F('Downloading {0} ({1})...', f["name"], human(f["size"])))
        bar = Progress()
        try:
            download_file(f['url'], f['size'], f['sha256'], dest,
                          progress=lambda done, total: bar(T('Downloading: {0}% ({1} / {2})'),
                                                           done, total))
        except KeyboardInterrupt:
            raise Stop(T('Stopped. What came is kept: run the same download again to go on from there.'))
        except (NetError, Missing, Untrusted, OSError) as e:
            raise Stop(F('The download failed: {0}', e))
    # (what vouches for it, next to it: the list of releases or the manifest, and the policy that gave the keys)
    keep = []
    if catalog_pair is not None:
        keep.append((RELEASES_NAME, catalog_pair))
    if manifest_pair is not None and manifest is not None and manifest['release']['file']['name'] == f['name']:
        keep.append((MANIFEST_NAME, manifest_pair))
    if policy_pair is not None:
        keep.append((POLICY_NAME, policy_pair))
    for name, pair in keep:
        _write_small(os.path.join(folder, name), pair[0])
        _write_small(os.path.join(folder, name + '.sig'), pair[1])
    log(f'download: {r["version"]} ({f["name"]}, {f["size"]} bytes, SHA-256 {f["sha256"]}) into {folder}, with ' +
        (', '.join(name for name, _ in keep) or 'nothing signed next to it'))
    say(F('Done: {0}, its size and SHA-256 those of the signed list.', dest))
    me = os.path.basename(__file__)
    say(F('Next: sudo python3 {0} {1} "{2}"', me, "write" if kind == "image" else "update", dest))
    return 0


def command_verify(args):
    path = args.get('file')
    if not path or not os.path.isfile(path):
        raise Stop(T('Give the file to check.'))
    v = vouch(path)
    say(f'{path}: SHA-256 {v.hash}')
    for line in vouch_text(v):
        say('  ' + line)
    return 0 if v.signed and not v.withdrawn else 1


def command_list(args):
    for d in list_disks((os.path.abspath(__file__),)):
        p = writable_problem(d, 0)
        say(d.title())
        for part in d.partitions:
            say(f'    {part.path}  {human(part.size)}')
        say('    ' + (T('It can be written.') if not p else F('Not written: {0}', p)))
    return 0


# ------------------------------------------------------------------------------------------------------- self-test
# Only for the tests (--selftest): Ed25519 signing (RFC 8032, 5.1.5 and 5.1.6) with throw-away keys. Nothing else of
# this program signs anything.

def _encode(p):
    zi = pow(p[2], _P - 2, _P)
    x, y = p[0] * zi % _P, p[1] * zi % _P
    return (y | ((x & 1) << 255)).to_bytes(32, 'little')


def _secret(seed):
    h = hashlib.sha512(seed).digest()
    a = int.from_bytes(h[:32], 'little')
    a &= (1 << 254) - 8
    a |= 1 << 254
    return a, h[32:]


def test_public_key(seed):
    return _encode(_multiply(_secret(seed)[0], _B))


def test_sign(seed, message):
    a, prefix = _secret(seed)
    public = _encode(_multiply(a, _B))
    r = _hash_mod_l(prefix, message)
    rb = _encode(_multiply(r, _B))
    s = (r + _hash_mod_l(rb, public, message) * a) % _L
    return rb + s.to_bytes(32, 'little')


TEST_SEED = bytes.fromhex('6a1c0d4e3b29f8875ad6c2e0b1f4398d7e5a60c2b9d8f1e03a4c7b6d5e2f1a09')
MANIFEST_122 = (
    'ewogImZvcm1hdCI6ICJoYWRlcy11cGRhdGUtbWFuaWZlc3QtMSIsCiAiY2hhbm5lbCI6ICJzdGFibGUiLAogInNlcmlhbCI6IDEwMjAyOTkwMDAsCiAiaXNzdWVkIjog'
    'IjIwMjYtMTEtMjZUMTM6NDE6MTVaIiwKICJleHBpcmVzIjogIjIwMjctMTEtMjZUMTM6NDE6MTVaIiwKICJyZWxlYXNlIjogewogICJ2ZXJzaW9uIjogIjEuMi4yIiwK'
    'ICAic2VyaWFsIjogMTAyMDI5OSwKICAibWluX3NlcmlhbCI6IDEwMDAwOTksCiAgImFyY2giOiAiR2VuZXJpYy54ODZfNjQiLAogICJub3RlcyI6ICJodHRwczovL2dp'
    'dGh1Yi5jb20vaGFkZXNkZXZscy9MaWJyZUVMRUMtSGFkZXMvcmVsZWFzZXMvdGFnL3YxLjIuMiIsCiAgImZpbGUiOiB7CiAgICJuYW1lIjogIkxpYnJlRUxFQy1IYWRl'
    'cy0xLjIuMi1HZW5lcmljLng4Nl82NC50YXIiLAogICAidXJsIjogImh0dHBzOi8vZ2l0aHViLmNvbS9oYWRlc2RldmxzL0xpYnJlRUxFQy1IYWRlcy9yZWxlYXNlcy9k'
    'b3dubG9hZC92MS4yLjIvTGlicmVFTEVDLUhhZGVzLTEuMi4yLUdlbmVyaWMueDg2XzY0LnRhciIsCiAgICJzaXplIjogNzIwMDc2ODAwLAogICAic2hhMjU2IjogImRm'
    'MTkxYWZlY2JiYjIzMGIxYmZhNTNjYTI4MGI3MTYxMjE2MDUyZTY5OTY1ZmU3ODZiMTk1ODM1NmFiZmE3MTYiCiAgfQogfQp9Cg==')
MANIFEST_122_SIGNATURE = 'ZMT4HUi5Zz1DrR9Zz+tKAuZW1GBduo5J//wyf0qtEymfoZV/AZjRj+j4xkgPz0ux+1s9lCN7xuvmSC6rthwWBQ=='
PY_SUMS = (
    'MjU0ZWRkZjE1ZDk1MzRlM2IyMGM1NTQ2OTA3N2FhMmYyNGYxNjdhYTRiODk3YTM2MzgxZDNlMjUxZTQ4MjljMiAgTGlicmVFTEVDLUhhZGVzLTkuOS45LUdlbmVyaWMu'
    'eDg2XzY0LmltZy5negpjZjVmMjNmOGM1NDEyZmFjNDRmNzQ5NmZmNmNjMGI4OTljNWIyNjJlMTUyMmQ0MDg4Y2M4NjcyMzYyODc5YjgzICBMaWJyZUVMRUMtSGFkZXMt'
    'OS45LjktR2VuZXJpYy54ODZfNjQudGFyCjkzNjM1Mzk2NWI0YmE5MTgwZTNhY2I3ODFkODFhYTYzNDM5MGFjOTVmZDI4NzRhOWNiYzRjNDg0NmI0OWZiZDQgIGhhZGVz'
    'LW1hbmlmZXN0Lmpzb24K')
PY_SIGNATURE = ('{"format": "hades-sha256sums-signature-1", "key": "a7dd8c40711c0eca", "signature": '
                '"8BRTFvHBcSKWvmVNnZwbixzz6Po/GDnY2enSj4BhPXwPnGPSlGLUpeeKLj3qJjTlh8Yhh+CxWrzEMYqJTnKECA=="}\n')
PY_KEY = 'Uf0IP98cVCIVJ4LXyMoNj2cndNxz/348zwJCIwzjK50='


class SelfTest:
    def __init__(self, folder):
        self.folder, self.failed, self.passed = folder, 0, 0

    def check(self, what, ok):
        if ok:
            self.passed += 1
            say(f'ok: {what}')
        else:
            self.failed += 1
            say(f'FAIL: {what}')

    def fresh(self, name):
        path = os.path.join(self.folder, name)
        if os.path.isdir(path):
            shutil.rmtree(path)
        os.makedirs(path)
        return path


def _sig_file(seed, label, data, fmt=SUMS_FORMAT):
    return ('{"format": "' + fmt + '", "key": "' + key_id(test_public_key(seed)) + '", "signature": "' +
            base64.b64encode(test_sign(seed, label + data)).decode() + '"}\n')


def _write(path, data):
    with open(path, 'wb') as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def selftest_ed25519(t):
    rfc = (('9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60',
            'd75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a', '',
            'e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b'),
           ('4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb',
            '3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c', '72',
            '92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00'),
           ('c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7',
            'fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025', 'af82',
            '6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a'))
    made = refused = True
    for seed, pub, msg, sig in rfc:
        seed, pub, msg, sig = (bytes.fromhex(x) for x in (seed, pub, msg, sig))
        made &= test_public_key(seed) == pub and test_sign(seed, msg) == sig and ed25519_verify(pub, msg, sig)
        for bit in range(0, 512, 37):
            s2 = bytearray(sig)
            s2[bit // 8] ^= 1 << (bit % 8)
            refused &= not ed25519_verify(pub, msg, bytes(s2))
        refused &= not ed25519_verify(pub, msg + b'\0', sig)
        p2 = bytearray(pub)
        p2[5] ^= 1
        refused &= not ed25519_verify(bytes(p2), msg, sig)
    t.check('Ed25519: the public keys and signatures of RFC 8032 (tests 1 to 3) are made and verified', made)
    t.check('... and a signature, message or key changed by one bit is refused', refused)
    sig = bytes.fromhex(rfc[0][3])
    big = int.from_bytes(sig[32:], 'little') + _L
    t.check('Ed25519: a signature whose S is not below L is refused (S + L is no second form of it)',
            big < 2 ** 256 and not ed25519_verify(bytes.fromhex(rfc[0][1]), b'', sig[:32] + big.to_bytes(32, 'little')))
    t.check('Ed25519: a key or a signature of the wrong length is refused',
            not ed25519_verify(bytes.fromhex(rfc[0][1])[:31], b'', sig) and not ed25519_verify(bytes.fromhex(rfc[0][1]), b'', sig[:63]))
    keys = list(key_map(RELEASE_KEYS).values())
    t.check('the two release keys are those of the update channel (ids 444378a0ca23e565 and da5e1e82124a210e)',
            [key_id(k) for k in keys] == ['444378a0ca23e565', 'da5e1e82124a210e'])
    manifest, real = base64.b64decode(MANIFEST_122), base64.b64decode(MANIFEST_122_SIGNATURE)
    t.check('the signature of the manifest of 1.2.2 (by key 1, made with openssl) holds for key 1, and not for key 2, '
            'nor for the manifest without its prefix',
            ed25519_verify(keys[0], MANIFEST_PREFIX + manifest, real) and not ed25519_verify(keys[1], MANIFEST_PREFIX + manifest, real)
            and not ed25519_verify(keys[0], manifest, real))
    t.check('the manifest of 1.2.2 is read as the client reads it (1.2.2, its .tar)',
            parse_manifest(manifest)['release']['file']['name'] == 'LibreELEC-Hades-1.2.2-Generic.x86_64.tar')


def selftest_sums(t):
    d = t.fresh('sums')
    image = os.path.join(d, 'LibreELEC-Hades-9.9.9-Generic.x86_64.img.gz')
    sums, sig = os.path.join(d, SUMS_NAME), os.path.join(d, SUMS_SIGNATURE_NAME)
    test_key = test_public_key(TEST_SEED)
    keys = list(key_map(RELEASE_KEYS).values())
    _write(image, 'image\n')
    _write(sums, base64.b64decode(PY_SUMS))
    _write(sig, PY_SIGNATURE)
    h = sha256_file(image)[0]
    c = check_sums(image, h, [base64.b64decode(PY_KEY)])
    t.check(f'a list signed by the publication\'s tool (hades-channel.py sums-wrap) is verified, and the image found in it: {c.why}',
            c.result == VERIFIED and c.key == 1 and c.line == 'LibreELEC-Hades-9.9.9-Generic.x86_64.img.gz')
    c = check_sums(image, h, keys)
    t.check(f'... and with the keys of the publisher it does not match (another key signed it): {c.why}',
            c.result == NO_MATCH and c.what == 'OtherKey')
    listing = (h + '  LibreELEC-Hades-9.9.9-Generic.x86_64.img.gz\n' + '0' * 63 + '1  LibreELEC-Hades-9.9.9-Generic.x86_64.tar\n').encode()
    _write(sums, listing)
    _write(sig, _sig_file(TEST_SEED, SUMS_LABEL, listing))
    c = check_sums(image, h, [test_key])
    t.check(f'verified: the signature holds and the list has the SHA-256 of the image ({c.why})', c.result == VERIFIED and c.key == 1)
    other = os.path.join(d, 'my-copy.img.gz')
    shutil.copy(image, other)
    t.check('verified under another file name: the image is found by its SHA-256', check_sums(other, h, [test_key]).result == VERIFIED)
    os.remove(other)
    c = check_sums(image, '0' * 64, [test_key])
    t.check(f'does not match: the list names the image with another SHA-256: {c.why}', c.result == NO_MATCH and c.what == 'OtherHash')
    own = os.path.join(d, 'own-build.img.gz')
    _write(own, 'my own build\n')
    c = check_sums(own, sha256_file(own)[0], [test_key])
    t.check(f'not signed: an image that the signed list next to it does not name: {c.why}', c.result == NOT_SIGNED and c.what == 'NotListed')
    os.remove(own)
    _write(sums, listing.replace(b'0' * 63 + b'1', b'0' * 63 + b'2'))
    c = check_sums(image, h, [test_key])
    t.check(f'does not match: a list changed after it was signed: {c.why}', c.result == NO_MATCH and c.what == 'Changed')
    _write(sums, listing)
    _write(sig, _sig_file(TEST_SEED, MANIFEST_PREFIX, listing))
    c = check_sums(image, h, [test_key])
    t.check('does not match: the same bytes signed as a manifest of the update channel are no signature of the list',
            c.result == NO_MATCH and c.what == 'Changed')
    other_seed = bytes.fromhex('4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb')
    _write(sig, '{"format": "' + SUMS_FORMAT + '", "key": "' + key_id(test_key) + '", "signature": "' +
           base64.b64encode(test_sign(other_seed, SUMS_LABEL + listing)).decode() + '"}\n')
    c = check_sums(image, h, [test_key])
    t.check('does not match: a signature by another key, under the name of the trusted one', c.result == NO_MATCH and c.what == 'Changed')
    _write(sig, _sig_file(TEST_SEED, SUMS_LABEL, listing).replace(SUMS_FORMAT, 'hades-update-signature-1'))
    c = check_sums(image, h, [test_key])
    t.check('does not match: a signature file of another format', c.result == NO_MATCH and c.what == 'NotASignature')
    _write(sig, 'not a signature\n')
    c = check_sums(image, h, [test_key])
    t.check('does not match: a file that is not a signature', c.result == NO_MATCH and c.what == 'NotASignature')
    good = _sig_file(TEST_SEED, SUMS_LABEL, listing)
    _write(sig, good)
    os.remove(sums)
    c = check_sums(image, h, [test_key])
    t.check('not signed: SHA256SUMS.sig without its SHA256SUMS', c.result == NOT_SIGNED and c.what == 'NoList')
    os.remove(sig)
    _write(sums, listing)
    c = check_sums(image, h, [test_key])
    t.check(f'not signed: SHA256SUMS without SHA256SUMS.sig ({c.why})', c.result == NOT_SIGNED and c.what == 'NoSignature')
    # copies of a second download, as a browser names them
    old_list = ('1' * 64 + '  LibreELEC-Hades-9.9.8-Generic.x86_64.img.gz\n').encode()
    old_good = _sig_file(TEST_SEED, SUMS_LABEL, old_list)

    def clear_copies():
        for n in os.listdir(d):
            if n.startswith('SHA256SUMS') and n not in (SUMS_NAME, SUMS_SIGNATURE_NAME):
                os.remove(os.path.join(d, n))

    _write(sums, old_list)
    _write(sig, good)
    _write(os.path.join(d, 'SHA256SUMS (1)'), listing)
    c = check_sums(image, h, [test_key])
    t.check(f'verified: an old SHA256SUMS next to the new signature, the new list saved as "SHA256SUMS (1)" ({c.why})',
            c.result == VERIFIED and c.files == 'SHA256SUMS (1), SHA256SUMS.sig' and not c.other_copies)
    clear_copies()
    _write(sig, old_good)
    _write(os.path.join(d, 'SHA256SUMS(1)'), listing)
    _write(os.path.join(d, 'SHA256SUMS(1).sig'), good)
    c = check_sums(image, h, [test_key])
    t.check(f'verified: the pair of another release under the plain names, this release\'s as copies without a space ({c.why})',
            c.result == VERIFIED and c.files == 'SHA256SUMS(1), SHA256SUMS(1).sig')
    clear_copies()
    _write(sig, good)
    _write(os.path.join(d, 'SHA256SUMS (1)'), old_list)
    c = check_sums(image, h, [test_key])
    t.check(f'does not match: an old list, the new signature, and a copy that is not of this image either ({c.why})',
            c.result == NO_MATCH and c.what == 'Changed' and c.other_copies and c.files == '')
    clear_copies()
    _write(sig, old_good)
    _write(os.path.join(d, 'SHA256SUMS (2)'), listing)
    _write(os.path.join(d, 'SHA256SUMS (2).sig'), '{"format": "' + SUMS_FORMAT + '", "key": "' + key_id(test_key) +
           '", "signature": "' + base64.b64encode(test_sign(other_seed, SUMS_LABEL + listing)).decode() + '"}\n')
    c = check_sums(image, h, [test_key])
    t.check(f'not signed: a copy of the list with the image, under a signature of another key with the name of the trusted one ({c.why})',
            c.result == NOT_SIGNED and c.what == 'NotListed' and c.other_copies)
    clear_copies()
    _write(os.path.join(d, 'SHA256SUMS.old'), listing)
    _write(os.path.join(d, 'SHA256SUMS (1).txt'), listing)
    _write(sig, good)
    _write(sums, old_list)
    c = check_sums(image, h, [test_key])
    t.check(f'does not match: a file that is no copy of a download (SHA256SUMS.old, SHA256SUMS (1).txt) is not taken ({c.why})',
            c.result == NO_MATCH and c.what == 'Changed' and not c.other_copies)
    clear_copies()
    os.remove(sig)
    _write(os.path.join(d, 'SHA256SUMS (1).sig'), good)
    _write(sums, listing)
    c = check_sums(image, h, [test_key])
    t.check(f'verified: the list under its plain name, the signature saved as "SHA256SUMS (1).sig" ({c.why})',
            c.result == VERIFIED and c.files == 'SHA256SUMS, SHA256SUMS (1).sig')
    shutil.rmtree(d)


ROOT_SEED = bytes.fromhex('11' * 32)
ROOT2_SEED = bytes.fromhex('22' * 32)
REL_SEED = bytes.fromhex('33' * 32)


def _b64(raw):
    return base64.b64encode(raw).decode()


def _policy(serial=1, roots=(ROOT_SEED,), releases=(REL_SEED,), floor=0, revoked=(), extra=''):
    return ('{"format": "hades-update-policy-1", "serial": %d, "issued": "2026-12-09T00:00:00Z", "root_keys": %s, '
            '"release_keys": %s, "floor": %d, "revoked": %s%s}' % (
                serial, json.dumps([_b64(test_public_key(s)) for s in roots]),
                json.dumps([_b64(test_public_key(s)) for s in releases]), floor, json.dumps(list(revoked)), extra)).encode()


def _policy_sig(data, seeds):
    return json.dumps({'format': POLICY_SIGNATURE_FORMAT, 'signatures': [
        {'key': key_id(test_public_key(s)), 'signature': _b64(test_sign(s, POLICY_PREFIX + data))} for s in seeds]}).encode()


def _release(version, serial, min_serial=1, arch=ARCH, tar=b'tar', img=b'img'):
    name = f'LibreELEC-Hades-{version}-Generic.x86_64'
    return {'version': version, 'serial': serial, 'min_serial': min_serial, 'arch': arch,
            'notes': f'https://github.com/hadesdevls/LibreELEC-Hades/releases/tag/v{version}',
            'file': {'name': name + '.tar', 'url': f'https://github.com/x/{name}.tar', 'size': len(tar),
                     'sha256': hashlib.sha256(tar).hexdigest()},
            'image': {'name': name + '.img.gz', 'url': f'https://github.com/x/{name}.img.gz', 'size': len(img),
                      'sha256': hashlib.sha256(img).hexdigest()}}


def _catalog(releases, channel=CHANNEL):
    return json.dumps({'format': RELEASES_FORMAT, 'channel': channel, 'serial': 5, 'issued': '2026-12-09T00:00:00Z',
                       'releases': releases}, indent=1).encode()


def _one_sig(seed, prefix, data, fmt):
    return json.dumps({'format': fmt, 'key': key_id(test_public_key(seed)), 'signature': _b64(test_sign(seed, prefix + data))}).encode()


def selftest_channel(t):
    roots = key_map([_b64(test_public_key(ROOT_SEED))])
    p = _policy(floor=20, revoked=[25])
    good = accept_policy(p, _policy_sig(p, [ROOT_SEED]), roots)
    t.check('a policy signed by the root key is taken: its release keys, its floor and what it revokes',
            list(good.keys) == [key_id(test_public_key(REL_SEED))] and good.floor == 20 and good.revoked == {25})

    def refused(what, data, sig, rts=roots):
        try:
            accept_policy(data, sig, rts)
            t.check(f'a policy {what} is refused', False)
        except Untrusted as e:
            t.check(f'a policy {what} is refused ({e})', True)

    refused('signed by a key that is not a root key', p, _policy_sig(p, [REL_SEED]))
    p2 = _policy(roots=(ROOT2_SEED,))
    refused('signed by the root key but not by one of its own root keys', p2, _policy_sig(p2, [ROOT_SEED]))
    p3 = _policy(roots=(ROOT_SEED, ROOT2_SEED))
    t.check('a policy that changes the root keys, signed by the old and the new, is taken',
            accept_policy(p3, _policy_sig(p3, [ROOT_SEED, ROOT2_SEED]), roots).policy == 1)
    p4 = _policy(roots=(ROOT_SEED,), releases=(ROOT_SEED,))
    refused('with a key that is a root key and a release key', p4, _policy_sig(p4, [ROOT_SEED]))
    p5 = _policy(extra=', "expires": "2027-01-01T00:00:00Z"')
    refused('with a field more', p5, _policy_sig(p5, [ROOT_SEED]))
    p6 = _policy(extra=', "floor": 0')
    refused('with a field twice', p6, _policy_sig(p6, [ROOT_SEED]))
    p7 = _policy(revoked=[3, 3])
    refused('that revokes a release twice', p7, _policy_sig(p7, [ROOT_SEED]))
    refused('whose signature is of other bytes', p, _policy_sig(_policy(floor=0), [ROOT_SEED]))
    refused('with a signature file that is not one', p, b'{"format": "hades-update-policy-signature-1", "signatures": []}')
    try:
        strict_json(b'{"a": NaN}')
        t.check('NaN is refused by the JSON of the channel', False)
    except ValueError:
        t.check('NaN is refused by the JSON of the channel', True)
    rel = key_map([_b64(test_public_key(REL_SEED))])
    listed = [_release('2.1', 30), _release('2.0', 25), _release('1.9', 19), _release('2.0.1', 26, arch='RPi5.aarch64')]
    data = _catalog(listed)
    verify_one(data, _one_sig(REL_SEED, RELEASES_PREFIX, data, RELEASES_SIGNATURE_FORMAT), rel, RELEASES_PREFIX,
               RELEASES_SIGNATURE_FORMAT, RELEASES_MAX, 'list of releases')
    c = parse_releases(data)
    t.check('the signed list of releases is read; what is offered leaves out the releases below the floor, those revoked '
            'and those of another architecture, newest first',
            [r['version'] for r in choices(c, good)] == ['2.1'] and
            [r['version'] for r in choices(c, pinned_trust())] == ['2.1', '2.0', '1.9'])

    def list_refused(what, d, sig=None, keys=rel):
        try:
            verify_one(d, sig if sig is not None else _one_sig(REL_SEED, RELEASES_PREFIX, d, RELEASES_SIGNATURE_FORMAT),
                       keys, RELEASES_PREFIX, RELEASES_SIGNATURE_FORMAT, RELEASES_MAX, 'list of releases')
            parse_releases(d)
            t.check(f'a list of releases {what} is refused', False)
        except Untrusted as e:
            t.check(f'a list of releases {what} is refused ({e})', True)

    list_refused('signed by another key', data, _one_sig(ROOT_SEED, RELEASES_PREFIX, data, RELEASES_SIGNATURE_FORMAT))
    list_refused('signed as a manifest', data, _one_sig(REL_SEED, MANIFEST_PREFIX, data, RELEASES_SIGNATURE_FORMAT))
    list_refused('of another channel', _catalog(listed, 'beta'))
    list_refused('with a release twice', _catalog(listed + [_release('2.1', 30)]))
    list_refused('with a min_serial above the serial', _catalog([_release('2.1', 30, min_serial=31)]))
    bad = _release('2.1', 30)
    bad['image']['name'] = 'LibreELEC-Hades-2.1-Generic.x86_64.img'
    list_refused('whose image is not an .img.gz', _catalog([bad]))
    bad = _release('2.1', 30)
    bad['file']['url'] = 'http://github.com/x.tar'
    list_refused('with an address that is not HTTPS', _catalog([bad]))
    bad = _release('2.1', 30)
    bad['size'] = 1
    list_refused('with a field more in a release', _catalog([bad]))
    t.check('redirects: the same host, and GitHub\'s hosts of files on the HTTPS port, are followed',
            redirect_allowed('https://github.com/a', 'https://github.com/b') and
            redirect_allowed('https://github.com/a', 'https://release-assets.githubusercontent.com/x') and
            redirect_allowed('https://example.org/a', 'https://objects.githubusercontent.com/x'))
    t.check('redirects: HTTP, another host, a user in the address and another port are not',
            not redirect_allowed('https://github.com/a', 'http://github.com/b') and
            not redirect_allowed('https://github.com/a', 'https://evil.example/b') and
            not redirect_allowed('https://github.com/a', 'https://user@github.com/b') and
            not redirect_allowed('https://github.com/a', 'https://release-assets.githubusercontent.com:8443/x'))
    t.check('the root key written in this program is a key of 32 bytes', all(len(k) == 32 for k in key_map(ROOT_KEYS).values()))


def selftest_proofs(t):
    d = t.fresh('proofs')
    tar_bytes = b'update file of 2.1\n'
    entry = _release('2.1', 30, tar=tar_bytes, img=b'img')
    data = _catalog([entry, _release('2.0', 25)])
    tar = os.path.join(d, 'renamed.tar')
    _write(tar, tar_bytes)
    rel = key_map([_b64(test_public_key(REL_SEED))])
    roots = key_map([_b64(test_public_key(ROOT_SEED))])
    p = _policy(floor=0)
    _write(os.path.join(d, POLICY_NAME), p)
    _write(os.path.join(d, POLICY_NAME + '.sig'), _policy_sig(p, [ROOT_SEED]))
    _write(os.path.join(d, RELEASES_NAME), data)
    _write(os.path.join(d, RELEASES_NAME + '.sig'), _one_sig(REL_SEED, RELEASES_PREFIX, data, RELEASES_SIGNATURE_FORMAT))
    v = vouch(tar, roots)
    proof = v.proof_for_update()
    t.check('an update file that the signed list next to it names by its SHA-256 (under another name) is vouched for, with '
            'the keys of the policy next to it', v.signed and proof is not None and proof.how == 'releases' and
            proof.entry['version'] == '2.1' and not v.withdrawn)
    t.check('... and without that policy the keys written in the program do not take the list (another key signed it)',
            not vouch(tar, key_map([_b64(test_public_key(ROOT2_SEED))])).signed)
    p = _policy(floor=31)
    _write(os.path.join(d, POLICY_NAME), p)
    _write(os.path.join(d, POLICY_NAME + '.sig'), _policy_sig(p, [ROOT_SEED]))
    t.check('a release below the floor of the policy next to it is said to be withdrawn', vouch(tar, roots).withdrawn)
    asked, saved = [], globals()['ask']
    globals()['ask'] = lambda prompt: asked.append(prompt) or 'CONTINUE'
    try:
        check_file(tar, roots)
        t.check('write: a release that the policy withdraws is not written, and nothing is asked', False)
    except Stop as e:
        t.check('write: a release that the policy withdraws is not written, and nothing is asked',
                str(e) == T('A release that LibreELEC Hades has withdrawn: it is not written') and not asked)
    finally:
        globals()['ask'] = saved
    p = _policy(floor=0)
    _write(os.path.join(d, POLICY_NAME), p)
    _write(os.path.join(d, POLICY_NAME + '.sig'), _policy_sig(p, [ROOT_SEED]))
    # the storage of a drive: placing the update
    storage = os.path.join(d, 'storage')
    up = os.path.join(storage, UPDATE_FOLDER)
    os.makedirs(up)
    for n in ('LibreELEC-Hades-1.0-Generic.x86_64.tar', 'KERNEL', 'old.img.gz', '.hidden.tar', 'notes.txt',
              MANIFEST_NAME, MANIFEST_NAME + '.sig'):
        _write(os.path.join(up, n), 'x')
    asked = []
    t.check('other updates in the folder are named (not the hidden ones, not other files)',
            other_updates(up, 'x.tar') == ['KERNEL', 'LibreELEC-Hades-1.0-Generic.x86_64.tar', 'old.img.gz'])
    try:
        place_update(storage, tar, v, lambda names: asked.append(names) or False)
        t.check('with other updates there and no yes, nothing is copied', False)
    except Stop:
        t.check('with other updates there and no yes, nothing is copied',
                not os.path.exists(os.path.join(up, 'LibreELEC-Hades-2.1-Generic.x86_64.tar')) and len(asked) == 1)
    dest = place_update(storage, tar, v, lambda names: True)
    names = sorted(os.listdir(up))
    t.check('the update is placed under the name that its signed list gives it, with the list and its signature, the other '
            'updates and the manifest of another file removed, nothing left half-written: ' + ', '.join(names),
            os.path.basename(dest) == 'LibreELEC-Hades-2.1-Generic.x86_64.tar' and
            names == ['.hidden.tar', 'LibreELEC-Hades-2.1-Generic.x86_64.tar', RELEASES_NAME, RELEASES_NAME + '.sig',
                      'notes.txt'] and open(dest, 'rb').read() == tar_bytes)
    t.check('the list placed next to it is byte for byte the one that was checked',
            open(os.path.join(up, RELEASES_NAME), 'rb').read() == data)
    # a manifest that names the file is preferred: every system since 1.2 reads it
    manifest = json.dumps({'format': MANIFEST_FORMAT, 'channel': CHANNEL, 'serial': 7, 'issued': '2026-12-09T00:00:00Z',
                           'expires': '2027-12-09T00:00:00Z', 'release': {k: entry[k] for k in
                                                                          ('version', 'serial', 'min_serial', 'arch', 'notes', 'file')}}).encode()
    _write(os.path.join(d, MANIFEST_NAME), manifest)
    _write(os.path.join(d, MANIFEST_NAME + '.sig'), _one_sig(REL_SEED, MANIFEST_PREFIX, manifest, MANIFEST_SIGNATURE_FORMAT))
    v = vouch(tar, roots)
    place_update(storage, tar, v, lambda names: True)
    t.check('with a signed manifest that names it, the manifest is placed next to it and the list removed',
            v.proof_for_update().how == 'manifest' and sorted(os.listdir(up)) == [
                '.hidden.tar', 'LibreELEC-Hades-2.1-Generic.x86_64.tar', MANIFEST_NAME, MANIFEST_NAME + '.sig', 'notes.txt'])
    _write(os.path.join(d, MANIFEST_NAME), manifest.replace(b'"serial": 7', b'"serial": 8'))
    v = vouch(tar, roots)
    t.check('a manifest changed after it was signed is said, and the list still vouches for the file',
            v.signed and v.bad and v.proof_for_update().how == 'releases')
    mib = 1024 ** 2
    t.check('room: the file, as much again or the system that runs and 16 MiB, whichever is more, and 128 MiB',
            room_needed(700 * mib, 650 * mib) == (700 + 700 + 128) * mib and
            room_needed(700 * mib, 690 * mib) == (700 + 706 + 128) * mib)
    shutil.rmtree(d)


def _gpt_disk(path, size, parts, label=HADES_LABEL):
    '''A file of size bytes with a protective MBR, a GPT with parts [(type guid, first byte, size)], and a FAT boot
    sector with label at the start of the first.'''
    import uuid
    with open(path, 'wb') as f:
        f.truncate(size)
        mbr = bytearray(SECTOR)
        mbr[510:512] = b'\x55\xaa'
        f.write(mbr)
        entries = bytearray(128 * 128)
        for i, (kind, first, length) in enumerate(parts):
            e = struct.pack('<16s16sQQ', uuid.UUID(kind).bytes_le, uuid.uuid4().bytes_le, first // SECTOR,
                            (first + length) // SECTOR - 1)
            entries[i * 128:i * 128 + len(e)] = e
        head = bytearray(SECTOR)
        head[:8] = b'EFI PART'
        struct.pack_into('<QII', head, 72, 2, 128, 128)
        f.seek(SECTOR)
        f.write(head)
        f.seek(2 * SECTOR)
        f.write(entries)
        boot = bytearray(SECTOR)
        boot[71:82] = label.ljust(11).encode()
        boot[510:512] = b'\x55\xaa'
        f.seek(parts[0][1])
        f.write(boot)


def selftest_drives(t):
    d = t.fresh('drives')
    fat = 'ebd0a0a2-b9e5-4433-87c0-68b99b26c7c7'
    mib = 1024 * 1024
    path = os.path.join(d, 'disk.img')

    def found(parts, label=HADES_LABEL):
        _gpt_disk(path, 1200 * mib, parts, label)
        fd, read = disk_reader(path)
        try:
            return find_hades(read)
        finally:
            os.close(fd)

    h = found([(fat, 4 * mib, 1024 * mib), (LINUX_TYPE, 1032 * mib, 32 * mib)])
    t.check('LibreELEC Hades is found on a disk: its system partition (FAT, LIBREELEC, 1 GiB) and the Linux partition '
            'after it', h == ((4 * mib, 1024 * mib, 1), (1032 * mib, 32 * mib, 2)))
    t.check('... not with another label', found([(fat, 4 * mib, 1024 * mib), (LINUX_TYPE, 1032 * mib, 32 * mib)], 'DATA') is None)
    t.check('... not with a system partition below 512 MiB', found([(fat, 4 * mib, 500 * mib), (LINUX_TYPE, 508 * mib, 32 * mib)]) is None)
    t.check('... not with the Linux partition more than 16 MiB after it',
            found([(fat, 4 * mib, 1024 * mib), (LINUX_TYPE, 1060 * mib, 32 * mib)]) is None)
    t.check('... not with a second partition of another type',
            found([(fat, 4 * mib, 1024 * mib), (fat, 1032 * mib, 32 * mib)]) is None)

    def disk(name, transport, size=64 * 10 ** 9, system=(), keep=(), removable=False, ro=False):
        x = Disk(name)
        x.transport, x.size, x.system, x.keep, x.removable, x.readonly = transport, size, list(system), list(keep), removable, ro
        x.mmc_type = 'SD' if transport == 'mmc' and name == 'mmcblk0' else 'MMC'
        return x

    need = 2 * 10 ** 9
    t.check('a USB drive and a memory card can be written',
            writable_problem(disk('sdb', 'usb'), need) is None and writable_problem(disk('mmcblk0', 'mmc', removable=True), need) is None)
    t.check('a disk inside the PC (NVMe, SATA, virtio, unknown) is never written', all(
        writable_problem(disk(n, tr), need) for n, tr in (('nvme0n1', 'nvme'), ('sda', 'sata'), ('vda', 'virtio'), ('sdc', 'other'), ('sdd', ''))))
    t.check('a USB drive that this system uses (its root, a swap) is never written',
            writable_problem(disk('sdb', 'usb', system=['/ (ext4)']), need) and writable_problem(disk('sdb', 'usb', system=['swap /dev/sdb2']), need))
    t.check('the drive of the image or of this program is never written', writable_problem(disk('sdb', 'usb', keep=['/x.img.gz']), need))
    t.check('a drive that is too small or read only is not written',
            writable_problem(disk('sdb', 'usb', size=need - 1), need) and writable_problem(disk('sdb', 'usb', ro=True), need))
    t.check('the boot areas of a memory chip and the memory soldered inside a PC (eMMC) are not written',
            writable_problem(disk('mmcblk0boot0', 'mmc'), need) and writable_problem(disk('mmcblk1', 'mmc'), need))
    t.check('an update is never placed on a disk that this system uses', update_problem(disk('sdb', 'usb', system=['/ (ext4)'])))
    info = os.path.join(d, 'mountinfo')
    _write(info, '22 1 8:2 / / rw,relatime shared:1 - ext4 /dev/sda2 rw\n'
                 '40 22 8:17 / /media/me/USB\\040DRIVE rw,nosuid shared:2 - vfat /dev/sdb1 rw\n'
                 '41 22 0:5 / /proc rw - proc proc rw\n')
    m = mounts(info)
    t.check('the mount points are read from mountinfo, with their escapes', [(x[0], x[2]) for x in m] == [
        ('8:2', '/'), ('8:17', '/media/me/USB DRIVE'), (None, '/proc')])
    shutil.rmtree(d)


def _test_image(size):
    '''An image of size bytes: a protective MBR and a GPT header in its first MiB, and a pattern after it.'''
    b = bytearray(size)
    b[510:512] = b'\x55\xaa'
    b[512:520] = b'EFI PART'
    struct.pack_into('<QII', b, 512 + 72, 2, 128, 128)
    for i in range(HEAD, size, 4096):
        b[i:i + 8] = struct.pack('<Q', i)
    return bytes(b)


def selftest_write(t):
    d = t.fresh('write')
    raw = _test_image(6 * 1024 * 1024)
    gz = os.path.join(d, 'LibreELEC-Hades-test.img.gz')
    with gzip.open(gz, 'wb') as f:
        f.write(raw)
    image = Image(gz)
    t.check('the size of an .img.gz is read from its end, and its first MiB unpacked', image.size == len(raw) and image.head == raw[:HEAD])
    t.check('an image with a GPT is taken', image.problem() is None)
    plain = os.path.join(d, 'not-an-image.img')
    _write(plain, bytes(2 * HEAD))
    t.check('a file without a partition table is not taken as an image', Image(plain).problem() is not None)
    target = os.path.join(d, 'drive.bin')
    capacity = 10 * 1024 * 1024
    _write(target, b'\xaa' * capacity)
    fd = os.open(target, os.O_RDWR)
    try:
        written, back, n = write_image(image, fd, capacity)
    finally:
        os.close(fd)
    got = open(target, 'rb').read()
    t.check('the image is written whole, read back and the same', written == back == hashlib.sha256(raw).hexdigest() and
            n == len(raw) and got[:len(raw)] == raw)
    t.check('the last MiB of the drive (where an old copy of a partition table is) is erased',
            got[capacity - HEAD:] == bytes(HEAD) and got[len(raw):capacity - HEAD] == b'\xaa' * (capacity - HEAD - len(raw)))
    _write(target, b'\xaa' * capacity)
    fd = os.open(target, os.O_RDWR)
    calls = []
    try:
        write_image(image, fd, capacity, cancelled=lambda: calls.append(1) or len(calls) > 1)
        t.check('a write cut short stops', False)
    except Cancelled:
        got = open(target, 'rb').read()
        t.check('a write cut short leaves the drive without a partition table (its first MiB is written last)',
                got[:HEAD] == bytes(HEAD) and got[HEAD:CHUNK] == raw[HEAD:CHUNK])
    finally:
        os.close(fd)
    small = os.path.join(d, 'small.bin')
    _write(small, bytes(4 * 1024 * 1024))
    fd = os.open(small, os.O_RDWR)
    try:
        write_image(image, fd, 4 * 1024 * 1024)
        t.check('an image larger than the drive is refused before anything is written', False)
    except Stop:
        t.check('an image larger than the drive is refused before anything is written', open(small, 'rb').read() == bytes(4 * 1024 * 1024))
    finally:
        os.close(fd)
    with open(gz, 'r+b') as f:
        f.seek(-4, os.SEEK_END)
        f.write(struct.pack('<I', len(raw) - HEAD))
    fd = os.open(target, os.O_RDWR)
    try:
        write_image(Image(gz), fd, capacity)
        t.check('an image larger than its gzip file says is stopped', False)
    except (Stop, OSError) as e:
        t.check(f'an image larger than its gzip file says is stopped ({e})', True)
    finally:
        os.close(fd)
    shutil.rmtree(d)


def selftest_download(t):
    d = t.fresh('download')
    content = os.urandom(3 * 1024 * 1024 + 17)
    sha = hashlib.sha256(content).hexdigest()
    calls = []

    class Response:
        def __init__(self, data):
            self.data, self.at = data, 0

        def read(self, n):
            piece = self.data[self.at:self.at + n]
            self.at += len(piece)
            return piece

        def __enter__(self):
            return self

        def __exit__(self, *a):
            return False

    def opener(cut=None, ranges=True, body=content):
        def open_(url, start):
            calls.append(start)
            if cut is not None and len(calls) == 1:
                return Response(body[:cut]), True
            return Response(body[start:] if ranges else body), ranges or start == 0
        return open_

    dest = os.path.join(d, 'f.tar')
    download_file('https://github.com/x/f.tar', len(content), sha, dest, opener(), tries=3)
    t.check('a download is kept only with the size and SHA-256 of the list, and no part is left',
            open(dest, 'rb').read() == content and not os.path.exists(dest + '.part'))
    os.remove(dest)
    calls.clear()
    download_file('https://github.com/x/f.tar', len(content), sha, dest, opener(cut=1024 * 1024), tries=3)
    t.check('a download cut short goes on from where it stopped (a Range)', calls == [0, 1024 * 1024] and
            open(dest, 'rb').read() == content)
    os.remove(dest)
    calls.clear()
    _write(dest + '.part', content[:2 * 1024 * 1024])
    download_file('https://github.com/x/f.tar', len(content), sha, dest, opener(ranges=False), tries=3)
    t.check('a part left by an earlier run, with a server that does not give ranges, is downloaded again whole',
            open(dest, 'rb').read() == content)
    os.remove(dest)
    calls.clear()
    wrong = bytearray(content)
    wrong[5] ^= 1
    try:
        download_file('https://github.com/x/f.tar', len(content), sha, dest, opener(body=bytes(wrong)), tries=2)
        t.check('a download whose SHA-256 differs is not kept', False)
    except Untrusted:
        t.check('a download whose SHA-256 differs is not kept, nor its part', not os.path.exists(dest) and
                not os.path.exists(dest + '.part'))
    try:
        download_file('https://github.com/x/f.tar', len(content) - 1, sha, dest, opener(), tries=2)
        t.check('a download longer than the list says is not kept', False)
    except Untrusted:
        t.check('a download longer than the list says is not kept', not os.path.exists(dest))
    shutil.rmtree(d)


def _fat_image(size, root_entries, menus, start=HEAD, sys_size=600 * 1024 * 1024):
    """An image of size bytes: a GPT with a system partition at start (sys_size bytes, a FAT16 boot sector with the label
    of Hades, its root directory at 4 MiB less one sector: across the end of a piece of the write) and a Linux partition
    right after it; root_entries (32 bytes each) in the root directory; menus [(offset, bytes)] written where they
    say. Returns (the image, where its root directory is)."""
    b = bytearray(size)
    b[510:512] = b'\x55\xaa'
    head = bytearray(SECTOR)
    head[:8] = b'EFI PART'
    struct.pack_into('<QII', head, 72, 2, 128, 128)
    b[SECTOR:2 * SECTOR] = head
    parts = ((ESP_TYPE_TEST, start, sys_size), (LINUX_TYPE, start + sys_size, 64 * 1024 * 1024))
    for i, (kind, first, length) in enumerate(parts):
        e = struct.pack('<16s16sQQ', uuid.UUID(kind).bytes_le, bytes(16), first // SECTOR, (first + length) // SECTOR - 1)
        b[2 * SECTOR + i * 128:2 * SECTOR + i * 128 + len(e)] = e
    boot = bytearray(SECTOR)
    root_at = 4 * 1024 * 1024 - SECTOR - start
    reserved = 1
    fat_sectors = (root_at // SECTOR - reserved) // 2
    pad = root_at - (reserved + 2 * fat_sectors) * SECTOR
    reserved += pad // SECTOR
    struct.pack_into('<HBHBHHBH', boot, 11, SECTOR, 4, reserved, 2, 512, 0, 0xF8, fat_sectors)
    boot[71:82] = HADES_LABEL.ljust(11).encode()
    boot[510:512] = b'\x55\xaa'
    b[start:start + SECTOR] = boot
    at = start + (reserved + 2 * fat_sectors) * SECTOR
    for i, entry in enumerate(root_entries):
        b[at + 32 * i:at + 32 * i + 32] = entry
    for offset, text in menus:
        b[offset:offset + len(text)] = text
    return bytes(b), at


ESP_TYPE_TEST = 'c12a7328-f81f-11d2-ba4b-00a0c93ec93b'


def _entry(name11, attr=0x20):
    e = bytearray(32)
    e[:11] = name11
    e[11] = attr
    return bytes(e)


def _long_entries(name, short11):
    """The entries of a long name (last part first) for the short name short11."""
    s = 0
    for c in short11:
        s = (((s & 1) << 7) + (s >> 1) + c) & 0xFF
    units = [ord(c) for c in name] + [0]
    units += [0xFFFF] * (-len(units) % 13)
    parts = [units[i:i + 13] for i in range(0, len(units), 13)]
    out = []
    for n in range(len(parts), 0, -1):
        e = bytearray(32)
        e[0] = n | (0x40 if n == len(parts) else 0)
        e[11], e[13] = 0x0F, s
        for at, u in zip((1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30), parts[n - 1]):
            struct.pack_into('<H', e, at, u)
        out.append(bytes(e))
    return out


def selftest_diag(t):
    d = t.fresh('diag')
    size = 12 * 1024 * 1024
    line = b' initcall_debug=0 log_buf_len=0M\n'
    # eight entries: one in the first piece, one whose second word is cut by the end of the second piece of a write
    # (8 MiB), the rest in between; and words that are not the kernel line's: values that are not 0 or 1, words that go
    # on, and an entry before the system partition
    places = [HEAD + 4096] + [5 * 1024 * 1024 + 4096 * i for i in range(6)] + [8 * 1024 * 1024 - 20]
    menus = [(p, line) for p in places] + [(6 * 1024 * 1024, b' initcall_debug=2 x\n'),
                                         (6 * 1024 * 1024 + 4096, b' initcall_debug=0x\n'),
                                         (6 * 1024 * 1024 + 8192, b' log_buf_len=0MB\n'),
                                         (6 * 1024 * 1024 + 12288, b' log_buf_len=1K\n'),
                                         (512 * 1024, line)]
    plain = [_entry(b'LIBREELEC  ', 0x08), _entry(b'KERNEL     '), b'\xe5' + _entry(b'OLD     TXT')[1:],
             _entry(SWITCH_OFF), _entry(b'SYSTEM     ')]
    raw, root = _fat_image(size, plain, menus)
    gz = os.path.join(d, 'LibreELEC-Hades-test.img.gz')
    with gzip.open(gz, 'wb') as f:
        f.write(raw)
    image = Image(gz)
    plan = diag_plan(image)
    t.check('the switch of the diagnostics is found off in the root directory of the system partition (DIAG-OFF.TXT)',
            plan.switch == 'off' and plan.switch_at == root + 3 * 32)
    t.check('the kernel line of the diagnostics: its two words found on the 8 entries, one of them cut by the end of a '
            'piece, and nothing else (a value that is not 0 or 1, a word that goes on, one outside the system partition)',
            plan.kernel_line() and sorted(plan.line) == [p + 16 for p in places] and
            sorted(plan.buffer) == [p + 30 for p in places])
    capacity = 16 * 1024 * 1024
    target = os.path.join(d, 'drive.bin')
    _write(target, b'\xaa' * capacity)
    fd = os.open(target, os.O_RDWR)
    try:
        written, back, n = write_image(image, fd, capacity, patches=plan.patches())
    finally:
        os.close(fd)
    got = open(target, 'rb').read()[:size]
    want = bytearray(raw)
    want[root + 96:root + 107] = SWITCH_ON
    for p in places:
        want[p + 16:p + 17] = b'1'
        want[p + 30:p + 31] = b'1'
    t.check('written with the diagnostics on: DIAG-ON.TXT and initcall_debug=1 log_buf_len=1M on the 8 entries, nothing '
            'else changed, and read back the same as written', got == bytes(want) and written == back ==
            hashlib.sha256(bytes(want)).hexdigest() and n == size)
    seven = [m for m in menus if m[0] != places[-1]]
    raw7, _ = _fat_image(size, plain, seven)
    img7 = os.path.join(d, 'seven.img')
    _write(img7, raw7)
    p7 = diag_plan(Image(img7))
    t.check('with 7 entries, not 8: only the switch is turned on, the kernel line is left as the image has it',
            p7.switch == 'off' and not p7.kernel_line() and p7.patches() == [(p7.switch_at, SWITCH_ON)])
    on = plain[:3] + _long_entries('DIAG-ON.TXT.TXT', b'DIAG-O~1TXT') + [_entry(b'DIAG-O~1TXT')]
    raw_on, _ = _fat_image(size, on, menus)
    img_on = os.path.join(d, 'on.img')
    _write(img_on, raw_on)
    t.check('a file named DIAG-ON.TXT.TXT (by its long name) is the switch on, and nothing is changed',
            diag_plan(Image(img_on)).switch == 'on' and diag_plan(Image(img_on)).patches() == [])
    own = plain[:3] + _long_entries('diag-off.txt', SWITCH_OFF) + [_entry(SWITCH_OFF)]
    raw_own, _ = _fat_image(size, own, menus)
    img_own = os.path.join(d, 'own.img')
    _write(img_own, raw_own)
    t.check('a DIAG-OFF.TXT with a long name of its own is not the switch of an image: nothing to turn on',
            diag_plan(Image(img_own)).switch is None)
    raw_no, _ = _fat_image(size, plain[:3], menus)
    img_no = os.path.join(d, 'none.img')
    _write(img_no, raw_no)
    t.check('an image without the switch has no diagnostics to turn on', diag_plan(Image(img_no)).switch is None)
    t.check('a patch cut by the end of a piece is applied on both sides of it',
            patched(b'abcd', 6, [(8, b'XYZ')]) == b'abXY' and patched(b'abcd', 10, [(8, b'XYZ'), (13, b'Q')]) == b'ZbcQ'
            and patched(b'efgh', 14, [(8, b'XYZ')]) == b'efgh')
    saved = {k: os.environ.pop(k) for k in ('https_proxy', 'HTTPS_PROXY', 'http_proxy', 'HTTP_PROXY', 'no_proxy',
                                            'NO_PROXY', 'all_proxy', 'ALL_PROXY') if k in os.environ}
    try:
        t.check('no proxy in the environment: none', https_proxy() == {})
        os.environ['http_proxy'] = 'http://plain.invalid:3128'
        t.check('a proxy only for plain HTTP is not used', https_proxy() == {})
        os.environ['https_proxy'] = 'http://proxy.invalid:3128'
        handlers = [h for h in opener().handlers if isinstance(h, urllib.request.ProxyHandler)]
        t.check('the HTTPS proxy of the environment is the one of every GET, and only for HTTPS',
                https_proxy() == {'https': 'http://proxy.invalid:3128'} and len(handlers) == 1 and
                handlers[0].proxies == {'https': 'http://proxy.invalid:3128'})
    finally:
        for k in ('https_proxy', 'http_proxy'):
            os.environ.pop(k, None)
        os.environ.update(saved)
    shutil.rmtree(d)


IMAGE_FS = 'e4a24bbb-334b-4c1c-b566-bfb2a9cbb0f3'


def _gpt_image(size, parts):
    '''An image of size bytes with a protective MBR and a GPT whose two copies are whole, with their checksums, the backup
    at its very end: parts [(type, first byte, size)].'''
    b = bytearray(size)
    last = size // SECTOR - 1
    b[446 + 4] = 0xEE
    struct.pack_into('<II', b, 446 + 8, 1, last)
    b[510:512] = b'\x55\xaa'
    entries = bytearray(128 * 128)
    for i, (kind, first, length) in enumerate(parts):
        struct.pack_into('<16s16sQQ', entries, i * 128, uuid.UUID(kind).bytes_le,
                         uuid.uuid5(uuid.NAMESPACE_URL, f'part {i}').bytes_le, first // SECTOR, (first + length) // SECTOR - 1)

    def header(mine, other, at):
        h = bytearray(SECTOR)
        h[:8] = b'EFI PART'
        struct.pack_into('<IIIIQQQQ16sQIII', h, 8, 0x10000, 92, 0, 0, mine, other, 34, last - 33,
                         uuid.uuid5(uuid.NAMESPACE_URL, 'disk').bytes_le, at, 128, 128, binascii.crc32(entries))
        struct.pack_into('<I', h, 16, binascii.crc32(bytes(h[:92])))
        return h

    b[SECTOR:2 * SECTOR] = header(1, last, 2)
    b[2 * SECTOR:2 * SECTOR + len(entries)] = entries
    b[(last - 32) * SECTOR:(last - 32) * SECTOR + len(entries)] = entries
    b[last * SECTOR:] = header(last, 1, last - 32)
    return b


def _superblock(fs, group, seed=True, sparse=True):
    '''An ext4 superblock of a file system of 8192 blocks of 1 KiB, 2048 to a group, with metadata_csum (and the seed of
    its checksums: seed), of the UUID fs, in the group group.'''
    sb = bytearray(SUPER)
    struct.pack_into('<I', sb, 4, 8192)
    struct.pack_into('<III', sb, 0x14, 1, 0, 0)
    struct.pack_into('<I', sb, 0x20, 2048)
    sb[0x38:0x3A] = b'\x53\xef'
    struct.pack_into('<H', sb, 0x5A, group)
    struct.pack_into('<III', sb, 0x5C, 0, 0x2000 if seed else 0, 0x400 | (1 if sparse else 0))
    sb[0x68:0x78] = uuid.UUID(fs).bytes
    sb[0x175] = 1
    struct.pack_into('<I', sb, 0x3FC, crc32c(sb[:0x3FC]))
    return sb


# the storage of _id_image: where it starts, so that the copy of the superblock of group 1 is cut by the end of the
# third piece of a read (12 MiB) and that of group 3 by the end of the fourth
ID_STORAGE = 12 * 1024 * 1024 - 2049 * 1024 - 512


def _id_image(boot_names=8, searches=4, other_serial=False, seed=True, bad_backup=False):
    '''An image of 20 MiB as those of LibreELEC Hades name their partitions: a GPT with a system partition (a FAT16 whose
    serial number is 1234-5678) from 1 MiB on and a storage of 8 MiB (ext4, IMAGE_FS, its superblock and the copies of
    groups 1 and 3) right after it; in the system partition, boot_names entries (of 8) that name it, one cut by the end
    of the first piece of a read (4 MiB), searches lines of GRUB (of 4) that look for it, one cut by the end of the
    second (8 MiB), the last of them with another serial number where other_serial, and the 4 entries that name the
    storage (one with a value that is not a UUID besides); and outside it, an entry before it and one in the storage,
    which are not its. Returns (the image, {what: [where the values are]}).'''
    size = 20 * 1024 * 1024
    b = _gpt_image(size, [(ESP_TYPE_TEST, HEAD, ID_STORAGE - HEAD), (LINUX_TYPE, ID_STORAGE, 8 * 1024 * 1024)])
    boot = bytearray(SECTOR)
    struct.pack_into('<HBHBHHBH', boot, 11, SECTOR, 4, 1, 2, 512, 0, 0xF8, 32)
    boot[38] = 0x29
    struct.pack_into('<I', boot, 39, 0x12345678)
    boot[43:54] = b'LIBREELEC  '
    boot[510:512] = b'\x55\xaa'
    b[HEAD:HEAD + SECTOR] = boot
    places = {'boot': [HEAD + 8192, 4 * 1024 * 1024 - 5] + [5 * 1024 * 1024 + 4096 * k for k in range(6)],
              'search': [8 * 1024 * 1024 - 40] + [6 * 1024 * 1024 + 4096 * k for k in range(3)],
              'storage': [3 * 1024 * 1024 + 4096 * k for k in range(4)]}
    for at in places['boot'][:boot_names]:
        b[at:at + 20] = b'boot=UUID=1234-5678 '
    for i, at in enumerate(places['search'][:searches]):
        b[at:at + 67] = GRUB_SEARCH + (b'1234-5679' if other_serial and i == searches - 1 else b'1234-5678') + b'\n'
    for at in places['storage']:
        b[at:at + 47] = b'disk=UUID=' + IMAGE_FS.encode() + b' '
    b[3 * 1024 * 1024 + 16384:3 * 1024 * 1024 + 16384 + 47] = b'disk=UUID=' + IMAGE_FS.upper().encode() + b' '
    b[512 * 1024:512 * 1024 + 20] = b'boot=UUID=1234-5678 '
    b[ID_STORAGE + 3 * 1024 * 1024:ID_STORAGE + 3 * 1024 * 1024 + 20] = b'boot=UUID=1234-5678 '
    for group, at in ((0, 1024), (1, 2049 * 1024), (3, 6145 * 1024)):
        b[ID_STORAGE + at:ID_STORAGE + at + SUPER] = _superblock(IMAGE_FS, group, seed)
    if bad_backup:
        b[size - SECTOR + 40] ^= 1
    return bytes(b), {k: [at + (len(GRUB_SEARCH) if k == 'search' else 10) for at in v[:{'boot': boot_names,
                                                                                         'search': searches}.get(k, 4)]]
                      for k, v in places.items()}


def selftest_ids(t):
    d = t.fresh('ids')
    raw, places = _id_image()
    gz = os.path.join(d, 'LibreELEC-Hades-test.img.gz')
    with gzip.open(gz, 'wb') as f:
        f.write(raw)
    image = Image(gz)
    s = scan_image(image).ids
    t.check('identifiers: the scan finds the serial number of the boot partition in its boot sector, its 8 entries and the '
            '4 lines of GRUB (one of each cut by the end of a piece), the 4 entries that name the storage (not one that '
            'is not a UUID, nor any outside the system partition), the superblock of the storage and its 2 copies (one '
            'cut by the end of a piece), and both copies of the GPT',
            s.serial() == (0x12345678, [HEAD + 39]) and sorted(s.boot_names) == sorted(places['boot']) and
            sorted(s.searches) == sorted(places['search']) and sorted(s.storage_names) == places['storage'] and
            [g.at for g in s.supers] == [ID_STORAGE + 1024, ID_STORAGE + 2049 * 1024, ID_STORAGE + 6145 * 1024] and
            s.knows_serial() and s.knows_storage() and s.storage_fs() == IMAGE_FS and s.table() is not None)
    t.check('CRC-32C (ext4): the check value of "123456789"', crc32c(b'123456789') ^ 0xFFFFFFFF == 0xE3069283)
    one, two = DriveIds(s), DriveIds(s)
    t.check('two drives written from one image get identifiers of their own, and none is the image\'s',
            len({one.disk, two.disk, one.system, two.system, one.storage, two.storage}) == 6 and
            one.serial != two.serial and 0x12345678 not in (one.serial, two.serial) and
            one.storage_fs != two.storage_fs and IMAGE_FS not in (one.storage_fs, two.storage_fs))
    capacity = 24 * 1024 * 1024
    target = os.path.join(d, 'drive.bin')
    _write(target, b'\xaa' * capacity)
    patches = id_patches(s, one)
    fd = os.open(target, os.O_RDWR)
    try:
        written, back, n = write_image(image, fd, capacity, patches=patches)
    finally:
        os.close(fd)
    got = open(target, 'rb').read()[:len(raw)]
    main, backup = _gpt_header(got, SECTOR), _gpt_header(got, len(raw) - SECTOR)
    entries = got[2 * SECTOR:2 * SECTOR + 128 * 128]
    t.check('the drive: both copies of its GPT have its GUIDs, the disk\'s and those of its two partitions, and their '
            'checksums are right; the protective MBR is the image\'s',
            main is not None and backup is not None and got[:SECTOR] == raw[:SECTOR] and
            main[0][56:72] == backup[0][56:72] == one.disk.bytes_le and
            binascii.crc32(entries) == _u32(main[0], 88) == _u32(backup[0], 88) and
            got[backup[1]:backup[1] + len(entries)] == entries and entries[16:32] == one.system.bytes_le and
            entries[128 + 16:128 + 32] == one.storage.bytes_le and entries[:16] == raw[2 * SECTOR:2 * SECTOR + 16])
    text = serial_text(one.serial).encode()
    t.check('... its boot partition has its serial number in its boot sector, its 8 entries and the 4 lines of GRUB, and '
            'its storage its UUID in each superblock (their checksums right) and the 4 entries that name it',
            _u32(got, HEAD + 39) == one.serial and
            all(got[at:at + 9] == text for at in places['boot'] + places['search']) and
            all(got[at:at + 36] == one.storage_fs.encode() for at in places['storage']) and
            all(super_ok(got[at:at + SUPER]) and got[at + 0x68:at + 0x78] == uuid.UUID(one.storage_fs).bytes
                for at in (ID_STORAGE + 1024, ID_STORAGE + 2049 * 1024, ID_STORAGE + 6145 * 1024)))
    changed = [i for at in range(0, len(raw), 4096) if got[at:at + 4096] != raw[at:at + 4096]
               for i in range(at, min(at + 4096, len(raw))) if got[i] != raw[i]] if len(got) == len(raw) else [-1]
    t.check(f'... nothing else changed ({len(changed)} bytes in the places of the identifiers), and what was written is '
            'what was read back', written == back and n == len(raw) and changed and
            all(any(at <= i < at + len(data) for at, data in patches) for i in changed))
    raw7, _ = _id_image(boot_names=7)
    other, _ = _id_image(other_serial=True)
    no_grub, _ = _id_image(searches=0)
    found = []
    for data in (raw7, other, no_grub):
        path = os.path.join(d, 'other.img')
        _write(path, data)
        found.append(DriveIds(scan_image(Image(path)).ids))
    t.check('menus that name the boot partition 7 times, or by two serial numbers: its serial number is the image\'s '
            '(the GUIDs and the storage are new); with no line of GRUB that looks for it (before 1.2), its 8 entries',
            found[0].serial is None and found[1].serial is None and found[0].disk and found[1].storage_fs and
            found[2].serial not in (None, 0x12345678))
    no_seed, _ = _id_image(seed=False)
    bad = bytearray(raw)
    bad[ID_STORAGE + 6145 * 1024 + 0x100] ^= 1
    stores = []
    for data in (no_seed, bytes(bad)):
        path = os.path.join(d, 'other.img')
        _write(path, data)
        stores.append(DriveIds(scan_image(Image(path)).ids).storage_fs)
    t.check('a storage without metadata_csum_seed, or with a copy of its superblock whose checksum is wrong: its UUID is '
            'the image\'s', stores == [None, None])
    broken, _ = _id_image(bad_backup=True)
    _write(path, broken)
    try:
        DriveIds(scan_image(Image(path)).ids)
        t.check('an image whose backup GPT is damaged is not written', False)
    except Stop:
        t.check('an image whose backup GPT is damaged is not written', True)
    plain = os.path.join(d, 'plain.img')
    _write(plain, _test_image(6 * 1024 * 1024))
    s = scan_image(Image(plain)).ids
    t.check('an image without the partitions of LibreELEC Hades is written as it is', id_patches(s, DriveIds(s)) == [])
    fat32 = bytearray(SECTOR)
    struct.pack_into('<H', fat32, 11, SECTOR)
    struct.pack_into('<H', fat32, 50, 6)
    fat32[66] = 0x29
    fat32[510:512] = b'\x55\xaa'
    fat16 = bytearray(raw[HEAD:HEAD + SECTOR])
    fat16[38] = 0
    t.check('a FAT32 keeps its serial number at 67, and in the copy of its boot sector; one without the signature of the '
            'extended record has none', serial_offset(fat32) == (67, 6) and serial_offset(fat16)[0] == -1)
    shutil.rmtree(d)


def selftest_log(t):
    d = t.fresh('log')
    linked, plain, other = (os.path.join(d, n) for n in ('linked', 'plain', 'other'))
    for folder in (linked, plain, other):
        os.makedirs(folder)
    _write(os.path.join(other, 'secret'), b'')
    os.symlink(os.path.join(other, 'secret'), os.path.join(linked, LOG_NAME))
    _write(os.path.join(other, 'two'), b'')
    os.link(os.path.join(other, 'two'), os.path.join(other, LOG_NAME))
    try:
        path = log_open([linked, other, plain])
        log('write: test')
        made = os.path.join(plain, LOG_NAME)
        lines = open(made, encoding='utf-8').read().splitlines() if os.path.exists(made) else []
        t.check('the log: a name that is a link, or a file with two names, is not written (root would write where they '
                'lead); the next folder is, a line with the time',
                path == os.path.join(plain, LOG_NAME) and open(os.path.join(other, 'secret'), 'rb').read() == b'' and
                open(os.path.join(other, 'two'), 'rb').read() == b'' and len(lines) == 1 and
                re.fullmatch(r'\d{4}-\d\d-\d\d \d\d:\d\d:\d\d  write: test', lines[0]) is not None)
    finally:
        for fd in _LOG:
            os.close(fd)
        _LOG.clear()
    shutil.rmtree(d)


def selftest_language(t):
    global LANGUAGE
    names = ('LANGUAGE', 'LC_ALL', 'LC_MESSAGES', 'LANG')
    kept_language, kept_env = LANGUAGE, {n: os.environ.get(n) for n in names}

    def env(**values):
        for n in names:
            os.environ.pop(n, None)
        os.environ.update(values)
        set_language()
        return LANGUAGE
    try:
        cases = {'pt_BR.UTF-8': 'pt_br', 'pt_PT': 'pt_pt', 'pt': 'pt_pt', 'zh_TW.UTF-8': 'zh_tw', 'zh_HK': 'zh_tw',
                 'zh_Hant': 'zh_tw', 'zh_CN.UTF-8': 'zh_cn', 'zh': 'zh_cn', 'de_DE@euro': 'de', 'es': 'es',
                 'en_US.UTF-8': 'en', 'ko_KR.UTF-8': 'ko', 'sv_SE.UTF-8': None, 'C': None}
        got = {v: language_of(v) for v in cases}
        t.check('language: the language of a locale or a name (' + ', '.join(f'{v} {w}' for v, w in cases.items()) + ')' +
                ('' if got == cases else ': ' + ', '.join(f'{v} gave {got[v]}' for v in cases if got[v] != cases[v])),
                got == cases)
        seen = [env(LANGUAGE='sv:it', LANG='en_US.UTF-8'), env(LANGUAGE='ja', LANG='fr_FR.UTF-8'),
                env(LC_ALL='ru_RU.UTF-8', LANG='de_DE.UTF-8'), env(LC_MESSAGES='pl_PL.UTF-8', LANG='de_DE.UTF-8'),
                env(LANGUAGE='de', LANG='C.UTF-8'), env(LANG='sv_SE.UTF-8'), env()]
        t.check('language: from the environment as gettext reads it (the first known one of the list LANGUAGE, then LC_ALL, '
                'LC_MESSAGES, LANG; no LANGUAGE with the locale C; else English): ' + ' '.join(seen),
                seen == ['it', 'ja', 'ru', 'pl', 'en', 'en', 'en'])
        set_language('pt-BR')
        ok = LANGUAGE == 'pt_br'
        try:
            set_language('xx')
            ok = False
        except Stop as e:
            ok = ok and LANGUAGE == 'pt_br' and 'zh_tw' in str(e)
        t.check('language: --language takes a name of the list or a locale (pt-BR), and refuses another, naming those there '
                'are', ok)
        forms = {'ru': [(1, 0), (2, 1), (5, 2), (11, 2), (12, 2), (21, 0), (22, 1), (111, 2), (112, 2)],
                 'pl': [(1, 0), (2, 1), (5, 2), (12, 2), (21, 2), (22, 1)], 'fr': [(0, 0), (1, 0), (2, 1)],
                 'pt_br': [(0, 0), (1, 0), (2, 1)], 'en': [(0, 1), (1, 0), (2, 1)], 'de': [(0, 1), (1, 0), (2, 1)],
                 'ja': [(1, 0), (5, 0)]}
        t.check('language: the plural form of a number in Russian, Polish, French, Portuguese of Brazil, English, German '
                'and Japanese', all(plural(lang, n) == want for lang, pairs in forms.items() for n, want in pairs))
        marker = re.compile(r'\{[^{}]*\}')
        bad, count = [], 0

        def fits(form, english):
            return sorted(marker.findall(form)) == sorted(marker.findall(english)) and form.count('\n') == english.count('\n')
        for lang, texts in TEXTS.items():
            if lang not in LANGUAGES or lang == 'en':
                bad.append(f'{lang}: not a language of the list')
                continue
            for key, value in texts.items():
                count += 1
                if isinstance(key, tuple):
                    if not isinstance(value, tuple) or len(value) != plurals(lang):
                        bad.append(f'{lang}: {key[1]!r}: not {plurals(lang)} plural forms')
                    else:
                        bad += [f'{lang}: {key[1]!r}: {f!r}' for f in value if f and not fits(f, key[1])]
                elif not isinstance(value, str) or (value and not fits(value, key)):
                    bad.append(f'{lang}: {key!r}: {value!r}')
        t.check(f'language: each of the {count} translations has the markers and the line breaks of its English, and a text '
                'with a number the plural forms of its language' + (': ' + '; '.join(bad[:3]) if bad else ''), not bad)
        long = []
        for lang in LANGUAGES:
            LANGUAGE = lang
            # (the words typed to confirm: "at most 20 characters" for the translators)
            for word in (T('CONTINUE'), T('UPDATE'), T('REMOVE')):
                if not 0 < len(word) <= 20 or '\n' in word:
                    long.append(f'{lang} {word!r}')
            if not T('yes') or any(c.isspace() for c in T('yes')):
                long.append(f'{lang} yes {T("yes")!r}')
        t.check('language: the words that a person types to confirm have 1 to 20 characters in every language, and the word '
                'for yes is one word' + (': ' + ', '.join(long) if long else ''), not long)
        helped = []
        for lang in LANGUAGES:
            LANGUAGE = lang
            try:
                text = usage()
                if '--language' not in text or '{' in text.replace('{' + '}', ''):
                    helped.append(lang)
            except Exception as e:
                helped.append(f'{lang} ({type(e).__name__})')
        t.check('language: the help is whole in every language' + (': ' + ', '.join(helped) if helped else ''), not helped)
        LANGUAGE = 'de'
        # (T and F by other names: texts.py takes the calls of T and F as texts of the catalogs, and these two have to be
        # in none)
        untranslated, formatted = T, F
        t.check('language: a text with no translation is said in English, with what goes into it',
                untranslated('A text that no catalog has') == 'A text that no catalog has' and
                formatted('{0} of {1}', 1, 2) == '1 of 2')
    finally:
        for n, v in kept_env.items():
            if v is None:
                os.environ.pop(n, None)
            else:
                os.environ[n] = v
        LANGUAGE = kept_language


# ---- the vectors of the tests of Secure Boot: those of the installer for Windows (TestVectors.cs: its test key, the
# certificate of that key, Microsoft's CA of 2011, its ext4 of blocks of 1 KiB, what sbsign 0.9.4 wrote for its two
# made-up PE files, its MokNew and MokAuth, and the certificate of a PC that it and the system make of the test key on
# 2026-11-18 with the serial 0), and two ext4 (mke2fs 1.47.2, 2 MiB, blocks of 1 KiB and of 4 KiB) of a folder with
# the key slot and the file of the drive's secrets as scripts/mkimage makes them
SB_TEST_KEY = ('-----BEGIN PRIVATE KEY-----\n'
               'MIIEvAIBADANBgkqhkiG9w0BAQEFAASCBKYwggSiAgEAAoIBAQDD5YDqLu3WtEUb\n'
               'A1dvbk8BeP0ecbgQbqkbbF+iV5TrsjNCIVgS+mJzcub4Ef8AN+8ntWqQmI3MWGH6\n'
               'LHuB21Kzh3XxyjAqDR23QdcsxMvEk47ccqvK7CmecC0ceKn2tTz6MfmVVNb0/hmg\n'
               'Eg3lbzniDS/vX0J3m4t8IvhqjnsCMthEgKE4/4UMNoohgnT3NF1QZg+bowBsGCbC\n'
               'hIHJ6Mn0znWm5bJitEv4YaRR8+D0JNdQLSdO4t6A8ESwKDeEhP5wtB554WzGWcIQ\n'
               'hBuomRwMDhwT90mamkO/2xH4gZXGtXgpX4GPE5pQfcxRwKfGqHILfC7RdWoSbMvT\n'
               'VIgQi4xXAgMBAAECggEASSVuEIN7bXscfqytvj7rIzqhEPgXaZNYc5Pw1bZsNeHx\n'
               'P9UhhNyXXFJgKerWU6ePFj2oT9uWvuGVnAt2BpP1enGvOZxshZcmLGJaTS4ihAEx\n'
               'C+GJghjSpYVvYr0vgZ5E6Ys1jWwDY7Fpshprs+rnKyAPcQsZz312BOEt7uPKzJO1\n'
               'Aij61/Z+gkCi/tSovMIxZznj1bgMvXF+3GYFZc2OqP9w5D/ummEo7H1xN5ryFJFG\n'
               'IKPTcfBkplqKUjArZ0zVA86l0IZeB8oF/8EXCMtUbt2Nn5aZb7/UwlCWPjTppc6V\n'
               'sT7jJ+1nV+eXgOAOl9jLBDnaasnKi0eVjV0ZE2pemQKBgQD/HeWr5T4CQq/DgsvL\n'
               'gTLSz3xxa0FSjb28J2yXO6HqfGwGjTfKImzAGfN+60QMum17pEFvG9qSq6vOM/ib\n'
               'q09ArKhtXuYH/kyCrcRXxYvRfY78V5Le0rhRiWwnAm8tLIQ1GhYeRNOIZ1n2A+Mk\n'
               'HR7e+5lVkcqlKmH7pnu2KiWYxQKBgQDEkx8DFZ9RduwKDI0NGd+fpD978Uz+BLO7\n'
               'e9YLDPQ2fhW7gLxt3EAa69PSuXdEiISaTf0a/QsCkHi11NyfgUpIulSh5Iy050SU\n'
               'eGc2QyARJzDWI4Sd7uaTQNljQjKW2ty1P0xazB9Kq7uDHEsiT1CHs2i3SM7g2RTG\n'
               'L2SJizkKawKBgGvY/rOpSIp6GIWFMJQKPSsDTa9A0S+N/gyhefWA3xUaniwy3MfV\n'
               'v7WCAv6/hFgBI7FmIcdPthnU+t9D9zAPvoQvuU/rE0GDzmJcBSm5uD7KXnzspIkP\n'
               '+Z12g8MF82vcatNsALexDt+WGWC4CfjFWryXDh4vcMRb42oX2iqLLLOlAoGAI6wj\n'
               'I5cn60uueABhFHCOkVToJGDcvPgzeaF2bVjzdHQbE4TALRucEoabURFRIIG5tprS\n'
               'hLRI7DU1gqHXS6bVyS7vLtXf5vBVFLBo4oL57cLz7NhTN6nj8/L/wDCCJ7gd91I+\n'
               'U/fY8d8KTzeyNs636XhYV3KCAHHEgFaXYxJ9znMCgYAfw6gHy5/F6QL+DD4RjVD4\n'
               'MkFtJ4yl3QOaEd1pjqI2qDq8Te2MEG2twYaZvSKczbZ+zpwEAUqVYtSbkEziB+dE\n'
               'OCbHtqwmX0jbWEG/c4qlvn2PUIH6FsDH7kROw76OsUXgoOjHFOtoEKSIZGAm7+Q7\n'
               'XESWWcnssueYRKwM9OPQBA==\n'
               '-----END PRIVATE KEY-----\n')
SB_TEST_CERT = ('MIIDFTCCAf2gAwIBAgIUEW7liN/zUrEgYss+8NVTVtuIBTswDQYJKoZIhvcNAQELBQAwGTEXMBUGA1UEAwwOSGFkZXMgdGVzdCBrZXkw'
                'IBcNMjYxMTE4MDU0OTU4WhgPMjEyNjEwMjUwNTQ5NThaMBkxFzAVBgNVBAMMDkhhZGVzIHRlc3Qga2V5MIIBIjANBgkqhkiG9w0BAQEF'
                'AAOCAQ8AMIIBCgKCAQEAw+WA6i7t1rRFGwNXb25PAXj9HnG4EG6pG2xfoleU67IzQiFYEvpic3Lm+BH/ADfvJ7VqkJiNzFhh+ix7gdtS'
                's4d18cowKg0dt0HXLMTLxJOO3HKryuwpnnAtHHip9rU8+jH5lVTW9P4ZoBIN5W854g0v719Cd5uLfCL4ao57AjLYRIChOP+FDDaKIYJ0'
                '9zRdUGYPm6MAbBgmwoSByejJ9M51puWyYrRL+GGkUfPg9CTXUC0nTuLegPBEsCg3hIT+cLQeeeFsxlnCEIQbqJkcDA4cE/dJmppDv9sR'
                '+IGVxrV4KV+BjxOaUH3MUcCnxqhyC3wu0XVqEmzL01SIEIuMVwIDAQABo1MwUTAdBgNVHQ4EFgQUUp+XTozDN/wuodmcHHxk5EQlW3Yw'
                'HwYDVR0jBBgwFoAUUp+XTozDN/wuodmcHHxk5EQlW3YwDwYDVR0TAQH/BAUwAwEB/zANBgkqhkiG9w0BAQsFAAOCAQEAj1QpwhNL9H5Y'
                'BXHW4rwVNb1YAoNkS1X8cFMt9bfoCLIsyiPhwqJl5SItXRarl35JJWvJBMzm7d2qCiYCD7Izo7erAmJOxdVOciy/kt97dwZD+bcIEwM7'
                '1hmjSBxRKrbeIHol/UxE+Ye32Opcy21h6woQnVdY/N8touFQ22f9FTvrYGYD6hLRRRYY/FKDTNRcQRSXl9gszzN4ndB8iRSD5NwBysA+'
                '7kPILPYTaGyo/T/hdtxDlWWF0/HGfJCh6DUuG9hMX0FY+EdbSOY4Kp/BxZS4yVJvqelvdvMrSZ0d9X/N6cDLuuykAQKiRLqACZUADdEP'
                'y0kXrliYae4Uo6d6hA==')
SB_TEST_MS_2011 = ('MIIGEDCCA/igAwIBAgIKYQjTxAAAAAAABDANBgkqhkiG9w0BAQsFADCBkTELMAkGA1UEBhMCVVMxEzARBgNVBAgTCldhc2hpbmd0b24x'
                   'EDAOBgNVBAcTB1JlZG1vbmQxHjAcBgNVBAoTFU1pY3Jvc29mdCBDb3Jwb3JhdGlvbjE7MDkGA1UEAxMyTWljcm9zb2Z0IENvcnBvcmF0'
                   'aW9uIFRoaXJkIFBhcnR5IE1hcmtldHBsYWNlIFJvb3QwHhcNMTEwNjI3MjEyMjQ1WhcNMjYwNjI3MjEzMjQ1WjCBgTELMAkGA1UEBhMC'
                   'VVMxEzARBgNVBAgTCldhc2hpbmd0b24xEDAOBgNVBAcTB1JlZG1vbmQxHjAcBgNVBAoTFU1pY3Jvc29mdCBDb3Jwb3JhdGlvbjErMCkG'
                   'A1UEAxMiTWljcm9zb2Z0IENvcnBvcmF0aW9uIFVFRkkgQ0EgMjAxMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBAKUIbEzH'
                   'RQlqSwykwId/BnUMQwFUZOAWfwftkn0LsnO/DArGSkVhoMUWLZbT9Sug+01Jm0GAkDy5VP3mvNGdxKQYin9BilxZg2gyu4xHye5xvCFP'
                   'mop8/0Q/jY8ysiZIrnW17slMHkoZfuSCmh14d00MsL32D9MW07z6K6VROF31+7rbeALb/+wKG5bVg7gZE+m2wHtAe+EfKCfJ+u9WXhzm'
                   'fpR+wPBEsnk55dqyYotNvzhw4mgkFMkzpAg31VhpXtN87cEEUwjnTrAqh2MIYW9jFVnqsit51wxhZ4pb/V6th3+6hmdPcVgSIgQiIs6L'
                   '71RxAM5QNVh2lQjuarGiAdUCAwEAAaOCAXYwggFyMBIGCSsGAQQBgjcVAQQFAgMBAAEwIwYJKwYBBAGCNxUCBBYEFPjBa7d/d1NK8yU3'
                   'HU6hJnsPIHCAMB0GA1UdDgQWBBQTrb9DCb2CcJyM1U8xbtUimIob1DAZBgkrBgEEAYI3FAIEDB4KAFMAdQBiAEMAQTALBgNVHQ8EBAMC'
                   'AYYwDwYDVR0TAQH/BAUwAwEB/zAfBgNVHSMEGDAWgBRFZlJD4X5YEb/WTp4jVQg7OiJqqDBcBgNVHR8EVTBTMFGgT6BNhktodHRwOi8v'
                   'Y3JsLm1pY3Jvc29mdC5jb20vcGtpL2NybC9wcm9kdWN0cy9NaWNDb3JUaGlQYXJNYXJSb29fMjAxMC0xMC0wNS5jcmwwYAYIKwYBBQUH'
                   'AQEEVDBSMFAGCCsGAQUFBzAChkRodHRwOi8vd3d3Lm1pY3Jvc29mdC5jb20vcGtpL2NlcnRzL01pY0NvclRoaVBhck1hclJvb18yMDEw'
                   'LTEwLTA1LmNydDANBgkqhkiG9w0BAQsFAAOCAgEANQhC/zDMzvd2DK0QaFg1KUYydid87xJBJ0IbSqptgThIWRNV8+lYNKYWC4KqXa2C'
                   '2oCDQQaPtB3yA7nzGl0b8VCQ+bNVhEIoHCC9sq5RFMXArJeVIRyQ2w/8d56Vc5GIyr29UrkFUA3fV56gYe0N5W0l2UAPF0DIzqNKwk2v'
                   'mhIdCFSPvce8uSs9SSsfMvxqIWlPm8h+QjT8NgYXi48gQMCzmiV1J83JA6P2XdHnNlR6uVC10xLRB7+7dN/cHo+A1e0Y9C8UFmsv3maM'
                   'sCPlx4TY7erBM4KtVksYLfFolQfNz/By8K673YaFmCwhTDMr8A9K8GiHtZJVMnWhaoJqPKMlEaTtrdcErsvYQFmghNGVTGKRIhp0HYw9'
                   'Rw5EpuSwmzQ1sfq2U6gsgeykBXHInbi66BtEZuRHVA6OVn+znxaYsobQaD6QI7UvXo9QhY3GjYJfQaH0Lg3gmdJsdeS2abUhhvoH0fbi'
                   'TdHarSx3Ux4lMjfHbFJylYaw8TVhahn1sjuBUFamMi3+oon5QoYnGFWhgspam/gwmFQUpkeWJS/IJuRBlBpcAj/lluOFWzw+P7tHFnJV'
                   '4iUisdl75wMGKqP3HpBGwwAN1hmJ4w41J2IDcRWm79AnoKBZN2D4OJS44Hhw+LpMhoeU9uCuAkXuZcK2o35pFnUHkpv1prxZg1g=')
SB_TEST_EXT4_SMALL = ('H4sIAAAAAAACA+zdB5hWxdkw4HeXFVZApGOs2EFcYAEpioKixooaTOwKwkrRiAKKNfaCNaaqWGJPbLFgiZoEsUZj7yUmJvYao4kV/c8Z'
                      '8I987rhz/Zv/IzD3nWvcd4GT8z7nnDnzPs/M2a1UgGy1L1r3SuWsqkplVLdK5bZ2lUrVV/+++/zWft63g0bMnVSpfPHFqHerwr+b9/08'
                      'X27XZv43Q4tt5qxSqexdU6mM3GfmkFa3bDX+wiOf2+vuSZ0O2WzDjTcZVbf9JqO2/08GM+xrf1L7ldeX/L7jzMMOH9nyir4TO259R6uz'
                      'qqqGV9rO/7uBRRyt329RqfnKv68u2rbzvy5dtFFF61C0d1tUKmNrYgfzq4eu+4LHcr6a4g+vql68LqONa9P+3d+e7zz4q9+31QMXmjP2'
                      'WGPljYqv3ynanuX13e22di3m/91WV/1zxm3tnhkY23bVvQ9q6QgCAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAsPr7g65Z2XZCFI6uL/7StVFX3Lr7Oe11d3bv4pk3xunOldfU+k6dO67XX5AP2HVepLFX82fKV'
                      'DtW9J4wZ1zC1bmrD2AOmNOw5efK04s/XLlr7Sm3V1P3GjG2YUle/5YLf95u04Pf9Zyz4/YBfLvj9Ovcs+P3AVxb8ftASVQt8P3i1Bb8f'
                      'MqKqfP9L/t/307fYfuPiz2pbLFE1edqEhinOPRlrW6m88OPjDl23zf/o/6+1mNf/gcW7//d+esBPytcftHA8ILf+v+3rL47W/0H/B/R/'
                      'QP8H9H9A/wf0f0D/B/R/QP8HFr3+P3u9IWcW39bM+9OaL19WzW9fM3KfmUNa3bLV+AuPfG6vuyd1OiT27wCA/14eiXf+yZceAAAAAAAA'
                      'AAAAAAAAAAAA/30Gjpg76cv2v7XPPtMWftxvb1gJP/Lo6/HXhN+HXKnUhv+2fr/qyx+SFJQ/9GhEM/d95fKVSvfK4Mf+53nI5Zp7tVve'
                      'fW6pa/KOf8RJecd/xp0L/z0ceVTxn741NV+//1VVjmzm//eeNd/892+9Vt7/7tpkYd7/QvyV9pXG4p936//y/t9igft/OTZsO/9r+bNx'
                      'RhWtQ9HebVGpjK1J2/caNWX8aw3M9f7f5tq8+/8z/wU/fWV2+fmnb2Off6ory3zD55+2Rdu4mfs+aHh5/R970ELv/0dWGu3/w78h/u5F'
                      '+05t8/ZdE/5/Rm2xMOMP53/XSmVQsd8v25fnv2+4NX41/n//qM8Tav99Hyzb9Np58ZSvDytet5z/+qhvOEYDJpbxH3fgV/9s0P9y/Dce'
                      '9e/9Lhj/l7F+GX+lUvOf3vfdZfx9bsg1/o8+K+M/56pc45+6Sxn/HdnGv/6YMv79sr3+3+1Txn/JObnGf0GXMv6ux+Ya/5bXlfEv/VCu'
                      '8S9xYhn/bU/lGv9TYfyf+Hmu8Z8Vxv9nX8k1/hYzyvh3npBr/FtfX8b/+n65xn/+3DL+oTvlGv8j95Txn75hrvGvN7qM/2etc43/gJ3L'
                      '+FfvmGv8l3Uu4//7ernG/3rvMv4Rq+Ya/7Uh/98m2/P/Rcj/P8v2/NeF/L9ntvf/sSH/Pzvb+/+MkP8fk+3nv3tC/t83289/XUL+/3K2'
                      '+d8uIf//Xrb53+0h/38y2/rP6SH/b8i2/rNbyP+vybb+2ynk/y0Wav334iL+m9s0Hn/LBeJfcP6//JW505o5///hi2X8XSbnev5vCvn/'
                      'r7Kd/2kI+f9h2c7/9gr5/0PZzv/+Ioz/P8w2/nfC+L9qttf/0DD+/yvb+9+UMP5vku36hzNHl/Hvmu3895Nh/H8328+/NWH8Xzfb/GeL'
                      'MP7PyDb/fTjU/5fMtv5xXqj/35Jt/WurUP+fnG39szrU/5/Ptv79Wqj/35Xt/Melof5/YLbzX9NC/f+ibOc/1w31//bZzn/fuXYZ/62d'
                      'co3/pK5l/LVtco1/xx3L+P+0Sq7xd92zjH/fdXON/7O7yvin759r/Nd9UcZ/58Rc4x99bRl/h+G5xt/75DL+C3fMNf5Zn5fxr/JkrvF/'
                      'cmcZ/xkP5hp/j5PK+Dd+dWHG35z574ObOf/dfYcy/jP3zfX8n9KtjP+dWbnGP6eujH+3K3ONv/3YMv4Tj8s1/t13KuNf79xc438ijP/j'
                      'so1/Zhj/n8r2+t88jP/V2d7/Wl1Txn9ttuPf22H8/+UXucZ/URj/l3s11/j3D+P/g9nmP8PC+H94tvnvJaH+Pzfb+sebof4/Mtv615BQ'
                      '/5+Zbf1zeqj/98i2/n1uqP/XZzv/8Vio/x+d7fxXVaj/75Dt/Oc2of7/Urbz391C/v9atud/p5D/75Lt+T855P+nZXv/vyvk/+tne//v'
                      'E/L/1bL9/Dcm5P8/z/bz3/Uh/98o2/xvbsj/38s2/xsf8v/9s63/9Az5/5yFWv9pzvz3D5o5//2jN8r4X1kh1/N/Q8j/L862/rtHyP9/'
                      'm+38T4eQ/7fLdv7njpD/P5ft/O+pIf+fkO38b8sw/g/KNv7Nwvh/bLbX/9mh/r9dtve/x8P4/9dsx78Nwvj/abaff/YL4/9m2a5/uDCM'
                      '/+dmO//9Vhj/e2eb/x4Y6v9XZ1v/GBzq/ytkW/96I9T/7822/nlxqP8fmm39e2So/++Z7fxHJdT/H8l2/uvRUP+vyXb+85xQ/78p2/nv'
                      '3nPC7//cKNf4R39Uxv+XnXON/7oby/jXmZpr/J+dUsZ//N65xt+1Vxn/+d1zjX/HDmX8aw/ONf6T9ijj/7hDrvHf2VDGv8WSuca/e/sy'
                      '/vtOWJjxh99/3r7x3/9du0D81V+b/z6mdt7X8khd/P8wFz4r/P7vA7Otf84ZV8Z/5Y25xn/K7mX8K12da/x7fVzG3/LlXOPvcUcZ/w1z'
                      'c43/k1PL+Ec/nmv8s24q43/sj7nGPyyM/6dkG//+a5XxD8v2+r8ojP9vZHv/ezuM/ztlO/61CuP/8Gw//2wexv/3s/38OzOM/2ucn2v8'
                      'T4Tx/6cn5Br/NqH+3yXb+kdVqP9fmm3967FQ/5+abf3z3FD/n9091/inh/r/M9nOfwwJ9f9J2c5/vRnq/7/Pdv7zklD/b5vt/PfckP9X'
                      'sj3/14f8//psz/+YkP/vle39v0/I/5/I9v5/V8j//5jt57+TQ/5/RLaf/3YK+f/l2eZ/3UL+/62Fmv815/nvGc18/ntKWP9fOzPX839H'
                      'yP/Xyrb+0yHk/19kW//dI+T/W2Vb/70h5P/fzXb+59OQ/7+S7fxPz5D/9892/nd8yP+PzHb+961Q//9ztvFfGMb/fbK9/vcL4/9vsr3/'
                      'bRDG/9bZjn+Ph/G/U7aff84O4/8vsv38u1kY/w/INv9pGcb/u7Nd/3BOqP9vmu3896Oh/v/PbOtflVD/79491/hHhvr/j7Otf18c6v8n'
                      'ZTv/8Uao/w/Jdv5rcKj/v5Xt/OeBof6/R7bz3yeOL+P/YEqu8d+9Wxn/tyflGn/nTmX8PxqRa/w79yzjX3mXXOO/5rQy/sHtc43/81ll'
                      '/CfX5hr/2p+U8e++8sKMvznz36c1c/77ul+Fn/85Mtfz/9ENZfzfvynX+G88vYz/hV/nGv+428v42xyfa/xrfVrGf/N5ucY/e9cy/gue'
                      'yDX+0/Yq4+/4QK7x79qjjP+el3KNv2PHMv5pn+Ua/1lh/O+VbfxPhfH/zGyv/yXC+L91tve/LcP4/3m2498FYfx/NdvPP++G8X/7bD//'
                      'rh/G/6OyzX+mhvG/X7b57+uh/n/dkFzjvyzU/6tWzjX+A0L9//Fs65/rhfr/+Gzr34+E+v8Psp3/OD/U/x/Idv5r61D/Xybb+c8Ws8v4'
                      'r8h2/nuXkP9flu357xLy/87Znv97Qv5/e7b3/xkh/5+S7f1/bMj/9872819dyP+fXqif/5oz//3jZs5///DpMv5dP871/F8b8v/fZZv/'
                      '9Qr5/wbZ1n8aQv5/arb1n5tC/r9jtvXfj0P+/2a29d9OIf//R7bzP7uF/H/DbOd/Tg/5/0+ynf+9PeT/a2Y7/7tFGP8Pyjb+mjD+35/t'
                      '9f9kGP9XzPb+d2YY/6/KdvybEsb/Wdl+/hkaxv9W2X7+fSeM/49mm//8Ioz/Y7LNf9cN9f8Xs61/TAv1/+9ku/7h0lD/PyHb+e/XQv1/'
                      'QLb17+pQ/6/Ldv5jq1D/Py/b+a/zwvq/LbOd/3w41P8/ynb++5OVyviPfjHX+GetXsZfn+38V/mT/7tXXno41/h7bFfGv8O9ucY/519l'
                      '/COPWZjxN2f+++fNnP9+9pIy/n2vyvX87350GX+P63KNv/3NZfwzL881/pMeKONfbrVc47/zwzL+Xw7NNf6uvynjP7xLrvHveEwZ/4NL'
                      '5Rr/dauV8T+1aa7xf7ZiGf+43XONv/e2ZfzXTs81/tGTyvirJ+ca/5th/N8t2/gvCeP/O9le/9PD+L9etve/IWH8PzHb8e+xMP6fke3n'
                      'n3PD+L9Ktp9/twnj/4fZ5j9VYfzfONv8d2ao/9+Zbf3jiVD/n55t/atVqP9fmO3vf9w81P87HJNr/BeF+n9ttvMfb/+xjP/WbOe/hoX6'
                      '/77Zzn/uH+r/f8p2/rtnyP8fyfb8jw/5/57Znv8bQv5/U7b3/09D/l+zUO//zZn/PqeZ89+P3hXGv9m5nv89Qv5/dbaf/04N+f+h2eZ/'
                      'd4T8/95s87+dQv6/Wbb1n24h//802/rPXSH/751t/ffkkP+fm239d0zI/4/Ndv6nT8j/B2U7/zM35P9/zXb+9/qQ/2+X7fzv4DD+t8s2'
                      '/gPD+P/bbK//i8P4PyHb+98bYfx/LtvxrxLG/znZfv4ZGcb//bP9/HtOGP8vzjb/eTSM/92yzX83C/X/n2db/2gZ6v+rZVv/ejzU/9/L'
                      'tv55dqj/b5Tt+of9wvq/XbKd/94g1P9fy3b+661Q/18/2/nPC0P9/7Rs5793vaWMf/VHco2/45Fl/D/7Q67xz36wjH/EXxZm/M2Z/76g'
                      'mfPfby9Rxn/WrQs7/kr7xuOv/Yb4y9eXNDP+I1Yu49/0uYUZPwAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAALC5aFK2maEsUrWXRWhWttmhLFq110doUrW3Rlipau6ItXbT2RetQtI5F'
                      '61S0zkXrUrSuRetWtGWK9q2iLVu05Yq2fNFWKNqKRVupaN2LtnLRVinaqkVbrWirF22Noq1ZtB5F61m0tYrWq2hrF62uaL2L1qdofYtW'
                      'X7R+RetftAFFW6doA4s2qGiDizakaOsWbb2iDS3a+kXboGjDija8aBs69QAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACwSKq5r32b4a2rN3EkIM/+v8xm/W91JCDP/j9l0uFbOBKQZ/9fq8dWsxwJyLP/9z/z'
                      '/esdCciz/+/97JytHQnIs/93vfyY7R0JyLP/j3ztussdCciz/++w41JXORKQZ/9fetmhoxwJyLP/NwyecqEjAXn2//UPGbGrIwF59v/V'
                      '7vtsF0cC8uz/h534wCWOBOTZ/8/4ePo9jgTk2f//cOumQxwJyLP/P9zm4w0cCciz/5+4+b2zHQnIs///de/j6x0JyLP/39LzpoccCciz'
                      '/190Vu29jgTk2f8/fW7IQEcC8uz/x19xUB9HAvLs/y+8vvkjjgTk2f/v2elfTzoSkGf/P3+5e3o4EpBn///nkBnPOBKQZ/+/6tCb13Qk'
                      'IM/+P+v+Vt0dCciz/781Y+ALjgTk2f9H9jquoyMBefb/rhNnvbVU8bptpaq6d/G1umgftKiu7t173r+pqq1UDq10rVQVr3cePXep8u8/'
                      '3+C4ZVoUX7fqesXqNcXXx6tGrb1E8fXisxr6tyy+vvKnX3+7VfF1+LCNvldsXpnda+zoJYuv00YMm9i6+Dpu5JoHtCm+vnTeyke0Lb52'
                      '77/fyeV72OLN289qV3xdtmrCRUsXX48+5jfXtC++Dt2jw+87lG/mwWXvK29W+7y3+9Odiq/vvLzRnzsXX9d6fss3upT723H8x12dVkj2'
                      'y0v7tB5YdO6hlQFVDftOm3Jw3fSJ0ybUjanbZ/K+4ydOnVC375jvN9TV962rH1x3UCM+KPtnpf83bDu4rn5Ao5tW3g7b9vvGbQc1vmnl'
                      'xib3OzC632ub3O/AuiGR/Y5sctv+xf8a33bzJt9zv7p+kR2vUdXUtsU56tf4thumnN/Ijjs1ud8h0eO8WUq8jV9WlX2bPM4D6iK7rWyR'
                      'sN/+fRvf+K5i29eauK5i52hRU4y9L6x62rY7tGjdYZmV1qgbsN5Gm2+7w+4N+0w95KgTT//ZuRdfcd1vZt/z4BPP/+2N9z76ouVSnZdb'
                      'pWffQRtsstWoncdMmHzg4cee/KOzfnHZ1Tfcdsd9jzz951fe/uDT6iXbd1tx9bX7r7vhZtt8b7dxe085+MgTTvvpORddfu3Nv7/7gcef'
                      '++vrf//w8yXadlp25R59Bq6/8Zbf2Wn0+H0POOyYk8448/xLr5p165w/PPzUCy+/9f4nVbVLd11htV79hgz/9sjv7jp20v4HHXH8qT+Z'
                      'eeGvrrnpd3f98bFnX3zt3X/NrWnT8Vvd1+y9ztARW2y34x57fX/aoUfP+OHPz7vkyutvuf3eh57800tv/uPjSqt2XZZfda36wcM23Xr7'
                      'XfacuN/0Hxx3yo/PvuCXv77xt3fe/+gzf3n1nX9+Jn7xi1/84he/+MUvfvEvCvH/p/KAllVN5VpFjhdJeYan5HiRXKtdwn5jqdayTe63'
                      'vq4+koj/ocncclAsla7cl7BtLP//bpPvuX+ZiTe6cacm91tfZKaN73dYUv7feKXlmCbf84C6fus0vuMVE2oHsW1vSqnvRLZdPuXaiGz7'
                      'eZP5/+C6fgMWn/z/0YmnfXhak9fWOnWRw1VZP6H/10eKeKsnnKfYsf51Qg0vVjvsnnJ9RG48f21y20GxrlQ5p8lt14nu99KEbWN1qVcT'
                      '6qyx+/uwlPMb2e8yKcc5suOVU66NyL2yb1I9u/E7/L2h/3/z/b1+8ej+of9vfXzPE33+E7/4xS9+8Ytf/OIXv/jzqf8tn1KniRS1nkrI'
                      'h+sjhamfpeTDkf1el1IfiuSHf09ZsxTZdq2UdTiReF9IqR1E4r01Jd5IHt4rIZeOrYeZk7DffpF4d0mpd0a2vSqhvhOrSfVMOUeRjYdW'
                      'lfl/U7XSxaMAWOb/2/2u74zTE+p/sdryWSl9OLJxXZP77RettfwtpS9F1pb9M6X/R66P36f0h0gfbp+yli4S8JsJNbxYf5iWUMOP3e/O'
                      'T6k7RiZLvp+whi82V9I5Yb4jVt/9V8r5jVyTlzRZ/18nel0tiv1/5MTPr/L5T/ziF7/4xS9+8Ytf/OLPp/53S0ptKZLzPJeSh0dyy64J'
                      'OV5s/d/UhNwytu0hKflwJD+cEfKmFlV7Nxxc5IlN5+SxdYRrpqxvibyH9gnHLZZXH5wSe6SQsEdCPS92rl9KuU4iJ+ykhPpUrE60Ukpt'
                      'O3Kcdy32+3xT9ctBi24toMz/d547aNmNU9bwRkqeP02p/0U6wdIp9bDI9dQjpcYbec9DktbDNn5FXZBSD4vs97KEbWN1+HWS1rQ1fjH+'
                      'KKH/xO6VSyas0Y5Vw3+ccm1E4u2Wcm1ExqRfpJyjyA3yzIT6X+z+uCjW/x763f3XTBgzrmFq3dSGsQdMadhz8uRpdVP3mTyte31rAABg'
                      '8bNeUj7ceMK0dEItKlYDq03ILWN1rDYJ28bWLJ2Q8kxrJCH+Vko9KZLT7pCyHi5ysCak1N4i7/mOlDVLkTpWVVXTa2li236Usg4nksOv'
                      'lVIfjcTbLeW5w8g5OrbJ/H9AtF64KOb/cw87Y3jr99tWtv/Kn5c/43NK7byvZZtevK6Z//qw4nXL+a+PKl6XP9+z/Nmgxxcvlpz/+sTi'
                      'dev5/+aU2rCf8PqM4nW7+f/mZ8Xrpef/+dnF6w7zX59fvC6fdS/396taP58R/n86+tNP5myQ8ox35D49O2VsiRSI+yWs/43dap9Oee4g'
                      'Mi61SBnTImPLoKQ6fOMbr5Dy2SFyrH6TMkcbiffilHp4ZNtrEtbhx5bDfpEw/sd+/kefhGsj9tnwyJTPd5HPWVs1+fx//8Xq+f9zn730'
                      'Oes/xC9+8Ytf/OIXv/jFL/581v9ulLL+L1bET8mlI0n84KR5h8YLtX9M+DmcsWVa66XUOyIbz03JaSOJ6fiUGn4kmW6bMN8RW4r6WEqt'
                      'JHJ+b0up70Rq6R1S1vBF9vurhLpDLA9/P2XeIXKOjk+p/y9Gz/9uO/WDFcakXJeR83RDSl0qcqyvTjjHsfrf0Sk1nkgtrSbhnhVbh3th'
                      'Si0tcu9ondCHY/esExPijb3nUxLW/8ZqaZMTnrOIvef6pFpp43sekFD/i3XDQ1OecYjcLPdpsv43IDqfvSj2/zYP/nANn//EL37xi1/8'
                      '4he/+MUv/nzqf9sm/E7bWI63Wso6zUhy+XhKXSqy7eUJtYNYnjYrpWYR2Xi5lLWlkbpD15R6WCQv7ZeUSze+43UScunY879dUt5zpEjz'
                      'p5Rn/iPH+dSEmkXsuePuKeusIse5d5P5f7/FKv+f1LDrKU+k9MPIwX4mZdtIoaZjwrMDsfvO2inP/0f2u1PKOvxIvAem1JYiF8jolDpr'
                      'pKh9dsqz9JFr+pGUcxSpHT6QMM8Sq9Fen3KfjcT785R4I+fo4YT3HLvfrdhk/b9+kf6ZH1/7/V/DOrzn85/4xS9+8Ytf/OIXv/jFn0/9'
                      '7ycpuVYkT/tLSo0nksS/l7JOK7Lf51P2G9m2Z0rNMlI7+F3KerhI/t8nqYbX+Js+LmW9UyQvXSph3VFsLc2eKTWLSI327oRjFVuz1Cul'
                      'vhOJd9WU8xs5R9snPP83ZDGq/215wmMnuP+LX/ziF7/4xS9+8Ytf/Pnk/ycnrLWIrXkYmvIsXWSCeLeUefhIYrp/wnMpsWnaNVNyy0hO'
                      '2y5hzULsubQNkp53bPxg/SOlVhI5SQelrFmIzKWvkZJLR+o7M1PqSpHzOyTluoqco71SahaRi+OhJvP/QXWDF6P8/6QDd5o6LuV4Rc7x'
                      'qglrrWI1nsNSrsvIwX4yZU1L5D1/mNKXItdH55T1cJH97p5yv4sUl1ZPuWdFbjznpjyzGDlH9yespYmtw9sv4R4dWzt0RsKYFOuH/RPW'
                      'O8bGhmWqmlr/MyR6jhbF/n/DzGfH+fwnfvGLX/ziF7/4xS9+8edT/+uRUuOJJEw3pzzjEUnyRqT83LFIjad/0lqaxhPxO1PW8ESSy4tS'
                      'culIvPUJeWnseae+CdvG8vBBKbW0SO1g5ZRn6SLH6jsJz5XG8vBHU+o7kfe8Scp1FTnQXZqs/9UvVvW/W9sdeunYlPpf5OI6PKWGF6mX'
                      'HJGypi1yjj9OqeFF9ntUyn4j950VUp7/jfT/81LuHZF4t0noS7H+PzHh/MZqtMul9P/IvEOrhHWHsXmldZPmShrfukPCHE3sWK3b5PN/'
                      '/aJzJYti///zcut6/k/84he/+MUvfvGLX/ziz6j+5zcgQ74mjBnXMLVuasPYA6Y07Dl58rS6qftMnta93oEBAACAxchKKWtaIouepqes'
                      '/4mspXmnyXUag6NrrV5OWB8WW9Oyd8JzabFneL+Vcqwii1reSog39jzcFQm/7yD2O/zqUp4djKyV+l7KM4uRg7VjyraRN71zyraRNXyD'
                      'U9Y7Rs7RJ02u/xkcfVZyUVz/c8hlux/7RsJ1GVvy9OeUn8MX2fjFlG0jHWL9pPVhjV8gB6TcsyLX9A8TnkuNrWntnbRmufGL6/aUNcuR'
                      '/vDblG0j8T6bsg43cu+oTvnd0JEb/LIp6w4j73mjlOMcGRw+S+n//Raf/t9mlb0v2y5hbWlsXOqY8jx85B7/YMKz5bG+tGnKGu/Im74y'
                      'YSyN3e+mJHx2iH1m+XbKe44EPDzpftf4nhtS1ndHjtXAlLE0Mh5+mvK70iN9eOuEazLWDVdJuXdE7lnvNrn+f/Bi9fM/69rd326VlOd/'
                      'IudpVMJ5ivWHDVP6Q2S/A5LG0sYv6h+krP+PXNOvF9veW/3N10f/xeT6YPFW9v/Oz9S85EgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAA8H/agwMSAAAAAEH/X/cjVAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                      'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAICzABKH9qkAAIAA')
SB_TEST_EXT4_DRIVE_1K = ('H4sIAAAAAAACA+3dQWgcVRgA4DczW43ptklqQcVKo0UEtUsVi4QqpNKDSKtC7UWUkCYjjYluzSaKerBepKKI3npSCkIRRUXwXhQUi948'
                         'eKrX9KAl1qMQ3+xu2qZZ20Jqd5P9Pvh33sxu5u3/dv6XOb0JAehaSYyeRvNAFsJ889B5g81YPHh8eCKEhYX9Z5PGofr+hVMV1jd3Homb'
                         '7+4KYbIUQvXe2/d9sH/vJ59PP/rkyItvvv//JNO37EjPRe1Lv0OSDIdyuJBX77kslC76fNpMPW2eeVuMgRhn4zjVWvbfH5YO3eDSsWwq'
                         'xYOza+wyeqZ0dZ97p/fUKUXXGX7/9tjOTXEbSzQ8WK//+bBYAXf/+srQfFj47b/+9qnPTnxpBAEAAAAAAAAAAAAAAAAAAODaWOhE2XVL'
                         '/8gCdLFibZtySNJKaKxzUw5pWqk01vDZHHrTqWpt5r4XqrMvj4f6WjlbwkBaOTQ6nte21/Kx2en8YLU6Exrr43yRDSSVw1P5aC0fmc5r'
                         'E2/kIy/lpljoOLGWT+95bO9D6y+p/7msUf/A2q7/P++/5+Gi/XdmPKDb6v/DO/76Xv2D+gfUP6D+AfUPqH9A/QPqH1D/gPoHVl/9n9w1'
                         'dCzuNp/eXFpsJiG0fHR1q+d4J0YTAFaXhbeu8D6wZpkBAQAAAAAAAAAAAAAAAACgAx0fnjgf18nRj9qf9h+7Q2PJo2X5l+rPQw6hp/7a'
                         'ey5ZXCSprlj06OaV5j8SwmA48PGy36FL7Bvt7pI78UN353/mn+7Of9c37f8OR96OLztKpeXzXxLnppWZvsL71YFi/ku3tnP+q+cf+kOr'
                         '/BtT/+L8ny2Z/4v/DYPNbV+MbTFiOuFsFkLtKvuuvlec45Yt3Tr/H/+xu+u/9m77v8PJ4v5nR6v7nzTcepn7n3KMzSvs+7msuP7P7Gzn'
                         '9X9y91y9sKd+unOyiMX+57L0ivd/B0sr6/u154v8J8fbO//F/PuTFvkn4ehl8t8TY2yF+T/xVZH/bb+0P//QMv+ey+RftE+sMP+n9xf5'
                         'f11uZ/6fFvk3+700/7Ak/xBK17jvfKjIv9zW6x8AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAALg6WYxSjHUxbohxY4yeGDfF6I2xPkY5xoYYG2P0xeiPMWDoAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAgA5QrkeSVuI2rbfTtBJ3NsR2f1iXjE9PvJrH9sYYP2dZMpm/btBg9df96We3hk2P'
                         'j47ntX2jh5NrdN5eAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'ADrSodHxvLa9lo/NTucHq9WZ7bWp6szgAwYGAAAA1pAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAABAR/kXEAMO1gAAIAA=')
SB_TEST_EXT4_DRIVE_4K = ('H4sIAAAAAAACA+3cT2hbdQAH8N9LImqamc71Igxai+BhNuBhKGNCJgjCcBcVT1qz9Wm7xmU2qU6H2F3Eg3oQPOhBGDj0sIsnh7BRPDnw'
                         'JgxREfHUw1TqxJMQ30tSt8bMyTKXtvl8yu/lvV/+vHx/ye/192sfLwRgaEVJybRXv07WVzvVmbXqpU6JOnecLM+F0Gw+/mvUrmptX36p'
                         '1Ehn48Hk5ovJEOZzITwznt/72sP73/mgct9DB6YPHx9E1O73EIVyKIQrc91YE8lP1KM+l1Q+vcW+RmP/8XGnvtuxV6fbGJ59e/QbrQAA'
                         'wycd49+ZlMnW+H81ZEOuVf/++IUDq+GJ/NWeV3jgsw+1HgAAAGwOzWZz/M9mtp/nAwAAABtc+v//QogypdA+F6AQMplSqX0O71jIZ6q1'
                         'emPXc7XFIzOhda7szrA9U5qtzMT1qXp8aHEhPlirNZL6YlJOF7dHpaPVuFKPpxfi+tyr8fQLsT+xAAAAwMAkc/kfLl4snhnpmv+vFNvz'
                         'fwAAAGBrzP+nn7p1f7r+e1F7AAAAwFad/3/64st3mf8DAACA+T8AAACw+ef/hdD7+n/bkvXRcEs0szD3UnoNvzuS8lUxG83Hr2g8AAAA'
                         '2ETz/z0/zkaPppfyf6xyNLpBr5sHAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAIANqPl6+FdNAAAAYNMLAAAAwJbnDAgA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAyOdnKzNxfaoeH1pciA/Wao2perXWmLhfwwAAAMAWEgAAAAAAAAAAAAAAAAAAAAAA'
                         'AACAm+dkee7vcpM8cmrwsX/elyxGe+XPhdtat+1l/lKU1FwWJSXb5753NUKYCMfP/ONzGBJLTw53lzv823Dnv+fL4c7/xxsboA+eSBbL'
                         '5R7Hv6hz5Lt+O7q2o67t3Gh6/Bs5NqzHv8nzw/39r14a7vznzg7+PSyn459yr/FPJumbVx//5DqlHxc+T/v/vW8Nsv8v71vJro3/qufv'
                         'nl/b/0o2c83xX7/Hx49/SvOf2z3I/Esn0vxRj/xReHNd/sy6/LdfUdJHjF3Hvt/dk+Y//fzg84ee+a/1+e/sc9/fH0vz//LeIPN/lOYP'
                         'vfOHdfn77+/dPtmW5v/27LD+/gcAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA'
                         'AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAOD/8xeOQbqVAAAgAA==')
SB_TEST_SIGNED = (('a48690f8fe850846d7e2161b57a8a03723e29a31235ff306e3fa3c73e632ce26', '261118064729Z',
                   'e138cd120cfb1d9688dbe12268537eb4a5d6ef7888c5c0a2e685e2228896697d'),
                  ('26f9286481cf753ec0678cd85e7cd85a3534b86dc4f87dee1f6f089a8c1989cc', '261118064729Z',
                   '38fefab251a68d3e94988a1b95e9f36ca946ad6d8fbc534d20c1fd9cdb62289f'))
SB_TEST_CERT_MARK = ('5031605e347524fd6f3a241cf7f5801142a81a8e8cd0e79655e76662fc850744', 884)
SB_TEST_CERT_PLAIN = ('5d401e102c198b5b73c45121a182add79d431319888ae04373d37a290035e9bf', 856)
SB_TEST_MOK_NEW = ('77da041027170564a553248fe5265026c6bff8d5b0c9d78513426d662ccfa667', 837)
SB_TEST_MOK_AUTH = '9be0547bdea75ba85858f0075785d0da2437f55311cf73e83cfa9e8e0100b148'


def _sb_test_pe(sections, tail, seed):
    '''The made-up PE files of the tests of the installer for Windows (SbVectors): headers, sections of those sizes and
    tail bytes after them, their bytes from a sequence of numbers that starts at seed.'''
    b = bytearray(0x400 + sum(sections) + tail)
    x = seed
    for i in range(0x400, len(b)):
        x = (x * 1664525 + 1013904223) & 0xFFFFFFFF
        b[i] = x >> 24
    b[0:2] = b'MZ'
    struct.pack_into('<I', b, 0x3C, 0x80)
    b[0x80:0x84] = b'PE\0\0'
    struct.pack_into('<HH', b, 0x84, 0x8664, len(sections))
    struct.pack_into('<H', b, 0x94, 0xF0)
    struct.pack_into('<H', b, 0x98, 0x20B)
    struct.pack_into('<I', b, 0x98 + 60, 0x400)
    struct.pack_into('<I', b, 0x98 + 108, 16)
    raw = 0x400
    for i, n in enumerate(sections):
        s = 0x98 + 0xF0 + 40 * i
        b[s:s + 3] = ('.s%d' % i).encode()
        struct.pack_into('<II', b, s + 16, n, raw)
        raw += n
    return bytes(b)


def _sb_vectors():
    '''(the test key, its certificate, Microsoft's CA of 2011): those of the installer for Windows.'''
    return (SbKey.from_pem(SB_TEST_KEY), base64.b64decode(SB_TEST_CERT), base64.b64decode(SB_TEST_MS_2011))


class _TestEfi(EfiVars):
    '''A folder of EFI variables whose files have the flags that efivarfs gives them, kept here (the tests run without
    root): a variable that this program makes is immutable, as efivarfs makes a variable whose name it does not know;
    an immutable one cannot be written or deleted. fail: {name: the error that writing it raises}; cannot_relock: the
    immutable flag cannot be put back; done: [(what, name, its flags then)].'''

    def __init__(self, root):
        EfiVars.__init__(self, root)
        self.flag, self.fail, self.cannot_relock, self.done = {}, {}, False, []

    def flags(self, path):
        return self.flag.get(os.path.basename(path).split('-')[0], 0)

    def set_flags(self, path, flags):
        if self.cannot_relock and flags & FS_IMMUTABLE_FL:
            raise OSError(errno.EPERM, 'Operation not permitted')
        self.flag[os.path.basename(path).split('-')[0]] = flags

    def _write(self, path, raw):
        name = os.path.basename(path).split('-')[0]
        if name in self.fail:
            raise self.fail[name]
        if self.flag.get(name, 0) & FS_IMMUTABLE_FL:
            raise PermissionError(errno.EPERM, 'Operation not permitted')
        new = not os.path.exists(path)
        EfiVars._write(self, path, raw)
        self.done.append(('write', name, self.flag.get(name, 0)))
        if new:
            self.flag[name] = FS_IMMUTABLE_FL

    def _remove(self, path):
        name = os.path.basename(path).split('-')[0]
        if self.flag.get(name, 0) & FS_IMMUTABLE_FL:
            raise PermissionError(errno.EPERM, 'Operation not permitted')
        EfiVars._remove(self, path)
        self.done.append(('delete', name, 0))
        self.flag.pop(name, None)


def selftest_secure_boot(t):
    d = t.fresh('secure-boot')
    t.check('DER: lengths, integers and object identifiers as X.509 writes them',
            der_len(0x7F) == b'\x7f' and der_len(0x80) == b'\x81\x80' and der_len(0x1234) == b'\x82\x12\x34' and
            der_int(0) == b'\x02\x01\x00' and der_int(128) == b'\x02\x02\x00\x80' and
            der_oid('1.2.840.113549.1.1.11') == bytes.fromhex('06092a864886f70d01010b') and
            der_oid('2.25.34302950247156877496004037119261977073') == SB_KEY_MARK[2:23])
    key, cert, ms = _sb_vectors()
    t.check('the test key of the installer for Windows is read from its PEM, written back the same, and its certificate '
            'is of it', key.pem() == SB_TEST_KEY and key.spki() == sb_cert_parts(cert)['spki'])
    # what sbsign 0.9.4 wrote for the made-up programs (the vectors of the installer for Windows)
    pes = (_sb_test_pe([0x1000, 0x600, 0x100], 49, 11), _sb_test_pe([0x1000, 0x600, 0xFD], 0, 12))
    signed = []
    for pe, (unsigned, when, want) in zip(pes, SB_TEST_SIGNED):
        s = authenticode_sign(pe, key, cert, when)
        signed.append(s)
        t.check(f'Authenticode: the signature of a PE of {len(pe)} bytes is the one that sbsign 0.9.4 writes, byte for '
                f'byte (the regions, the padding, the signed attributes, the checksum)',
                hashlib.sha256(pe).hexdigest() == unsigned and hashlib.sha256(s).hexdigest() == want)
    t.check('Authenticode: a signed file verifies with its certificate',
            all(authenticode_verify(s, cert) is None for s in signed))
    bad = bytearray(signed[0])
    bad[0x500] ^= 1
    t.check('... and not where a byte of what it signs changed, nor with another certificate, nor when it is signed '
            'twice', authenticode_verify(bytes(bad), cert) is not None and authenticode_verify(signed[0], ms) is not None
            and authenticode_verify(pes[0], cert) is not None)
    try:
        authenticode_sign(signed[0], key, cert, SB_TEST_SIGNED[0][1])
        t.check('a file that is signed already is not signed again', False)
    except ValueError:
        t.check('a file that is signed already is not signed again', True)
    # the certificate of a PC (the vectors of the installer for Windows and of the system, 2026-11-18, serial 0)
    now = calendar.timegm((2026, 11, 18, 0, 0, 0))
    marked, plain = sb_cert_make(key, time.gmtime(now), bytes(16)), sb_cert_make(key, time.gmtime(now), bytes(16), mark=False)
    t.check('the certificate of the key of a PC is the one that the installer for Windows and the system make, with the '
            'mark of a key of 2.0 and without it', (hashlib.sha256(marked).hexdigest(), len(marked)) == SB_TEST_CERT_MARK
            and (hashlib.sha256(plain).hexdigest(), len(plain)) == SB_TEST_CERT_PLAIN)
    t.check('... both are taken as the certificate of the key; only the first is marked',
            sb_cert_check(marked, key, now) is None and sb_cert_check(plain, key, now) is None and
            sb_cert_marked(marked) and not sb_cert_marked(plain))
    t.check('... and a certificate that is not of this form, or not of this key, is not',
            sb_cert_check(cert, key, now) is not None and sb_cert_check(ms, key, now) is not None)
    serials = [sb_cert_parts(sb_cert_make(key, time.gmtime(now)))['serial'] for _ in range(2)]
    t.check('a new certificate has a random serial number of 16 bytes, positive, its first byte not 0',
            serials[0] != serials[1] and all(s[:2] == b'\x02\x10' and s[2] & 0xC0 == 0x40 for s in serials))
    if openssl_path():
        new = SbKey.generate()
        c = sb_cert_make(new, time.gmtime())
        t.check('openssl makes a key of 2048 bits, and what is signed with it verifies (its certificate, a PE)',
                new.n.bit_length() == 2048 and new.e == 65537 and sb_cert_check(c, new) is None and
                authenticode_verify(authenticode_sign(pes[1], new, c, signing_time_now()), c) is None)
    else:
        say('(no openssl here: the making of a key is not tried)')
    saved = os.environ.get('PATH')
    os.environ['PATH'] = d
    try:
        t.check('without the program openssl, there is no key to make', openssl_path() is None)
        try:
            SbKey.generate()
            t.check('... and making one says so', False)
        except SbError:
            t.check('... and making one says so', True)
    finally:
        if saved is None:
            os.environ.pop('PATH', None)
        else:
            os.environ['PATH'] = saved
    # the request to shim
    new = mok_new(cert)
    t.check('MokNew and MokAuth are those of the installer for Windows (code 4821), and MokTimeout is -1',
            (hashlib.sha256(new).hexdigest(), len(new)) == SB_TEST_MOK_NEW and mok_auth(new, '4821').hex() ==
            SB_TEST_MOK_AUTH and mok_timeout() == b'\xff\xff\xff\xff')
    codes = [mok_code() for _ in range(400)]
    t.check('the code is four digits, and 400 codes are not alike, their first digits take almost every value',
            all(len(c) == 4 and c.isdigit() for c in codes) and len(set(codes)) > 300 and len({c[0] for c in codes}) >= 8)
    t.check('the SHA-256 of Microsoft\'s CA of 2011 is the first that the look at the firmware looks for; a database '
            'is read list by list', hashlib.sha256(ms).hexdigest() == MICROSOFT_THIRD_PARTY[0] and
            sorted(cert_hashes(mok_new(cert) + mok_new(ms))) == sorted([hashlib.sha256(cert).hexdigest(),
                                                                         MICROSOFT_THIRD_PARTY[0]]) and
            cert_hashes(bytes(10)) == [])
    v = os.path.join(d, 'vars')
    os.makedirs(v)
    efi = _TestEfi(v)
    _write(efi.path('SecureBoot', GLOBAL_GUID), b'\x06\0\0\0\x01')
    _write(efi.path('db', DB_GUID), struct.pack('<I', 39) + mok_new(cert) + mok_new(ms))
    look = firmware_look(efi)
    _write(efi.path('db', DB_GUID), struct.pack('<I', 39) + mok_new(cert))
    _write(efi.path('SecureBoot', GLOBAL_GUID), b'\x06\0\0\0\x00')
    t.check('the look at the firmware: Secure Boot on and Microsoft\'s CA in db; off and not in it; nothing known '
            'without the variables', look == (1, 1) and firmware_look(efi) == (0, 0) and firmware_look(None) == (-1, -1))
    try:
        efi.set('SecureBoot', GLOBAL_GUID, 7, b'\x01')
        t.check('a variable that this program does not write cannot be written', False)
    except PermissionError:
        t.check('a variable that this program does not write cannot be written',
                open(efi.path('SecureBoot', GLOBAL_GUID), 'rb').read() == b'\x06\0\0\0\x00')
    ok, note, steps = mok_request(efi, marked, '4821')
    got = [efi.get(n, SHIM_GUID) for n in ('MokNew', 'MokAuth', 'MokTimeout')]
    t.check('the request to shim: MokNew, MokAuth and MokTimeout written, non-volatile, and read back',
            ok and got == [(7, mok_new(marked)), (7, mok_auth(mok_new(marked), '4821')), (7, mok_timeout())] and
            mok_pending(efi) and len(steps) == 3)
    # (efivarfs: the variables are immutable now; written again, each is taken off and put back, around its write alone)
    efi.flag['MokNew'] = FS_IMMUTABLE_FL | 0x80000
    efi.done = []
    ok, note, steps = mok_request(efi, plain, '1234')
    t.check('written again over immutable variables: the flag is off for the write alone and put back as it was',
            ok and [x for x in efi.done if x[0] == 'write'] == [('write', 'MokNew', 0x80000), ('write', 'MokAuth', 0),
                                                                 ('write', 'MokTimeout', 0)] and
            efi.flag == {'MokNew': FS_IMMUTABLE_FL | 0x80000, 'MokAuth': FS_IMMUTABLE_FL,
                         'MokTimeout': FS_IMMUTABLE_FL} and efi.get('MokNew', SHIM_GUID)[1] == mok_new(plain))
    for n in ('MokNew', 'MokAuth', 'MokTimeout'):
        efi.delete(n, SHIM_GUID)
    efi.fail['MokTimeout'] = OSError(errno.ENOSPC, 'No space left on device')
    ok, note, steps = mok_request(efi, marked, '4821')
    t.check('where the third cannot be written, the two that were are deleted: nothing is left of the request',
            not ok and not any(os.path.exists(efi.path(n, SHIM_GUID)) for n in ('MokNew', 'MokAuth', 'MokTimeout')) and
            steps[-2:] == ['MokNew: deleted', 'MokAuth: deleted'])
    efi.fail = {}
    foreign = mok_new(ms)
    _write(efi.path('MokNew', SHIM_GUID), struct.pack('<I', 7) + foreign)
    ok, note, steps = mok_request(efi, marked, '4821')
    t.check('a request of somebody else that waits in the firmware is left as it is, and nothing is written',
            not ok and efi.get('MokNew', SHIM_GUID) == (7, foreign) and not mok_pending(efi) and
            not os.path.exists(efi.path('MokAuth', SHIM_GUID)))
    os.unlink(efi.path('MokNew', SHIM_GUID))
    efi.cannot_relock = True
    efi.set('MokAuth', SHIM_GUID, 7, b'x')
    efi.flag['MokAuth'] = FS_IMMUTABLE_FL
    efi.set('MokAuth', SHIM_GUID, 7, b'y')
    t.check('an immutable flag that cannot be put back is said', efi.get('MokAuth', SHIM_GUID) == (7, b'y') and
            len(efi.warnings) == 1 and 'immutable' in efi.warnings[0])
    shutil.rmtree(d)


def selftest_drive_secret(t):
    d = t.fresh('drive-secret')
    t.check('the hash of a secret: SHA-256 of "hades-drive 1" and its 4096 bytes (the vectors of the kernel)',
            drive_hash(bytes(4096)).hex() == '17f5c7a106e817b62aace9e1355d2a7d37383c8af43d5b8e0117c7273b31900b' and
            drive_hash(bytes(range(256)) * 16).hex() ==
            '03717144c46fd3c1a4c9f6062fa032ab991b650239cd8d82a83ac9d43c592009')
    # the list: entries of other drives, numbered; the oldest is replaced when it is full
    pu = ['%08x-0000-4000-8000-%012x' % (i, i) for i in range(17)]
    data, n = b'', 0
    for i in range(16):
        at, data = drives_with(data, n, pu[i], bytes([i]) * 32, 100 + i)
        n = drives_count(data)
    t.check('the list of drives: 16 entries of 88 bytes after its head, numbered 1 to 16, each with its PARTUUID',
            n == 16 and len(data) == 16 + 16 * 88 and [drive_serial(data, i) for i in range(16)] == list(range(1, 17)) and
            drives_find(data, n, pu[5].upper().lower()) == 5 and uuid_is(drive_entry(data, 5)[32:72], pu[5]))
    at, again = drives_with(data, n, pu[3], b'\xaa' * 32, 7)
    at2, full = drives_with(data, n, pu[16], b'\xbb' * 32, 9)
    t.check('a drive that is in it keeps its entry with a new number; a new one, when it is full, takes the oldest',
            at == 3 and drive_serial(again, 3) == 17 and drives_count(again) == 16 and drive_entry(again, 3)[:32] ==
            b'\xaa' * 32 and at2 == 0 and drive_serial(full, 0) == 17 and uuid_is(drive_entry(full, 0)[32:72], pu[16]))
    t.check('what is not a list is not one', drives_count(b'HadesDrv\x02' + bytes(7)) == -1 and
            drives_count(data[:-1]) == -1 and drives_count(b'HadesDrv\x01\x11' + bytes(6)) == -1 and
            drives_count(None) == -1)
    m = map_fresh()
    struct.pack_into('<16I', m, 16, 5, 0, 3, *([9] * 13))
    t.check('the map: a PC takes its own place, else the oldest (a free one first); taking it numbers it after the '
            'others; a map with a number at its end is not one', map_ok(m) and map_pick(m, 7) == 7 and
            map_pick(m, -1) == 1 and (map_take(m, 1) or map_number(m, 1)) == 10 and
            not map_ok(bytes(m[:16]) + b'\xff' * 4 + bytes(m[20:])))
    efi = _TestEfi(t.fresh('drive-secret-vars'))
    for name, block, drive, key in (('1 KiB', SB_TEST_EXT4_DRIVE_1K, [[1123 * 1024, 69632]], [[1191 * 1024, 4096]]),
                                    ('4 KiB', SB_TEST_EXT4_DRIVE_4K, [[9 * 4096, 9 * 4096], [20 * 4096, 8 * 4096]],
                                     [[28 * 4096, 4096]])):
        fs = gzip.decompress(base64.b64decode(block))
        e = Ext4(lambda o, n: fs[o:o + n], len(fs))
        t.check(f'ext4 of blocks of {name}: the file of the drive\'s secrets and the key slot are found where debugfs '
                f'puts them, in a file system that is clean', e.clean and e.find(DRIVE_PATH, DRIVE_FILE) == drive and
                e.find(SLOT_PATH, SLOT_BYTES) == key and slot_state(e.read_runs(key)) == '')
        disk = os.path.join(d, 'disk.img')
        at = HEAD
        _write(disk, bytes(at) + fs + bytes(HEAD))
        for f in os.listdir(efi.root):
            os.unlink(os.path.join(efi.root, f))
        efi.flag = {}
        steps = []
        fd = os.open(disk, os.O_RDWR)
        try:
            first = drive_secret(fd, at, len(fs), pu[0], efi, steps)
            after = open(disk, 'rb').read()
            listed = efi.get(DRIVES_NAME, HADES_GUID)
            second = drive_secret(fd, at, len(fs), pu[0], efi)
        finally:
            os.close(fd)
        place, mapped = drive[0][0] + 4096, drive[0][0]
        e0 = drive_entry(listed[1], 0)
        changed = _changed(after[at:at + len(fs)], fs)
        allowed = set(range(place, place + 4096)) | set(range(mapped + 16, mapped + 20))
        t.check(f'... the secret of a PC: written in place 1, its hash in the list with the PARTUUID and the sector, the '
                f'place taken in the map, in that order, and nothing else of the disk changed ({name})',
                steps == ['secret', 'list', 'map'] and first[:4] == (0, 0, 1, place // SECTOR) and
                listed[0] == 7 and e0[:32] == drive_hash(after[at + place:at + place + 4096]) and
                uuid_is(e0[32:72], pu[0]) and struct.unpack('<QII', e0[72:88]) == (place // SECTOR, 8, 1) and
                map_number(after[at + mapped:at + mapped + 4096], 0) == 1 and set(changed) <= allowed and
                any(i >= place for i in changed))
        listed = efi.get(DRIVES_NAME, HADES_GUID)[1]
        t.check(f'... made again by the same PC: the same place and entry, numbered after ({name})',
                second[:4] == (0, 0, 1, place // SECTOR) and drive_serial(listed, 0) == 2 and
                map_number(open(disk, 'rb').read()[at + mapped:at + mapped + 4096], 0) == 2)
    # the order of the kernel: where the list cannot be written, the map stays as it was (the secret proves nothing)
    before = open(disk, 'rb').read()
    efi.fail[DRIVES_NAME] = OSError(errno.ENOSPC, 'No space left on device')
    steps = []
    fd = os.open(disk, os.O_RDWR)
    try:
        drive_secret(fd, at, len(fs), pu[1], efi, steps)
        t.check('where the list cannot be written, the map is not taken', False)
    except DriveProblem:
        got = open(disk, 'rb').read()
        t.check('where the list cannot be written, the map is not taken: the secret was written first, the list not',
                steps == ['secret'] and got[at + mapped:at + mapped + 4096] == before[at + mapped:at + mapped + 4096])
    finally:
        os.close(fd)
    efi.fail = {}
    # a list that is not one, or not non-volatile, is written again with this drive alone
    _write(efi.path(DRIVES_NAME, HADES_GUID), struct.pack('<I', 6) + listed)
    efi.flag = {}
    fd = os.open(disk, os.O_RDWR)
    try:
        k, entry, n, start, warning = drive_secret(fd, at, len(fs), pu[2], efi)
    finally:
        os.close(fd)
    t.check('a list that is not non-volatile is not kept: written again with this drive alone',
            (entry, n) == (0, 1) and uuid_is(drive_entry(efi.get(DRIVES_NAME, HADES_GUID)[1], 0)[32:72], pu[2]))
    # a storage that was not shut down cleanly: nothing is written
    raw = bytearray(open(disk, 'rb').read())
    struct.pack_into('<H', raw, at + 1024 + 0x3A, 0)
    _write(disk, bytes(raw))
    var = efi.get(DRIVES_NAME, HADES_GUID)
    fd = os.open(disk, os.O_RDWR)
    try:
        drive_secret(fd, at, len(fs), pu[3], efi)
        t.check('a storage that was not shut down cleanly gets no secret', False)
    except DriveProblem as e:
        t.check(f'a storage that was not shut down cleanly gets no secret, and nothing is written ({e})',
                open(disk, 'rb').read() == bytes(raw) and efi.get(DRIVES_NAME, HADES_GUID) == var)
    finally:
        os.close(fd)
    small = gzip.decompress(base64.b64decode(SB_TEST_EXT4_SMALL))
    e = Ext4(lambda o, n: small[o:o + n], len(small))
    t.check('ext4 of the installer for Windows (blocks of 1 KiB, a directory with an index, an extent tree of depth 1): '
            'the key slot in the two stretches that debugfs gives', e.clean and
            e.find(SLOT_PATH, SLOT_BYTES) == [[2179 * 1024, 3072], [2212 * 1024, 1024]] and
            slot_state(e.read_runs(e.find(SLOT_PATH, SLOT_BYTES))) == '')
    filled = slot_fill(SB_TEST_KEY)
    t.check('the slot with a key: its first line, the PEM, and LF to 4096 bytes; read as that key; what is neither is '
            'refused', len(filled) == 4096 and slot_state(filled) == SB_TEST_KEY and
            filled.startswith((SLOT_FIRST + '-----BEGIN PRIVATE KEY-----\n').encode()) and
            set(filled[len(SLOT_FIRST) + len(SB_TEST_KEY):]) == {10} and
            all(_raises(slot_state, x) for x in (filled[:-1], b'x' * 4096, (SLOT_FIRST + 'key').encode().ljust(4096, b'\n'))))
    rc = [main(['--drive-secret', disk, '--efivars', p]) for p in (EFIVARS, '/sys')] + \
        [main(['--drive-secret', d, '--efivars', efi.root])]
    t.check('--drive-secret refuses the EFI variables of this PC (anything under /sys) and what is not a file', rc == [1, 1, 1])
    shutil.rmtree(d)
    shutil.rmtree(efi.root)


def _changed(a, b):
    '''The offsets of the bytes in which a and b (as long as each other) differ.'''
    out = []
    for at in range(0, len(a), 4096):
        if a[at:at + 4096] != b[at:at + 4096]:
            out += [i for i in range(at, min(at + 4096, len(a))) if a[i] != b[i]]
    return out


class _Dev:
    def __init__(self, path):
        self.path = path


def _raises(f, *args):
    try:
        f(*args)
        return False
    except ValueError:
        return True


def _sb_fat(order, cer=False, full=False):
    '''A system partition of LibreELEC Hades in a FAT16 of 8 MiB (clusters of one sector): KERNEL, /EFI/BOOT/bootx64.efi
    (two made-up PE), /EFI/BOOT/grub.cfg, /secureboot/shimx64.efi and mmx64.efi; order: the clusters of the folders and
    files, given in that order from cluster 2 (a number: as many clusters left free), so that the stream of a scan
    may meet a file before its folder. cer: a
    HADES-SB.CER is there already; full: no free cluster is left. (its bytes, {path: bytes})'''
    files = {'KERNEL': _sb_test_pe([0x1200, 0x800, 0x100], 7, 21), 'EFI/BOOT/bootx64.efi': _sb_test_pe([0x1000, 0x400], 3, 22),
             'EFI/BOOT/grub.cfg': b'set timeout=0\n', 'secureboot/shimx64.efi': bytes(range(256)) * 20,
             'secureboot/mmx64.efi': bytes(range(255, -1, -1)) * 18}
    if cer:
        files['HADES-SB.CER'] = b'0' * 900
    names = {'EFI': b'EFI        ', 'EFI/BOOT': b'BOOT       ', 'secureboot': b'SECURE~1   ', 'KERNEL': b'KERNEL     ',
             'EFI/BOOT/bootx64.efi': b'BOOTX64 EFI', 'EFI/BOOT/grub.cfg': b'GRUB    CFG',
             'secureboot/shimx64.efi': b'SHIMX64 EFI', 'secureboot/mmx64.efi': b'MMX64   EFI',
             'HADES-SB.CER': b'HADES-SBCER'}
    size, fat_sectors, entries = 8 * 1024 * 1024, 64, 512
    data_at = (1 + 2 * fat_sectors) * SECTOR + entries * 32
    clusters = (size - data_at) // SECTOR
    table = [0] * (clusters + 2)
    table[0], table[1] = 0xFFF8, 0xFFFF
    first, nxt = {}, 2
    for p in order + (['HADES-SB.CER'] if cer else []):
        if isinstance(p, int):
            nxt += p
            continue
        n = max(1, (len(files[p]) + SECTOR - 1) // SECTOR) if p in files else 1
        first[p] = nxt
        for c in range(nxt, nxt + n):
            table[c] = c + 1 if c + 1 < nxt + n else 0xFFFF
        nxt += n
    if full:
        for c in range(nxt, clusters + 2):
            table[c] = 0xFFF7
    b = bytearray(size)
    struct.pack_into('<HBHBHHBH', b, 11, SECTOR, 1, 1, 2, entries, size // SECTOR, 0xF8, fat_sectors)
    b[71:82] = HADES_LABEL.ljust(11).encode()
    b[510:512] = b'\x55\xaa'
    fat = struct.pack(f'<{clusters + 2}H', *table)
    for copy in range(2):
        at = SECTOR + copy * fat_sectors * SECTOR
        b[at:at + len(fat)] = fat

    def entry(p, folder):
        e = bytearray(_entry(names[p], 0x10 if folder else 0x20))
        struct.pack_into('<HI', e, 26, first[p], 0 if folder else len(files[p]))
        return bytes(e)

    def folder(p, kids, parent):
        out = bytearray(SECTOR)
        for i, (n11, c) in enumerate(((b'.          ', first[p]), (b'..         ', first[parent] if parent else 0))):
            e = bytearray(_entry(n11, 0x10))
            struct.pack_into('<H', e, 26, c)
            out[32 * i:32 * i + 32] = e
        for i, k in enumerate(kids):
            out[64 + 32 * i:96 + 32 * i] = entry(k, k not in files)
        return bytes(out)

    root = [_entry(b'LIBREELEC  ', 0x08), entry('EFI', True)] + _long_entries('secureboot', names['secureboot']) + \
        [entry('secureboot', True), entry('KERNEL', False)] + ([entry('HADES-SB.CER', False)] if cer else [])
    root_at = (1 + 2 * fat_sectors) * SECTOR
    for i, e in enumerate(root):
        b[root_at + 32 * i:root_at + 32 * i + 32] = e
    content = dict(files)
    content['EFI'] = folder('EFI', ['EFI/BOOT'], None)
    content['EFI/BOOT'] = folder('EFI/BOOT', ['EFI/BOOT/bootx64.efi', 'EFI/BOOT/grub.cfg'], 'EFI')
    content['secureboot'] = folder('secureboot', ['secureboot/shimx64.efi', 'secureboot/mmx64.efi'], None)
    for p, c in first.items():
        at = data_at + (c - 2) * SECTOR
        b[at:at + len(content[p])] = content[p]
    return bytes(b), files


def _sb_image(order, cer=False, full=False):
    '''An image of LibreELEC Hades as the scan of write knows it: a GPT, the system partition (_sb_fat) and the storage
    (the ext4 of blocks of 1 KiB with the key slot and the file of the drive's secrets). (its bytes, files, system,
    storage)'''
    fat, files = _sb_fat(order, cer, full)
    storage = gzip.decompress(base64.b64decode(SB_TEST_EXT4_DRIVE_1K))
    system = (HEAD, len(fat), 1)
    store = (HEAD + len(fat), len(storage), 2)
    b = _gpt_image(HEAD + len(fat) + len(storage) + HEAD,
                   [(ESP_TYPE_TEST, system[0], system[1]), (LINUX_TYPE, store[0], store[1])])
    b[system[0]:system[0] + len(fat)] = fat
    b[store[0]:store[0] + len(storage)] = storage
    return bytes(b), files, system, store


def _sb_files(raw, system):
    '''{path: bytes} of what a system partition (raw: the image) has, read through its FAT.'''
    f = Fat16(lambda o, n: raw[system[0] + o:system[0] + o + n], system[1])
    out = {}

    def walk(entries, prefix):
        for e in entries:
            if e.name.lower() in ('.', '..'):
                continue
            path = prefix + e.name
            if e.folder:
                walk(dir_list(b''.join(f.cluster(c) for c in f.chain(e.first, 64))), path + '/')
            else:
                need = (e.size + f.cluster_bytes - 1) // f.cluster_bytes
                out[path.lower()] = b''.join(f.cluster(c) for c in f.chain(e.first, need))[:e.size]

    walk(dir_list(f.root), '')
    return out


def selftest_sb_write(t):
    d = t.fresh('sb-write')
    key = _sb_vectors()[0]
    cert = sb_cert_make(key, time.gmtime(calendar.timegm((2026, 11, 18, 0, 0, 0))), bytes(16))
    when = SB_TEST_SIGNED[0][1]
    plain = ['EFI', 'EFI/BOOT', 'secureboot', 'KERNEL', 'EFI/BOOT/bootx64.efi', 'EFI/BOOT/grub.cfg',
             'secureboot/shimx64.efi', 'secureboot/mmx64.efi']
    # (/EFI/BOOT, bootx64.efi and mmx64.efi in the first piece of the scan, /EFI and /secureboot that name them in the
    # second: two passes read again what came by too soon, the second what the first found)
    late = ['EFI/BOOT', 'EFI/BOOT/bootx64.efi', 'secureboot/mmx64.efi', 8000, 'EFI', 'secureboot', 'KERNEL',
            'EFI/BOOT/grub.cfg', 'secureboot/shimx64.efi']
    for name, order, passes, packed in (('in the order of its folders', plain, 0, False),
                                        ('with files before the folders that name them, gzip', late, 2, True)):
        raw, files, system, storage = _sb_image(order)
        path = os.path.join(d, 'LibreELEC-Hades-sb.img' + ('.gz' if packed else ''))
        if packed:
            with gzip.open(path, 'wb') as f:
                f.write(raw)
        else:
            _write(path, raw)
        plan = scan_image(Image(path), secure=True)
        s = plan.sb
        t.check(f'the scan of an image {name} collects what Secure Boot needs ({s and s.why}; {s and s.passes} passes)',
                s is not None and s.known and s.passes == passes and plan.ids.system == system and
                plan.ids.storage == storage and s.grub_bytes == files['EFI/BOOT/bootx64.efi'] and
                s.kernel_bytes == files['KERNEL'] and s.shim_bytes == files['secureboot/shimx64.efi'] and
                s.mm_bytes == files['secureboot/mmx64.efi'] and s.storage == raw[storage[0]:storage[0] + storage[1]])
    b = sb_build(system, storage, s, key, cert, True, when)
    image = Image(path)
    target = os.path.join(d, 'drive.img')
    _write(target, bytes(len(raw) + HEAD))
    efi = _TestEfi(t.fresh('sb-write-vars'))
    job = SbWrite(key, cert, '4821', b)
    fd = os.open(target, os.O_RDWR)
    try:
        written, back, n = write_image(image, fd, len(raw) + HEAD, patches=b.system + b.storage)
        sb_finish_write(fd, plan, job, efi)
    finally:
        os.close(fd)
    made = open(target, 'rb').read()[:len(raw)]
    got = _sb_files(made, system)
    t.check('written with Secure Boot: bootx64.efi is shim, mmx64.efi is MokManager, grubx64.efi is GRUB and KERNEL the '
            'kernel, both signed with the key of the PC over what they were, and HADES-SB.CER is its certificate',
            written == back and got['efi/boot/bootx64.efi'] == files['secureboot/shimx64.efi'] and
            got['efi/boot/mmx64.efi'] == files['secureboot/mmx64.efi'] and got['hades-sb.cer'] == cert and
            authenticode_verify(got['efi/boot/grubx64.efi'], cert) is None and
            authenticode_verify(got['kernel'], cert) is None and
            got['efi/boot/grubx64.efi'] == authenticode_sign(files['EFI/BOOT/bootx64.efi'], key, cert, when) and
            got['kernel'] == authenticode_sign(files['KERNEL'], key, cert, when) and
            got['efi/boot/grub.cfg'] == files['EFI/BOOT/grub.cfg'] and sb_disk_cert(
                lambda o, n: made[system[0] + o:system[0] + o + n], system[1]) == cert)
    st = made[storage[0]:storage[0] + storage[1]]
    e = Ext4(lambda o, n: st[o:o + n], len(st))
    was = raw[storage[0]:storage[0] + storage[1]]
    key_runs = e.find(SLOT_PATH, SLOT_BYTES)
    mapped = e.find(DRIVE_PATH, DRIVE_FILE)[0][0]
    outside = [i for i in _changed(st, was) if not any(a <= i < a + n for a, n in key_runs) and
               not mapped + 4096 <= i < mapped + 8192 and not mapped + 16 <= i < mapped + 20]
    listed = efi.get(DRIVES_NAME, HADES_GUID)
    t.check('... the key in the slot of the storage, the request to shim and the secret of the drive in the variables of '
            'the PC, and nothing else of the storage changed', slot_state(e.read_runs(key_runs)) == key.pem() and
            not outside and job.enrolled and job.drive and efi.get('MokNew', SHIM_GUID) == (7, mok_new(cert)) and
            listed is not None and drive_entry(listed[1], 0)[:32] == drive_hash(st[mapped + 4096:mapped + 8192]) and
            uuid_is(drive_entry(listed[1], 0)[32:72], str(uuid.uuid5(uuid.NAMESPACE_URL, 'part 1'))))
    bad = SbBuild()
    bad.system, bad.storage, bad.grub, bad.kernel, bad.cert = list(b.system), b.storage, b.grub, b.kernel, b.cert
    bad.system[1] = (bad.system[1][0], bytes(len(bad.system[1][1])))
    t.check('the check of the changes finds two FATs that differ',
            sb_build_check(system, bad, s, list(s.fat.table), (), ()) == 'the two FATs differ in what the patches make')
    # the update: the key of the drive (its slot) is the one of its certificate
    store = os.path.join(d, 'storage.img')
    _write(store, st)
    found = sb_check_update(lambda o, n: made[o:o + n], system, storage, store)
    t.check('update --secure-boot: the key in the slot of the drive is the one of its certificate',
            found[0].pem() == key.pem() and found[1] == cert)
    refused = []
    for what, disk, part in (('a drive that does not start with Secure Boot', raw, st),
                             ('a storage whose slot is empty', made, was),
                             ('a storage that was not shut down cleanly',
                              made, st[:1024 + 0x3A] + b'\0\0' + st[1024 + 0x3C:])):
        _write(store, part)
        try:
            sb_check_update(lambda o, n, x=disk: x[o:o + n], system, storage, store)
            refused.append(what)
        except Stop:
            pass
    t.check('update --secure-boot refuses a drive that does not start with Secure Boot, a slot without its key and a '
            f'storage that was not shut down cleanly ({refused or "all refused"})', not refused)
    if openssl_path():
        other = bytearray(st)
        content = slot_fill(SbKey.generate().pem())
        for a, n in key_runs:
            other[a:a + n], content = content[:n], content[n:]
        _write(store, bytes(other))
        try:
            sb_check_update(lambda o, n: made[o:o + n], system, storage, store)
            t.check('update --secure-boot refuses a key in the slot that is not the one of the certificate', False)
        except Stop:
            t.check('update --secure-boot refuses a key in the slot that is not the one of the certificate', True)
    _write(store, st)
    sb_update_drive(_Dev(target), storage, _Dev(store), efi)
    again = open(store, 'rb').read()
    listed = efi.get(DRIVES_NAME, HADES_GUID)[1]
    t.check('update --secure-boot: the drive gets a new secret of this PC, in its own place and entry',
            drives_count(listed) == 1 and drive_serial(listed, 0) == 2 and
            drive_entry(listed, 0)[:32] == drive_hash(again[mapped + 4096:mapped + 8192]) and
            again[mapped + 4096:mapped + 8192] != st[mapped + 4096:mapped + 8192])
    # what cannot start with Secure Boot, said before anything is written
    for what, kw, words in (('a HADES-SB.CER there already', {'cer': True}, 'HADES-SB.CER'),
                            ('no room left in its system partition', {'full': True}, None)):
        raw2, _, system2, storage2 = _sb_image(plain, **kw)
        p2 = os.path.join(d, 'other.img')
        _write(p2, raw2)
        s2 = scan_image(Image(p2), secure=True).sb
        try:
            sb_build(system2, storage2, s2, key, cert, True, when)
            t.check(f'an image with {what} is refused', False)
        except SbError as e:
            t.check(f'an image with {what} is refused ({e})', words is None or words in str(e))
    filled, content = bytearray(raw), slot_fill(SB_TEST_KEY)
    for a, n in key_runs:
        filled[storage[0] + a:storage[0] + a + n], content = content[:n], content[n:]
    _write(p2, bytes(filled))
    try:
        sb_build(system, storage, scan_image(Image(p2), secure=True).sb, key, cert, True, when)
        t.check('an image whose key slot is not empty is refused', False)
    except SbError as e:
        t.check(f'an image whose key slot is not empty is refused ({e})', True)
    shutil.rmtree(d)
    shutil.rmtree(efi.root)
    # the file of a disk and the folder of EFI variables of the tests (--to-file, --drive-secret, --efivars), with
    # mounts of their own: sysfs and efivarfs mounted in the folder of the test
    p = os.path.realpath(t.fresh('sb-test-places'))
    disk, folder, kernel_fs, vars_fs = (os.path.join(p, n) for n in ('disk.img', 'vars', 'sys', 'efivars'))
    for x in (folder, kernel_fs, vars_fs):
        os.mkdir(x)
    for x in (disk, os.path.join(kernel_fs, 'power')):
        _write(x, b'')
    os.symlink('/dev/null', os.path.join(p, 'null.img'))

    def esc(s):
        return s.replace('\\', '\\134').replace(' ', '\\040').replace('\t', '\\011').replace('\n', '\\012')

    info = os.path.join(p, 'mountinfo')
    _write(info, (f'21 1 8:2 / / rw - ext4 /dev/sda2 rw\n30 21 0:30 / {esc(kernel_fs)} rw - sysfs sysfs rw\n'
                  f'31 21 0:31 / {esc(vars_fs)} rw - efivarfs efivarfs rw\n').encode())

    def taken(path, is_folder=False):
        try:
            return test_place(path, is_folder, info) == os.path.realpath(path)
        except Stop:
            return False

    wrong = [x for x, is_folder in ((disk, True), (folder, False), ('/dev/null', False), ('/dev/sda', False), ('/dev', True),
                                    ('/proc/self/status', False), ('/proc', True), ('/sys/power/state', False),
                                    ('/sys/firmware/efi/efivars', True), (os.path.join(p, 'null.img'), False),
                                    (os.path.join(kernel_fs, 'power'), False), (vars_fs, True))
             if taken(x, is_folder)]
    t.check('the file of a disk and the folder of EFI variables of the tests (--to-file, --drive-secret, --efivars) are '
            'taken; under /dev, /proc or /sys, a link to /dev/null, on sysfs or efivarfs mounted elsewhere, a file for a '
            'folder and a folder for a file are refused' + (f' (taken: {", ".join(wrong)})' if wrong else ''),
            taken(disk) and taken(folder, True) and not wrong)
    shutil.rmtree(p)


def selftest_reasons(t):
    '''What the person reads never carries a reason in English (which goes to the log), in any of the languages: what the
    check against SHA256SUMS found, of each kind; a manifest, a list of releases and a policy next to the file that are
    not taken; an image that cannot start with Secure Boot; a disk on a bus that the kernel does not name.'''
    global LANGUAGE
    kept = LANGUAGE
    d = t.fresh('reasons')
    try:
        # (next to a file: a SHA256SUMS.sig that is no signature, and a manifest, a list of releases and a policy that do
        # not hold; and, in folders of their own, none of the two, and a signature without its list)
        path = os.path.join(d, 'LibreELEC-Hades-test.img.gz')
        for name in (SUMS_SIGNATURE_NAME, SUMS_NAME, MANIFEST_NAME, MANIFEST_NAME + '.sig', RELEASES_NAME,
                     RELEASES_NAME + '.sig', POLICY_NAME, POLICY_NAME + '.sig'):
            _write(os.path.join(d, name), '{"format": "x"}\n')
        _write(path, b'not an image')
        bare, half = os.path.join(d, 'bare'), os.path.join(d, 'half')
        os.makedirs(bare)
        os.makedirs(os.path.join(half))
        _write(os.path.join(half, SUMS_SIGNATURE_NAME), '{"format": "x"}\n')
        real = [check_sums(os.path.join(folder, 'x.img.gz'), '0' * 64, []) for folder in (bare, half)]
        made = [Origin(result, what, f'{what}: the reason in English next to the file')
                for result, what in ((NOT_SIGNED, 'NotListed'), (NO_MATCH, 'OtherKey'), (NO_MATCH, 'Changed'),
                                     (NO_MATCH, 'OtherHash'), (NO_MATCH, 'Unreadable'))]
        made[2].other_copies = True
        leaks, said = [], {}
        for lang in LANGUAGES:
            LANGUAGE = lang
            v = vouch(path)
            kinds = [v.sums] + real + made
            for o in kinds:
                v.sums = o
                lines = vouch_text(v)
                english = [o.why, v.note[0]] + [problem for _, problem in v.proofs if problem]
                said.setdefault(lang, []).append(lines)
                for line in lines:
                    if 'next to the file' in line or any(e and e in line for e in english):
                        leaks.append(f'{lang} {o.what}: {line[:80]}')
        whats = [o.what for o in kinds]
        same = [f'{lang} {whats[i]}' for lang in LANGUAGES[1:] for i, lines in enumerate(said[lang])
                if set(lines) & set(said['en'][i])]
        firsts = [lines[0] for lines in said['en']]
        t.check('what is said of a file never carries the reason in English, in any language (that is for the log): '
                f'SHA256SUMS of each kind ({", ".join(whats)}), a manifest, a list of releases and a policy next to it that '
                'are not taken; each kind its own sentence, and each sentence translated' +
                (': ' + '; '.join((leaks + same)[:3]) if leaks or same else ''),
                not leaks and not same and len(set(firsts)) == len(firsts))
        bad = []
        for lang in LANGUAGES:
            LANGUAGE = lang
            cases = []
            for why, kind, name, must in (('the chain of bootx64.efi is broken', None, '', 'bootx64'),
                                          ('the image has a HADES-SB.CER already', 'changed', SB_CERT_NAME, SB_CERT_NAME),
                                          ('the image has no /secureboot folder', 'old', '', '/secureboot')):
                s = SbSystem()
                s.why, s.kind, s.name = why, kind, name
                try:
                    sb_build((0, 0), (0, 0), s, None, None, False, 0)
                    cases.append((why, '', must, False))
                except SbError as e:
                    cases.append((why, str(e), must, True))
            cases.append(('another change of the write covers it', sb_cannot(why='another change of the write covers it'),
                          '', True))
            for why, text, must, raised in cases:
                if not raised or not text or why in text or (must == 'bootx64') == (must in text):
                    bad.append(f'{lang}: {why}: {text[:70]!r}')
        t.check('an image that cannot start with Secure Boot: the reason in English never in what is said, in any '
                'language; a sentence of its own where it was made for Secure Boot before (the file named) or has not '
                'its programs (the folder named)' + (': ' + '; '.join(bad[:3]) if bad else ''), not bad)
        bus = []
        for lang in LANGUAGES:
            LANGUAGE = lang
            for transport, want in (('other', None), ('', None), ('nvme', 'NVMe'), ('sata', 'SATA')):
                x = Disk('sdc')
                x.transport, x.size = transport, 64 * 10 ** 9
                text, title = writable_problem(x, 10 ** 9) or '', x.title()
                if not text or 'other' in text or 'OTHER' in title or (want and (want not in text or want not in title)):
                    bus.append(f'{lang} {transport or "none"}: {text[:60]!r} / {title!r}')
        t.check('a disk on a bus that the kernel calls "other", or none, is said without it (a word in English); NVMe and '
                'SATA by those names, which are the same in every language' + (': ' + '; '.join(bus[:3]) if bus else ''),
                not bus)
    finally:
        LANGUAGE = kept
        shutil.rmtree(d, ignore_errors=True)


def selftest(folder):
    os.makedirs(folder, exist_ok=True)
    t = SelfTest(os.path.abspath(folder))
    for part in (selftest_ed25519, selftest_sums, selftest_channel, selftest_proofs, selftest_drives, selftest_write,
                 selftest_download, selftest_diag, selftest_ids, selftest_log, selftest_language, selftest_reasons,
                 selftest_secure_boot, selftest_drive_secret, selftest_sb_write):
        try:
            part(t)
        except Exception as e:
            t.check(f'{part.__name__} ran to its end ({type(e).__name__}: {e})', False)
    say(f'{t.passed} passed, {t.failed} failed (Python {sys.version.split()[0]})')
    say('ALL PASSED' if t.failed == 0 else f'FAILED: {t.failed}')
    return 0 if t.failed == 0 else 1


# ------------------------------------------------------------------------------------------------------- main

def usage():
    '''What --help says: each command as it is typed (its words are those of the program, in any language), and what it
    does under it.'''
    me = os.path.basename(__file__)
    # Translators: the name of a value in the help of the commands, in capitals where the language has them (one word)
    image, device, file, folder, version = (T('IMAGE'), T('DEVICE'), T('FILE'), T('FOLDER'), T('VERSION'))
    lines = [F('LibreELEC Hades installer for Linux {0}', PROGRAM_VERSION),
             f'  sudo python3 {me} write [{image}] [--to {device}] [--diagnostics] [--secure-boot]',
             '      ' + T('Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.'),
             '      ' + T('--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only '
                          'in the storage of the drive (this needs the program openssl).'),
             f'  sudo python3 {me} update [{file}.tar] [--to {device}] [--secure-boot]',
             '      ' + T('Updates LibreELEC Hades on a drive, keeping its settings.'),
             '      ' + T('--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are '
                          'checked, the signed proof of the update is required, and this PC is told about the drive. It '
                          'does not turn Secure Boot on: that needs its system partition written again, which only write '
                          'does here.'),
             f'       python3 {me} download [--version {version}] [--update-file] [--folder {folder}] [--list]',
             '      ' + T('Downloads a release from GitHub, checked against its signature.'),
             f'       python3 {me} verify {file}',
             '      ' + T('Checks a file against the signatures next to it.'),
             f'       python3 {me} list',
             '      ' + T('The drives of this PC, and which can be written.'),
             '  --language ' + '|'.join(LANGUAGES),
             '      ' + T('The language of the texts (else that of the system).')]
    return '\n'.join(lines)


def parse_args(argv):
    args, rest = {}, []
    it = iter(argv)
    for a in it:
        if a in ('--to', '--version', '--folder', '--language', '--lang', '--selftest', '--drive-secret', '--efivars',
                 '--to-file'):
            args['language' if a == '--lang' else a[2:]] = next(it, None)
        elif a in ('--list', '--update-file', '--keys', '--diagnostics', '--secure-boot'):
            args[a[2:].replace('-', '_')] = True
        elif a in ('-h', '--help'):
            args['help'] = True
        else:
            rest.append(a)
    if rest:
        args['command'] = rest[0]
    if len(rest) > 1:
        args['file'] = rest[1]
    if len(rest) > 2:
        args['extra'] = rest[2:]
    return args


def main(argv):
    args = parse_args(argv)
    try:
        set_language(args.get('language'))
    except Stop as e:
        say(str(e))
        return 2
    if args.get('selftest'):
        return selftest(args['selftest'])
    if args.get('drive-secret'):
        try:
            return command_drive_secret(args)
        except Stop as e:
            say(str(e))
            return 1
    if args.get('keys'):
        for text in RELEASE_KEYS:
            say(f'release {text}')
        for text in ROOT_KEYS:
            say(f'root {text}')
        return 0
    commands = {'write': command_write, 'update': command_update, 'download': command_download,
                'verify': command_verify, 'list': command_list}
    command = commands.get(args.get('command'))
    if args.get('help') or command is None or args.get('extra'):
        say(usage())
        return 0 if args.get('help') else 2
    if sys.platform != 'linux':
        say(T('This program is for Linux.'))
        return 2
    if command in (command_write, command_update, command_download, command_verify):
        log_open()
        log(f'started: {args["command"]}; {PROGRAM_VERSION}, Python {sys.version.split()[0]}, language {LANGUAGE}')
    try:
        rc = command(args)
        log(f'{args["command"]}: done')
        return rc
    except Stop as e:
        log(f'{args["command"]}: stopped: {e}')
        say(str(e))
        return 1
    except KeyboardInterrupt:
        log(f'{args["command"]}: stopped by the person')
        say(T('Stopped.'))
        return 1



# ---- TEXTS: the translations, written by tools/hades-installer/texts.py from its catalogs (not by hand)
TEXTS = {
    'es': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(Un LibreELEC Hades anterior a 2.0 no lee esa lista: pregunta antes en su pantalla.)',
        '(the newest)': '(la más nueva)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(El sistema aún no leyó las particiones nuevas de la unidad ({0}): desconéctala y vuelve a conectarla para verlas.)',
        '(update file only)': '(solo el archivo de actualización)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} retirada por LibreELEC Hades no se ofrece.)', '({0} retiradas por LibreELEC Hades no se ofrecen.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: uno de {0}, no {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: para un LibreELEC Hades que arranca con Secure Boot: se comprueban su clave y su certificado, se exige la prueba firmada de la actualización y se le presenta la unidad a este PC. No activa Secure Boot: para eso hay que volver a escribir su partición del sistema, y aquí eso solo lo hace «write».',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: arranca con Secure Boot, con una clave de este PC que se crea aquí y se guarda solo en el almacenamiento de la unidad (hace falta el programa openssl).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Una versión que LibreELEC Hades ha retirado: no se escribe',
        'An update is the .tar file of a release.': 'Una actualización es el archivo .tar de una versión.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'Pidiendo a GitHub las versiones de LibreELEC Hades...',
        'Cancelled.': 'Cancelado.',
        'Cancelled. Nothing was copied.': 'Cancelado. No se copió nada.',
        'Cancelled. Nothing was written.': 'Cancelado. No se escribió nada.',
        'Cancelled: give the path of the file.': 'Cancelado: indica la ruta del archivo.',
        'Checking {0}...': 'Comprobando {0}...',
        'Checking: {0}% ({1} / {2})': 'Comprobando: {0} % ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Comprueba un archivo con las firmas que tiene al lado.',
        'CONTINUE': 'CONTINUAR',
        'Copying...': 'Copiando...',
        'DEVICE': 'DISPOSITIVO',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Hecho: {0} está en la carpeta de actualizaciones de la unidad, escrito y leído de vuelta. Arranca LibreELEC Hades desde ella: instala la actualización y vuelve a arrancar.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Hecho: {0} escritos y leídos de vuelta, idénticos (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Hecho: {0}, con el tamaño y el SHA-256 de la lista firmada.',
        'Downloading {0} ({1})...': 'Descargando {0} ({1})...',
        'Downloading: {0}% ({1} / {2})': 'Descargando: {0} % ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Descarga una versión de GitHub, comprobada con su firma.',
        'Drives of this PC:': 'Unidades de este PC:',
        'Every release of the list has been withdrawn.': 'Todas las versiones de la lista están retiradas.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Se pierde todo lo que tenga. Escribe el nombre de la unidad ({0}) para borrarla y escribir la imagen:',
        'FILE': 'ARCHIVO',
        'FOLDER': 'CARPETA',
        'GitHub could not be asked: {0}': 'No se pudo preguntar a GitHub: {0}',
        'Give the file to check.': 'Indica el archivo que comprobar.',
        'IMAGE': 'IMAGEN',
        'It can be written.': 'Se puede escribir.',
        'It has no LibreELEC Hades.': 'No tiene LibreELEC Hades.',
        'It holds {0}.': 'Contiene {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Instala {0} en su próximo arranque, por sí solo: el {1} firmado se copia junto al archivo, y el sistema lo comprueba.',
        'It is a boot area of a memory chip.': 'Es un área de arranque de un chip de memoria.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Es un disco dentro del PC ({0}): para instalar ahí, usa el instalador para Windows o la entrada "Installer" de una unidad USB de LibreELEC Hades.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Es un disco dentro del PC: para instalar ahí, usa el instalador para Windows o la entrada "Installer" de una unidad USB de LibreELEC Hades.',
        'It is not an image of a disk (its size).': 'No es una imagen de un disco (su tamaño).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'No es una imagen de un disco con tabla de particiones GPT, como las de LibreELEC Hades.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'No se copia: LibreELEC Hades no instalaría una versión retirada.',
        'It is not used: what is signed next to it does not match it.': 'No se usa: lo firmado que hay junto a él no coincide con él.',
        'It is not written: what is signed next to it does not match it.': 'No se escribe: lo firmado que hay junto a él no coincide con él.',
        'It is read only.': 'Es de solo lectura.',
        'It is too small ({0}; the image needs {1}).': 'Es demasiado pequeña ({0}; la imagen necesita {1}).',
        'Its partition table cannot be read.': 'No se puede leer su tabla de particiones.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades ha RETIRADO esta versión ({0}): su política ya no deja instalarla (lo más probable, un problema de seguridad). Usa una más nueva.',
        'LibreELEC Hades installer for Linux {0}': 'Instalador de LibreELEC Hades para Linux {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades que tiene: aquí no se puede leer su versión',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades que tiene: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Después: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'No hay ninguna unidad que se pueda usar. Conecta la unidad USB o la tarjeta de memoria, espera unos segundos y vuelve a ejecutarlo.',
        'No image was found here: give its path, or download one first ("download").': 'No se encontró ninguna imagen aquí: indica su ruta, o descárgala antes ("download").',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Aún no hay publicada una política de las claves raíz: se usan las claves escritas en este programa.',
        'No update file was found here: give its path, or download one first ("download").': 'No se encontró ningún archivo de actualización aquí: indica su ruta, o descárgalo antes ("download").',
        'Not offered: {0}': 'No se ofrece: {0}',
        'Not written: {0}': 'No se escribe: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Nada firmado por LibreELEC Hades respalda este archivo.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Nada firmado que el sistema lea nombra este archivo: en su próximo arranque LibreELEC Hades pregunta en su pantalla antes de instalarlo, y con Secure Boot no lo instala.',
        'Nothing was copied: the system would install one of those in place of this one.': 'No se copió nada: el sistema instalaría uno de esos en lugar de este.',
        'Number of the drive (Enter: cancel):': 'Número de la unidad (Intro: cancelar):',
        'Number of the release (Enter: the newest):': 'Número de la versión (Intro: la más nueva):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Continúa solo si sabes de dónde viene (una compilación tuya, por ejemplo). Escribe {0} para seguir:',
        'Only the keys written in this program are used.': 'Solo se usan las claves escritas en este programa.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Política {0} de las claves raíz: {1} claves, suelo {2}, versiones retiradas: {3}.',
        'Reading: {0}% ({1} / {2})': 'Leyendo: {0} % ({1} / {2})',
        'Releases (newest first):': 'Versiones (la más nueva primero):',
        'REMOVE': 'QUITAR',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'Secure Boot está desactivado ahora en este PC: actívalo en la BIOS para arrancar LibreELEC Hades con él.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot necesita el programa openssl, que este sistema no tiene: instálalo (el paquete openssl) y vuelve a ejecutar esto, o escribe sin --secure-boot. No se escribió nada.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: acepta la llave en el primer arranque',
        'Secure Boot: one step the first time': 'Secure Boot: un paso la primera vez',
        'serial {0}': 'serie {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS y SHA256SUMS.sig, junto a este archivo, no son de la misma versión, o uno de los dos se cambió. Pon junto a él los dos de la versión de este archivo (descárgalos otra vez, en una carpeta propia) y vuelve a ejecutar la orden.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'No se puede leer SHA256SUMS o SHA256SUMS.sig, junto a este archivo.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'El SHA256SUMS.sig que hay junto a este archivo no es una firma de LibreELEC Hades. Vuelve a descargar la versión.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'El SHA256SUMS.sig que hay junto a este archivo no se hizo con una clave de LibreELEC Hades. Vuelve a descargar la versión.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Firmado por LibreELEC Hades: SHA256SUMS lo incluye como {0} (clave {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Firmado por LibreELEC Hades: {0} lo nombra ({1}, {2}).',
        'Start with Secure Boot': 'Arrancar con Secure Boot',
        'Stopped.': 'Detenido.',
        'Stopped. The drive is left without a valid system: write it again.': 'Detenido. La unidad queda sin un sistema válido: vuelve a escribirla.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Detenido. Lo descargado se guarda: vuelve a ejecutar la misma descarga para seguir desde ahí.',
        'The channel has no release to offer.': 'El canal no tiene ninguna versión que ofrecer.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'El diagnóstico está encendido: LibreELEC Hades guarda lo que encuentra en la carpeta hades-diag, en la parte de la unidad llamada LIBREELEC, y no envía nada a ningún sitio. Para apagarlo, vuelve a llamar DIAG-OFF.TXT al archivo DIAG-ON.TXT de ahí.',
        'The download failed: {0}': 'La descarga falló: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'La unidad cambió mientras se preparaba. No se escribió nada: vuelve a empezar.',
        'The drive gives another size than before. Nothing was written.': 'La unidad da otro tamaño que antes. No se escribió nada.',
        'The drives of this PC, and which can be written.': 'Las unidades de este PC, y cuáles se pueden escribir.',
        'The file changed while it was being copied. Nothing was left.': 'El archivo cambió mientras se copiaba. No se dejó nada.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'El firmware de este PC no tiene el certificado de Microsoft que usan los programas de arranque de Linux («Microsoft 3rd Party UEFI CA»), así que Hades no arrancará con Secure Boot activado. En la BIOS busca «Allow Microsoft 3rd Party UEFI CA» o parecido, y actívalo.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'La primera vez que arranque Hades sale una pantalla azul (es normal). Elige «Enroll MOK», «Continue», «Yes», escribe el código de 4 cifras que te mostrará este instalador al terminar, y elige «Reboot». Se hace una vez; después Hades arranca sin preguntas.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'La primera vez que arranque Hades sale una pantalla azul. Elige «Enroll MOK», «Continue», «Yes», escribe este código y elige «Reboot». Solo se pide una vez. Guarda el código hasta entonces.',
        'The image does not fit on the drive.': 'La imagen no cabe en la unidad.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'La imagen terminó a los {0} bytes, no a los {1}: no está entera.',
        'The image is larger than it says, or than the drive.': 'La imagen es más grande de lo que declara, o que la unidad.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'El instalador crea una llave que es solo de este PC. Se guarda en el almacenamiento de Hades y en ningún otro sitio.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'No se pudo crear la clave de Secure Boot ({0}). No se escribió nada.',
        'The key slot of this image cannot be used ({0}).': 'El hueco de la clave de esta imagen no se puede usar ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'La clave que guarda este LibreELEC Hades no es la de su certificado ({0}). No se ha cambiado nada. Actualízalo desde dentro de LibreELEC Hades.',
        'The language of the texts (else that of the system).': 'El idioma de los textos (si no, el del sistema).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'El LibreELEC Hades de esta unidad tiene un certificado de Secure Boot, pero su clave ya no está en su almacenamiento y sus actualizaciones no se pueden firmar. Escribe la imagen con --secure-boot (borra la unidad), o usa el instalador para Windows, que puede crearle una clave nueva. No se ha cambiado nada.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'La lista de versiones NO está firmada por LibreELEC Hades, y no se descarga nada: {0}',
        'The log, {0}, says why.': 'El motivo está en el registro, {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'El manifiesto NO está firmado por LibreELEC Hades: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'Las otras copias que hay allí (como SHA256SUMS (1)) tampoco son de este archivo.',
        'The signed SHA256SUMS next to this file does not list it.': 'El SHA256SUMS firmado que hay junto a este archivo no lo incluye.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'El SHA256SUMS firmado que hay junto a este archivo le da otra huella: se cambió. Vuelve a descargarlo.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'El almacenamiento de LibreELEC Hades de la unidad tiene {0} libres, y la actualización necesita {1} (el archivo y sitio para que el sistema lo desempaquete). Arranca LibreELEC Hades una vez desde esta unidad si nunca ha arrancado (su primer arranque hace el almacenamiento tan grande como la unidad), o libera espacio en él.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'El almacenamiento de este Hades todavía no tiene su hueco para la clave. Arranca Hades una vez con esta versión, apágalo y vuelve a actualizar con Secure Boot. No se ha cambiado nada.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'El almacenamiento de este Hades no se apagó limpiamente: arranca Hades, apágalo y vuelve a actualizar. No se ha cambiado nada.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'El sistema aún no muestra las particiones de LibreELEC Hades de esta unidad: desconéctala y vuelve a conectarla.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Hay un SHA256SUMS.sig junto a este archivo, pero ningún SHA256SUMS.',
        'There is no drive {0}.': 'No hay ninguna unidad {0}.',
        'There is no file {0}.': 'No existe el archivo {0}.',
        'There is no room for three more entries in the folders of the image.': 'No hay sitio para tres entradas más en las carpetas de la imagen.',
        'There is no SHA256SUMS.sig next to this file.': 'No hay ningún SHA256SUMS.sig junto a este archivo.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'No hay sitio suficiente en la partición de sistema de la imagen para Secure Boot.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'En su carpeta de actualizaciones hay estas otras, y el sistema instalaría una de ellas en lugar de esta: {0}. Escribe {1} para quitarlas:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Esta unidad se BORRARÁ entera y quedará solo para LibreELEC Hades:',
        'This image cannot start with Secure Boot.': 'Esta imagen no puede arrancar con Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Esta imagen no puede arrancar con Secure Boot: no trae los programas que Secure Boot necesita (shimx64.efi y mmx64.efi, en la carpeta /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Esta imagen no puede arrancar con Secure Boot: ya tiene {0}, así que ya se preparó antes para arrancar con Secure Boot. Usa la imagen tal como se descargó.',
        'This image has its diagnostics on already: what is written from it has them on.': 'Esta imagen ya tiene el diagnóstico encendido: lo que se escriba con ella lo tendrá encendido.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Esta imagen de LibreELEC Hades no tiene diagnóstico que encender: hace falta una más reciente. No se escribió nada.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Este LibreELEC Hades no arranca con Secure Boot, y una actualización no lo activa (para eso hay que volver a escribir su partición del sistema). Escribe la imagen con --secure-boot (borra la unidad), o usa el instalador para Windows. No se ha cambiado nada.',
        'This Linux system uses it ({0}).': 'Este sistema Linux la usa ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Para escribir en una unidad hacen falta permisos de root: ejecútalo con sudo.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'No se pudo presentar la unidad a este PC: cuando arranque con Secure Boot, puede que pregunte en el equipo antes de seguir.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Este PC no ha aceptado la petición que hace que la pantalla azul ofrezca la llave sola. En el primer arranque elige «Enroll key from disk», el disco de Hades, el archivo HADES-SB.CER, y después «Continue», «Yes» y «Reboot». No se pide código.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Este PC conoce la unidad: cuando arranque con Secure Boot, comprobará que es esta unidad, sin preguntar.',
        'This program is for Linux.': 'Este programa es para Linux.',
        'Unmounted {0}.': 'Desmontado {0}.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Desconecta la unidad y arranca el PC desde ella (el menú de arranque del PC: F8, F11, F12 o Esc, según el fabricante). El primer arranque hace el almacenamiento tan grande como la unidad.',
        'UPDATE': 'ACTUALIZAR',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Actualiza LibreELEC Hades en una unidad, conservando sus ajustes.',
        'Use {0}? (yes/no)': '¿Usar {0}? (sí/no)',
        'VERSION': 'VERSIÓN',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Lo que dio GitHub NO está firmado por LibreELEC Hades, y no se descarga nada: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': 'Lo que escribe en el firmware de este PC, una vez, al terminar: una petición de 1 KB más o menos para que el programa de arranque de Hades (shim) ofrezca esa clave al arrancar Hades la próxima vez, y la entrada de esta unidad en la lista de las unidades de Hades que arranca este PC (HadesDrives), para que la reconozca en su primer arranque. Nada más: no cambia las listas de Secure Boot del PC (db, KEK, PK, dbx), el orden de arranque ni el arranque de otro sistema, y no deja nada en marcha.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'Lo que se leyó de vuelta NO coincide con la imagen: puede que la unidad esté fallando. No la uses; vuelve a escribirla o usa otra unidad.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'Lo que se leyó de vuelta de la unidad NO coincide con el archivo: puede que esté fallando. No se dejó nada.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Al arrancar con Secure Boot, el arranque de Hades (que viene de Debian 13) actualiza en el firmware una lista que bloquea cargadores de Linux antiguos con fallos conocidos (de antes de febrero de 2025). Si este PC tiene otro Linux con Secure Boot sin actualizar desde entonces, actualízalo antes. A Windows no le afecta.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': 'Con --secure-boot la actualización necesita a su lado la prueba firmada de su versión (SHA256SUMS y su firma, o lo que «download» guarda con ella): LibreELEC Hades con Secure Boot no instala nada más por sí solo. No se copió nada.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'Con el diagnóstico encendido: el archivo DIAG-ON.TXT y la línea del kernel del diagnóstico como la tiene la imagen ({0} y {1} sitios, 8 de cada uno esperados): el sistema la enciende desde el arranque siguiente al primero.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Con el diagnóstico encendido: el archivo DIAG-ON.TXT y la línea del kernel del diagnóstico en sus 8 entradas (initcall_debug=1 log_buf_len=1M), desde el primer arranque.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Escribe una imagen en una unidad USB o una tarjeta de memoria (la borra); --diagnostics: con el diagnóstico encendido.',
        'Writing failed: {0}. The drive is left without a valid system.': 'Falló la escritura: {0}. La unidad queda sin un sistema válido.',
        'Writing. Do not unplug the drive until this says it is done.': 'Escribiendo. No desconectes la unidad hasta que esto diga que ha terminado.',
        'Writing: {0}% ({1} / {2})': 'Escribiendo: {0} % ({1} / {2})',
        'yes': 'sí',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Tus ajustes y complementos se conservan. Escribe {0} para copiar la actualización a la unidad:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0} no se puede instalar sobre el LibreELEC Hades de la unidad (es demasiado antigua para ella): escribe su imagen en su lugar ("write": borra la unidad).',
        '{0} cannot be mounted: {1}': 'No se puede montar {0}: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': 'No se puede abrir {0} en exclusiva ({1}): algo la sigue usando. No se escribió nada.',
        '{0} cannot be read as an image: {1}': '{0} no se puede leer como imagen: {1}',
        '{0} cannot be read: {1}': 'No se puede leer {0}: {1}',
        '{0} cannot be unmounted: {1}': 'No se puede desmontar {0}: {1}',
        '{0} cannot be updated. {1}': 'No se puede actualizar {0}. {1}',
        '{0} cannot be written. {1}': 'No se puede escribir en {0}. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': 'No se pudo desmontar {0}: {1}. Desmóntalo antes de desconectar la unidad.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} es una carpeta: bórrala a mano.',
        '{0} is mounted from it: unmount it first.': '{0} está montado desde ella: desmóntalo antes.',
        '{0} is not a folder that can be written.': '{0} no es una carpeta en la que se pueda escribir.',
        '{0} is not a folder.': '{0} no es una carpeta.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} no es un nombre de archivo de actualización (letras, cifras, ".", "_" y "-", terminado en .tar).',
        '{0} is not one of the releases offered.': '{0} no es una de las versiones que se ofrecen.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} no es la versión más nueva. No está verificado que volver a ella conserve todo lo que guardó una más nueva: los ajustes que solo conoce una versión más nueva pueden perderse o no tenerse en cuenta.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} es más antigua que el LibreELEC Hades de la unidad: una versión anterior no se instala desde un archivo puesto a mano. Para volver atrás, usa Ajustes > LibreELEC > Actualizaciones > Versiones disponibles en LibreELEC Hades, o escribe la imagen de esa versión ("write": borra la unidad).',
        '{0} is there already and is not that file: move it away first.': '{0} ya existe y no es ese archivo: muévelo antes.',
        '{0} is there already, whole.': '{0} ya está, entero.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0}, junto a este archivo, no se tiene en cuenta: no se puede leer, o no cuadra con su firma de LibreELEC Hades.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0}, junto a este archivo, está firmado por una clave raíz de LibreELEC Hades: se usan las claves de su política {1}.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'de': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(Ein LibreELEC Hades, das älter als 2.0 ist, liest diese Liste nicht: Es fragt zuerst auf seinem Bildschirm nach.)',
        '(the newest)': '(die neueste)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(Das System hat die neuen Partitionen des Laufwerks noch nicht eingelesen ({0}): Ziehen Sie es ab und stecken Sie es erneut an, um sie zu sehen.)',
        '(update file only)': '(nur Update-Datei)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} von LibreELEC Hades zurückgezogene Version wird nicht angeboten.)', '({0} von LibreELEC Hades zurückgezogene Versionen werden nicht angeboten.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: eines von {0}, nicht {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: für ein LibreELEC Hades, das mit Secure Boot startet: Sein Schlüssel und sein Zertifikat werden geprüft, der signierte Nachweis des Updates ist erforderlich, und dieser PC lernt das Laufwerk kennen. Secure Boot wird damit nicht eingeschaltet: Dafür muss seine Systempartition neu geschrieben werden, und das tut hier nur „write“.',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: Es startet mit Secure Boot, mit einem Schlüssel dieses PCs, der hier erstellt und nur im Speicher des Laufwerks aufbewahrt wird (dafür wird das Programm openssl benötigt).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Eine Version, die LibreELEC Hades zurückgezogen hat: Sie wird nicht geschrieben',
        'An update is the .tar file of a release.': 'Ein Update ist die .tar-Datei einer Version.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'GitHub wird nach den Versionen von LibreELEC Hades gefragt...',
        'Cancelled.': 'Abgebrochen.',
        'Cancelled. Nothing was copied.': 'Abgebrochen. Es wurde nichts kopiert.',
        'Cancelled. Nothing was written.': 'Abgebrochen. Es wurde nichts geschrieben.',
        'Cancelled: give the path of the file.': 'Abgebrochen: Geben Sie den Pfad der Datei an.',
        'Checking {0}...': '{0} wird geprüft...',
        'Checking: {0}% ({1} / {2})': 'Prüfung: {0} % ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Prüft eine Datei anhand der Signaturen daneben.',
        'CONTINUE': 'FORTFAHREN',
        'Copying...': 'Kopieren...',
        'DEVICE': 'GERÄT',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Fertig: {0} befindet sich im Update-Ordner des Laufwerks, geschrieben und zurückgelesen. Starten Sie LibreELEC Hades davon: Es installiert das Update und startet neu.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Fertig: {0} geschrieben und zurückgelesen, identisch (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Fertig: {0}, Größe und SHA-256 stimmen mit der signierten Liste überein.',
        'Downloading {0} ({1})...': '{0} ({1}) wird heruntergeladen...',
        'Downloading: {0}% ({1} / {2})': 'Download: {0} % ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Lädt eine Version von GitHub herunter und prüft sie anhand ihrer Signatur.',
        'Drives of this PC:': 'Laufwerke dieses PCs:',
        'Every release of the list has been withdrawn.': 'Jede Version der Liste wurde zurückgezogen.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Alles darauf geht verloren. Geben Sie den Namen des Laufwerks ({0}) ein, um es zu löschen und das Abbild zu schreiben:',
        'FILE': 'DATEI',
        'FOLDER': 'ORDNER',
        'GitHub could not be asked: {0}': 'GitHub konnte nicht abgefragt werden: {0}',
        'Give the file to check.': 'Geben Sie die zu prüfende Datei an.',
        'IMAGE': 'ABBILD',
        'It can be written.': 'Es kann beschrieben werden.',
        'It has no LibreELEC Hades.': 'Es enthält kein LibreELEC Hades.',
        'It holds {0}.': 'Es enthält {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Es installiert {0} beim nächsten Start von selbst: Das signierte {1} wird neben die Update-Datei kopiert, und das System prüft es.',
        'It is a boot area of a memory chip.': 'Es ist ein Boot-Bereich eines Speicherchips.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Es ist ein Datenträger im PC ({0}): Verwenden Sie zum Installieren dort das Installationsprogramm für Windows oder den Eintrag „Installer“ eines USB-Laufwerks mit LibreELEC Hades.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Es ist ein Datenträger im PC: Verwenden Sie zum Installieren dort das Installationsprogramm für Windows oder den Eintrag „Installer“ eines USB-Laufwerks mit LibreELEC Hades.',
        'It is not an image of a disk (its size).': 'Es ist kein Abbild eines Datenträgers (seine Größe).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'Es ist kein Abbild eines Datenträgers mit GPT-Partitionstabelle, wie es die von LibreELEC Hades haben.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Es wird nicht kopiert: LibreELEC Hades würde keine Version installieren, die zurückgezogen wurde.',
        'It is not used: what is signed next to it does not match it.': 'Es wird nicht verwendet: Die daneben liegende Signatur passt nicht dazu.',
        'It is not written: what is signed next to it does not match it.': 'Es wird nicht geschrieben: Die daneben liegende Signatur passt nicht dazu.',
        'It is read only.': 'Es ist schreibgeschützt (nur Lesen).',
        'It is too small ({0}; the image needs {1}).': 'Es ist zu klein ({0}; das Abbild benötigt {1}).',
        'Its partition table cannot be read.': 'Seine Partitionstabelle kann nicht gelesen werden.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades hat diese Version ({0}) ZURÜCKGEZOGEN: Seine Richtlinie erlaubt ihre Installation nicht mehr (höchstwahrscheinlich ein Sicherheitsproblem). Verwenden Sie eine neuere.',
        'LibreELEC Hades installer for Linux {0}': 'Installationsprogramm von LibreELEC Hades für Linux {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades darauf: Seine Version kann hier nicht gelesen werden',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades darauf: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Als Nächstes: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Es kann kein Laufwerk verwendet werden. Schließen Sie das USB-Laufwerk oder die Speicherkarte an, warten Sie ein paar Sekunden und führen Sie das Programm erneut aus.',
        'No image was found here: give its path, or download one first ("download").': 'Hier wurde kein Abbild gefunden: Geben Sie seinen Pfad an, oder laden Sie zuerst eines herunter („download“).',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Es ist noch keine Richtlinie der Stammschlüssel veröffentlicht: Die in diesem Programm eingetragenen Schlüssel werden verwendet.',
        'No update file was found here: give its path, or download one first ("download").': 'Hier wurde keine Update-Datei gefunden: Geben Sie ihren Pfad an, oder laden Sie zuerst eine herunter („download“).',
        'Not offered: {0}': 'Nicht angeboten: {0}',
        'Not written: {0}': 'Nicht geschrieben: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Nichts, was von LibreELEC Hades signiert wurde, bürgt für diese Datei.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Nichts Signiertes, das das System liest, nennt diese Datei: Beim nächsten Start fragt LibreELEC Hades auf seinem Bildschirm nach, bevor es sie installiert, und mit Secure Boot installiert es sie nicht.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Es wurde nichts kopiert: Das System würde eine davon anstelle dieser installieren.',
        'Number of the drive (Enter: cancel):': 'Nummer des Laufwerks (Eingabetaste: abbrechen):',
        'Number of the release (Enter: the newest):': 'Nummer der Version (Eingabetaste: die neueste):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Fahren Sie nur fort, wenn Sie wissen, woher sie stammt (zum Beispiel Ihr eigener Build). Geben Sie {0} ein, um fortzufahren:',
        'Only the keys written in this program are used.': 'Es werden nur die in diesem Programm eingetragenen Schlüssel verwendet.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Richtlinie {0} der Stammschlüssel: {1} Schlüssel, Untergrenze {2}, zurückgezogene Versionen: {3}.',
        'Reading: {0}% ({1} / {2})': 'Lesen: {0} % ({1} / {2})',
        'Releases (newest first):': 'Versionen (neueste zuerst):',
        'REMOVE': 'ENTFERNEN',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'Secure Boot ist auf diesem PC gerade ausgeschaltet: Schalten Sie es im BIOS ein, um LibreELEC Hades damit zu starten.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot benötigt das Programm openssl, das dieses System nicht hat: Installieren Sie es (das Paket openssl) und führen Sie dies erneut aus, oder schreiben Sie ohne --secure-boot. Es wurde nichts geschrieben.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: den Schlüssel beim ersten Start akzeptieren',
        'Secure Boot: one step the first time': 'Secure Boot: ein Schritt beim ersten Mal',
        'serial {0}': 'Seriennummer {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS und SHA256SUMS.sig neben dieser Datei gehören nicht zur selben Version, oder eine von ihnen wurde verändert. Legen Sie die beiden der Version dieser Datei daneben (laden Sie sie erneut herunter, in einen eigenen Ordner) und führen Sie den Befehl erneut aus.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'SHA256SUMS oder SHA256SUMS.sig neben dieser Datei kann nicht gelesen werden.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig neben dieser Datei ist keine Signatur von LibreELEC Hades. Laden Sie die Version erneut herunter.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig neben dieser Datei wurde nicht mit einem Schlüssel von LibreELEC Hades erstellt. Laden Sie die Version erneut herunter.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Von LibreELEC Hades signiert: SHA256SUMS führt es als {0} auf (Schlüssel {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Von LibreELEC Hades signiert: {0} nennt es ({1}, {2}).',
        'Start with Secure Boot': 'Mit Secure Boot starten',
        'Stopped.': 'Angehalten.',
        'Stopped. The drive is left without a valid system: write it again.': 'Angehalten. Das Laufwerk bleibt ohne gültiges System zurück: Schreiben Sie es erneut.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Angehalten. Das bisher Empfangene bleibt erhalten: Führen Sie denselben Download erneut aus, um dort fortzufahren.',
        'The channel has no release to offer.': 'Der Kanal hat keine Version anzubieten.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'Die Diagnose ist eingeschaltet: LibreELEC Hades speichert, was es findet, im Ordner hades-diag auf dem Teil des Laufwerks namens LIBREELEC und sendet nichts irgendwohin. Um sie auszuschalten, nennen Sie die Datei DIAG-ON.TXT dort wieder DIAG-OFF.TXT.',
        'The download failed: {0}': 'Der Download ist fehlgeschlagen: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'Das Laufwerk hat sich während der Vorbereitung geändert. Es wurde nichts geschrieben: Beginnen Sie von vorn.',
        'The drive gives another size than before. Nothing was written.': 'Das Laufwerk meldet eine andere Größe als zuvor. Es wurde nichts geschrieben.',
        'The drives of this PC, and which can be written.': 'Die Laufwerke dieses PCs und welche beschrieben werden können.',
        'The file changed while it was being copied. Nothing was left.': 'Die Datei hat sich während des Kopierens geändert. Es wurde nichts zurückgelassen.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'Der Firmware dieses PCs fehlt das Microsoft-Zertifikat, das Linux-Bootprogramme verwenden („Microsoft 3rd Party UEFI CA“), daher startet Hades mit eingeschaltetem Secure Boot nicht. Suchen Sie im BIOS nach „Allow Microsoft 3rd Party UEFI CA“ oder Ähnlichem und schalten Sie es ein.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Beim ersten Start von Hades erscheint ein blauer Bildschirm (das ist normal). Wählen Sie „Enroll MOK“, „Continue“, „Yes“, geben Sie den 4-stelligen Code ein, den Ihnen dieses Installationsprogramm nach Abschluss anzeigt, und wählen Sie „Reboot“. Das geschieht nur einmal; danach startet Hades ohne Rückfragen.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Beim ersten Start von Hades erscheint ein blauer Bildschirm. Wählen Sie „Enroll MOK“, „Continue“, „Yes“, geben Sie diesen Code ein und wählen Sie „Reboot“. Das wird nur einmal verlangt. Bewahren Sie den Code bis dahin auf.',
        'The image does not fit on the drive.': 'Das Abbild passt nicht auf das Laufwerk.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'Das Abbild endete nach {0} Bytes statt {1}: Es ist nicht vollständig.',
        'The image is larger than it says, or than the drive.': 'Das Abbild ist größer, als es angibt, oder größer als das Laufwerk.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'Das Installationsprogramm erstellt einen Schlüssel, der nur zu diesem PC gehört. Er wird im Hades-Speicher aufbewahrt und sonst nirgends.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Der Schlüssel für Secure Boot konnte nicht erstellt werden ({0}). Es wurde nichts geschrieben.',
        'The key slot of this image cannot be used ({0}).': 'Der Schlüsselplatz dieses Abbilds kann nicht verwendet werden ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'Der Schlüssel, den dieses LibreELEC Hades aufbewahrt, ist nicht der seines Zertifikats ({0}). Es wurde nichts geändert. Aktualisieren Sie es aus LibreELEC Hades heraus.',
        'The language of the texts (else that of the system).': 'Die Sprache der Texte (sonst die des Systems).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'Das LibreELEC Hades auf diesem Laufwerk hat ein Secure-Boot-Zertifikat, aber sein Schlüssel ist nicht mehr in seinem Speicher, und seine Updates können nicht signiert werden. Schreiben Sie das Abbild mit --secure-boot (das Laufwerk wird gelöscht), oder verwenden Sie das Installationsprogramm für Windows, das ihm einen neuen Schlüssel erstellen kann. Es wurde nichts geändert.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Die Liste der Versionen ist NICHT von LibreELEC Hades signiert, und es wird nichts heruntergeladen: {0}',
        'The log, {0}, says why.': 'Der Grund steht im Protokoll {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'Das Manifest ist NICHT von LibreELEC Hades signiert: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'Die anderen Kopien davon dort (etwa SHA256SUMS (1)) gehören auch nicht zu dieser Datei.',
        'The signed SHA256SUMS next to this file does not list it.': 'Die signierte SHA256SUMS neben dieser Datei führt sie nicht auf.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'Die signierte SHA256SUMS neben dieser Datei nennt für sie eine andere Prüfsumme: Die Datei wurde verändert. Laden Sie sie erneut herunter.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'Der Speicher von LibreELEC Hades auf dem Laufwerk hat {0} frei, und das Update benötigt {1} (die Datei und Platz, damit das System sie entpacken kann). Starten Sie LibreELEC Hades einmal auf diesem Laufwerk, falls es noch nie gestartet wurde (beim ersten Start wird der Speicher so groß wie das Laufwerk), oder geben Sie darin etwas Platz frei.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'Der Speicher dieses Hades hat noch keinen Schlüsselplatz. Starten Sie Hades einmal mit dieser Version, fahren Sie es herunter und kommen Sie zurück, um mit Secure Boot zu aktualisieren. Es wurde nichts geändert.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'Der Speicher dieses Hades wurde nicht sauber heruntergefahren: Starten Sie Hades, fahren Sie es herunter und aktualisieren Sie erneut. Es wurde nichts geändert.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'Das System zeigt die Partitionen von LibreELEC Hades auf diesem Laufwerk noch nicht an: Ziehen Sie es ab und stecken Sie es erneut an.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Neben dieser Datei liegt eine SHA256SUMS.sig, aber keine SHA256SUMS.',
        'There is no drive {0}.': 'Es gibt kein Laufwerk {0}.',
        'There is no file {0}.': 'Es gibt keine Datei {0}.',
        'There is no room for three more entries in the folders of the image.': 'In den Ordnern des Abbilds ist kein Platz für drei weitere Einträge.',
        'There is no SHA256SUMS.sig next to this file.': 'Neben dieser Datei liegt keine SHA256SUMS.sig.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'In der Systempartition des Abbilds ist nicht genug Platz für Secure Boot.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Diese anderen Updates liegen in seinem Update-Ordner, und das System würde eines davon anstelle dieses installieren: {0}. Geben Sie {1} ein, um sie zu entfernen:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Dieses Laufwerk wird ganz GELÖSCHT und gehört dann allein LibreELEC Hades:',
        'This image cannot start with Secure Boot.': 'Dieses Abbild kann nicht mit Secure Boot starten.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Dieses Abbild kann nicht mit Secure Boot starten: Es enthält die Programme nicht, die Secure Boot braucht (shimx64.efi und mmx64.efi im Ordner /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Dieses Abbild kann nicht mit Secure Boot starten: Es hat bereits {0}, wurde also schon zuvor für den Start mit Secure Boot eingerichtet. Verwenden Sie das Abbild so, wie es heruntergeladen wurde.',
        'This image has its diagnostics on already: what is written from it has them on.': 'Bei diesem Abbild ist die Diagnose bereits eingeschaltet: Was davon geschrieben wird, hat sie eingeschaltet.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Dieses Abbild von LibreELEC Hades hat keine Diagnose zum Einschalten: Ein neueres wird benötigt. Es wurde nichts geschrieben.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Dieses LibreELEC Hades startet nicht mit Secure Boot, und ein Update schaltet es nicht ein (dafür muss seine Systempartition neu geschrieben werden). Schreiben Sie das Abbild mit --secure-boot (das Laufwerk wird gelöscht), oder verwenden Sie das Installationsprogramm für Windows. Es wurde nichts geändert.',
        'This Linux system uses it ({0}).': 'Dieses Linux-System verwendet es ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Zum Schreiben auf ein Laufwerk sind Root-Rechte nötig: Führen Sie es mit sudo aus.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'Dieser PC konnte das Laufwerk nicht kennenlernen: Wenn es mit Secure Boot startet, fragt es möglicherweise am Computer nach, bevor es weitermacht.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Dieser PC hat die Anforderung nicht übernommen, die den blauen Bildschirm den Schlüssel von selbst anbieten lässt. Wählen Sie beim ersten Start „Enroll key from disk“, den Hades-Datenträger, die Datei HADES-SB.CER, dann „Continue“, „Yes“ und „Reboot“. Es wird kein Code verlangt.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Dieser PC kennt das Laufwerk: Wenn es mit Secure Boot startet, weist es ohne Nachfrage nach, dass es dieses Laufwerk ist.',
        'This program is for Linux.': 'Dieses Programm ist für Linux.',
        'Unmounted {0}.': '{0} ausgehängt.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Ziehen Sie das Laufwerk ab und starten Sie den PC davon (das Bootmenü des PCs: F8, F11, F12 oder Esc, je nach Hersteller). Beim ersten Start wird der Speicher so groß wie das Laufwerk.',
        'UPDATE': 'AKTUALISIEREN',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Aktualisiert LibreELEC Hades auf einem Laufwerk und behält dessen Einstellungen.',
        'Use {0}? (yes/no)': '{0} verwenden? (ja/nein)',
        'VERSION': 'VERSION',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Was GitHub geliefert hat, ist NICHT von LibreELEC Hades signiert, und es wird nichts heruntergeladen: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': 'Was es in die Firmware dieses PCs schreibt, einmalig, wenn es fertig ist: eine Anforderung von etwa 1 KB an das Boot-Programm von Hades (shim), diesen Schlüssel beim nächsten Start von Hades anzubieten, und den Eintrag dieses Laufwerks in der Liste der Hades-Laufwerke, die dieser PC startet (HadesDrives), damit er das Laufwerk bei seinem ersten Start erkennt. Sonst nichts: Es ändert weder die Secure-Boot-Listen des PCs (db, KEK, PK, dbx) noch die Startreihenfolge oder den Start eines anderen Systems, und nichts davon bleibt laufend.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'Was zurückgelesen wurde, stimmt NICHT mit dem Abbild überein: Das Laufwerk könnte defekt sein. Verwenden Sie es nicht; schreiben Sie es erneut, oder verwenden Sie ein anderes Laufwerk.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'Was vom Laufwerk zurückgelesen wurde, stimmt NICHT mit der Datei überein: Das Laufwerk könnte defekt sein. Es wurde nichts zurückgelassen.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Wenn es mit Secure Boot startet, aktualisiert das Boot-Programm von Hades (es stammt aus Debian 13) in der Firmware eine Liste, die alte Linux-Bootloader mit bekannten Fehlern sperrt (von vor Februar 2025). Wenn dieser PC ein anderes Linux mit Secure Boot hat, das seitdem nicht aktualisiert wurde, aktualisieren Sie es zuerst. Windows ist nicht betroffen.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': 'Mit --secure-boot braucht das Update den signierten Nachweis seiner Version daneben (SHA256SUMS und seine Signatur, oder was „download“ damit aufbewahrt): LibreELEC Hades mit Secure Boot installiert sonst nichts von selbst. Es wurde nichts kopiert.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'Bei eingeschalteter Diagnose: die Datei DIAG-ON.TXT und die Kernelzeile der Diagnose, wie das Abbild sie hat ({0} und {1} Stellen, erwartet waren je 8): Das System schaltet sie ab dem Start nach dem ersten ein.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Bei eingeschalteter Diagnose: die Datei DIAG-ON.TXT und die Kernelzeile der Diagnose in seinen 8 Einträgen (initcall_debug=1 log_buf_len=1M), vom allerersten Start an.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Schreibt ein Abbild auf ein USB-Laufwerk oder eine Speicherkarte (und löscht sie dabei); --diagnostics: mit eingeschalteter Diagnose.',
        'Writing failed: {0}. The drive is left without a valid system.': 'Das Schreiben ist fehlgeschlagen: {0}. Das Laufwerk bleibt ohne gültiges System zurück.',
        'Writing. Do not unplug the drive until this says it is done.': 'Es wird geschrieben. Ziehen Sie das Laufwerk nicht ab, bis hier steht, dass es fertig ist.',
        'Writing: {0}% ({1} / {2})': 'Schreiben: {0} % ({1} / {2})',
        'yes': 'ja',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Ihre Einstellungen und Add-ons bleiben erhalten. Geben Sie {0} ein, um das Update auf das Laufwerk zu kopieren:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0} kann nicht über das LibreELEC Hades auf dem Laufwerk installiert werden (dieses ist dafür zu alt): Schreiben Sie stattdessen sein Abbild („write“: Das Laufwerk wird gelöscht).',
        '{0} cannot be mounted: {1}': '{0} kann nicht eingehängt werden: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} kann nicht exklusiv geöffnet werden ({1}): Etwas verwendet es noch. Es wurde nichts geschrieben.',
        '{0} cannot be read as an image: {1}': '{0} kann nicht als Abbild gelesen werden: {1}',
        '{0} cannot be read: {1}': '{0} kann nicht gelesen werden: {1}',
        '{0} cannot be unmounted: {1}': '{0} kann nicht ausgehängt werden: {1}',
        '{0} cannot be updated. {1}': '{0} kann nicht aktualisiert werden. {1}',
        '{0} cannot be written. {1}': '{0} kann nicht geschrieben werden. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0} konnte nicht ausgehängt werden: {1}. Hängen Sie es aus, bevor Sie das Laufwerk abziehen.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} ist ein Ordner: Entfernen Sie ihn von Hand.',
        '{0} is mounted from it: unmount it first.': '{0} ist davon eingehängt: Hängen Sie es zuerst aus.',
        '{0} is not a folder that can be written.': '{0} ist kein beschreibbarer Ordner.',
        '{0} is not a folder.': '{0} ist kein Ordner.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} ist kein Name einer Update-Datei (Buchstaben, Ziffern, „.“, „_“ und „-“, endend auf .tar).',
        '{0} is not one of the releases offered.': '{0} gehört nicht zu den angebotenen Versionen.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} ist nicht die neueste Version. Es ist nicht geprüft, dass ein Zurückgehen darauf alles behält, was eine neuere Version gespeichert hat: Einstellungen, die nur eine neuere Version kennt, können verloren gehen oder ignoriert werden.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} ist älter als das LibreELEC Hades auf dem Laufwerk: Eine ältere Version wird nicht aus einer von Hand abgelegten Datei installiert. Um zurückzugehen, verwenden Sie in LibreELEC Hades Einstellungen > LibreELEC > Aktualisierungen > Verfügbare Versionen, oder schreiben Sie das Abbild dieser Version („write“: Das Laufwerk wird gelöscht).',
        '{0} is there already and is not that file: move it away first.': '{0} ist bereits vorhanden und nicht diese Datei: Verschieben Sie sie zuerst weg.',
        '{0} is there already, whole.': '{0} ist bereits vorhanden, vollständig.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0} neben dieser Datei wird nicht verwendet: Sie kann nicht gelesen werden, oder ihre Signatur von LibreELEC Hades stimmt nicht.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} neben dieser Datei ist mit einem Stammschlüssel von LibreELEC Hades signiert: Die Schlüssel ihrer Richtlinie {1} werden verwendet.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'fr': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': "(Une version de LibreELEC Hades antérieure à la 2.0 ne lit pas cette liste : elle pose d'abord la question à l'écran.)",
        '(the newest)': '(la plus récente)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': "(Le système n'a pas encore relu les nouvelles partitions du lecteur ({0}) : débranchez-le puis rebranchez-le pour les voir.)",
        '(update file only)': '(fichier de mise à jour uniquement)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ("({0} version retirée par LibreELEC Hades n'est pas proposée.)", '({0} versions retirées par LibreELEC Hades ne sont pas proposées.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': "--language\xa0: l'une des valeurs {0}, et non {1}",
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': "--secure-boot : pour un LibreELEC Hades qui démarre avec Secure Boot : sa clé et son certificat sont vérifiés, la preuve signée de la mise à jour est exigée, et ce PC apprend à reconnaître le lecteur. Cela n'active pas Secure Boot : il faudrait réécrire sa partition système, ce que seul « write » fait ici.",
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot : il démarre avec Secure Boot, avec une clé de ce PC créée ici et conservée uniquement dans le stockage du lecteur (le programme openssl est nécessaire).',
        'A release that LibreELEC Hades has withdrawn: it is not written': "Une version retirée par LibreELEC Hades\xa0: elle n'est pas écrite",
        'An update is the .tar file of a release.': "Une mise à jour est le fichier .tar d'une version.",
        'Asking GitHub for the releases of LibreELEC Hades...': 'Interrogation de GitHub sur les versions de LibreELEC Hades...',
        'Cancelled.': 'Annulé.',
        'Cancelled. Nothing was copied.': "Annulé. Rien n'a été copié.",
        'Cancelled. Nothing was written.': "Annulé. Rien n'a été écrit.",
        'Cancelled: give the path of the file.': 'Annulé\xa0: indiquez le chemin du fichier.',
        'Checking {0}...': 'Vérification de {0}...',
        'Checking: {0}% ({1} / {2})': 'Vérification\xa0: {0}\xa0% ({1} / {2})',
        'Checks a file against the signatures next to it.': "Vérifie un fichier à l'aide des signatures qui l'accompagnent.",
        'CONTINUE': 'CONTINUER',
        'Copying...': 'Copie...',
        'DEVICE': 'PÉRIPHÉRIQUE',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Terminé\xa0: {0} se trouve dans le dossier des mises à jour du lecteur, écrit puis relu. Démarrez LibreELEC Hades depuis ce lecteur\xa0: il installe la mise à jour et redémarre.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Terminé\xa0: {0} écrit puis relu, identique (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Terminé\xa0: {0}, dont la taille et le SHA-256 sont ceux de la liste signée.',
        'Downloading {0} ({1})...': 'Téléchargement de {0} ({1})...',
        'Downloading: {0}% ({1} / {2})': 'Téléchargement\xa0: {0}\xa0% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Télécharge une version depuis GitHub, vérifiée par rapport à sa signature.',
        'Drives of this PC:': 'Lecteurs de ce PC\xa0:',
        'Every release of the list has been withdrawn.': 'Toutes les versions de la liste ont été retirées.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': "Tout ce qu'il contient sera perdu. Saisissez le nom du lecteur ({0}) pour l'effacer et écrire l'image\xa0:",
        'FILE': 'FICHIER',
        'FOLDER': 'DOSSIER',
        'GitHub could not be asked: {0}': "Impossible d'interroger GitHub\xa0: {0}",
        'Give the file to check.': 'Indiquez le fichier à vérifier.',
        'IMAGE': 'IMAGE',
        'It can be written.': 'Il peut être écrit.',
        'It has no LibreELEC Hades.': 'Il ne contient pas LibreELEC Hades.',
        'It holds {0}.': 'Il contient {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Il installe {0} à son prochain démarrage, tout seul\xa0: le fichier {1} signé est copié à côté du fichier de mise à jour, et le système le vérifie.',
        'It is a boot area of a memory chip.': "C'est une zone de démarrage d'une puce mémoire.",
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': "C'est un disque interne du PC ({0})\xa0: pour y installer, utilisez le programme d'installation pour Windows, ou l'entrée «\xa0Installer\xa0» d'un lecteur USB LibreELEC Hades.",
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': "C'est un disque interne du PC\xa0: pour y installer, utilisez le programme d'installation pour Windows, ou l'entrée «\xa0Installer\xa0» d'un lecteur USB LibreELEC Hades.",
        'It is not an image of a disk (its size).': "Ce n'est pas une image de disque (sa taille).",
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': "Ce n'est pas une image de disque avec une table de partitions GPT, comme celles de LibreELEC Hades.",
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': "Il n'est pas copié\xa0: LibreELEC Hades n'installerait pas une version retirée.",
        'It is not used: what is signed next to it does not match it.': "Il n'est pas utilisé\xa0: ce qui est signé à côté ne lui correspond pas.",
        'It is not written: what is signed next to it does not match it.': "Il n'est pas écrit\xa0: ce qui est signé à côté ne lui correspond pas.",
        'It is read only.': 'Il est en lecture seule.',
        'It is too small ({0}; the image needs {1}).': "Il est trop petit ({0}\xa0; l'image demande {1}).",
        'Its partition table cannot be read.': 'Sa table de partitions est illisible.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': "LibreELEC Hades a RETIRÉ cette version ({0})\xa0: sa politique ne permet plus de l'installer (très probablement un problème de sécurité). Utilisez-en une plus récente.",
        'LibreELEC Hades installer for Linux {0}': "Programme d'installation de LibreELEC Hades pour Linux {0}",
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades dessus\xa0: sa version ne peut pas être lue ici',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades dessus\xa0: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Ensuite\xa0: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': "Aucun lecteur n'est utilisable. Branchez la clé USB ou la carte mémoire, attendez quelques secondes et relancez cette commande.",
        'No image was found here: give its path, or download one first ("download").': "Aucune image trouvée ici\xa0: indiquez son chemin, ou téléchargez-en une d'abord («\xa0download\xa0»).",
        'No policy of the root keys is published yet: the keys written in this program are used.': "Aucune politique des clés racines n'est encore publiée\xa0: les clés écrites dans ce programme sont utilisées.",
        'No update file was found here: give its path, or download one first ("download").': "Aucun fichier de mise à jour trouvé ici\xa0: indiquez son chemin, ou téléchargez-en un d'abord («\xa0download\xa0»).",
        'Not offered: {0}': 'Non proposé\xa0: {0}',
        'Not written: {0}': 'Non écrit\xa0: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': "Rien de signé par LibreELEC Hades n'atteste ce fichier.",
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': "Aucune signature lue par le système ne nomme ce fichier\xa0: à son prochain démarrage, LibreELEC Hades pose la question à l'écran avant de l'installer, et avec Secure Boot il ne l'installe pas.",
        'Nothing was copied: the system would install one of those in place of this one.': "Rien n'a été copié\xa0: le système installerait l'une d'elles à la place de ce fichier.",
        'Number of the drive (Enter: cancel):': 'Numéro du lecteur (Entrée\xa0: annuler)\xa0:',
        'Number of the release (Enter: the newest):': 'Numéro de la version (Entrée\xa0: la plus récente)\xa0:',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': "Ne continuez que si vous savez d'où il vient (votre propre version compilée, par exemple). Saisissez {0} pour continuer\xa0:",
        'Only the keys written in this program are used.': 'Seules les clés écrites dans ce programme sont utilisées.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Politique {0} des clés racines\xa0: {1} clés, plancher {2}, versions retirées\xa0: {3}.',
        'Reading: {0}% ({1} / {2})': 'Lecture\xa0: {0}\xa0% ({1} / {2})',
        'Releases (newest first):': "Versions (les plus récentes d'abord)\xa0:",
        'REMOVE': 'SUPPRIMER',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': "Secure Boot est désactivé sur ce PC pour l'instant : activez-le dans le BIOS pour démarrer LibreELEC Hades avec lui.",
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': "Secure Boot nécessite le programme openssl, que ce système n'a pas : installez-le (le paquet openssl) et relancez ceci, ou écrivez sans --secure-boot. Rien n'a été écrit.",
        'Secure Boot: accept the key on the first start': 'Secure Boot\xa0: accepter la clé au premier démarrage',
        'Secure Boot: one step the first time': 'Secure Boot\xa0: une étape la première fois',
        'serial {0}': 'série {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": "SHA256SUMS et SHA256SUMS.sig à côté de ce fichier ne sont pas de la même version, ou l'un d'eux a été modifié. Placez les deux de la version de ce fichier à côté de lui (téléchargez-les de nouveau, dans un dossier à part) et relancez la commande.",
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'SHA256SUMS ou SHA256SUMS.sig à côté de ce fichier est illisible.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': "SHA256SUMS.sig à côté de ce fichier n'est pas une signature de LibreELEC Hades. Téléchargez de nouveau la version.",
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': "SHA256SUMS.sig à côté de ce fichier n'a pas été créé avec une clé de LibreELEC Hades. Téléchargez de nouveau la version.",
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Signé par LibreELEC Hades\xa0: SHA256SUMS le liste sous {0} (clé {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Signé par LibreELEC Hades\xa0: {0} le nomme ({1}, {2}).',
        'Start with Secure Boot': 'Démarrer avec Secure Boot',
        'Stopped.': 'Arrêté.',
        'Stopped. The drive is left without a valid system: write it again.': 'Arrêté. Le lecteur reste sans système valide\xa0: écrivez-le de nouveau.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Arrêté. Ce qui est arrivé est conservé\xa0: relancez le même téléchargement pour continuer à partir de là.',
        'The channel has no release to offer.': "Le canal n'a aucune version à proposer.",
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': "Les diagnostics sont activés\xa0: LibreELEC Hades conserve ce qu'il trouve dans le dossier hades-diag, sur la partie du lecteur nommée LIBREELEC, et n'envoie rien nulle part. Pour les désactiver, renommez de nouveau le fichier DIAG-ON.TXT en DIAG-OFF.TXT à cet endroit.",
        'The download failed: {0}': 'Le téléchargement a échoué\xa0: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': "Le lecteur a changé pendant sa préparation. Rien n'a été écrit\xa0: recommencez.",
        'The drive gives another size than before. Nothing was written.': "Le lecteur indique une autre taille qu'avant. Rien n'a été écrit.",
        'The drives of this PC, and which can be written.': 'Les lecteurs de ce PC, et ceux sur lesquels on peut écrire.',
        'The file changed while it was being copied. Nothing was left.': "Le fichier a changé pendant sa copie. Rien n'a été conservé.",
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': "Le microprogramme de ce PC n'a pas le certificat Microsoft qu'utilisent les programmes de démarrage de Linux («\xa0Microsoft 3rd Party UEFI CA\xa0»), donc Hades ne démarrera pas avec Secure Boot activé. Dans le BIOS, cherchez «\xa0Allow Microsoft 3rd Party UEFI CA\xa0» ou similaire, et activez-le.",
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': "La première fois que Hades démarre, un écran bleu apparaît (c'est normal). Choisissez «\xa0Enroll MOK\xa0», «\xa0Continue\xa0», «\xa0Yes\xa0», saisissez le code à 4 chiffres que ce programme d'installation vous montre à la fin, puis choisissez «\xa0Reboot\xa0». Cela ne se fait qu'une fois\xa0; ensuite Hades démarre sans aucune question.",
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': "La première fois que Hades démarre, un écran bleu apparaît. Choisissez «\xa0Enroll MOK\xa0», «\xa0Continue\xa0», «\xa0Yes\xa0», saisissez ce code puis choisissez «\xa0Reboot\xa0». Il n'est demandé qu'une seule fois. Conservez le code jusque-là.",
        'The image does not fit on the drive.': "L'image ne tient pas sur le lecteur.",
        'The image ended after {0} bytes, not {1}: it is not whole.': "L'image s'est arrêtée après {0} octets, et non {1}\xa0: elle n'est pas entière.",
        'The image is larger than it says, or than the drive.': "L'image est plus grande qu'elle ne l'indique, ou que le lecteur.",
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': "Le programme d'installation crée une clé qui n'appartient qu'à ce PC. Elle est conservée dans le stockage Hades et nulle part ailleurs.",
        'The key of Secure Boot could not be made ({0}). Nothing was written.': "La clé de Secure Boot n'a pas pu être créée ({0}). Rien n'a été écrit.",
        'The key slot of this image cannot be used ({0}).': "L'emplacement de clé de cette image est inutilisable ({0}).",
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': "La clé que conserve ce LibreELEC Hades n'est pas celle de son certificat ({0}). Rien n'a été modifié. Mettez-le à jour depuis LibreELEC Hades.",
        'The language of the texts (else that of the system).': 'La langue des textes (sinon celle du système).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': "Le LibreELEC Hades de ce lecteur a un certificat Secure Boot, mais sa clé n'est plus dans son stockage, et ses mises à jour ne peuvent pas être signées. Écrivez l'image avec --secure-boot (cela efface le lecteur), ou utilisez le programme d'installation pour Windows, qui peut lui créer une nouvelle clé. Rien n'a été modifié.",
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': "La liste des versions n'est PAS signée par LibreELEC Hades, et rien n'est téléchargé\xa0: {0}",
        'The log, {0}, says why.': 'La raison figure dans le journal {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': "Le manifeste n'est PAS signé par LibreELEC Hades\xa0: {0}",
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': "Les autres copies qui s'y trouvent (comme SHA256SUMS (1)) ne sont pas non plus de ce fichier.",
        'The signed SHA256SUMS next to this file does not list it.': 'Le SHA256SUMS signé à côté de ce fichier ne le contient pas.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'Le SHA256SUMS signé à côté de ce fichier lui donne une autre somme de contrôle\xa0: il a été modifié. Téléchargez-le de nouveau.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': "Le stockage de LibreELEC Hades sur le lecteur a {0} de libre, et la mise à jour en demande {1} (le fichier, et de la place pour que le système le décompresse). Démarrez une fois LibreELEC Hades sur ce lecteur s'il n'a jamais démarré (son premier démarrage agrandit le stockage à la taille du lecteur), ou libérez de l'espace dedans.",
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': "Le stockage de ce Hades n'a pas encore son emplacement de clé. Démarrez Hades une fois avec cette version, éteignez-le, puis revenez mettre à jour avec Secure Boot. Rien n'a été modifié.",
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': "Le stockage de ce Hades n'a pas été arrêté proprement\xa0: démarrez Hades, éteignez-le, puis mettez à jour de nouveau. Rien n'a été modifié.",
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': "Le système n'affiche pas encore les partitions de LibreELEC Hades sur ce lecteur\xa0: débranchez-le puis rebranchez-le.",
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Il y a un SHA256SUMS.sig à côté de ce fichier, mais pas de SHA256SUMS.',
        'There is no drive {0}.': "Il n'y a pas de lecteur {0}.",
        'There is no file {0}.': "Il n'y a pas de fichier {0}.",
        'There is no room for three more entries in the folders of the image.': "Il n'y a pas de place pour trois entrées de plus dans les dossiers de l'image.",
        'There is no SHA256SUMS.sig next to this file.': "Il n'y a pas de SHA256SUMS.sig à côté de ce fichier.",
        'There is not enough room in the system partition of the image for Secure Boot.': "Il n'y a pas assez de place dans la partition système de l'image pour Secure Boot.",
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Ces autres mises à jour se trouvent dans son dossier de mises à jour, et le système en installerait une à la place de celle-ci\xa0: {0}. Saisissez {1} pour les supprimer\xa0:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Ce lecteur sera EFFACÉ, en entier, et réservé à LibreELEC Hades seul\xa0:',
        'This image cannot start with Secure Boot.': 'Cette image ne peut pas démarrer avec Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Cette image ne peut pas démarrer avec Secure Boot\xa0: elle ne contient pas les programmes dont Secure Boot a besoin (shimx64.efi et mmx64.efi, dans le dossier /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': "Cette image ne peut pas démarrer avec Secure Boot\xa0: elle contient déjà {0}, elle a donc déjà été préparée pour démarrer avec Secure Boot. Utilisez l'image telle qu'elle a été téléchargée.",
        'This image has its diagnostics on already: what is written from it has them on.': 'Cette image a déjà ses diagnostics activés\xa0: ce qui en est écrit les a activés.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': "Cette image de LibreELEC Hades n'a pas de diagnostics à activer\xa0: il en faut une plus récente. Rien n'a été écrit.",
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': "Ce LibreELEC Hades ne démarre pas avec Secure Boot, et une mise à jour ne l'active pas (il faudrait réécrire sa partition système). Écrivez l'image avec --secure-boot (cela efface le lecteur), ou utilisez le programme d'installation pour Windows. Rien n'a été modifié.",
        'This Linux system uses it ({0}).': "Ce système Linux l'utilise ({0}).",
        'This needs the rights of root to write to a drive: run it with sudo.': 'Il faut les droits de root pour écrire sur un lecteur\xa0: lancez la commande avec sudo.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': "Ce PC n'a pas pu apprendre à reconnaître le lecteur : quand il démarrera avec Secure Boot, il pourra poser une question sur l'ordinateur avant de continuer.",
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': "Ce PC n'a pas pris en compte la demande qui fait proposer la clé par l'écran bleu lui-même. Au premier démarrage, choisissez «\xa0Enroll key from disk\xa0», le disque de Hades, le fichier HADES-SB.CER, puis «\xa0Continue\xa0», «\xa0Yes\xa0» et «\xa0Reboot\xa0». Aucun code n'est demandé.",
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': "Ce PC connaît le lecteur : quand il démarrera avec Secure Boot, il prouvera que c'est bien ce lecteur, sans rien demander.",
        'This program is for Linux.': 'Ce programme est pour Linux.',
        'Unmounted {0}.': '{0} démonté.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Débranchez le lecteur et démarrez le PC dessus (le menu de démarrage du PC\xa0: F8, F11, F12 ou Échap, selon le fabricant). Au premier démarrage, le stockage prend la taille du lecteur.',
        'UPDATE': 'METTRE À JOUR',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Met à jour LibreELEC Hades sur un lecteur, en conservant ses réglages.',
        'Use {0}? (yes/no)': 'Utiliser {0}\xa0? (oui/non)',
        'VERSION': 'VERSION',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': "Ce que GitHub a fourni n'est PAS signé par LibreELEC Hades, et rien n'est téléchargé\xa0: {0}",
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': "Ce qu'il écrit dans le microprogramme de ce PC, une seule fois, à la fin : une demande d'environ 1 Ko pour que le programme de démarrage de Hades (shim) propose cette clé au prochain démarrage de Hades, et l'entrée de ce lecteur dans la liste des lecteurs Hades que ce PC démarre (HadesDrives), pour qu'il reconnaisse le lecteur à son premier démarrage. Rien d'autre : il ne modifie pas les listes Secure Boot du PC (db, KEK, PK, dbx), l'ordre de démarrage ni le démarrage d'un autre système, et rien de lui ne reste en cours d'exécution.",
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': "Ce qui a été relu ne correspond PAS à l'image\xa0: le lecteur est peut-être défaillant. Ne l'utilisez pas\xa0; écrivez-le de nouveau, ou utilisez un autre lecteur.",
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': "Ce qui a été relu sur le lecteur ne correspond PAS au fichier\xa0: le lecteur est peut-être défaillant. Rien n'a été conservé.",
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': "Quand il démarre avec Secure Boot, le programme de démarrage de Hades (il provient de Debian 13) met à jour, dans le microprogramme, une liste qui bloque d'anciens chargeurs de démarrage Linux présentant des failles connues (antérieurs à février 2025). Si ce PC a un autre Linux avec Secure Boot qui n'a pas été mis à jour depuis, mettez-le d'abord à jour. Windows n'est pas concerné.",
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': "Avec --secure-boot, la mise à jour a besoin de la preuve signée de sa version à côté d'elle (SHA256SUMS et sa signature, ou ce que « download » conserve avec elle) : LibreELEC Hades avec Secure Boot n'installe rien d'autre tout seul. Rien n'a été copié.",
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': "Avec les diagnostics activés\xa0: le fichier DIAG-ON.TXT, et la ligne de noyau des diagnostics telle que l'image l'a ({0} et {1} emplacements, 8 de chaque attendus)\xa0: le système l'active à partir du démarrage qui suit le premier.",
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Avec les diagnostics activés\xa0: le fichier DIAG-ON.TXT, et la ligne de noyau des diagnostics sur ses 8 entrées (initcall_debug=1 log_buf_len=1M), dès le tout premier démarrage.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': "Écrit une image sur un lecteur USB ou une carte mémoire (en l'effaçant)\xa0; --diagnostics\xa0: avec les diagnostics activés.",
        'Writing failed: {0}. The drive is left without a valid system.': "L'écriture a échoué\xa0: {0}. Le lecteur reste sans système valide.",
        'Writing. Do not unplug the drive until this says it is done.': "Écriture en cours. Ne débranchez pas le lecteur avant que ce message indique que c'est terminé.",
        'Writing: {0}% ({1} / {2})': 'Écriture\xa0: {0}\xa0% ({1} / {2})',
        'yes': 'oui',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Vos réglages et vos greffons sont conservés. Saisissez {0} pour copier la mise à jour sur le lecteur\xa0:',
        '{0} B': '{0} o',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0} ne peut pas être installé par-dessus le LibreELEC Hades du lecteur (il est trop ancien pour cela)\xa0: écrivez plutôt son image («\xa0write\xa0»\xa0: cela efface le lecteur).',
        '{0} cannot be mounted: {1}': '{0} ne peut pas être monté\xa0: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': "{0} ne peut pas être ouvert pour lui seul ({1})\xa0: quelque chose l'utilise encore. Rien n'a été écrit.",
        '{0} cannot be read as an image: {1}': '{0} ne peut pas être lu comme une image\xa0: {1}',
        '{0} cannot be read: {1}': '{0} ne peut pas être lu : {1}',
        '{0} cannot be unmounted: {1}': '{0} ne peut pas être démonté\xa0: {1}',
        '{0} cannot be updated. {1}': '{0} ne peut pas être mis à jour. {1}',
        '{0} cannot be written. {1}': '{0} ne peut pas être écrit. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': "{0} n'a pas pu être démonté\xa0: {1}. Démontez-le avant de débrancher le lecteur.",
        '{0} GB': '{0} Go',
        '{0} is a folder: remove it by hand.': '{0} est un dossier\xa0: supprimez-le à la main.',
        '{0} is mounted from it: unmount it first.': "{0} est monté depuis lui\xa0: démontez-le d'abord.",
        '{0} is not a folder that can be written.': "{0} n'est pas un dossier où l'on peut écrire.",
        '{0} is not a folder.': "{0} n'est pas un dossier.",
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': "{0} n'est pas un nom de fichier de mise à jour (lettres, chiffres, «\xa0.\xa0», «\xa0_\xa0» et «\xa0-\xa0», se terminant par .tar).",
        '{0} is not one of the releases offered.': '{0} ne fait pas partie des versions proposées.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': "{0} n'est pas la version la plus récente. Il n'est pas vérifié que revenir à elle conserve tout ce qu'une version plus récente a enregistré\xa0: les réglages que seule une version plus récente connaît peuvent être perdus ou ignorés.",
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': "La version {0} est plus ancienne que le LibreELEC Hades du lecteur\xa0: une version plus ancienne n'est pas installée depuis un fichier placé à la main. Pour revenir en arrière, utilisez Paramètres > LibreELEC > Mises à jour > Versions disponibles dans LibreELEC Hades, ou écrivez l'image de cette version («\xa0write\xa0»\xa0: cela efface le lecteur).",
        '{0} is there already and is not that file: move it away first.': "{0} existe déjà et n'est pas ce fichier\xa0: déplacez-le d'abord.",
        '{0} is there already, whole.': '{0} existe déjà, en entier.',
        '{0} MB': '{0} Mo',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': "{0} à côté de ce fichier n'est pas pris en compte\xa0: il est illisible, ou sa signature de LibreELEC Hades ne correspond pas.",
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} à côté de ce fichier est signé par une clé racine de LibreELEC Hades\xa0: les clés de sa politique {1} sont utilisées.',
        '{0} TB': '{0} To',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}\xa0: {1}',
    },
    'it': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(Una versione di LibreELEC Hades precedente alla 2.0 non legge questo elenco: prima lo chiede sullo schermo.)',
        '(the newest)': '(la più recente)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': "(Il sistema non ha ancora letto le nuove partizioni dell'unità ({0}): scollegala e ricollegala per vederle.)",
        '(update file only)': '(solo file di aggiornamento)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} versione ritirata da LibreELEC Hades non viene proposta.)', '({0} versioni ritirate da LibreELEC Hades non vengono proposte.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: una tra {0}, non {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': "--secure-boot: per un LibreELEC Hades che si avvia con Secure Boot: vengono verificati la sua chiave e il suo certificato, è richiesta la prova firmata dell'aggiornamento e questo PC impara a riconoscere l'unità. Non attiva Secure Boot: per farlo bisogna riscrivere la sua partizione di sistema, cosa che qui fa solo «write».",
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': "--secure-boot: si avvia con Secure Boot, con una chiave di questo PC creata qui e conservata solo nell'archivio dell'unità (serve il programma openssl).",
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Una versione ritirata da LibreELEC Hades: non viene scritta',
        'An update is the .tar file of a release.': 'Un aggiornamento è il file .tar di una versione.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'Richiesta a GitHub delle versioni di LibreELEC Hades...',
        'Cancelled.': 'Annullato.',
        'Cancelled. Nothing was copied.': 'Annullato. Non è stato copiato nulla.',
        'Cancelled. Nothing was written.': 'Annullato. Non è stato scritto nulla.',
        'Cancelled: give the path of the file.': 'Annullato: indica il percorso del file.',
        'Checking {0}...': 'Verifica di {0}...',
        'Checking: {0}% ({1} / {2})': 'Verifica: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Verifica un file con le firme che lo accompagnano.',
        'CONTINUE': 'CONTINUA',
        'Copying...': 'Copia in corso...',
        'DEVICE': 'DISPOSITIVO',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': "Fatto: {0} è nella cartella degli aggiornamenti dell'unità, scritto e riletto. Avvia LibreELEC Hades da essa: installa l'aggiornamento e si riavvia.",
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Fatto: {0} scritto e riletto, identico (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': "Fatto: {0}, con dimensione e SHA-256 uguali a quelli dell'elenco firmato.",
        'Downloading {0} ({1})...': 'Download di {0} ({1})...',
        'Downloading: {0}% ({1} / {2})': 'Download: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Scarica una versione da GitHub, verificata con la sua firma.',
        'Drives of this PC:': 'Unità di questo PC:',
        'Every release of the list has been withdrawn.': "Tutte le versioni dell'elenco sono state ritirate.",
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': "Tutto ciò che contiene andrà perso. Scrivi il nome dell'unità ({0}) per cancellarla e scrivere l'immagine:",
        'FILE': 'FILE',
        'FOLDER': 'CARTELLA',
        'GitHub could not be asked: {0}': 'Impossibile interrogare GitHub: {0}',
        'Give the file to check.': 'Indica il file da verificare.',
        'IMAGE': 'IMMAGINE',
        'It can be written.': 'Si può scrivere.',
        'It has no LibreELEC Hades.': 'Non contiene LibreELEC Hades.',
        'It holds {0}.': 'Contiene {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Installa {0} al prossimo avvio, da solo: il {1} firmato viene copiato accanto al file di aggiornamento e il sistema lo verifica.',
        'It is a boot area of a memory chip.': "È un'area di avvio di un chip di memoria.",
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': "È un disco interno del PC ({0}): per installare lì, usa il programma di installazione per Windows o la voce «Installer» di un'unità USB di LibreELEC Hades.",
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': "È un disco interno del PC: per installare lì, usa il programma di installazione per Windows o la voce «Installer» di un'unità USB di LibreELEC Hades.",
        'It is not an image of a disk (its size).': "Non è un'immagine di disco (la sua dimensione).",
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': "Non è un'immagine di disco con tabella delle partizioni GPT, come quelle di LibreELEC Hades.",
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Non viene copiato: LibreELEC Hades non installerebbe una versione ritirata.',
        'It is not used: what is signed next to it does not match it.': 'Non viene usato: ciò che è firmato accanto non corrisponde.',
        'It is not written: what is signed next to it does not match it.': 'Non viene scritto: ciò che è firmato accanto non corrisponde.',
        'It is read only.': 'È di sola lettura.',
        'It is too small ({0}; the image needs {1}).': "È troppo piccolo ({0}; l'immagine richiede {1}).",
        'Its partition table cannot be read.': 'La sua tabella delle partizioni non può essere letta.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades ha RITIRATO questa versione ({0}): la sua politica non permette più di installarla (molto probabilmente un problema di sicurezza). Usa una versione più recente.',
        'LibreELEC Hades installer for Linux {0}': 'Programma di installazione di LibreELEC Hades per Linux {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades al suo interno: la versione non può essere letta qui',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades al suo interno: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Poi: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Nessuna unità è utilizzabile. Collega la chiavetta USB o la scheda di memoria, attendi qualche secondo ed esegui di nuovo il comando.',
        'No image was found here: give its path, or download one first ("download").': 'Qui non è stata trovata nessuna immagine: indica il suo percorso, oppure scaricane prima una («download»).',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Non è ancora pubblicata nessuna politica delle chiavi radice: vengono usate le chiavi scritte in questo programma.',
        'No update file was found here: give its path, or download one first ("download").': 'Qui non è stato trovato nessun file di aggiornamento: indica il suo percorso, oppure scaricane prima uno («download»).',
        'Not offered: {0}': 'Non proposto: {0}',
        'Not written: {0}': 'Non scritto: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Nulla di firmato da LibreELEC Hades garantisce questo file.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Nulla di firmato che il sistema legga nomina questo file: al prossimo avvio LibreELEC Hades lo chiede sullo schermo prima di installarlo, e con Secure Boot non lo installa.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Non è stato copiato nulla: il sistema installerebbe uno di quelli al posto di questo.',
        'Number of the drive (Enter: cancel):': "Numero dell'unità (Invio: annulla):",
        'Number of the release (Enter: the newest):': 'Numero della versione (Invio: la più recente):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Continua solo se sai da dove viene (una tua compilazione, per esempio). Scrivi {0} per procedere:',
        'Only the keys written in this program are used.': 'Vengono usate solo le chiavi scritte in questo programma.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Politica {0} delle chiavi radice: {1} chiavi, soglia minima {2}, versioni ritirate: {3}.',
        'Reading: {0}% ({1} / {2})': 'Lettura: {0}% ({1} / {2})',
        'Releases (newest first):': 'Versioni (prima le più recenti):',
        'REMOVE': 'RIMUOVI',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'Secure Boot è disattivato su questo PC al momento: attivalo nel BIOS per avviare LibreELEC Hades con esso.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot richiede il programma openssl, che questo sistema non ha: installalo (il pacchetto openssl) ed esegui di nuovo questo comando, oppure scrivi senza --secure-boot. Non è stato scritto nulla.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: accetta la chiave al primo avvio',
        'Secure Boot: one step the first time': 'Secure Boot: un passaggio la prima volta',
        'serial {0}': 'serie {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS e SHA256SUMS.sig accanto a questo file non sono della stessa versione, oppure uno dei due è stato modificato. Metti accanto al file i due della sua versione (scaricali di nuovo, in una cartella a parte) e ripeti il comando.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'SHA256SUMS o SHA256SUMS.sig accanto a questo file non può essere letto.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig accanto a questo file non è una firma di LibreELEC Hades. Scarica di nuovo la versione.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig accanto a questo file non è stato creato con una chiave di LibreELEC Hades. Scarica di nuovo la versione.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Firmato da LibreELEC Hades: SHA256SUMS lo elenca come {0} (chiave {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Firmato da LibreELEC Hades: {0} lo nomina ({1}, {2}).',
        'Start with Secure Boot': 'Avvia con Secure Boot',
        'Stopped.': 'Interrotto.',
        'Stopped. The drive is left without a valid system: write it again.': "Interrotto. L'unità resta senza un sistema valido: scrivila di nuovo.",
        'Stopped. What came is kept: run the same download again to go on from there.': 'Interrotto. Ciò che è arrivato è conservato: esegui di nuovo lo stesso download per proseguire da lì.',
        'The channel has no release to offer.': 'Il canale non ha nessuna versione da proporre.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': "La diagnostica è attiva: LibreELEC Hades conserva ciò che trova nella cartella hades-diag, nella parte dell'unità chiamata LIBREELEC, e non invia nulla da nessuna parte. Per disattivarla, rinomina di nuovo il file DIAG-ON.TXT in DIAG-OFF.TXT lì.",
        'The download failed: {0}': 'Il download non è riuscito: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': "L'unità è cambiata durante la preparazione. Non è stato scritto nulla: ricomincia.",
        'The drive gives another size than before. Nothing was written.': "L'unità indica una dimensione diversa da prima. Non è stato scritto nulla.",
        'The drives of this PC, and which can be written.': 'Le unità di questo PC e quali si possono scrivere.',
        'The file changed while it was being copied. Nothing was left.': 'Il file è cambiato durante la copia. Non è stato conservato nulla.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'Il firmware di questo PC non ha il certificato Microsoft che usano i programmi di avvio di Linux («Microsoft 3rd Party UEFI CA»), quindi Hades non partirà con Secure Boot attivo. Nel BIOS cerca «Allow Microsoft 3rd Party UEFI CA» o simile e attivalo.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'La prima volta che Hades parte compare una schermata blu (è normale). Scegli «Enroll MOK», «Continue», «Yes», digita il codice di 4 cifre che questo programma di installazione ti mostra a lavoro finito e scegli «Reboot». Si fa una volta sola; poi Hades parte senza domande.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'La prima volta che Hades parte compare una schermata blu. Scegli «Enroll MOK», «Continue», «Yes», digita questo codice e scegli «Reboot». Viene chiesto una volta sola. Conserva il codice fino ad allora.',
        'The image does not fit on the drive.': "L'immagine non entra nell'unità.",
        'The image ended after {0} bytes, not {1}: it is not whole.': "L'immagine è terminata dopo {0} byte, non {1}: non è integra.",
        'The image is larger than it says, or than the drive.': "L'immagine è più grande di quanto dichiara, o dell'unità.",
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': "Il programma di installazione crea una chiave che appartiene solo a questo PC. Viene conservata nell'archivio Hades e in nessun altro posto.",
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Non è stato possibile creare la chiave di Secure Boot ({0}). Non è stato scritto nulla.',
        'The key slot of this image cannot be used ({0}).': 'Lo slot della chiave di questa immagine non può essere usato ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': "La chiave che questo LibreELEC Hades conserva non è quella del suo certificato ({0}). Non è stato modificato nulla. Aggiornalo dall'interno di LibreELEC Hades.",
        'The language of the texts (else that of the system).': 'La lingua dei testi (altrimenti quella del sistema).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': "Il LibreELEC Hades di questa unità ha un certificato di Secure Boot, ma la sua chiave non è più nel suo archivio e i suoi aggiornamenti non possono essere firmati. Scrivi l'immagine con --secure-boot (cancella l'unità), oppure usa il programma di installazione per Windows, che può creargli una nuova chiave. Non è stato modificato nulla.",
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': "L'elenco delle versioni NON è firmato da LibreELEC Hades e non viene scaricato nulla: {0}",
        'The log, {0}, says why.': 'Il motivo è nel registro {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'Il manifesto NON è firmato da LibreELEC Hades: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'Anche le altre copie di essi lì (come SHA256SUMS (1)) non sono di questo file.',
        'The signed SHA256SUMS next to this file does not list it.': 'Il SHA256SUMS firmato accanto a questo file non lo elenca.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'Il SHA256SUMS firmato accanto a questo file gli dà un altro checksum: è stato modificato. Scaricalo di nuovo.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': "L'archivio di LibreELEC Hades sull'unità ha {0} liberi e l'aggiornamento ne richiede {1} (il file, e lo spazio perché il sistema lo decomprima). Avvia LibreELEC Hades una volta su questa unità se non è mai partito (il primo avvio rende l'archivio grande quanto l'unità), oppure libera dello spazio al suo interno.",
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': "L'archivio di questo Hades non ha ancora il suo slot della chiave. Avvia Hades una volta con questa versione, spegnilo e torna ad aggiornare con Secure Boot. Non è stato modificato nulla.",
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': "L'archivio di questo Hades non è stato chiuso correttamente: avvia Hades, spegnilo e aggiorna di nuovo. Non è stato modificato nulla.",
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'Il sistema non mostra ancora le partizioni di LibreELEC Hades su questa unità: scollegala e ricollegala.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': "Accanto a questo file c'è un SHA256SUMS.sig, ma non un SHA256SUMS.",
        'There is no drive {0}.': "Non esiste l'unità {0}.",
        'There is no file {0}.': 'Non esiste il file {0}.',
        'There is no room for three more entries in the folders of the image.': "Non c'è spazio per altre tre voci nelle cartelle dell'immagine.",
        'There is no SHA256SUMS.sig next to this file.': "Accanto a questo file non c'è nessun SHA256SUMS.sig.",
        'There is not enough room in the system partition of the image for Secure Boot.': "Nella partizione di sistema dell'immagine non c'è abbastanza spazio per Secure Boot.",
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Questi altri aggiornamenti sono nella sua cartella degli aggiornamenti e il sistema ne installerebbe uno al posto di questo: {0}. Scrivi {1} per rimuoverli:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Questa unità verrà CANCELLATA, per intero, e lasciata solo per LibreELEC Hades:',
        'This image cannot start with Secure Boot.': 'Questa immagine non può avviarsi con Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Questa immagine non può avviarsi con Secure Boot: non contiene i programmi di cui Secure Boot ha bisogno (shimx64.efi e mmx64.efi, nella cartella /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': "Questa immagine non può avviarsi con Secure Boot: ha già {0}, quindi è già stata preparata in precedenza per avviarsi con Secure Boot. Usa l'immagine così come è stata scaricata.",
        'This image has its diagnostics on already: what is written from it has them on.': "Questa immagine ha già la diagnostica attiva: ciò che ne viene scritto ce l'ha attiva.",
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Questa immagine di LibreELEC Hades non ha una diagnostica da attivare: ne serve una più recente. Non è stato scritto nulla.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': "Questo LibreELEC Hades non si avvia con Secure Boot, e un aggiornamento non lo attiva (per farlo bisogna riscrivere la sua partizione di sistema). Scrivi l'immagine con --secure-boot (cancella l'unità), oppure usa il programma di installazione per Windows. Non è stato modificato nulla.",
        'This Linux system uses it ({0}).': 'Questo sistema Linux la usa ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': "Servono i diritti di root per scrivere su un'unità: eseguilo con sudo.",
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': "Non è stato possibile far riconoscere l'unità a questo PC: quando si avvierà con Secure Boot, potrebbe fare una domanda sul computer prima di proseguire.",
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Questo PC non ha accettato la richiesta che fa proporre la chiave dalla schermata blu da sola. Al primo avvio scegli «Enroll key from disk», il disco di Hades, il file HADES-SB.CER, poi «Continue», «Yes» e «Reboot». Non viene chiesto nessun codice.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': "Questo PC conosce l'unità: quando si avvierà con Secure Boot, dimostrerà di essere questa unità, senza chiedere nulla.",
        'This program is for Linux.': 'Questo programma è per Linux.',
        'Unmounted {0}.': '{0} smontato.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': "Scollega l'unità e avvia il PC da essa (il menu di avvio del PC: F8, F11, F12 o Esc, a seconda del produttore). Il primo avvio rende l'archivio grande quanto l'unità.",
        'UPDATE': 'AGGIORNA',
        'Updates LibreELEC Hades on a drive, keeping its settings.': "Aggiorna LibreELEC Hades su un'unità, conservandone le impostazioni.",
        'Use {0}? (yes/no)': 'Usare {0}? (sì/no)',
        'VERSION': 'VERSIONE',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Ciò che GitHub ha fornito NON è firmato da LibreELEC Hades e non viene scaricato nulla: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': "Ciò che scrive nel firmware di questo PC, una volta, quando finisce: una richiesta di circa 1 KB perché il programma di avvio di Hades (shim) proponga quella chiave al prossimo avvio di Hades, e la voce di questa unità nell'elenco delle unità di Hades che questo PC avvia (HadesDrives), perché riconosca l'unità al suo primo avvio. Nient'altro: non modifica gli elenchi di Secure Boot del PC (db, KEK, PK, dbx), l'ordine di avvio né l'avvio di un altro sistema, e nulla di esso resta in esecuzione.",
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': "Ciò che è stato riletto NON corrisponde all'immagine: l'unità potrebbe essere in avaria. Non usarla; scrivila di nuovo, oppure usa un'altra unità.",
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': "Ciò che è stato riletto dall'unità NON corrisponde al file: l'unità potrebbe essere in avaria. Non è stato conservato nulla.",
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Quando parte con Secure Boot, il programma di avvio di Hades (proviene da Debian 13) aggiorna, nel firmware, un elenco che blocca i vecchi boot loader di Linux con difetti noti (precedenti a febbraio 2025). Se questo PC ha un altro Linux con Secure Boot che non è stato aggiornato da allora, aggiornalo prima. Windows non è interessato.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': "Con --secure-boot l'aggiornamento ha bisogno accanto a sé della prova firmata della sua versione (SHA256SUMS e la sua firma, o ciò che «download» conserva con esso): LibreELEC Hades con Secure Boot non installa nient'altro da solo. Non è stato copiato nulla.",
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': "Con la diagnostica attiva: il file DIAG-ON.TXT e la riga del kernel della diagnostica come l'ha l'immagine ({0} e {1} posizioni, 8 di ciascuna previste): il sistema la attiva dall'avvio successivo al primo.",
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Con la diagnostica attiva: il file DIAG-ON.TXT e la riga del kernel della diagnostica sulle sue 8 voci (initcall_debug=1 log_buf_len=1M), fin dal primissimo avvio.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': "Scrive un'immagine su un'unità USB o una scheda di memoria (la cancella); --diagnostics: con la diagnostica attiva.",
        'Writing failed: {0}. The drive is left without a valid system.': "Scrittura non riuscita: {0}. L'unità resta senza un sistema valido.",
        'Writing. Do not unplug the drive until this says it is done.': "Scrittura in corso. Non scollegare l'unità finché non dice che è finita.",
        'Writing: {0}% ({1} / {2})': 'Scrittura: {0}% ({1} / {2})',
        'yes': 'sì',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': "Le tue impostazioni e i tuoi add-on vengono conservati. Scrivi {0} per copiare l'aggiornamento sull'unità:",
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': "{0} non può essere installato sopra il LibreELEC Hades dell'unità (è troppo vecchio): scrivi invece la sua immagine («write»: cancella l'unità).",
        '{0} cannot be mounted: {1}': '{0} non può essere montato: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} non può essere aperto per sé solo ({1}): qualcosa lo usa ancora. Non è stato scritto nulla.',
        '{0} cannot be read as an image: {1}': '{0} non può essere letto come immagine: {1}',
        '{0} cannot be read: {1}': 'Impossibile leggere {0}: {1}',
        '{0} cannot be unmounted: {1}': '{0} non può essere smontato: {1}',
        '{0} cannot be updated. {1}': '{0} non può essere aggiornato. {1}',
        '{0} cannot be written. {1}': '{0} non può essere scritto. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': "Non è stato possibile smontare {0}: {1}. Smontalo prima di scollegare l'unità.",
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} è una cartella: rimuovila a mano.',
        '{0} is mounted from it: unmount it first.': '{0} è montato da esso: smontalo prima.',
        '{0} is not a folder that can be written.': '{0} non è una cartella in cui si può scrivere.',
        '{0} is not a folder.': '{0} non è una cartella.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} non è un nome valido di file di aggiornamento (lettere, cifre, «.», «_» e «-», che termina in .tar).',
        '{0} is not one of the releases offered.': '{0} non è una delle versioni proposte.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} non è la versione più recente. Non è verificato che tornare ad essa conservi tutto ciò che una versione più recente ha salvato: le impostazioni che solo una versione più recente conosce possono andare perse o essere ignorate.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': "La versione {0} è più vecchia del LibreELEC Hades sull'unità: una versione più vecchia non viene installata da un file messo a mano. Per tornare indietro, usa Impostazioni > LibreELEC > Aggiornamenti > Versioni disponibili in LibreELEC Hades, oppure scrivi l'immagine di quella versione («write»: cancella l'unità).",
        '{0} is there already and is not that file: move it away first.': "{0} c'è già e non è quel file: spostalo prima.",
        '{0} is there already, whole.': "{0} c'è già, per intero.",
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0} accanto a questo file non viene preso in considerazione: non può essere letto, oppure la sua firma di LibreELEC Hades non corrisponde.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} accanto a questo file è firmato da una chiave radice di LibreELEC Hades: vengono usate le chiavi della sua politica {1}.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'pt_br': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(Um LibreELEC Hades anterior à versão 2.0 não lê essa lista: ele pergunta primeiro na tela.)',
        '(the newest)': '(a mais recente)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(O sistema ainda não leu as novas partições da unidade ({0}): desconecte-a e conecte-a de novo para vê-las.)',
        '(update file only)': '(somente arquivo de atualização)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} versão retirada pelo LibreELEC Hades não é oferecida.)', '({0} versões retiradas pelo LibreELEC Hades não são oferecidas.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: um entre {0}, não {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: para um LibreELEC Hades que inicia com o Secure Boot: a chave e o certificado dele são verificados, a prova assinada da atualização é exigida e este PC passa a conhecer a unidade. Isso não ativa o Secure Boot: para isso é preciso gravar de novo a partição do sistema dele, o que aqui só o "write" faz.',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: ele inicia com o Secure Boot, com uma chave deste PC que é criada aqui e guardada só no armazenamento da unidade (é preciso o programa openssl).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Uma versão retirada pelo LibreELEC Hades: ela não é gravada',
        'An update is the .tar file of a release.': 'Uma atualização é o arquivo .tar de uma versão.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'Consultando o GitHub sobre as versões do LibreELEC Hades...',
        'Cancelled.': 'Cancelado.',
        'Cancelled. Nothing was copied.': 'Cancelado. Nada foi copiado.',
        'Cancelled. Nothing was written.': 'Cancelado. Nada foi gravado.',
        'Cancelled: give the path of the file.': 'Cancelado: informe o caminho do arquivo.',
        'Checking {0}...': 'Verificando {0}...',
        'Checking: {0}% ({1} / {2})': 'Verificação: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Verifica um arquivo com as assinaturas ao lado dele.',
        'CONTINUE': 'CONTINUAR',
        'Copying...': 'Copiando...',
        'DEVICE': 'DISPOSITIVO',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Concluído: {0} está na pasta de atualizações da unidade, gravado e relido. Inicie o LibreELEC Hades por ela: ele instala a atualização e reinicia.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Concluído: {0} gravado e relido, idêntico (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Concluído: {0}, com tamanho e SHA-256 iguais aos da lista assinada.',
        'Downloading {0} ({1})...': 'Baixando {0} ({1})...',
        'Downloading: {0}% ({1} / {2})': 'Baixando: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Baixa uma versão do GitHub, verificada com a assinatura dela.',
        'Drives of this PC:': 'Unidades deste PC:',
        'Every release of the list has been withdrawn.': 'Todas as versões da lista foram retiradas.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Tudo o que há nela será perdido. Digite o nome da unidade ({0}) para apagá-la e gravar a imagem:',
        'FILE': 'ARQUIVO',
        'FOLDER': 'PASTA',
        'GitHub could not be asked: {0}': 'Não foi possível consultar o GitHub: {0}',
        'Give the file to check.': 'Informe o arquivo a verificar.',
        'IMAGE': 'IMAGEM',
        'It can be written.': 'Pode ser gravada.',
        'It has no LibreELEC Hades.': 'Não tem o LibreELEC Hades.',
        'It holds {0}.': 'Contém {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Ele instala {0} na próxima inicialização, sozinho: o {1} assinado é copiado ao lado do arquivo de atualização, e o sistema o verifica.',
        'It is a boot area of a memory chip.': 'É uma área de inicialização de um chip de memória.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'É um disco interno do PC ({0}): para instalar nele, use o instalador para Windows ou a entrada "Installer" de uma unidade USB do LibreELEC Hades.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'É um disco interno do PC: para instalar nele, use o instalador para Windows ou a entrada "Installer" de uma unidade USB do LibreELEC Hades.',
        'It is not an image of a disk (its size).': 'Não é uma imagem de disco (o tamanho dela).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'Não é uma imagem de disco com tabela de partições GPT, como as do LibreELEC Hades.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Não é copiado: o LibreELEC Hades não instalaria uma versão que foi retirada.',
        'It is not used: what is signed next to it does not match it.': 'Não é usado: o que está assinado ao lado dele não corresponde.',
        'It is not written: what is signed next to it does not match it.': 'Não é gravado: o que está assinado ao lado dele não corresponde.',
        'It is read only.': 'É somente leitura.',
        'It is too small ({0}; the image needs {1}).': 'É pequeno demais ({0}; a imagem precisa de {1}).',
        'Its partition table cannot be read.': 'A tabela de partições dele não pode ser lida.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'O LibreELEC Hades RETIROU esta versão ({0}): a política dele não permite mais instalá-la (provavelmente um problema de segurança). Use uma mais recente.',
        'LibreELEC Hades installer for Linux {0}': 'Instalador do LibreELEC Hades para Linux {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades nela: a versão não pode ser lida aqui',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades nela: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Em seguida: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Nenhuma unidade pode ser usada. Conecte o pendrive USB ou o cartão de memória, aguarde alguns segundos e execute isto de novo.',
        'No image was found here: give its path, or download one first ("download").': 'Nenhuma imagem foi encontrada aqui: informe o caminho dela ou baixe uma primeiro ("download").',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Ainda não há uma política das chaves raiz publicada: são usadas as chaves escritas neste programa.',
        'No update file was found here: give its path, or download one first ("download").': 'Nenhum arquivo de atualização foi encontrado aqui: informe o caminho dele ou baixe um primeiro ("download").',
        'Not offered: {0}': 'Não oferecido: {0}',
        'Not written: {0}': 'Não gravado: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Nada assinado pelo LibreELEC Hades garante este arquivo.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Nada assinado que o sistema leia cita este arquivo: na próxima inicialização, o LibreELEC Hades pergunta na tela antes de instalá-lo e, com o Secure Boot, não o instala.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Nada foi copiado: o sistema instalaria um desses no lugar deste.',
        'Number of the drive (Enter: cancel):': 'Número da unidade (Enter: cancelar):',
        'Number of the release (Enter: the newest):': 'Número da versão (Enter: a mais recente):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Só continue se souber de onde ele vem (uma compilação sua, por exemplo). Digite {0} para prosseguir:',
        'Only the keys written in this program are used.': 'São usadas apenas as chaves escritas neste programa.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Política {0} das chaves raiz: {1} chaves, piso {2}, versões retiradas: {3}.',
        'Reading: {0}% ({1} / {2})': 'Leitura: {0}% ({1} / {2})',
        'Releases (newest first):': 'Versões (a mais recente primeiro):',
        'REMOVE': 'REMOVER',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'O Secure Boot está desativado neste PC agora: ative-o no BIOS para iniciar o LibreELEC Hades com ele.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'O Secure Boot precisa do programa openssl, que este sistema não tem: instale-o (o pacote openssl) e execute isto de novo, ou grave sem --secure-boot. Nada foi gravado.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: aceite a chave na primeira inicialização',
        'Secure Boot: one step the first time': 'Secure Boot: uma etapa na primeira vez',
        'serial {0}': 'série {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS e SHA256SUMS.sig ao lado deste arquivo não são da mesma versão, ou um deles foi alterado. Coloque os dois da versão deste arquivo ao lado dele (baixe-os de novo, em uma pasta só deles) e execute o comando de novo.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'SHA256SUMS ou SHA256SUMS.sig ao lado deste arquivo não pode ser lido.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig ao lado deste arquivo não é uma assinatura do LibreELEC Hades. Baixe a versão de novo.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig ao lado deste arquivo não foi feito com uma chave do LibreELEC Hades. Baixe a versão de novo.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Assinado pelo LibreELEC Hades: o SHA256SUMS a lista como {0} (chave {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Assinado pelo LibreELEC Hades: {0} a cita ({1}, {2}).',
        'Start with Secure Boot': 'Iniciar com Secure Boot',
        'Stopped.': 'Interrompido.',
        'Stopped. The drive is left without a valid system: write it again.': 'Interrompido. A unidade ficou sem um sistema válido: grave-a de novo.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Interrompido. O que chegou foi mantido: execute o mesmo download de novo para continuar daí.',
        'The channel has no release to offer.': 'O canal não tem nenhuma versão para oferecer.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'O diagnóstico está ativado: o LibreELEC Hades guarda o que encontra na pasta hades-diag, na parte da unidade chamada LIBREELEC, e não envia nada a lugar nenhum. Para desativá-lo, renomeie de novo o arquivo DIAG-ON.TXT para DIAG-OFF.TXT lá.',
        'The download failed: {0}': 'O download falhou: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'A unidade mudou enquanto era preparada. Nada foi gravado: comece de novo.',
        'The drive gives another size than before. Nothing was written.': 'A unidade informa um tamanho diferente do de antes. Nada foi gravado.',
        'The drives of this PC, and which can be written.': 'As unidades deste PC e quais podem ser gravadas.',
        'The file changed while it was being copied. Nothing was left.': 'O arquivo mudou enquanto era copiado. Nada foi mantido.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'O firmware deste PC não tem o certificado da Microsoft que os programas de inicialização do Linux usam ("Microsoft 3rd Party UEFI CA"), então o Hades não vai iniciar com o Secure Boot ativado. Na BIOS, procure "Allow Microsoft 3rd Party UEFI CA" ou algo parecido e ative.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Na primeira vez que o Hades inicia, aparece uma tela azul (é normal). Escolha "Enroll MOK", "Continue", "Yes", digite o código de 4 dígitos que este instalador mostra ao terminar e escolha "Reboot". Isso é feito uma vez; depois o Hades inicia sem perguntas.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Na primeira vez que o Hades inicia, aparece uma tela azul. Escolha "Enroll MOK", "Continue", "Yes", digite este código e escolha "Reboot". Isso só é pedido uma vez. Guarde o código até lá.',
        'The image does not fit on the drive.': 'A imagem não cabe na unidade.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'A imagem terminou após {0} bytes, não {1}: não está inteira.',
        'The image is larger than it says, or than the drive.': 'A imagem é maior do que diz ser, ou do que a unidade.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'O instalador cria uma chave que pertence só a este PC. Ela fica no armazenamento do Hades e em mais nenhum lugar.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Não foi possível criar a chave do Secure Boot ({0}). Nada foi gravado.',
        'The key slot of this image cannot be used ({0}).': 'O espaço da chave desta imagem não pode ser usado ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'A chave que este LibreELEC Hades guarda não é a do certificado dele ({0}). Nada foi alterado. Atualize-o de dentro do LibreELEC Hades.',
        'The language of the texts (else that of the system).': 'O idioma dos textos (senão, o do sistema).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'O LibreELEC Hades desta unidade tem um certificado do Secure Boot, mas a chave dele não está mais no armazenamento, e as atualizações dele não podem ser assinadas. Grave a imagem com --secure-boot (isso apaga a unidade) ou use o instalador para Windows, que pode criar uma chave nova para ele. Nada foi alterado.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'A lista de versões NÃO está assinada pelo LibreELEC Hades, e nada é baixado: {0}',
        'The log, {0}, says why.': 'O motivo está no registro {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'O manifesto NÃO está assinado pelo LibreELEC Hades: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'As outras cópias deles lá (como SHA256SUMS (1)) também não são deste arquivo.',
        'The signed SHA256SUMS next to this file does not list it.': 'O SHA256SUMS assinado ao lado deste arquivo não o inclui.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'O SHA256SUMS assinado ao lado deste arquivo informa outra soma de verificação para ele: ele foi alterado. Baixe-o de novo.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'O armazenamento do LibreELEC Hades na unidade tem {0} livres, e a atualização precisa de {1} (o arquivo e espaço para o sistema descompactá-lo). Inicie o LibreELEC Hades uma vez nesta unidade se ele nunca iniciou (a primeira inicialização deixa o armazenamento do tamanho da unidade), ou libere espaço nele.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'O armazenamento deste Hades ainda não tem o espaço da chave. Inicie o Hades uma vez com esta versão, desligue-o e volte para atualizar com o Secure Boot. Nada foi alterado.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'O armazenamento deste Hades não foi desligado corretamente: inicie o Hades, desligue-o e atualize de novo. Nada foi alterado.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'O sistema ainda não mostra as partições do LibreELEC Hades nesta unidade: desconecte-a e conecte-a de novo.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Há um SHA256SUMS.sig ao lado deste arquivo, mas não há SHA256SUMS.',
        'There is no drive {0}.': 'Não existe a unidade {0}.',
        'There is no file {0}.': 'Não existe o arquivo {0}.',
        'There is no room for three more entries in the folders of the image.': 'Não há espaço para mais três entradas nas pastas da imagem.',
        'There is no SHA256SUMS.sig next to this file.': 'Não há SHA256SUMS.sig ao lado deste arquivo.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'Não há espaço suficiente na partição de sistema da imagem para o Secure Boot.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Estas outras atualizações estão na pasta de atualizações dele, e o sistema instalaria uma delas no lugar desta: {0}. Digite {1} para removê-las:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Esta unidade será APAGADA, inteira, e ficará só para o LibreELEC Hades:',
        'This image cannot start with Secure Boot.': 'Esta imagem não pode iniciar com o Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Esta imagem não pode iniciar com o Secure Boot: ela não traz os programas de que o Secure Boot precisa (shimx64.efi e mmx64.efi, na pasta /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Esta imagem não pode iniciar com o Secure Boot: ela já tem {0}, então já foi preparada antes para iniciar com o Secure Boot. Use a imagem como ela foi baixada.',
        'This image has its diagnostics on already: what is written from it has them on.': 'Esta imagem já tem o diagnóstico ativado: o que for gravado a partir dela também o terá.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Esta imagem do LibreELEC Hades não tem diagnóstico para ativar: é preciso uma mais recente. Nada foi gravado.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Este LibreELEC Hades não inicia com o Secure Boot, e uma atualização não o ativa (para isso é preciso gravar de novo a partição do sistema dele). Grave a imagem com --secure-boot (isso apaga a unidade) ou use o instalador para Windows. Nada foi alterado.',
        'This Linux system uses it ({0}).': 'Este sistema Linux a usa ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Isto precisa dos direitos de root para gravar em uma unidade: execute com sudo.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'Não foi possível apresentar a unidade a este PC: quando ela iniciar com o Secure Boot, talvez faça uma pergunta no computador antes de continuar.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Este PC não aceitou a solicitação que faz a tela azul oferecer a chave sozinha. Na primeira inicialização, escolha "Enroll key from disk", o disco do Hades, o arquivo HADES-SB.CER, depois "Continue", "Yes" e "Reboot". Nenhum código é pedido.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Este PC conhece a unidade: quando ela iniciar com o Secure Boot, vai provar que é esta unidade, sem perguntar nada.',
        'This program is for Linux.': 'Este programa é para Linux.',
        'Unmounted {0}.': '{0} desmontado.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Desconecte a unidade e inicie o PC por ela (o menu de inicialização do PC: F8, F11, F12 ou Esc, conforme o fabricante). A primeira inicialização deixa o armazenamento do tamanho da unidade.',
        'UPDATE': 'ATUALIZAR',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Atualiza o LibreELEC Hades em uma unidade, mantendo as configurações dele.',
        'Use {0}? (yes/no)': 'Usar {0}? (sim/não)',
        'VERSION': 'VERSÃO',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'O que o GitHub entregou NÃO está assinado pelo LibreELEC Hades, e nada é baixado: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': 'O que ele grava no firmware deste PC, uma vez, ao terminar: uma solicitação de cerca de 1 KB para o programa de inicialização do Hades (shim) oferecer essa chave na próxima inicialização do Hades, e a entrada desta unidade na lista das unidades do Hades que este PC inicia (HadesDrives), para que ele reconheça a unidade na primeira inicialização. Nada mais: ele não altera as listas do Secure Boot do PC (db, KEK, PK, dbx), a ordem de inicialização nem a inicialização de outro sistema, e nada dele continua em execução.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'O que foi relido NÃO confere com a imagem: a unidade pode estar falhando. Não a use; grave-a de novo ou use outra unidade.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'O que foi relido da unidade NÃO confere com o arquivo: a unidade pode estar falhando. Nada foi mantido.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Quando inicia com o Secure Boot, o programa de inicialização do Hades (vem do Debian 13) atualiza, no firmware, uma lista que bloqueia gerenciadores de inicialização antigos do Linux com falhas conhecidas (anteriores a fevereiro de 2025). Se este PC tem outro Linux com Secure Boot que não é atualizado desde então, atualize-o antes. O Windows não é afetado.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': 'Com --secure-boot, a atualização precisa ter ao lado a prova assinada da versão dela (SHA256SUMS e a assinatura, ou o que o "download" guarda com ela): o LibreELEC Hades com o Secure Boot não instala mais nada sozinho. Nada foi copiado.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'Com o diagnóstico ativado: o arquivo DIAG-ON.TXT e a linha do kernel do diagnóstico como a imagem a tem ({0} e {1} lugares, eram esperados 8 de cada): o sistema a ativa a partir da inicialização seguinte à primeira.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Com o diagnóstico ativado: o arquivo DIAG-ON.TXT e a linha do kernel do diagnóstico nas 8 entradas dela (initcall_debug=1 log_buf_len=1M), desde a primeiríssima inicialização.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Grava uma imagem em uma unidade USB ou em um cartão de memória (apagando-o); --diagnostics: com o diagnóstico ativado.',
        'Writing failed: {0}. The drive is left without a valid system.': 'Falha na gravação: {0}. A unidade ficou sem um sistema válido.',
        'Writing. Do not unplug the drive until this says it is done.': 'Gravando. Não desconecte a unidade até isto dizer que terminou.',
        'Writing: {0}% ({1} / {2})': 'Gravação: {0}% ({1} / {2})',
        'yes': 'sim',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Suas configurações e add-ons são mantidos. Digite {0} para copiar a atualização para a unidade:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': 'A versão {0} não pode ser instalada sobre o LibreELEC Hades da unidade (ela é antiga demais para isso): grave a imagem dela em vez disso ("write": apaga a unidade).',
        '{0} cannot be mounted: {1}': '{0} não pode ser montado: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} não pode ser aberto só para si ({1}): algo ainda o usa. Nada foi gravado.',
        '{0} cannot be read as an image: {1}': '{0} não pode ser lido como imagem: {1}',
        '{0} cannot be read: {1}': 'Não é possível ler {0}: {1}',
        '{0} cannot be unmounted: {1}': '{0} não pode ser desmontado: {1}',
        '{0} cannot be updated. {1}': '{0} não pode ser atualizado. {1}',
        '{0} cannot be written. {1}': '{0} não pode ser gravado. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0} não pôde ser desmontado: {1}. Desmonte-o antes de desconectar a unidade.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} é uma pasta: remova-a manualmente.',
        '{0} is mounted from it: unmount it first.': '{0} está montado a partir dela: desmonte-o antes.',
        '{0} is not a folder that can be written.': '{0} não é uma pasta em que se possa gravar.',
        '{0} is not a folder.': '{0} não é uma pasta.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} não é um nome de arquivo de atualização (letras, dígitos, ".", "_" e "-", terminando em .tar).',
        '{0} is not one of the releases offered.': '{0} não é uma das versões oferecidas.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} não é a versão mais recente. Não está verificado que voltar a ela mantenha tudo o que uma versão mais nova salvou: configurações que só uma versão mais nova conhece podem ser perdidas ou ignoradas.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': 'A versão {0} é mais antiga que o LibreELEC Hades da unidade: uma versão mais antiga não é instalada a partir de um arquivo colocado à mão. Para voltar, use Ajustes > LibreELEC > Atualizações > Versões Disponíveis no LibreELEC Hades, ou grave a imagem dessa versão ("write": apaga a unidade).',
        '{0} is there already and is not that file: move it away first.': '{0} já está lá e não é esse arquivo: mova-o antes.',
        '{0} is there already, whole.': '{0} já está lá, inteiro.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0} ao lado deste arquivo não é levado em conta: não pode ser lido, ou sua assinatura do LibreELEC Hades não confere.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} ao lado deste arquivo está assinado por uma chave raiz do LibreELEC Hades: são usadas as chaves da sua política {1}.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'pt_pt': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(Um LibreELEC Hades anterior à versão 2.0 não lê esta lista: pergunta primeiro no ecrã.)',
        '(the newest)': '(a mais recente)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(O sistema ainda não leu as novas partições da unidade ({0}): retire-a e ligue-a de novo para as ver.)',
        '(update file only)': '(apenas ficheiro de atualização)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} versão retirada pelo LibreELEC Hades não é oferecida.)', '({0} versões retiradas pelo LibreELEC Hades não são oferecidas.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: um de {0}, não {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: para um LibreELEC Hades que arranca com o Secure Boot: a chave e o certificado dele são verificados, a prova assinada da atualização é exigida e este PC fica a conhecer a unidade. Não ativa o Secure Boot: para isso é preciso voltar a gravar a partição do sistema dele, e aqui só o "write" o faz.',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: arranca com o Secure Boot, com uma chave deste PC que é criada aqui e guardada só no armazenamento da unidade (é preciso o programa openssl).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Uma versão retirada pelo LibreELEC Hades: não é gravada',
        'An update is the .tar file of a release.': 'Uma atualização é o ficheiro .tar de uma versão.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'A consultar o GitHub sobre as versões do LibreELEC Hades...',
        'Cancelled.': 'Cancelado.',
        'Cancelled. Nothing was copied.': 'Cancelado. Não foi copiado nada.',
        'Cancelled. Nothing was written.': 'Cancelado. Não foi gravado nada.',
        'Cancelled: give the path of the file.': 'Cancelado: indique o caminho do ficheiro.',
        'Checking {0}...': 'A verificar {0}...',
        'Checking: {0}% ({1} / {2})': 'Verificação: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Verifica um ficheiro com as assinaturas que estão junto dele.',
        'CONTINUE': 'CONTINUAR',
        'Copying...': 'A copiar...',
        'DEVICE': 'DISPOSITIVO',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Concluído: {0} está na pasta de atualizações da unidade, gravado e relido. Inicie o LibreELEC Hades a partir dela: instala a atualização e reinicia.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Concluído: {0} gravado e relido, idêntico (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Concluído: {0}, com o tamanho e o SHA-256 da lista assinada.',
        'Downloading {0} ({1})...': 'A transferir {0} ({1})...',
        'Downloading: {0}% ({1} / {2})': 'A transferir: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Transfere uma versão do GitHub, verificada com a respetiva assinatura.',
        'Drives of this PC:': 'Unidades deste PC:',
        'Every release of the list has been withdrawn.': 'Todas as versões da lista foram retiradas.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Tudo o que ela contém será perdido. Escreva o nome da unidade ({0}) para a apagar e gravar a imagem:',
        'FILE': 'FICHEIRO',
        'FOLDER': 'PASTA',
        'GitHub could not be asked: {0}': 'Não foi possível consultar o GitHub: {0}',
        'Give the file to check.': 'Indique o ficheiro a verificar.',
        'IMAGE': 'IMAGEM',
        'It can be written.': 'Pode ser gravada.',
        'It has no LibreELEC Hades.': 'Não tem o LibreELEC Hades.',
        'It holds {0}.': 'Contém {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Instala {0} no próximo arranque, sozinho: o {1} assinado é copiado para junto do ficheiro de atualização, e o sistema verifica-o.',
        'It is a boot area of a memory chip.': 'É uma área de arranque de um chip de memória.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'É um disco interno do PC ({0}): para instalar nele, use o instalador para Windows ou a entrada "Installer" de uma unidade USB do LibreELEC Hades.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'É um disco interno do PC: para instalar nele, use o instalador para Windows ou a entrada "Installer" de uma unidade USB do LibreELEC Hades.',
        'It is not an image of a disk (its size).': 'Não é uma imagem de disco (o tamanho).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'Não é uma imagem de disco com tabela de partições GPT, como as do LibreELEC Hades.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Não é copiado: o LibreELEC Hades não instalaria uma versão que foi retirada.',
        'It is not used: what is signed next to it does not match it.': 'Não é utilizado: o que está assinado junto dele não corresponde.',
        'It is not written: what is signed next to it does not match it.': 'Não é gravado: o que está assinado junto dele não corresponde.',
        'It is read only.': 'É só de leitura.',
        'It is too small ({0}; the image needs {1}).': 'É demasiado pequeno ({0}; a imagem precisa de {1}).',
        'Its partition table cannot be read.': 'A sua tabela de partições não pode ser lida.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'O LibreELEC Hades RETIROU esta versão ({0}): a sua política já não permite instalá-la (provavelmente um problema de segurança). Use uma mais recente.',
        'LibreELEC Hades installer for Linux {0}': 'Instalador do LibreELEC Hades para Linux {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades nela: a versão não pode ser lida aqui',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades nela: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'A seguir: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Nenhuma unidade pode ser usada. Ligue a pen USB ou o cartão de memória, aguarde alguns segundos e execute isto de novo.',
        'No image was found here: give its path, or download one first ("download").': 'Não foi encontrada aqui nenhuma imagem: indique o caminho dela ou transfira uma primeiro ("download").',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Ainda não há nenhuma política das chaves de raiz publicada: são usadas as chaves escritas neste programa.',
        'No update file was found here: give its path, or download one first ("download").': 'Não foi encontrado aqui nenhum ficheiro de atualização: indique o caminho dele ou transfira um primeiro ("download").',
        'Not offered: {0}': 'Não oferecido: {0}',
        'Not written: {0}': 'Não gravado: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Nada assinado pelo LibreELEC Hades garante este ficheiro.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Nada assinado que o sistema leia refere este ficheiro: no próximo arranque, o LibreELEC Hades pergunta no ecrã antes de o instalar e, com o Secure Boot, não o instala.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Não foi copiado nada: o sistema instalaria uma dessas em vez desta.',
        'Number of the drive (Enter: cancel):': 'Número da unidade (Enter: cancelar):',
        'Number of the release (Enter: the newest):': 'Número da versão (Enter: a mais recente):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Só continue se souber de onde vem (uma compilação sua, por exemplo). Escreva {0} para prosseguir:',
        'Only the keys written in this program are used.': 'São usadas apenas as chaves escritas neste programa.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Política {0} das chaves de raiz: {1} chaves, mínimo {2}, versões retiradas: {3}.',
        'Reading: {0}% ({1} / {2})': 'Leitura: {0}% ({1} / {2})',
        'Releases (newest first):': 'Versões (as mais recentes primeiro):',
        'REMOVE': 'REMOVER',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'O Secure Boot está desativado neste PC neste momento: ative-o na BIOS para arrancar o LibreELEC Hades com ele.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'O Secure Boot precisa do programa openssl, que este sistema não tem: instale-o (o pacote openssl) e volte a executar isto, ou grave sem --secure-boot. Não foi gravado nada.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: aceite a chave no primeiro arranque',
        'Secure Boot: one step the first time': 'Secure Boot: um passo na primeira vez',
        'serial {0}': 'série {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS e SHA256SUMS.sig junto deste ficheiro não são da mesma versão, ou um deles foi alterado. Coloque os dois da versão deste ficheiro junto dele (transfira-os de novo, para uma pasta só deles) e execute o comando de novo.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'SHA256SUMS ou SHA256SUMS.sig junto deste ficheiro não pode ser lido.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig junto deste ficheiro não é uma assinatura do LibreELEC Hades. Transfira a versão de novo.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig junto deste ficheiro não foi feito com uma chave do LibreELEC Hades. Transfira a versão de novo.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Assinado pelo LibreELEC Hades: o SHA256SUMS lista-a como {0} (chave {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Assinado pelo LibreELEC Hades: {0} refere-a ({1}, {2}).',
        'Start with Secure Boot': 'Arrancar com Secure Boot',
        'Stopped.': 'Interrompido.',
        'Stopped. The drive is left without a valid system: write it again.': 'Interrompido. A unidade ficou sem um sistema válido: grave-a de novo.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Interrompido. O que chegou foi mantido: execute a mesma transferência de novo para continuar daí.',
        'The channel has no release to offer.': 'O canal não tem nenhuma versão para oferecer.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'Os diagnósticos estão ativados: o LibreELEC Hades guarda o que encontra na pasta hades-diag, na parte da unidade chamada LIBREELEC, e não envia nada para lado nenhum. Para os desativar, volte a dar ao ficheiro DIAG-ON.TXT o nome DIAG-OFF.TXT, lá.',
        'The download failed: {0}': 'A transferência falhou: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'A unidade mudou enquanto era preparada. Não foi gravado nada: comece de novo.',
        'The drive gives another size than before. Nothing was written.': 'A unidade indica um tamanho diferente do de antes. Não foi gravado nada.',
        'The drives of this PC, and which can be written.': 'As unidades deste PC e quais se podem gravar.',
        'The file changed while it was being copied. Nothing was left.': 'O ficheiro mudou enquanto era copiado. Não ficou nada.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'O firmware deste PC não tem o certificado da Microsoft que os programas de arranque do Linux usam ("Microsoft 3rd Party UEFI CA"), pelo que o Hades não arranca com o Secure Boot ativado. Na BIOS, procure "Allow Microsoft 3rd Party UEFI CA" ou algo semelhante e ative-o.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Na primeira vez que o Hades arranca, aparece um ecrã azul (é normal). Escolha "Enroll MOK", "Continue", "Yes", escreva o código de 4 dígitos que este instalador mostra quando acabar e escolha "Reboot". Faz-se uma vez; depois disso o Hades arranca sem perguntas.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Na primeira vez que o Hades arranca, aparece um ecrã azul. Escolha "Enroll MOK", "Continue", "Yes", escreva este código e escolha "Reboot". Só é pedido uma vez. Guarde o código até lá.',
        'The image does not fit on the drive.': 'A imagem não cabe na unidade.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'A imagem terminou após {0} bytes, e não {1}: não está inteira.',
        'The image is larger than it says, or than the drive.': 'A imagem é maior do que diz ser, ou do que a unidade.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'O instalador cria uma chave que pertence só a este PC. Fica no armazenamento do Hades e em mais lado nenhum.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Não foi possível criar a chave do Secure Boot ({0}). Não foi gravado nada.',
        'The key slot of this image cannot be used ({0}).': 'A ranhura da chave desta imagem não pode ser usada ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'A chave que este LibreELEC Hades guarda não é a do certificado dele ({0}). Não foi alterado nada. Atualize-o a partir de dentro do LibreELEC Hades.',
        'The language of the texts (else that of the system).': 'A língua dos textos (caso contrário, a do sistema).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'O LibreELEC Hades desta unidade tem um certificado do Secure Boot, mas a chave dele já não está no armazenamento, e as atualizações dele não podem ser assinadas. Grave a imagem com --secure-boot (apaga a unidade) ou utilize o instalador para Windows, que lhe pode criar uma chave nova. Não foi alterado nada.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'A lista de versões NÃO está assinada pelo LibreELEC Hades, e não é transferido nada: {0}',
        'The log, {0}, says why.': 'O motivo está no registo {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'O manifesto NÃO está assinado pelo LibreELEC Hades: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'As outras cópias deles aí (como SHA256SUMS (1)) também não são deste ficheiro.',
        'The signed SHA256SUMS next to this file does not list it.': 'O SHA256SUMS assinado junto deste ficheiro não o inclui.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'O SHA256SUMS assinado junto deste ficheiro dá-lhe outra soma de verificação: foi alterado. Transfira-o de novo.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'O armazenamento do LibreELEC Hades na unidade tem {0} livres, e a atualização precisa de {1} (o ficheiro e espaço para o sistema o descomprimir). Inicie o LibreELEC Hades uma vez nesta unidade, se nunca arrancou (o primeiro arranque dá ao armazenamento o tamanho da unidade), ou liberte espaço nele.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'O armazenamento deste Hades ainda não tem a ranhura da chave. Inicie o Hades uma vez com esta versão, desligue-o e volte para atualizar com o Secure Boot. Não foi alterado nada.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'O armazenamento deste Hades não foi encerrado corretamente: inicie o Hades, desligue-o e atualize de novo. Não foi alterado nada.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'O sistema ainda não mostra as partições do LibreELEC Hades nesta unidade: retire-a e ligue-a de novo.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Junto deste ficheiro há um SHA256SUMS.sig, mas não há SHA256SUMS.',
        'There is no drive {0}.': 'Não existe a unidade {0}.',
        'There is no file {0}.': 'Não existe o ficheiro {0}.',
        'There is no room for three more entries in the folders of the image.': 'Não há espaço para mais três entradas nas pastas da imagem.',
        'There is no SHA256SUMS.sig next to this file.': 'Não há nenhum SHA256SUMS.sig junto deste ficheiro.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'Não há espaço suficiente na partição de sistema da imagem para o Secure Boot.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Estas outras atualizações estão na pasta de atualizações dele, e o sistema instalaria uma delas em vez desta: {0}. Escreva {1} para as remover:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Esta unidade vai ser APAGADA, por inteiro, e ficará só para o LibreELEC Hades:',
        'This image cannot start with Secure Boot.': 'Esta imagem não pode arrancar com o Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Esta imagem não pode arrancar com o Secure Boot: não traz os programas de que o Secure Boot precisa (shimx64.efi e mmx64.efi, na pasta /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Esta imagem não pode arrancar com o Secure Boot: já tem {0}, por isso já foi preparada antes para arrancar com o Secure Boot. Use a imagem tal como foi transferida.',
        'This image has its diagnostics on already: what is written from it has them on.': 'Esta imagem já tem os diagnósticos ativados: o que for gravado a partir dela também os tem.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Esta imagem do LibreELEC Hades não tem diagnósticos para ativar: é preciso uma mais recente. Não foi gravado nada.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Este LibreELEC Hades não arranca com o Secure Boot, e uma atualização não o ativa (para isso é preciso voltar a gravar a partição do sistema dele). Grave a imagem com --secure-boot (apaga a unidade) ou utilize o instalador para Windows. Não foi alterado nada.',
        'This Linux system uses it ({0}).': 'Este sistema Linux usa-a ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Isto precisa dos direitos de root para gravar numa unidade: execute com sudo.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'Não foi possível dar a conhecer a unidade a este PC: quando arrancar com o Secure Boot, pode fazer uma pergunta no computador antes de continuar.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Este PC não aceitou o pedido que faz o ecrã azul oferecer a chave sozinho. No primeiro arranque, escolha "Enroll key from disk", o disco do Hades, o ficheiro HADES-SB.CER, depois "Continue", "Yes" e "Reboot". Não é pedido nenhum código.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Este PC conhece a unidade: quando arrancar com o Secure Boot, prova que é esta unidade, sem perguntar nada.',
        'This program is for Linux.': 'Este programa é para Linux.',
        'Unmounted {0}.': '{0} desmontado.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Retire a unidade e arranque o PC a partir dela (o menu de arranque do PC: F8, F11, F12 ou Esc, consoante o fabricante). O primeiro arranque dá ao armazenamento o tamanho da unidade.',
        'UPDATE': 'ATUALIZAR',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Atualiza o LibreELEC Hades numa unidade, mantendo as respetivas definições.',
        'Use {0}? (yes/no)': 'Usar {0}? (sim/não)',
        'VERSION': 'VERSÃO',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'O que o GitHub devolveu NÃO está assinado pelo LibreELEC Hades, e não é transferido nada: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': 'O que escreve no firmware deste PC, uma vez, quando acaba: um pedido de cerca de 1 KB para o programa de arranque do Hades (shim) oferecer essa chave no próximo arranque do Hades, e a entrada desta unidade na lista das unidades do Hades que este PC arranca (HadesDrives), para que reconheça a unidade no primeiro arranque. Nada mais: não altera as listas do Secure Boot do PC (db, KEK, PK, dbx), a ordem de arranque nem o arranque de outro sistema, e nada dele fica em execução.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'O que foi relido NÃO corresponde à imagem: a unidade pode estar a falhar. Não a use; grave-a de novo ou use outra unidade.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'O que foi relido da unidade NÃO corresponde ao ficheiro: a unidade pode estar a falhar. Não ficou nada.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Quando arranca com o Secure Boot, o programa de arranque do Hades (vem do Debian 13) atualiza, no firmware, uma lista que bloqueia gestores de arranque antigos do Linux com falhas conhecidas (anteriores a fevereiro de 2025). Se este PC tem outro Linux com Secure Boot que não é atualizado desde então, atualize-o primeiro. O Windows não é afetado.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': 'Com --secure-boot, a atualização precisa de ter ao lado a prova assinada da versão dela (SHA256SUMS e a assinatura, ou o que o "download" guarda com ela): o LibreELEC Hades com o Secure Boot não instala mais nada sozinho. Não foi copiado nada.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'Com os diagnósticos ativados: o ficheiro DIAG-ON.TXT e a linha do kernel dos diagnósticos tal como a imagem a tem ({0} e {1} sítios, eram esperados 8 de cada): o sistema ativa-a a partir do arranque seguinte ao primeiro.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Com os diagnósticos ativados: o ficheiro DIAG-ON.TXT e a linha do kernel dos diagnósticos nas 8 entradas dela (initcall_debug=1 log_buf_len=1M), desde o primeiríssimo arranque.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Grava uma imagem numa unidade USB ou num cartão de memória (apagando-o); --diagnostics: com os diagnósticos ativados.',
        'Writing failed: {0}. The drive is left without a valid system.': 'A gravação falhou: {0}. A unidade ficou sem um sistema válido.',
        'Writing. Do not unplug the drive until this says it is done.': 'A gravar. Não retire a unidade até isto dizer que terminou.',
        'Writing: {0}% ({1} / {2})': 'Gravação: {0}% ({1} / {2})',
        'yes': 'sim',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'As suas definições e add-ons são mantidos. Escreva {0} para copiar a atualização para a unidade:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': 'A versão {0} não pode ser instalada sobre o LibreELEC Hades da unidade (é demasiado antiga para isso): grave antes a imagem dela ("write": apaga a unidade).',
        '{0} cannot be mounted: {1}': '{0} não pode ser montado: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} não pode ser aberto só para si ({1}): algo ainda o usa. Não foi gravado nada.',
        '{0} cannot be read as an image: {1}': '{0} não pode ser lido como imagem: {1}',
        '{0} cannot be read: {1}': 'Não é possível ler {0}: {1}',
        '{0} cannot be unmounted: {1}': '{0} não pode ser desmontado: {1}',
        '{0} cannot be updated. {1}': '{0} não pode ser atualizado. {1}',
        '{0} cannot be written. {1}': '{0} não pode ser gravado. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0} não pôde ser desmontado: {1}. Desmonte-o antes de retirar a unidade.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} é uma pasta: remova-a manualmente.',
        '{0} is mounted from it: unmount it first.': '{0} está montado a partir dela: desmonte-o primeiro.',
        '{0} is not a folder that can be written.': '{0} não é uma pasta onde se possa gravar.',
        '{0} is not a folder.': '{0} não é uma pasta.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} não é um nome de ficheiro de atualização (letras, dígitos, ".", "_" e "-", terminando em .tar).',
        '{0} is not one of the releases offered.': '{0} não é uma das versões oferecidas.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} não é a versão mais recente. Não está verificado que voltar a ela mantenha tudo o que uma versão mais nova guardou: as definições que só uma versão mais nova conhece podem perder-se ou ser ignoradas.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': 'A versão {0} é mais antiga do que o LibreELEC Hades da unidade: uma versão mais antiga não é instalada a partir de um ficheiro colocado à mão. Para voltar atrás, use Definições > LibreELEC > Atualizações > Versões Disponíveis no LibreELEC Hades, ou grave a imagem dessa versão ("write": apaga a unidade).',
        '{0} is there already and is not that file: move it away first.': '{0} já lá está e não é esse ficheiro: mova-o primeiro.',
        '{0} is there already, whole.': '{0} já lá está, inteiro.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0} junto deste ficheiro não é tido em conta: não pode ser lido, ou a sua assinatura do LibreELEC Hades não confere.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} junto deste ficheiro está assinado por uma chave de raiz do LibreELEC Hades: são usadas as chaves da sua política {1}.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'nl': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(Een LibreELEC Hades ouder dan 2.0 leest die lijst niet: het vraagt eerst op zijn scherm.)',
        '(the newest)': '(de nieuwste)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(Het systeem heeft de nieuwe partities van het station ({0}) nog niet ingelezen: koppel het los en sluit het opnieuw aan om ze te zien.)',
        '(update file only)': '(alleen updatebestand)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} ingetrokken door LibreELEC Hades wordt niet aangeboden.)', '({0} ingetrokken door LibreELEC Hades worden niet aangeboden.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: een van {0}, niet {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: voor een LibreELEC Hades dat met Secure Boot start: de sleutel en het certificaat worden gecontroleerd, het ondertekende bewijs van de update is vereist en deze pc leert het station kennen. Secure Boot wordt hiermee niet ingeschakeld: daarvoor moet de systeempartitie opnieuw worden geschreven, en dat doet hier alleen "write".',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: het start met Secure Boot, met een sleutel van deze pc die hier wordt gemaakt en alleen in de opslag van het station wordt bewaard (hiervoor is het programma openssl nodig).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Een release die LibreELEC Hades heeft ingetrokken: wordt niet geschreven',
        'An update is the .tar file of a release.': 'Een update is het .tar-bestand van een release.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'GitHub wordt om de releases van LibreELEC Hades gevraagd...',
        'Cancelled.': 'Geannuleerd.',
        'Cancelled. Nothing was copied.': 'Geannuleerd. Er is niets gekopieerd.',
        'Cancelled. Nothing was written.': 'Geannuleerd. Er is niets geschreven.',
        'Cancelled: give the path of the file.': 'Geannuleerd: geef het pad van het bestand op.',
        'Checking {0}...': '{0} controleren...',
        'Checking: {0}% ({1} / {2})': 'Controleren: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Controleert een bestand aan de hand van de handtekeningen ernaast.',
        'CONTINUE': 'DOORGAAN',
        'Copying...': 'Kopiëren...',
        'DEVICE': 'APPARAAT',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Klaar: {0} staat in de updatemap van het station, geschreven en teruggelezen. Start LibreELEC Hades ervan: het installeert de update en start opnieuw.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Klaar: {0} geschreven en teruggelezen, identiek (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Klaar: {0}, de grootte en de SHA-256 ervan komen overeen met die van de ondertekende lijst.',
        'Downloading {0} ({1})...': '{0} ({1}) wordt gedownload...',
        'Downloading: {0}% ({1} / {2})': 'Downloaden: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Downloadt een release van GitHub, gecontroleerd aan de hand van de handtekening.',
        'Drives of this PC:': 'Stations van deze pc:',
        'Every release of the list has been withdrawn.': 'Elke release van de lijst is ingetrokken.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Alles erop gaat verloren. Typ de naam van het station ({0}) om het te wissen en het image te schrijven:',
        'FILE': 'BESTAND',
        'FOLDER': 'MAP',
        'GitHub could not be asked: {0}': 'GitHub kon niet worden geraadpleegd: {0}',
        'Give the file to check.': 'Geef het te controleren bestand op.',
        'IMAGE': 'IMAGE',
        'It can be written.': 'Er kan naar worden geschreven.',
        'It has no LibreELEC Hades.': 'Er staat geen LibreELEC Hades op.',
        'It holds {0}.': 'Er staat {0} op.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Het installeert {0} bij de volgende start, vanzelf: de ondertekende {1} wordt naast het updatebestand gekopieerd, en het systeem controleert die.',
        'It is a boot area of a memory chip.': 'Het is een opstartgebied van een geheugenchip.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Het is een schijf in de pc ({0}): gebruik het installatieprogramma voor Windows, of het item "Installer" van een USB-station met LibreELEC Hades, om er te installeren.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Het is een schijf in de pc: gebruik het installatieprogramma voor Windows, of het item "Installer" van een USB-station met LibreELEC Hades, om er te installeren.',
        'It is not an image of a disk (its size).': 'Het is geen image van een schijf (de grootte).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'Het is geen image van een schijf met een GPT-partitietabel, zoals die van LibreELEC Hades.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Het wordt niet gekopieerd: LibreELEC Hades zou een ingetrokken release niet installeren.',
        'It is not used: what is signed next to it does not match it.': 'Het wordt niet gebruikt: wat ernaast is ondertekend komt er niet mee overeen.',
        'It is not written: what is signed next to it does not match it.': 'Het wordt niet geschreven: wat ernaast is ondertekend komt er niet mee overeen.',
        'It is read only.': 'Het is alleen-lezen.',
        'It is too small ({0}; the image needs {1}).': 'Het is te klein ({0}; het image heeft {1} nodig).',
        'Its partition table cannot be read.': 'De partitietabel ervan kan niet worden gelezen.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades heeft deze release ({0}) INGETROKKEN: volgens het beleid mag ze niet meer worden geïnstalleerd (hoogstwaarschijnlijk een beveiligingsprobleem). Gebruik een nieuwere.',
        'LibreELEC Hades installer for Linux {0}': 'LibreELEC Hades-installatieprogramma voor Linux {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades erop: de versie kan hier niet worden gelezen',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades erop: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Volgende: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Er kan geen station worden gebruikt. Sluit het USB-station of de geheugenkaart aan, wacht een paar seconden en voer dit opnieuw uit.',
        'No image was found here: give its path, or download one first ("download").': 'Hier is geen image gevonden: geef het pad op, of download er eerst een ("download").',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Er is nog geen beleid voor de rootsleutels gepubliceerd: de sleutels die in dit programma staan worden gebruikt.',
        'No update file was found here: give its path, or download one first ("download").': 'Hier is geen updatebestand gevonden: geef het pad op, of download er eerst een ("download").',
        'Not offered: {0}': 'Niet aangeboden: {0}',
        'Not written: {0}': 'Niet geschreven: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Niets dat door LibreELEC Hades is ondertekend, staat in voor dit bestand.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Niets wat het systeem leest en dat is ondertekend, noemt dit bestand: bij de volgende start vraagt LibreELEC Hades op zijn scherm of het mag worden geïnstalleerd, en met Secure Boot installeert het dit niet.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Er is niets gekopieerd: het systeem zou een van die in plaats van deze installeren.',
        'Number of the drive (Enter: cancel):': 'Nummer van het station (Enter: annuleren):',
        'Number of the release (Enter: the newest):': 'Nummer van de release (Enter: de nieuwste):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Ga alleen verder als u weet waar het vandaan komt (bijvoorbeeld uw eigen build). Typ {0} om door te gaan:',
        'Only the keys written in this program are used.': 'Alleen de sleutels die in dit programma staan worden gebruikt.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Beleid {0} van de rootsleutels: {1} sleutels, ondergrens {2}, ingetrokken releases: {3}.',
        'Reading: {0}% ({1} / {2})': 'Lezen: {0}% ({1} / {2})',
        'Releases (newest first):': 'Releases (nieuwste eerst):',
        'REMOVE': 'VERWIJDEREN',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'Secure Boot staat op deze pc nu uit: schakel het in het BIOS in om LibreELEC Hades ermee te starten.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot heeft het programma openssl nodig, dat dit systeem niet heeft: installeer het (het pakket openssl) en voer dit opnieuw uit, of schrijf zonder --secure-boot. Er is niets geschreven.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: de sleutel accepteren bij de eerste start',
        'Secure Boot: one step the first time': 'Secure Boot: de eerste keer één stap',
        'serial {0}': 'serienummer {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS en SHA256SUMS.sig naast dit bestand zijn niet van dezelfde release, of een van beide is gewijzigd. Zet de twee van de release van dit bestand ernaast (download ze opnieuw, in een eigen map) en voer de opdracht opnieuw uit.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'SHA256SUMS of SHA256SUMS.sig naast dit bestand kan niet worden gelezen.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig naast dit bestand is geen handtekening van LibreELEC Hades. Download de release opnieuw.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig naast dit bestand is niet gemaakt met een sleutel van LibreELEC Hades. Download de release opnieuw.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Ondertekend door LibreELEC Hades: SHA256SUMS vermeldt het als {0} (sleutel {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Ondertekend door LibreELEC Hades: {0} vermeldt het ({1}, {2}).',
        'Start with Secure Boot': 'Starten met Secure Boot',
        'Stopped.': 'Gestopt.',
        'Stopped. The drive is left without a valid system: write it again.': 'Gestopt. Het station heeft geen geldig systeem meer: schrijf het opnieuw.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Gestopt. Wat binnen is, blijft bewaard: voer dezelfde download opnieuw uit om daar verder te gaan.',
        'The channel has no release to offer.': 'Het kanaal heeft geen release om aan te bieden.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'De diagnose staat aan: LibreELEC Hades bewaart wat het vindt in de map hades-diag, op het deel van het station dat LIBREELEC heet, en verstuurt niets naar buiten. Om haar uit te zetten, geeft u het bestand DIAG-ON.TXT daar weer de naam DIAG-OFF.TXT.',
        'The download failed: {0}': 'De download is mislukt: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'Het station is veranderd terwijl het werd voorbereid. Er is niets geschreven: begin opnieuw.',
        'The drive gives another size than before. Nothing was written.': 'Het station geeft een andere grootte dan eerst. Er is niets geschreven.',
        'The drives of this PC, and which can be written.': 'De stations van deze pc, en welke kunnen worden beschreven.',
        'The file changed while it was being copied. Nothing was left.': 'Het bestand is veranderd terwijl het werd gekopieerd. Er is niets achtergebleven.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': "De firmware van deze pc heeft het Microsoft-certificaat niet dat Linux-opstartprogramma's gebruiken (“Microsoft 3rd Party UEFI CA”), dus Hades start niet met Secure Boot aan. Zoek in het BIOS naar “Allow Microsoft 3rd Party UEFI CA” of iets dergelijks en schakel het in.",
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'De eerste keer dat Hades start, verschijnt er een blauw scherm (dat is normaal). Kies “Enroll MOK”, “Continue”, “Yes”, typ de code van 4 cijfers die dit installatieprogramma u toont als het klaar is, en kies “Reboot”. Dit gebeurt één keer; daarna start Hades zonder vragen.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'De eerste keer dat Hades start, verschijnt er een blauw scherm. Kies “Enroll MOK”, “Continue”, “Yes”, typ deze code en kies “Reboot”. Het wordt maar één keer gevraagd. Bewaar de code tot dan.',
        'The image does not fit on the drive.': 'Het image past niet op het station.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'Het image eindigde na {0} bytes, niet {1}: het is niet compleet.',
        'The image is larger than it says, or than the drive.': 'Het image is groter dan het zegt, of dan het station.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'Het installatieprogramma maakt een sleutel die alleen bij deze pc hoort. Hij wordt bewaard in de Hades-opslag en nergens anders.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'De sleutel voor Secure Boot kon niet worden gemaakt ({0}). Er is niets geschreven.',
        'The key slot of this image cannot be used ({0}).': 'De sleutelsleuf van dit image kan niet worden gebruikt ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'De sleutel die deze LibreELEC Hades bewaart, is niet die van het certificaat ({0}). Er is niets gewijzigd. Werk het bij vanuit LibreELEC Hades zelf.',
        'The language of the texts (else that of the system).': 'De taal van de teksten (anders die van het systeem).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'De LibreELEC Hades op dit station heeft een Secure Boot-certificaat, maar de sleutel staat niet meer in de opslag, en de updates kunnen niet worden ondertekend. Schrijf het image met --secure-boot (dit wist het station), of gebruik het installatieprogramma voor Windows, dat er een nieuwe sleutel voor kan maken. Er is niets gewijzigd.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'De lijst met releases is NIET ondertekend door LibreELEC Hades, en er wordt niets gedownload: {0}',
        'The log, {0}, says why.': 'De reden staat in het logboek {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'Het manifest is NIET ondertekend door LibreELEC Hades: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'De andere exemplaren ervan daar (zoals SHA256SUMS (1)) zijn ook niet van dit bestand.',
        'The signed SHA256SUMS next to this file does not list it.': 'De ondertekende SHA256SUMS naast dit bestand vermeldt het niet.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'De ondertekende SHA256SUMS naast dit bestand geeft het een andere controlesom: het is gewijzigd. Download het opnieuw.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'De opslag van LibreELEC Hades op het station heeft {0} vrij, en de update heeft {1} nodig (het bestand, en ruimte voor het systeem om het uit te pakken). Start LibreELEC Hades één keer op dit station als het nog nooit is gestart (bij de eerste start wordt de opslag zo groot als het station), of maak er wat ruimte in vrij.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'De opslag van deze Hades heeft zijn sleutelsleuf nog niet. Start Hades één keer met deze versie, sluit het af en kom terug om bij te werken met Secure Boot. Er is niets gewijzigd.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'De opslag van deze Hades is niet netjes afgesloten: start Hades, sluit het af en werk opnieuw bij. Er is niets gewijzigd.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'Het systeem toont de partities van LibreELEC Hades op dit station nog niet: koppel het los en sluit het opnieuw aan.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Er staat een SHA256SUMS.sig naast dit bestand, maar geen SHA256SUMS.',
        'There is no drive {0}.': 'Er is geen station {0}.',
        'There is no file {0}.': 'Er is geen bestand {0}.',
        'There is no room for three more entries in the folders of the image.': 'Er is geen ruimte voor nog drie items in de mappen van het image.',
        'There is no SHA256SUMS.sig next to this file.': 'Er staat geen SHA256SUMS.sig naast dit bestand.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'Er is niet genoeg ruimte in de systeempartitie van het image voor Secure Boot.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Deze andere updates staan in de updatemap, en het systeem zou er een van installeren in plaats van deze: {0}. Typ {1} om ze te verwijderen:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Dit station wordt GEWIST, helemaal, en blijft over voor LibreELEC Hades alleen:',
        'This image cannot start with Secure Boot.': 'Dit image kan niet starten met Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': "Dit image kan niet starten met Secure Boot: het bevat de programma's niet die Secure Boot nodig heeft (shimx64.efi en mmx64.efi, in de map /secureboot).",
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Dit image kan niet starten met Secure Boot: het heeft al {0}, dus het is al eerder klaargemaakt om met Secure Boot te starten. Gebruik het image zoals het is gedownload.',
        'This image has its diagnostics on already: what is written from it has them on.': 'Dit image heeft zijn diagnose al aan: wat ervan wordt geschreven, heeft haar aan.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Dit image van LibreELEC Hades heeft geen diagnose om in te schakelen: een recenter image is nodig. Er is niets geschreven.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Deze LibreELEC Hades start niet met Secure Boot, en een update schakelt het niet in (daarvoor moet de systeempartitie opnieuw worden geschreven). Schrijf het image met --secure-boot (dit wist het station), of gebruik het installatieprogramma voor Windows. Er is niets gewijzigd.',
        'This Linux system uses it ({0}).': 'Dit Linux-systeem gebruikt het ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Om naar een station te schrijven zijn rootrechten nodig: voer het uit met sudo.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'Deze pc kon het station niet leren kennen: als het met Secure Boot start, kan het op de computer iets vragen voordat het verdergaat.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Deze pc nam het verzoek niet over waardoor het blauwe scherm de sleutel zelf aanbiedt. Kies bij de eerste start “Enroll key from disk”, de schijf van Hades, het bestand HADES-SB.CER, dan “Continue”, “Yes” en “Reboot”. Er wordt geen code gevraagd.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Deze pc kent het station: als het met Secure Boot start, bewijst het zonder te vragen dat het dit station is.',
        'This program is for Linux.': 'Dit programma is voor Linux.',
        'Unmounted {0}.': '{0} ontkoppeld.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Koppel het station los en start de pc ervan (het opstartmenu van de pc: F8, F11, F12 of Esc, afhankelijk van de fabrikant). Bij de eerste start wordt de opslag zo groot als het station.',
        'UPDATE': 'BIJWERKEN',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Werkt LibreELEC Hades op een station bij, met behoud van de instellingen.',
        'Use {0}? (yes/no)': '{0} gebruiken? (ja/nee)',
        'VERSION': 'VERSIE',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Wat GitHub gaf is NIET ondertekend door LibreELEC Hades, en er wordt niets gedownload: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': 'Wat het in de firmware van deze pc schrijft, eenmalig, als het klaar is: een verzoek van ongeveer 1 KB voor het opstartprogramma van Hades (shim) om die sleutel bij de volgende start van Hades aan te bieden, en de vermelding van dit station in de lijst van Hades-stations die deze pc start (HadesDrives), zodat het station bij de eerste start wordt herkend. Verder niets: het wijzigt de Secure Boot-lijsten van de pc (db, KEK, PK, dbx), de opstartvolgorde of de start van een ander systeem niet, en er blijft niets van actief.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'Wat is teruggelezen komt NIET overeen met het image: het station gaat misschien kapot. Gebruik het niet; schrijf het opnieuw, of gebruik een ander station.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'Wat van het station is teruggelezen komt NIET overeen met het bestand: het station gaat misschien kapot. Er is niets achtergebleven.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Als het met Secure Boot start, werkt het opstartprogramma van Hades (het komt uit Debian 13) in de firmware een lijst bij die oude Linux-bootloaders met bekende fouten blokkeert (van vóór februari 2025). Als deze pc een ander Linux met Secure Boot heeft dat sindsdien niet is bijgewerkt, werk het dan eerst bij. Windows wordt er niet door beïnvloed.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': 'Met --secure-boot heeft de update het ondertekende bewijs van de release ernaast nodig (SHA256SUMS en de handtekening ervan, of wat "download" erbij bewaart): LibreELEC Hades met Secure Boot installeert verder niets uit zichzelf. Er is niets gekopieerd.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'Met de diagnose aan: het bestand DIAG-ON.TXT, en de kernelregel van de diagnose zoals het image die heeft ({0} en {1} plaatsen, 8 van elk verwacht): het systeem schakelt die in vanaf de start na de eerste.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Met de diagnose aan: het bestand DIAG-ON.TXT, en de kernelregel van de diagnose in de 8 items (initcall_debug=1 log_buf_len=1M), vanaf de allereerste start.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Schrijft een image naar een USB-station of een geheugenkaart (en wist die); --diagnostics: met de diagnose aan.',
        'Writing failed: {0}. The drive is left without a valid system.': 'Schrijven mislukt: {0}. Het station heeft geen geldig systeem meer.',
        'Writing. Do not unplug the drive until this says it is done.': 'Bezig met schrijven. Koppel het station niet los voordat hier staat dat het klaar is.',
        'Writing: {0}% ({1} / {2})': 'Schrijven: {0}% ({1} / {2})',
        'yes': 'ja',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Uw instellingen en add-ons blijven behouden. Typ {0} om de update naar het station te kopiëren:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0} kan niet over de LibreELEC Hades op het station heen worden geïnstalleerd (het is er te oud voor): schrijf in plaats daarvan het image ervan ("write": het wist het station).',
        '{0} cannot be mounted: {1}': '{0} kan niet worden aangekoppeld: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} kan niet voor zichzelf alleen worden geopend ({1}): iets gebruikt het nog. Er is niets geschreven.',
        '{0} cannot be read as an image: {1}': '{0} kan niet als image worden gelezen: {1}',
        '{0} cannot be read: {1}': '{0} kan niet worden gelezen: {1}',
        '{0} cannot be unmounted: {1}': '{0} kan niet worden ontkoppeld: {1}',
        '{0} cannot be updated. {1}': '{0} kan niet worden bijgewerkt. {1}',
        '{0} cannot be written. {1}': '{0} kan niet worden geschreven. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0} kon niet worden ontkoppeld: {1}. Koppel het los voordat u het station losmaakt.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} is een map: verwijder die met de hand.',
        '{0} is mounted from it: unmount it first.': '{0} is ervan aangekoppeld: koppel het eerst los.',
        '{0} is not a folder that can be written.': '{0} is geen map waarin kan worden geschreven.',
        '{0} is not a folder.': '{0} is geen map.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} is geen naam van een updatebestand (letters, cijfers, ".", "_" en "-", eindigend op .tar).',
        '{0} is not one of the releases offered.': '{0} is niet een van de aangeboden releases.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} is niet de nieuwste release. Er is niet geverifieerd dat teruggaan ernaar alles behoudt wat een nieuwere release heeft opgeslagen: instellingen die alleen een nieuwere release kent, kunnen verloren gaan of worden genegeerd.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} is ouder dan de LibreELEC Hades op het station: een oudere release wordt niet geïnstalleerd vanuit een met de hand geplaatst bestand. Om terug te gaan, gebruikt u Instellingen > LibreELEC > Updates > Beschikbare versies in LibreELEC Hades, of schrijft u het image van die release ("write": het wist het station).',
        '{0} is there already and is not that file: move it away first.': '{0} staat er al en is niet dat bestand: verplaats het eerst.',
        '{0} is there already, whole.': '{0} staat er al, compleet.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0} naast dit bestand wordt niet gebruikt: het kan niet worden gelezen, of de handtekening van LibreELEC Hades klopt niet.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} naast dit bestand is ondertekend met een rootsleutel van LibreELEC Hades: de sleutels van beleid {1} worden gebruikt.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'pl': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(LibreELEC Hades starszy niż 2.0 nie odczytuje tej listy: najpierw pyta na swoim ekranie.)',
        '(the newest)': '(najnowsze)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(System nie odczytał jeszcze nowych partycji napędu ({0}): odłącz go i podłącz ponownie, aby je zobaczyć.)',
        '(update file only)': '(tylko plik aktualizacji)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} wydanie wycofane przez LibreELEC Hades nie jest oferowane.)', '({0} wydania wycofane przez LibreELEC Hades nie są oferowane.)', '({0} wydań wycofanych przez LibreELEC Hades nie jest oferowanych.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: jeden z {0}, a nie {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: dla LibreELEC Hades uruchamianego z Secure Boot: sprawdzany jest jego klucz i certyfikat, wymagany jest podpisany dowód aktualizacji, a ten komputer poznaje napęd. Nie włącza to Secure Boot: do tego trzeba ponownie zapisać jego partycję systemową, a tutaj robi to tylko „write”.',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: uruchamia się z Secure Boot, z kluczem tego komputera, który jest tworzony tutaj i przechowywany tylko w magazynie napędu (wymaga to programu openssl).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Wydanie wycofane przez LibreELEC Hades: nie zostanie zapisane',
        'An update is the .tar file of a release.': 'Aktualizacja to plik .tar wydania.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'Pobieranie z GitHuba listy wydań LibreELEC Hades...',
        'Cancelled.': 'Anulowano.',
        'Cancelled. Nothing was copied.': 'Anulowano. Nic nie zostało skopiowane.',
        'Cancelled. Nothing was written.': 'Anulowano. Nic nie zostało zapisane.',
        'Cancelled: give the path of the file.': 'Anulowano: podaj ścieżkę pliku.',
        'Checking {0}...': 'Sprawdzanie {0}...',
        'Checking: {0}% ({1} / {2})': 'Sprawdzanie: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Sprawdza plik na podstawie podpisów obok niego.',
        'CONTINUE': 'KONTYNUUJ',
        'Copying...': 'Kopiowanie...',
        'DEVICE': 'URZĄDZENIE',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Gotowe: {0} znajduje się w folderze aktualizacji napędu, zapisany i odczytany z powrotem. Uruchom z niego LibreELEC Hades: zainstaluje aktualizację i uruchomi się ponownie.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Gotowe: {0} zapisano i odczytano z powrotem, identyczne (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Gotowe: {0}, jego rozmiar i SHA-256 zgadzają się z podpisaną listą.',
        'Downloading {0} ({1})...': 'Pobieranie {0} ({1})...',
        'Downloading: {0}% ({1} / {2})': 'Pobieranie: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Pobiera wydanie z GitHuba, sprawdzone na podstawie jego podpisu.',
        'Drives of this PC:': 'Napędy tego komputera:',
        'Every release of the list has been withdrawn.': 'Każde wydanie z listy zostało wycofane.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Wszystko na nim zostanie utracone. Wpisz nazwę napędu ({0}), aby go wymazać i zapisać obraz:',
        'FILE': 'PLIK',
        'FOLDER': 'FOLDER',
        'GitHub could not be asked: {0}': 'Nie udało się zapytać GitHuba: {0}',
        'Give the file to check.': 'Podaj plik do sprawdzenia.',
        'IMAGE': 'OBRAZ',
        'It can be written.': 'Można na nim zapisywać.',
        'It has no LibreELEC Hades.': 'Nie ma LibreELEC Hades.',
        'It holds {0}.': 'Zawiera {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Zainstaluje {0} przy następnym uruchomieniu, samo: podpisany {1} jest kopiowany obok pliku aktualizacji, a system go sprawdza.',
        'It is a boot area of a memory chip.': 'To obszar rozruchowy układu pamięci.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'To dysk wewnątrz komputera ({0}): aby tam zainstalować, użyj instalatora dla systemu Windows lub pozycji „Installer” napędu USB z LibreELEC Hades.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'To dysk wewnątrz komputera: aby tam zainstalować, użyj instalatora dla systemu Windows lub pozycji „Installer” napędu USB z LibreELEC Hades.',
        'It is not an image of a disk (its size).': 'To nie jest obraz dysku (jego rozmiar).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'To nie jest obraz dysku z tablicą partycji GPT, jak obrazy LibreELEC Hades.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Nie zostanie skopiowany: LibreELEC Hades nie zainstalowałby wycofanego wydania.',
        'It is not used: what is signed next to it does not match it.': 'Nie zostanie użyty: to, co jest obok podpisane, się z nim nie zgadza.',
        'It is not written: what is signed next to it does not match it.': 'Nie zostanie zapisany: to, co jest obok podpisane, się z nim nie zgadza.',
        'It is read only.': 'Jest tylko do odczytu.',
        'It is too small ({0}; the image needs {1}).': 'Jest za mały ({0}; obraz wymaga {1}).',
        'Its partition table cannot be read.': 'Nie można odczytać jego tablicy partycji.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades WYCOFAŁ to wydanie ({0}): jego zasady nie pozwalają już go instalować (najpewniej problem z bezpieczeństwem). Użyj nowszego.',
        'LibreELEC Hades installer for Linux {0}': 'Instalator LibreELEC Hades dla Linuksa {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades na nim: nie można tu odczytać jego wersji',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades na nim: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Dalej: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Żaden napęd nie może być użyty. Podłącz napęd USB lub kartę pamięci, poczekaj kilka sekund i uruchom to ponownie.',
        'No image was found here: give its path, or download one first ("download").': 'Nie znaleziono tu obrazu: podaj jego ścieżkę lub najpierw jeden pobierz („download”).',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Nie opublikowano jeszcze żadnych zasad kluczy głównych: używane są klucze zapisane w tym programie.',
        'No update file was found here: give its path, or download one first ("download").': 'Nie znaleziono tu pliku aktualizacji: podaj jego ścieżkę lub najpierw jeden pobierz („download”).',
        'Not offered: {0}': 'Nie oferowany: {0}',
        'Not written: {0}': 'Nie zapisano: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Nic podpisanego przez LibreELEC Hades nie poświadcza tego pliku.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Nic podpisanego, co czyta system, nie wymienia tego pliku: przy następnym uruchomieniu LibreELEC Hades zapyta na swoim ekranie, zanim go zainstaluje, a przy Secure Boot go nie zainstaluje.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Nic nie skopiowano: system zainstalowałby któryś z nich zamiast tego.',
        'Number of the drive (Enter: cancel):': 'Numer napędu (Enter: anuluj):',
        'Number of the release (Enter: the newest):': 'Numer wydania (Enter: najnowsze):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Kontynuuj tylko wtedy, gdy wiesz, skąd pochodzi (na przykład własna kompilacja). Wpisz {0}, aby przejść dalej:',
        'Only the keys written in this program are used.': 'Używane są tylko klucze zapisane w tym programie.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Zasady {0} kluczy głównych: kluczy {1}, dolny próg {2}, wycofanych wydań: {3}.',
        'Reading: {0}% ({1} / {2})': 'Odczyt: {0}% ({1} / {2})',
        'Releases (newest first):': 'Wydania (od najnowszego):',
        'REMOVE': 'USUŃ',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'Secure Boot jest teraz wyłączony na tym komputerze: włącz go w BIOS, aby uruchomić z nim LibreELEC Hades.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot wymaga programu openssl, którego ten system nie ma: zainstaluj go (pakiet openssl) i uruchom to ponownie albo zapisz bez --secure-boot. Nic nie zostało zapisane.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: zaakceptuj klucz przy pierwszym uruchomieniu',
        'Secure Boot: one step the first time': 'Secure Boot: jeden krok za pierwszym razem',
        'serial {0}': 'numer seryjny {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS i SHA256SUMS.sig obok tego pliku nie pochodzą z tego samego wydania albo jeden z nich został zmieniony. Umieść obok niego oba pliki wydania tego pliku (pobierz je ponownie, do osobnego folderu) i uruchom polecenie ponownie.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'Nie można odczytać SHA256SUMS lub SHA256SUMS.sig obok tego pliku.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig obok tego pliku nie jest podpisem LibreELEC Hades. Pobierz wydanie ponownie.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig obok tego pliku nie został wykonany kluczem LibreELEC Hades. Pobierz wydanie ponownie.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Podpisano przez LibreELEC Hades: SHA256SUMS wymienia go jako {0} (klucz {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Podpisano przez LibreELEC Hades: {0} wymienia go ({1}, {2}).',
        'Start with Secure Boot': 'Uruchamiaj z Secure Boot',
        'Stopped.': 'Zatrzymano.',
        'Stopped. The drive is left without a valid system: write it again.': 'Zatrzymano. Napęd został bez prawidłowego systemu: zapisz go ponownie.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Zatrzymano. To, co przyszło, zostało zachowane: uruchom to samo pobieranie ponownie, aby kontynuować od tego miejsca.',
        'The channel has no release to offer.': 'Kanał nie ma żadnego wydania do zaoferowania.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'Diagnostyka jest włączona: LibreELEC Hades zapisuje to, co znajdzie, w folderze hades-diag, na części napędu o nazwie LIBREELEC, i nigdzie niczego nie wysyła. Aby ją wyłączyć, zmień tam nazwę pliku DIAG-ON.TXT z powrotem na DIAG-OFF.TXT.',
        'The download failed: {0}': 'Pobieranie nie powiodło się: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'Napęd zmienił się podczas przygotowywania. Nic nie zostało zapisane: zacznij od nowa.',
        'The drive gives another size than before. Nothing was written.': 'Napęd podaje inny rozmiar niż poprzednio. Nic nie zostało zapisane.',
        'The drives of this PC, and which can be written.': 'Napędy tego komputera i które z nich można zapisać.',
        'The file changed while it was being copied. Nothing was left.': 'Plik zmienił się podczas kopiowania. Nic nie zostało.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'Oprogramowanie układowe tego komputera nie ma certyfikatu Microsoftu, którego używają programy rozruchowe Linuksa („Microsoft 3rd Party UEFI CA”), więc Hades nie wystartuje z włączonym Secure Boot. W BIOS poszukaj „Allow Microsoft 3rd Party UEFI CA” lub podobnej pozycji i ją włącz.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Przy pierwszym uruchomieniu Hades pojawia się niebieski ekran (to normalne). Wybierz „Enroll MOK”, „Continue”, „Yes”, wpisz 4-cyfrowy kod, który ten instalator pokaże po zakończeniu, i wybierz „Reboot”. Robi się to raz; potem Hades startuje bez pytań.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Przy pierwszym uruchomieniu Hades pojawia się niebieski ekran. Wybierz „Enroll MOK”, „Continue”, „Yes”, wpisz ten kod i wybierz „Reboot”. Jest to wymagane tylko raz. Zachowaj kod do tego czasu.',
        'The image does not fit on the drive.': 'Obraz nie mieści się na napędzie.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'Obraz skończył się po {0} bajtach, a nie {1}: nie jest kompletny.',
        'The image is larger than it says, or than the drive.': 'Obraz jest większy, niż podaje, albo niż napęd.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'Instalator tworzy klucz należący wyłącznie do tego komputera. Jest przechowywany w magazynie Hades i nigdzie indziej.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Nie udało się utworzyć klucza Secure Boot ({0}). Nic nie zostało zapisane.',
        'The key slot of this image cannot be used ({0}).': 'Nie można użyć gniazda klucza tego obrazu ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'Klucz, który przechowuje ten LibreELEC Hades, nie jest kluczem jego certyfikatu ({0}). Nic nie zostało zmienione. Zaktualizuj go z poziomu LibreELEC Hades.',
        'The language of the texts (else that of the system).': 'Język tekstów (w przeciwnym razie język systemu).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'LibreELEC Hades na tym napędzie ma certyfikat Secure Boot, ale jego klucza nie ma już w magazynie i jego aktualizacji nie można podpisać. Zapisz obraz z --secure-boot (wymaże to napęd) albo użyj instalatora dla Windows, który może utworzyć mu nowy klucz. Nic nie zostało zmienione.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Lista wydań NIE jest podpisana przez LibreELEC Hades i nic nie jest pobierane: {0}',
        'The log, {0}, says why.': 'Przyczyna jest w dzienniku {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'Manifest NIE jest podpisany przez LibreELEC Hades: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'Inne ich kopie tam (takie jak SHA256SUMS (1)) również nie pochodzą od tego pliku.',
        'The signed SHA256SUMS next to this file does not list it.': 'Podpisany SHA256SUMS obok tego pliku go nie zawiera.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'Podpisany SHA256SUMS obok tego pliku podaje dla niego inną sumę kontrolną: został zmieniony. Pobierz go ponownie.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'Magazyn LibreELEC Hades na napędzie ma {0} wolnego miejsca, a aktualizacja potrzebuje {1} (plik i miejsce, aby system mógł go rozpakować). Uruchom LibreELEC Hades raz na tym napędzie, jeśli nigdy nie był uruchamiany (jego pierwszy start powiększa magazyn do rozmiaru napędu), albo zwolnij w nim trochę miejsca.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'Magazyn tego Hades nie ma jeszcze swojego gniazda klucza. Uruchom Hades raz w tej wersji, wyłącz go i wróć, aby zaktualizować z Secure Boot. Nic nie zostało zmienione.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'Magazyn tego Hades nie został poprawnie wyłączony: uruchom Hades, wyłącz go i zaktualizuj ponownie. Nic nie zostało zmienione.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'System nie pokazuje jeszcze partycji LibreELEC Hades na tym napędzie: odłącz go i podłącz ponownie.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Obok tego pliku jest SHA256SUMS.sig, ale nie ma SHA256SUMS.',
        'There is no drive {0}.': 'Nie ma napędu {0}.',
        'There is no file {0}.': 'Nie ma pliku {0}.',
        'There is no room for three more entries in the folders of the image.': 'W folderach obrazu nie ma miejsca na trzy kolejne pozycje.',
        'There is no SHA256SUMS.sig next to this file.': 'Obok tego pliku nie ma SHA256SUMS.sig.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'W partycji systemowej obrazu nie ma dość miejsca na Secure Boot.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Te inne aktualizacje są w jego folderze aktualizacji, a system zainstalowałby jedną z nich zamiast tej: {0}. Wpisz {1}, aby je usunąć:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Ten napęd zostanie WYMAZANY w całości i przeznaczony wyłącznie dla LibreELEC Hades:',
        'This image cannot start with Secure Boot.': 'Ten obraz nie może startować z Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Ten obraz nie może startować z Secure Boot: nie zawiera programów potrzebnych do Secure Boot (shimx64.efi i mmx64.efi w folderze /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Ten obraz nie może startować z Secure Boot: ma już {0}, więc został już wcześniej przygotowany do startu z Secure Boot. Użyj obrazu w takiej postaci, w jakiej został pobrany.',
        'This image has its diagnostics on already: what is written from it has them on.': 'Ten obraz ma już włączoną diagnostykę: to, co z niego zapisano, ma ją włączoną.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Ten obraz LibreELEC Hades nie ma diagnostyki do włączenia: potrzebny jest nowszy. Nic nie zostało zapisane.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Ten LibreELEC Hades nie uruchamia się z Secure Boot, a aktualizacja go nie włącza (do tego trzeba ponownie zapisać jego partycję systemową). Zapisz obraz z --secure-boot (wymaże to napęd) albo użyj instalatora dla Windows. Nic nie zostało zmienione.',
        'This Linux system uses it ({0}).': 'Używa go ten system Linux ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Zapis na napęd wymaga uprawnień roota: uruchom to przez sudo.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'Nie udało się przedstawić napędu temu komputerowi: gdy uruchomi się z Secure Boot, może zadać pytanie na komputerze, zanim przejdzie dalej.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Ten komputer nie przyjął żądania, dzięki któremu niebieski ekran sam oferuje klucz. Przy pierwszym uruchomieniu wybierz „Enroll key from disk”, dysk Hades, plik HADES-SB.CER, potem „Continue”, „Yes” i „Reboot”. Kod nie jest wymagany.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Ten komputer zna napęd: gdy uruchomi się z Secure Boot, udowodni, że to ten napęd, bez pytania.',
        'This program is for Linux.': 'Ten program jest dla Linuksa.',
        'Unmounted {0}.': 'Odmontowano {0}.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Odłącz napęd i uruchom z niego komputer (menu rozruchowe komputera: F8, F11, F12 lub Esc, zależnie od producenta). Pierwszy start powiększa magazyn do rozmiaru napędu.',
        'UPDATE': 'AKTUALIZUJ',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Aktualizuje LibreELEC Hades na napędzie, zachowując jego ustawienia.',
        'Use {0}? (yes/no)': 'Użyć {0}? (tak/nie)',
        'VERSION': 'WERSJA',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'To, co dał GitHub, NIE jest podpisane przez LibreELEC Hades i nic nie jest pobierane: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': 'Co zapisuje w oprogramowaniu układowym tego komputera, jednorazowo, na końcu: żądanie o rozmiarze około 1 KB, aby program rozruchowy Hades (shim) zaoferował ten klucz przy następnym uruchomieniu Hades, oraz wpis tego napędu na liście napędów Hades, które uruchamia ten komputer (HadesDrives), aby rozpoznał napęd przy jego pierwszym uruchomieniu. Nic poza tym: nie zmienia list Secure Boot komputera (db, KEK, PK, dbx), kolejności rozruchu ani startu innego systemu, i nic z tego nie pozostaje uruchomione.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'To, co odczytano z powrotem, NIE zgadza się z obrazem: napęd może się psuć. Nie używaj go; zapisz go ponownie albo użyj innego napędu.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'To, co odczytano z powrotem z napędu, NIE zgadza się z plikiem: napęd może się psuć. Nic nie zostało.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Gdy startuje z Secure Boot, program rozruchowy Hades (pochodzi z Debiana 13) aktualizuje w oprogramowaniu układowym listę blokującą stare programy rozruchowe Linuksa ze znanymi błędami (sprzed lutego 2025). Jeśli ten komputer ma inny Linux z Secure Boot, który nie był od tego czasu aktualizowany, zaktualizuj go najpierw. Windows nie jest tym dotknięty.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': 'Z --secure-boot aktualizacja potrzebuje obok siebie podpisanego dowodu swojej wersji (SHA256SUMS i jego podpisu albo tego, co „download” przechowuje razem z nią): LibreELEC Hades z Secure Boot nie instaluje sam niczego innego. Nic nie zostało skopiowane.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'Z włączoną diagnostyką: plik DIAG-ON.TXT i wiersz jądra diagnostyki taki, jaki ma obraz ({0} i {1} miejsc, oczekiwano po 8): system włącza ją od startu po pierwszym.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Z włączoną diagnostyką: plik DIAG-ON.TXT i wiersz jądra diagnostyki w jego 8 pozycjach (initcall_debug=1 log_buf_len=1M), od samego pierwszego startu.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Zapisuje obraz na napędzie USB lub karcie pamięci (wymazuje go); --diagnostics: z włączoną diagnostyką.',
        'Writing failed: {0}. The drive is left without a valid system.': 'Zapis nie powiódł się: {0}. Napęd został bez prawidłowego systemu.',
        'Writing. Do not unplug the drive until this says it is done.': 'Zapisywanie. Nie odłączaj napędu, dopóki nie pojawi się informacja, że skończono.',
        'Writing: {0}% ({1} / {2})': 'Zapis: {0}% ({1} / {2})',
        'yes': 'tak',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Twoje ustawienia i dodatki zostają zachowane. Wpisz {0}, aby skopiować aktualizację na napęd:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0} nie można zainstalować na LibreELEC Hades na napędzie (jest dla niego za stary): zamiast tego zapisz jego obraz („write”: wymazuje napęd).',
        '{0} cannot be mounted: {1}': 'Nie można zamontować {0}: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': 'Nie można otworzyć {0} na wyłączność ({1}): coś jeszcze go używa. Nic nie zostało zapisane.',
        '{0} cannot be read as an image: {1}': 'Nie można odczytać {0} jako obrazu: {1}',
        '{0} cannot be read: {1}': 'Nie można odczytać {0}: {1}',
        '{0} cannot be unmounted: {1}': 'Nie można odmontować {0}: {1}',
        '{0} cannot be updated. {1}': 'Nie można zaktualizować {0}. {1}',
        '{0} cannot be written. {1}': 'Nie można zapisać {0}. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': 'Nie udało się odmontować {0}: {1}. Odmontuj go przed odłączeniem napędu.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} jest folderem: usuń go ręcznie.',
        '{0} is mounted from it: unmount it first.': '{0} jest z niego zamontowany: najpierw go odmontuj.',
        '{0} is not a folder that can be written.': '{0} nie jest folderem, do którego można zapisywać.',
        '{0} is not a folder.': '{0} nie jest folderem.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} nie jest nazwą pliku aktualizacji (litery, cyfry, „.”, „_” i „-”, kończąca się na .tar).',
        '{0} is not one of the releases offered.': '{0} nie jest jednym z oferowanych wydań.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} nie jest najnowszym wydaniem. Nie sprawdzono, czy powrót do niego zachowuje wszystko, co zapisało nowsze wydanie: ustawienia znane tylko nowszemu wydaniu mogą zostać utracone lub zignorowane.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} jest starsze niż LibreELEC Hades na napędzie: starsze wydanie nie jest instalowane z pliku umieszczonego ręcznie. Aby wrócić, użyj Ustawienia > LibreELEC > Aktualizacje > Dostępne wersje w LibreELEC Hades albo zapisz obraz tego wydania („write”: wymazuje napęd).',
        '{0} is there already and is not that file: move it away first.': '{0} już tam jest i nie jest tym plikiem: najpierw go przenieś.',
        '{0} is there already, whole.': '{0} już tam jest, w całości.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0} obok tego pliku nie jest brany pod uwagę: nie można go odczytać albo jego podpis LibreELEC Hades się nie zgadza.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} obok tego pliku jest podpisany kluczem głównym LibreELEC Hades: używane są klucze jego zasad {1}.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'ru': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(LibreELEC Hades старше 2.0 не читает этот список: сначала он спрашивает на своём экране.)',
        '(the newest)': '(самый новый)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(Система ещё не прочитала новые разделы накопителя ({0}): отключите его и подключите снова, чтобы увидеть их.)',
        '(update file only)': '(только файл обновления)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('({0} выпуск, отозванный LibreELEC Hades, не предлагается.)', '({0} выпуска, отозванных LibreELEC Hades, не предлагаются.)', '({0} выпусков, отозванных LibreELEC Hades, не предлагаются.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: одно из {0}, а не {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: для LibreELEC Hades, который запускается с Secure Boot: проверяются его ключ и сертификат, требуется подписанное подтверждение обновления, и этот компьютер узнаёт накопитель. Secure Boot это не включает: для этого нужно заново записать его системный раздел, а здесь это делает только «write».',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: он запускается с Secure Boot, с ключом этого компьютера, который создаётся здесь и хранится только в хранилище накопителя (для этого нужна программа openssl).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'Выпуск, отозванный LibreELEC Hades: он не записывается',
        'An update is the .tar file of a release.': 'Обновление — это файл .tar выпуска.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'Запрос у GitHub списка выпусков LibreELEC Hades...',
        'Cancelled.': 'Отменено.',
        'Cancelled. Nothing was copied.': 'Отменено. Ничего не скопировано.',
        'Cancelled. Nothing was written.': 'Отменено. Ничего не записано.',
        'Cancelled: give the path of the file.': 'Отменено: укажите путь к файлу.',
        'Checking {0}...': 'Проверка {0}...',
        'Checking: {0}% ({1} / {2})': 'Проверка: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Проверяет файл по подписям рядом с ним.',
        'CONTINUE': 'ПРОДОЛЖИТЬ',
        'Copying...': 'Копирование...',
        'DEVICE': 'УСТРОЙСТВО',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': 'Готово: {0} лежит в папке обновлений накопителя, записан и прочитан обратно. Запустите с него LibreELEC Hades: он установит обновление и запустится снова.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Готово: {0} записано и прочитано обратно, совпадает (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': 'Готово: {0}, его размер и SHA-256 совпадают с подписанным списком.',
        'Downloading {0} ({1})...': 'Скачивание {0} ({1})...',
        'Downloading: {0}% ({1} / {2})': 'Скачивание: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'Скачивает выпуск с GitHub и проверяет его по подписи.',
        'Drives of this PC:': 'Накопители этого компьютера:',
        'Every release of the list has been withdrawn.': 'Все выпуски из списка отозваны.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Всё на нём будет потеряно. Введите имя накопителя ({0}), чтобы стереть его и записать образ:',
        'FILE': 'ФАЙЛ',
        'FOLDER': 'ПАПКА',
        'GitHub could not be asked: {0}': 'Не удалось обратиться к GitHub: {0}',
        'Give the file to check.': 'Укажите файл для проверки.',
        'IMAGE': 'ОБРАЗ',
        'It can be written.': 'На него можно записывать.',
        'It has no LibreELEC Hades.': 'На нём нет LibreELEC Hades.',
        'It holds {0}.': 'На нём {0}.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': 'Он установит {0} при следующем запуске сам: подписанный {1} копируется рядом с файлом обновления, и система проверяет его.',
        'It is a boot area of a memory chip.': 'Это загрузочная область микросхемы памяти.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Это диск внутри компьютера ({0}): чтобы установить на него, используйте установщик для Windows или пункт «Installer» USB-накопителя с LibreELEC Hades.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Это диск внутри компьютера: чтобы установить на него, используйте установщик для Windows или пункт «Installer» USB-накопителя с LibreELEC Hades.',
        'It is not an image of a disk (its size).': 'Это не образ диска (его размер).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'Это не образ диска с таблицей разделов GPT, как у образов LibreELEC Hades.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Он не копируется: LibreELEC Hades не установил бы отозванный выпуск.',
        'It is not used: what is signed next to it does not match it.': 'Он не используется: подписанное рядом с ним не совпадает с ним.',
        'It is not written: what is signed next to it does not match it.': 'Он не записывается: подписанное рядом с ним не совпадает с ним.',
        'It is read only.': 'Он только для чтения.',
        'It is too small ({0}; the image needs {1}).': 'Он слишком мал ({0}; образу нужно {1}).',
        'Its partition table cannot be read.': 'Его таблицу разделов не удаётся прочитать.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades ОТОЗВАЛ этот выпуск ({0}): его политика больше не позволяет его устанавливать (скорее всего, проблема безопасности). Используйте более новый.',
        'LibreELEC Hades installer for Linux {0}': 'Установщик LibreELEC Hades для Linux {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'LibreELEC Hades на нём: его версию здесь прочитать нельзя',
        'LibreELEC Hades on it: {0}': 'LibreELEC Hades на нём: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Далее: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Ни один накопитель нельзя использовать. Подключите USB-накопитель или карту памяти, подождите несколько секунд и запустите это снова.',
        'No image was found here: give its path, or download one first ("download").': 'Здесь образ не найден: укажите путь к нему или сначала скачайте его («download»).',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Политика корневых ключей ещё не опубликована: используются ключи, записанные в этой программе.',
        'No update file was found here: give its path, or download one first ("download").': 'Здесь файл обновления не найден: укажите путь к нему или сначала скачайте его («download»).',
        'Not offered: {0}': 'Не предлагается: {0}',
        'Not written: {0}': 'Не записывается: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'Ничто, подписанное LibreELEC Hades, не подтверждает этот файл.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Ничто подписанное, что читает система, не называет этот файл: при следующем запуске LibreELEC Hades спросит на своём экране, прежде чем установить его, а при Secure Boot не установит его.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Ничего не скопировано: система установила бы один из них вместо этого.',
        'Number of the drive (Enter: cancel):': 'Номер накопителя (Enter: отмена):',
        'Number of the release (Enter: the newest):': 'Номер выпуска (Enter: самый новый):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Продолжайте, только если знаете, откуда он (например, ваша собственная сборка). Введите {0}, чтобы продолжить:',
        'Only the keys written in this program are used.': 'Используются только ключи, записанные в этой программе.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Политика {0} корневых ключей: ключей {1}, нижний порог {2}, отозванных выпусков: {3}.',
        'Reading: {0}% ({1} / {2})': 'Чтение: {0}% ({1} / {2})',
        'Releases (newest first):': 'Выпуски (сначала новые):',
        'REMOVE': 'УДАЛИТЬ',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'Secure Boot сейчас выключен на этом компьютере: включите его в BIOS, чтобы запускать LibreELEC Hades с ним.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Для Secure Boot нужна программа openssl, которой нет в этой системе: установите её (пакет openssl) и запустите это снова или запишите без --secure-boot. Ничего не записано.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: принять ключ при первом запуске',
        'Secure Boot: one step the first time': 'Secure Boot: один шаг в первый раз',
        'serial {0}': 'серийный номер {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'SHA256SUMS и SHA256SUMS.sig рядом с этим файлом — не от одного выпуска, или один из них изменён. Положите рядом с ним оба файла выпуска этого файла (скачайте их снова, в отдельную папку) и запустите команду снова.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'SHA256SUMS или SHA256SUMS.sig рядом с этим файлом не удаётся прочитать.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig рядом с этим файлом не является подписью LibreELEC Hades. Скачайте выпуск снова.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'SHA256SUMS.sig рядом с этим файлом сделан не ключом LibreELEC Hades. Скачайте выпуск снова.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Подписано LibreELEC Hades: SHA256SUMS перечисляет его как {0} (ключ {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Подписано LibreELEC Hades: {0} называет его ({1}, {2}).',
        'Start with Secure Boot': 'Запускать с Secure Boot',
        'Stopped.': 'Остановлено.',
        'Stopped. The drive is left without a valid system: write it again.': 'Остановлено. На накопителе нет допустимой системы: запишите её снова.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Остановлено. Полученное сохранено: запустите то же скачивание снова, чтобы продолжить с этого места.',
        'The channel has no release to offer.': 'В канале нет выпуска, который можно предложить.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'Диагностика включена: LibreELEC Hades сохраняет то, что находит, в папке hades-diag, на части накопителя с именем LIBREELEC, и ничего никуда не отправляет. Чтобы отключить её, снова назовите там файл DIAG-ON.TXT именем DIAG-OFF.TXT.',
        'The download failed: {0}': 'Не удалось скачать: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'Накопитель изменился во время подготовки. Ничего не записано: начните заново.',
        'The drive gives another size than before. Nothing was written.': 'Накопитель сообщает размер, отличный от прежнего. Ничего не записано.',
        'The drives of this PC, and which can be written.': 'Накопители этого компьютера и какие из них можно записывать.',
        'The file changed while it was being copied. Nothing was left.': 'Файл изменился во время копирования. Ничего не осталось.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'В микропрограмме этого компьютера нет сертификата Microsoft, который используют загрузчики Linux («Microsoft 3rd Party UEFI CA»), поэтому Hades не запустится при включённом Secure Boot. В BIOS найдите «Allow Microsoft 3rd Party UEFI CA» или подобный пункт и включите его.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'При первом запуске Hades появляется синий экран (это нормально). Выберите «Enroll MOK», «Continue», «Yes», введите 4-значный код, который этот установщик покажет по завершении, и выберите «Reboot». Это делается один раз; после этого Hades запускается без вопросов.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'При первом запуске Hades появляется синий экран. Выберите «Enroll MOK», «Continue», «Yes», введите этот код и выберите «Reboot». Это спрашивается только один раз. Сохраните код до тех пор.',
        'The image does not fit on the drive.': 'Образ не помещается на накопитель.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'Образ закончился после {0} байт, а не {1}: он неполный.',
        'The image is larger than it says, or than the drive.': 'Образ больше, чем он сообщает, или чем накопитель.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'Установщик создаёт ключ, принадлежащий только этому компьютеру. Он хранится в хранилище Hades и больше нигде.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Не удалось создать ключ Secure Boot ({0}). Ничего не записано.',
        'The key slot of this image cannot be used ({0}).': 'Слот ключа этого образа нельзя использовать ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'Ключ, который хранит этот LibreELEC Hades, — не ключ его сертификата ({0}). Ничего не изменено. Обновите его изнутри LibreELEC Hades.',
        'The language of the texts (else that of the system).': 'Язык текстов (иначе язык системы).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'У LibreELEC Hades на этом накопителе есть сертификат Secure Boot, но его ключа больше нет в хранилище, и его обновления нельзя подписать. Запишите образ с --secure-boot (это сотрёт накопитель) или воспользуйтесь установщиком для Windows, который может создать ему новый ключ. Ничего не изменено.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Список выпусков НЕ подписан LibreELEC Hades, и ничего не скачивается: {0}',
        'The log, {0}, says why.': 'Причина указана в журнале {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'Манифест НЕ подписан LibreELEC Hades: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'Другие их копии там (например, SHA256SUMS (1)) тоже не от этого файла.',
        'The signed SHA256SUMS next to this file does not list it.': 'Подписанный SHA256SUMS рядом с этим файлом не содержит его.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'Подписанный SHA256SUMS рядом с этим файлом указывает для него другую контрольную сумму: он изменён. Скачайте его снова.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'В хранилище LibreELEC Hades на накопителе свободно {0}, а обновлению нужно {1} (файл и место, чтобы система могла его распаковать). Запустите LibreELEC Hades на этом накопителе один раз, если он ни разу не запускался (при первом запуске хранилище становится размером с накопитель), или освободите в нём немного места.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'В хранилище этого Hades ещё нет слота для ключа. Запустите Hades один раз с этой версией, выключите его и вернитесь, чтобы обновить с Secure Boot. Ничего не изменено.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'Хранилище этого Hades было выключено некорректно: запустите Hades, выключите его и обновите снова. Ничего не изменено.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'Система ещё не показывает разделы LibreELEC Hades на этом накопителе: отключите его и подключите снова.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Рядом с этим файлом есть SHA256SUMS.sig, но нет SHA256SUMS.',
        'There is no drive {0}.': 'Накопителя {0} нет.',
        'There is no file {0}.': 'Файла {0} нет.',
        'There is no room for three more entries in the folders of the image.': 'В папках образа нет места для ещё трёх записей.',
        'There is no SHA256SUMS.sig next to this file.': 'Рядом с этим файлом нет SHA256SUMS.sig.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'В системном разделе образа недостаточно места для Secure Boot.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Эти другие обновления лежат в его папке обновлений, и система установила бы одно из них вместо этого: {0}. Введите {1}, чтобы удалить их:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Этот накопитель будет СТЁРТ целиком и отдан только LibreELEC Hades:',
        'This image cannot start with Secure Boot.': 'Этот образ не может запускаться с Secure Boot.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'Этот образ не может запускаться с Secure Boot: в нём нет программ, которые нужны Secure Boot (shimx64.efi и mmx64.efi в папке /secureboot).',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Этот образ не может запускаться с Secure Boot: в нём уже есть {0}, значит, он уже был подготовлен к запуску с Secure Boot. Используйте образ в том виде, в каком он был скачан.',
        'This image has its diagnostics on already: what is written from it has them on.': 'В этом образе диагностика уже включена: записанное с него имеет её включённой.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'В этом образе LibreELEC Hades нет диагностики, которую можно включить: нужен более новый. Ничего не записано.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Этот LibreELEC Hades не запускается с Secure Boot, и обновление его не включает (для этого нужно заново записать его системный раздел). Запишите образ с --secure-boot (это сотрёт накопитель) или воспользуйтесь установщиком для Windows. Ничего не изменено.',
        'This Linux system uses it ({0}).': 'Его использует эта система Linux ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Для записи на накопитель нужны права root: запустите это через sudo.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'Не удалось сообщить этому компьютеру о накопителе: при запуске с Secure Boot он может задать вопрос на компьютере, прежде чем продолжить.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Этот компьютер не принял запрос, из-за которого синий экран сам предлагает ключ. При первом запуске выберите «Enroll key from disk», диск Hades, файл HADES-SB.CER, затем «Continue», «Yes» и «Reboot». Код не запрашивается.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Этот компьютер знает накопитель: при запуске с Secure Boot он без вопросов докажет, что это именно этот накопитель.',
        'This program is for Linux.': 'Эта программа предназначена для Linux.',
        'Unmounted {0}.': 'Размонтировано {0}.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Отключите накопитель и запустите с него компьютер (меню загрузки компьютера: F8, F11, F12 или Esc, в зависимости от производителя). При первом запуске хранилище становится размером с накопитель.',
        'UPDATE': 'ОБНОВИТЬ',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Обновляет LibreELEC Hades на накопителе, сохраняя его настройки.',
        'Use {0}? (yes/no)': 'Использовать {0}? (да/нет)',
        'VERSION': 'ВЕРСИЯ',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'То, что дал GitHub, НЕ подписано LibreELEC Hades, и ничего не скачивается: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': 'Что он записывает в микропрограмму этого компьютера, один раз, по завершении: запрос размером около 1 КБ, чтобы загрузчик Hades (shim) предложил этот ключ при следующем запуске Hades, и запись об этом накопителе в списке накопителей Hades, которые запускает этот компьютер (HadesDrives), чтобы он узнал накопитель при первом запуске. Больше ничего: он не меняет списки Secure Boot компьютера (db, KEK, PK, dbx), порядок загрузки или запуск другой системы, и ничего из него не остаётся работать.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'Прочитанное обратно НЕ совпадает с образом: накопитель может выходить из строя. Не используйте его; запишите снова или используйте другой накопитель.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'Прочитанное обратно с накопителя НЕ совпадает с файлом: накопитель может выходить из строя. Ничего не осталось.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'При запуске с Secure Boot загрузчик Hades (он из Debian 13) обновляет в микропрограмме список, блокирующий старые загрузчики Linux с известными ошибками (до февраля 2025). Если на этом компьютере есть другой Linux с Secure Boot, не обновлявшийся с тех пор, сначала обновите его. Windows это не затрагивает.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': 'С --secure-boot обновлению нужно подписанное подтверждение его выпуска рядом с ним (SHA256SUMS и его подпись или то, что «download» хранит вместе с ним): LibreELEC Hades с Secure Boot больше ничего не устанавливает сам. Ничего не скопировано.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'С включённой диагностикой: файл DIAG-ON.TXT и строка ядра диагностики, как она есть в образе ({0} и {1} мест, ожидалось по 8): система включает её с запуска после первого.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'С включённой диагностикой: файл DIAG-ON.TXT и строка ядра диагностики в его 8 пунктах (initcall_debug=1 log_buf_len=1M), с самого первого запуска.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Записывает образ на USB-накопитель или карту памяти (стирая её); --diagnostics: с включённой диагностикой.',
        'Writing failed: {0}. The drive is left without a valid system.': 'Запись не удалась: {0}. На накопителе нет допустимой системы.',
        'Writing. Do not unplug the drive until this says it is done.': 'Идёт запись. Не отключайте накопитель, пока здесь не будет сказано, что всё готово.',
        'Writing: {0}% ({1} / {2})': 'Запись: {0}% ({1} / {2})',
        'yes': 'да',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Ваши настройки и дополнения сохраняются. Введите {0}, чтобы скопировать обновление на накопитель:',
        '{0} B': '{0} Б',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0} нельзя установить поверх LibreELEC Hades на накопителе (он для этого слишком стар): вместо этого запишите его образ («write»: он стирает накопитель).',
        '{0} cannot be mounted: {1}': '{0} не удаётся смонтировать: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} не удаётся открыть в монопольном режиме ({1}): что-то ещё его использует. Ничего не записано.',
        '{0} cannot be read as an image: {1}': '{0} не удаётся прочитать как образ: {1}',
        '{0} cannot be read: {1}': 'Не удаётся прочитать {0}: {1}',
        '{0} cannot be unmounted: {1}': '{0} не удаётся размонтировать: {1}',
        '{0} cannot be updated. {1}': '{0} нельзя обновить. {1}',
        '{0} cannot be written. {1}': '{0} нельзя записать. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0} не удалось размонтировать: {1}. Размонтируйте его перед отключением накопителя.',
        '{0} GB': '{0} ГБ',
        '{0} is a folder: remove it by hand.': '{0} — это папка: удалите её вручную.',
        '{0} is mounted from it: unmount it first.': '{0} смонтирован с него: сначала размонтируйте его.',
        '{0} is not a folder that can be written.': '{0} — не папка, в которую можно записывать.',
        '{0} is not a folder.': '{0} — не папка.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} — не имя файла обновления (буквы, цифры, «.», «_» и «-», заканчивающееся на .tar).',
        '{0} is not one of the releases offered.': '{0} — не один из предлагаемых выпусков.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} — не самый новый выпуск. Не проверено, что возврат к нему сохраняет всё, что сохранил более новый выпуск: настройки, известные только более новому выпуску, могут быть потеряны или проигнорированы.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} старше, чем LibreELEC Hades на накопителе: более старый выпуск не устанавливается из файла, положенного вручную. Чтобы вернуться, используйте Настройки > LibreELEC > Обновления > Доступные версии в LibreELEC Hades или запишите образ этого выпуска («write»: он стирает накопитель).',
        '{0} is there already and is not that file: move it away first.': '{0} уже есть, и это не тот файл: сначала переместите его.',
        '{0} is there already, whole.': '{0} уже есть, целиком.',
        '{0} MB': '{0} МБ',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '{0} рядом с этим файлом не принимается: его не удаётся прочитать, или его подпись LibreELEC Hades не сходится.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '{0} рядом с этим файлом подписан корневым ключом LibreELEC Hades: используются ключи его политики {1}.',
        '{0} TB': '{0} ТБ',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'tr': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': "(2.0'dan eski bir LibreELEC Hades bu listeyi okumaz: önce ekranında sorar.)",
        '(the newest)': '(en yeni)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(Sistem sürücünün yeni bölümlerini henüz okumadı ({0}): görmek için sürücüyü çıkarıp yeniden takın.)',
        '(update file only)': '(yalnızca güncelleme dosyası)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('(LibreELEC Hades tarafından geri çekilen {0} sürüm sunulmaz.)', '(LibreELEC Hades tarafından geri çekilen {0} sürüm sunulmaz.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: {0} değerlerinden biri olmalı, {1} değil',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: Secure Boot ile başlayan bir LibreELEC Hades için: anahtarı ve sertifikası denetlenir, güncellemenin imzalı kanıtı istenir ve bu bilgisayar sürücüyü tanır. Secure Boot\'u açmaz: bunun için sistem bölümünün yeniden yazılması gerekir ve bunu burada yalnızca "write" yapar.',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: Secure Boot ile, burada oluşturulan ve yalnızca sürücünün deposunda saklanan bu bilgisayara ait bir anahtarla başlar (openssl programı gerekir).',
        'A release that LibreELEC Hades has withdrawn: it is not written': "LibreELEC Hades'in geri çektiği bir sürüm: yazılmaz",
        'An update is the .tar file of a release.': 'Güncelleme, bir sürümün .tar dosyasıdır.',
        'Asking GitHub for the releases of LibreELEC Hades...': "GitHub'dan LibreELEC Hades sürümleri isteniyor...",
        'Cancelled.': 'İptal edildi.',
        'Cancelled. Nothing was copied.': 'İptal edildi. Hiçbir şey kopyalanmadı.',
        'Cancelled. Nothing was written.': 'İptal edildi. Hiçbir şey yazılmadı.',
        'Cancelled: give the path of the file.': 'İptal edildi: dosyanın yolunu verin.',
        'Checking {0}...': '{0} denetleniyor...',
        'Checking: {0}% ({1} / {2})': 'Denetleniyor: %{0} ({1} / {2})',
        'Checks a file against the signatures next to it.': 'Bir dosyayı yanındaki imzalara göre denetler.',
        'CONTINUE': 'DEVAM',
        'Copying...': 'Kopyalanıyor...',
        'DEVICE': 'AYGIT',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': "Bitti: {0}, sürücünün güncelleme klasöründe, yazıldı ve geri okundu. LibreELEC Hades'i buradan başlatın: güncellemeyi yükler ve yeniden başlar.",
        'Done: {0} written and read back, identical (SHA-256 {1}...).': 'Bitti: {0} yazıldı ve geri okundu, aynı (SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': "Bitti: {0}, boyutu ve SHA-256'sı imzalı listeyle aynı.",
        'Downloading {0} ({1})...': '{0} indiriliyor ({1})...',
        'Downloading: {0}% ({1} / {2})': 'İndiriliyor: %{0} ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': "GitHub'dan bir sürüm indirir, imzasına göre denetler.",
        'Drives of this PC:': 'Bu bilgisayarın sürücüleri:',
        'Every release of the list has been withdrawn.': 'Listedeki her sürüm geri çekildi.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'Üzerindeki her şey kaybolur. Silmek ve görüntüyü yazmak için sürücünün adını ({0}) yazın:',
        'FILE': 'DOSYA',
        'FOLDER': 'KLASÖR',
        'GitHub could not be asked: {0}': "GitHub'a sorulamadı: {0}",
        'Give the file to check.': 'Denetlenecek dosyayı verin.',
        'IMAGE': 'GÖRÜNTÜ',
        'It can be written.': 'Yazılabilir.',
        'It has no LibreELEC Hades.': 'Üzerinde LibreELEC Hades yok.',
        'It holds {0}.': '{0} içeriyor.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': '{0} sürümünü bir sonraki başlatmada kendi kendine yükler: imzalı {1}, güncelleme dosyasının yanına kopyalanır ve sistem onu denetler.',
        'It is a boot area of a memory chip.': 'Bir bellek yongasının önyükleme alanıdır.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Bilgisayarın içindeki bir disk ({0}): oraya yüklemek için Windows yükleyicisini veya LibreELEC Hades USB sürücüsünün "Installer" girdisini kullanın.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'Bilgisayarın içindeki bir disk: oraya yüklemek için Windows yükleyicisini veya LibreELEC Hades USB sürücüsünün "Installer" girdisini kullanın.',
        'It is not an image of a disk (its size).': 'Bir disk görüntüsü değil (boyutu).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'LibreELEC Hades görüntüleri gibi GPT bölüm tablolu bir disk görüntüsü değil.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'Kopyalanmaz: LibreELEC Hades geri çekilmiş bir sürümü yüklemezdi.',
        'It is not used: what is signed next to it does not match it.': 'Kullanılmaz: yanında imzalanan şey onunla eşleşmiyor.',
        'It is not written: what is signed next to it does not match it.': 'Yazılmaz: yanında imzalanan şey onunla eşleşmiyor.',
        'It is read only.': 'Salt okunur.',
        'It is too small ({0}; the image needs {1}).': 'Çok küçük ({0}; görüntü {1} gerektiriyor).',
        'Its partition table cannot be read.': 'Bölüm tablosu okunamıyor.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades bu sürümü ({0}) GERİ ÇEKTİ: ilkesi artık yüklenmesine izin vermiyor (büyük olasılıkla bir güvenlik sorunu). Daha yenisini kullanın.',
        'LibreELEC Hades installer for Linux {0}': 'Linux için LibreELEC Hades yükleyicisi {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'Üzerinde LibreELEC Hades var: sürümü burada okunamıyor',
        'LibreELEC Hades on it: {0}': 'Üzerinde LibreELEC Hades var: {0}',
        'Next: sudo python3 {0} {1} "{2}"': 'Sonraki: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': 'Hiçbir sürücü kullanılamıyor. USB sürücüyü veya bellek kartını takın, birkaç saniye bekleyin ve bunu yeniden çalıştırın.',
        'No image was found here: give its path, or download one first ("download").': 'Burada görüntü bulunamadı: yolunu verin veya önce bir tane indirin ("download").',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'Kök anahtarların ilkesi henüz yayımlanmadı: bu programda yazılı anahtarlar kullanılır.',
        'No update file was found here: give its path, or download one first ("download").': 'Burada güncelleme dosyası bulunamadı: yolunu verin veya önce bir tane indirin ("download").',
        'Not offered: {0}': 'Sunulmuyor: {0}',
        'Not written: {0}': 'Yazılmadı: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': "LibreELEC Hades'in imzaladığı hiçbir şey bu dosyayı doğrulamıyor.",
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Sistemin okuduğu imzalı hiçbir şey bu dosyayı adlandırmıyor: bir sonraki başlatmada LibreELEC Hades onu yüklemeden önce ekranında sorar ve Secure Boot ile yüklemez.',
        'Nothing was copied: the system would install one of those in place of this one.': 'Hiçbir şey kopyalanmadı: sistem bunun yerine onlardan birini yüklerdi.',
        'Number of the drive (Enter: cancel):': 'Sürücünün numarası (Enter: iptal):',
        'Number of the release (Enter: the newest):': 'Sürümün numarası (Enter: en yeni):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Yalnızca nereden geldiğini biliyorsanız devam edin (örneğin kendi derlemeniz). Devam etmek için {0} yazın:',
        'Only the keys written in this program are used.': 'Yalnızca bu programda yazılı anahtarlar kullanılır.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Kök anahtarların {0} ilkesi: {1} anahtar, alt sınır {2}, geri çekilen sürümler: {3}.',
        'Reading: {0}% ({1} / {2})': 'Okunuyor: %{0} ({1} / {2})',
        'Releases (newest first):': 'Sürümler (en yeni önce):',
        'REMOVE': 'KALDIR',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': "Secure Boot şu anda bu bilgisayarda kapalı: LibreELEC Hades'i onunla başlatmak için BIOS'ta açın.",
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot için bu sistemde olmayan openssl programı gerekir: onu yükleyin (openssl paketi) ve bunu yeniden çalıştırın ya da --secure-boot olmadan yazın. Hiçbir şey yazılmadı.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: anahtarı ilk başlatmada kabul edin',
        'Secure Boot: one step the first time': 'Secure Boot: ilk seferde tek bir adım',
        'serial {0}': 'seri no {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'Bu dosyanın yanındaki SHA256SUMS ve SHA256SUMS.sig aynı sürümden değil veya biri değiştirilmiş. Bu dosyanın sürümüne ait ikisini yanına koyun (yeniden, kendi klasörlerine indirin) ve komutu yeniden çalıştırın.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'Bu dosyanın yanındaki SHA256SUMS veya SHA256SUMS.sig okunamıyor.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'Bu dosyanın yanındaki SHA256SUMS.sig bir LibreELEC Hades imzası değil. Sürümü yeniden indirin.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'Bu dosyanın yanındaki SHA256SUMS.sig bir LibreELEC Hades anahtarıyla yapılmamış. Sürümü yeniden indirin.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'LibreELEC Hades tarafından imzalandı: SHA256SUMS bunu {0} olarak listeliyor (anahtar {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'LibreELEC Hades tarafından imzalandı: {0} bunu adlandırıyor ({1}, {2}).',
        'Start with Secure Boot': 'Secure Boot ile başlat',
        'Stopped.': 'Durduruldu.',
        'Stopped. The drive is left without a valid system: write it again.': 'Durduruldu. Sürücüde geçerli bir sistem kalmadı: yeniden yazın.',
        'Stopped. What came is kept: run the same download again to go on from there.': 'Durduruldu. Gelenler saklandı: kaldığı yerden devam etmek için aynı indirmeyi yeniden çalıştırın.',
        'The channel has no release to offer.': 'Kanalda sunulacak bir sürüm yok.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': 'Tanılama açık: LibreELEC Hades bulduklarını sürücünün LIBREELEC adlı bölümündeki hades-diag klasöründe saklar ve hiçbir yere bir şey göndermez. Kapatmak için oradaki DIAG-ON.TXT dosyasının adını yeniden DIAG-OFF.TXT yapın.',
        'The download failed: {0}': 'İndirme başarısız oldu: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': 'Sürücü hazırlanırken değişti. Hiçbir şey yazılmadı: baştan başlayın.',
        'The drive gives another size than before. Nothing was written.': 'Sürücü öncekinden farklı bir boyut bildiriyor. Hiçbir şey yazılmadı.',
        'The drives of this PC, and which can be written.': 'Bu bilgisayarın sürücüleri ve hangilerine yazılabileceği.',
        'The file changed while it was being copied. Nothing was left.': 'Dosya kopyalanırken değişti. Hiçbir şey bırakılmadı.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': "Bu bilgisayarın bellenimi, Linux önyükleme programlarının kullandığı Microsoft sertifikasına (“Microsoft 3rd Party UEFI CA”) sahip değil, bu yüzden Hades Secure Boot açıkken başlamaz. BIOS'ta “Allow Microsoft 3rd Party UEFI CA” veya benzerini bulun ve açın.",
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Hades ilk kez başladığında mavi bir ekran görünür (normaldir). “Enroll MOK”, “Continue”, “Yes” seçin, bu yükleyicinin bitince size gösterdiği 4 haneli kodu yazın ve “Reboot” seçin. Bir kez yapılır; bundan sonra Hades soru sormadan başlar.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Hades ilk kez başladığında mavi bir ekran görünür. “Enroll MOK”, “Continue”, “Yes” seçin, bu kodu yazın ve “Reboot” seçin. Yalnızca bir kez sorulur. Kodu o zamana kadar saklayın.',
        'The image does not fit on the drive.': 'Görüntü sürücüye sığmıyor.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'Görüntü {1} değil, {0} bayttan sonra bitti: tam değil.',
        'The image is larger than it says, or than the drive.': 'Görüntü, bildirdiğinden veya sürücüden büyük.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'Yükleyici yalnızca bu bilgisayara ait bir anahtar oluşturur. Hades deposunda saklanır, başka hiçbir yerde değil.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Secure Boot anahtarı oluşturulamadı ({0}). Hiçbir şey yazılmadı.',
        'The key slot of this image cannot be used ({0}).': 'Bu görüntünün anahtar yuvası kullanılamıyor ({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': "Bu LibreELEC Hades'in sakladığı anahtar, sertifikasının anahtarı değil ({0}). Hiçbir şey değiştirilmedi. Onu LibreELEC Hades'in içinden güncelleyin.",
        'The language of the texts (else that of the system).': 'Metinlerin dili (yoksa sistemin dili).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': "Bu sürücüdeki LibreELEC Hades'in bir Secure Boot sertifikası var, ancak anahtarı artık deposunda değil ve güncellemeleri imzalanamıyor. Görüntüyü --secure-boot ile yazın (sürücüyü siler) ya da ona yeni bir anahtar oluşturabilen Windows yükleyicisini kullanın. Hiçbir şey değiştirilmedi.",
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Sürümler listesi LibreELEC Hades tarafından İMZALANMAMIŞ ve hiçbir şey indirilmiyor: {0}',
        'The log, {0}, says why.': 'Nedeni günlükte yazıyor: {0}.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'Manifest LibreELEC Hades tarafından İMZALANMAMIŞ: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'Orada bunların diğer kopyaları (SHA256SUMS (1) gibi) de bu dosyaya ait değil.',
        'The signed SHA256SUMS next to this file does not list it.': 'Bu dosyanın yanındaki imzalı SHA256SUMS onu listelemiyor.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'Bu dosyanın yanındaki imzalı SHA256SUMS onun için başka bir sağlama toplamı veriyor: değiştirilmiş. Yeniden indirin.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'Sürücüdeki LibreELEC Hades deposunda {0} boş yer var ve güncelleme {1} gerektiriyor (dosya ve sistemin açması için yer). LibreELEC Hades hiç başlatılmadıysa bu sürücüde bir kez başlatın (ilk başlatma depoyu sürücü kadar büyük yapar) veya içinde biraz yer açın.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': "Bu Hades'in deposunda henüz anahtar yuvası yok. Hades'i bu sürümle bir kez başlatın, kapatın ve Secure Boot ile güncellemek için geri gelin. Hiçbir şey değiştirilmedi.",
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': "Bu Hades'in deposu düzgün kapatılmamış: Hades'i başlatın, kapatın ve yeniden güncelleyin. Hiçbir şey değiştirilmedi.",
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'Sistem bu sürücüdeki LibreELEC Hades bölümlerini henüz göstermiyor: sürücüyü çıkarıp yeniden takın.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'Bu dosyanın yanında bir SHA256SUMS.sig var, ancak SHA256SUMS yok.',
        'There is no drive {0}.': '{0} sürücüsü yok.',
        'There is no file {0}.': '{0} dosyası yok.',
        'There is no room for three more entries in the folders of the image.': 'Görüntünün klasörlerinde üç girdi daha için yer yok.',
        'There is no SHA256SUMS.sig next to this file.': 'Bu dosyanın yanında SHA256SUMS.sig yok.',
        'There is not enough room in the system partition of the image for Secure Boot.': 'Görüntünün sistem bölümünde Secure Boot için yeterli yer yok.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'Bu diğer güncellemeler güncelleme klasöründe ve sistem bunun yerine onlardan birini yüklerdi: {0}. Kaldırmak için {1} yazın:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Bu sürücü bütünüyle SİLİNECEK ve yalnızca LibreELEC Hades için bırakılacak:',
        'This image cannot start with Secure Boot.': 'Bu görüntü Secure Boot ile başlayamaz.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': "Bu görüntü Secure Boot ile başlayamaz: Secure Boot'un ihtiyaç duyduğu programları içermiyor (/secureboot klasöründeki shimx64.efi ve mmx64.efi).",
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'Bu görüntü Secure Boot ile başlayamaz: içinde zaten {0} var, yani daha önce Secure Boot ile başlayacak şekilde hazırlanmış. Görüntüyü indirildiği haliyle kullanın.',
        'This image has its diagnostics on already: what is written from it has them on.': 'Bu görüntüde tanılama zaten açık: ondan yazılanda da açık olur.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': "LibreELEC Hades'in bu görüntüsünde açılacak tanılama yok: daha yenisi gerekir. Hiçbir şey yazılmadı.",
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'Bu LibreELEC Hades Secure Boot ile başlamıyor ve bir güncelleme onu açmaz (bunun için sistem bölümünün yeniden yazılması gerekir). Görüntüyü --secure-boot ile yazın (sürücüyü siler) ya da Windows yükleyicisini kullanın. Hiçbir şey değiştirilmedi.',
        'This Linux system uses it ({0}).': 'Bu Linux sistemi onu kullanıyor ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Bir sürücüye yazmak için root hakları gerekir: sudo ile çalıştırın.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'Sürücü bu bilgisayara tanıtılamadı: Secure Boot ile başladığında, devam etmeden önce bilgisayarda bir soru sorabilir.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'Bu bilgisayar, mavi ekranın anahtarı kendisinin sunmasını sağlayan isteği kabul etmedi. İlk başlatmada “Enroll key from disk”, Hades diskini, HADES-SB.CER dosyasını, sonra “Continue”, “Yes” ve “Reboot” seçin. Kod istenmez.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'Bu bilgisayar sürücüyü tanıyor: Secure Boot ile başladığında, sormadan bu sürücü olduğunu kanıtlar.',
        'This program is for Linux.': 'Bu program Linux içindir.',
        'Unmounted {0}.': '{0} bağlantısı kesildi.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Sürücüyü çıkarın ve bilgisayarı ondan başlatın (bilgisayarın önyükleme menüsü: üreticiye göre F8, F11, F12 veya Esc). İlk başlatma depoyu sürücü kadar büyük yapar.',
        'UPDATE': 'GÜNCELLE',
        'Updates LibreELEC Hades on a drive, keeping its settings.': "Bir sürücüdeki LibreELEC Hades'i ayarlarını koruyarak günceller.",
        'Use {0}? (yes/no)': '{0} kullanılsın mı? (evet/hayır)',
        'VERSION': 'SÜRÜM',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': "GitHub'ın verdiği LibreELEC Hades tarafından İMZALANMAMIŞ ve hiçbir şey indirilmiyor: {0}",
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': "Bitince bu bilgisayarın bellenimine bir kez yazdığı şey: Hades'in önyükleme programının (shim) bu anahtarı Hades'in bir sonraki başlatılışında sunması için yaklaşık 1 KB'lık bir istek ve bu sürücünün, bu bilgisayarın başlattığı Hades sürücüleri listesindeki kaydı (HadesDrives); böylece sürücüyü ilk başlatılışında tanır. Başka hiçbir şey: bilgisayarın Secure Boot listelerini (db, KEK, PK, dbx), önyükleme sırasını veya başka bir sistemin başlatılmasını değiştirmez ve hiçbir parçası çalışır durumda kalmaz.",
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'Geri okunan görüntüyle EŞLEŞMİYOR: sürücü bozuluyor olabilir. Kullanmayın; yeniden yazın veya başka bir sürücü kullanın.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'Sürücüden geri okunan dosyayla EŞLEŞMİYOR: sürücü bozuluyor olabilir. Hiçbir şey bırakılmadı.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': "Secure Boot ile başladığında Hades'in önyükleme programı (Debian 13'ten gelir), bellenimde bilinen hataları olan eski Linux önyükleyicilerini (Şubat 2025'ten öncekileri) engelleyen bir listeyi günceller. Bu bilgisayarda o zamandan beri güncellenmemiş Secure Boot'lu başka bir Linux varsa önce onu güncelleyin. Windows etkilenmez.",
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': '--secure-boot ile güncellemenin yanında sürümünün imzalı kanıtı bulunmalıdır (SHA256SUMS ve imzası ya da "download" komutunun onunla birlikte sakladığı şey): Secure Boot ile LibreELEC Hades kendiliğinden başka hiçbir şey yüklemez. Hiçbir şey kopyalanmadı.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': 'Tanılama açık: DIAG-ON.TXT dosyası ve tanılamanın çekirdek satırı görüntüdeki haliyle ({0} ve {1} yerde, her birinden 8 bekleniyordu): sistem onu ilk başlatmadan sonraki başlatmadan itibaren açar.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': 'Tanılama açık: DIAG-ON.TXT dosyası ve tanılamanın çekirdek satırı 8 girdisinde (initcall_debug=1 log_buf_len=1M), en ilk başlatmadan itibaren.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'Bir görüntüyü USB sürücüye veya bellek kartına yazar (siler); --diagnostics: tanılama açık olarak.',
        'Writing failed: {0}. The drive is left without a valid system.': 'Yazma başarısız oldu: {0}. Sürücüde geçerli bir sistem kalmadı.',
        'Writing. Do not unplug the drive until this says it is done.': 'Yazılıyor. Burada bittiği yazana kadar sürücüyü çıkarmayın.',
        'Writing: {0}% ({1} / {2})': 'Yazılıyor: %{0} ({1} / {2})',
        'yes': 'evet',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': 'Ayarlarınız ve eklentileriniz korunur. Güncellemeyi sürücüye kopyalamak için {0} yazın:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0}, sürücüdeki LibreELEC Hades\'in üzerine yüklenemez (ona göre çok eski): bunun yerine görüntüsünü yazın ("write": sürücüyü siler).',
        '{0} cannot be mounted: {1}': '{0} bağlanamıyor: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} yalnızca kendisi için açılamıyor ({1}): bir şey hâlâ kullanıyor. Hiçbir şey yazılmadı.',
        '{0} cannot be read as an image: {1}': '{0} görüntü olarak okunamıyor: {1}',
        '{0} cannot be read: {1}': '{0} okunamıyor: {1}',
        '{0} cannot be unmounted: {1}': '{0} bağlantısı kesilemiyor: {1}',
        '{0} cannot be updated. {1}': '{0} güncellenemez. {1}',
        '{0} cannot be written. {1}': '{0} yazılamaz. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0} bağlantısı kesilemedi: {1}. Sürücüyü çıkarmadan önce bağlantısını kesin.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} bir klasör: elle kaldırın.',
        '{0} is mounted from it: unmount it first.': '{0} ondan bağlanmış: önce bağlantısını kesin.',
        '{0} is not a folder that can be written.': '{0} yazılabilir bir klasör değil.',
        '{0} is not a folder.': '{0} bir klasör değil.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} bir güncelleme dosyası adı değil (harfler, rakamlar, ".", "_" ve "-"; .tar ile biter).',
        '{0} is not one of the releases offered.': '{0} sunulan sürümlerden biri değil.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} en yeni sürüm değil. Ona geri dönmenin daha yeni bir sürümün kaydettiği her şeyi koruduğu doğrulanmadı: yalnızca daha yeni bir sürümün bildiği ayarlar kaybolabilir veya yok sayılabilir.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0}, sürücüdeki LibreELEC Hades\'ten eski: eski bir sürüm elle konan dosyadan yüklenmez. Geri dönmek için LibreELEC Hades\'te Ayarlar > LibreELEC > Güncellemeler > Kullanılabilir Sürümler\'i kullanın veya o sürümün görüntüsünü yazın ("write": sürücüyü siler).',
        '{0} is there already and is not that file: move it away first.': '{0} zaten orada ve o dosya değil: önce başka yere taşıyın.',
        '{0} is there already, whole.': '{0} zaten orada, tam.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': 'Bu dosyanın yanındaki {0} dikkate alınmıyor: okunamıyor veya LibreELEC Hades imzası tutmuyor.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': 'Bu dosyanın yanındaki {0}, bir LibreELEC Hades kök anahtarıyla imzalanmış: {1} ilkesinin anahtarları kullanılır.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'zh_cn': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '（早于 2.0 的 LibreELEC Hades 不会读取该列表：它会先在屏幕上询问。）',
        '(the newest)': '（最新）',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '（系统尚未读取到该驱动器上的新分区（{0}）：请拔出后重新插入，即可看到它们。）',
        '(update file only)': '（仅更新文件）',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('（LibreELEC Hades 已撤回的 {0} 个版本不会提供。）',),
        '({0})': '（{0}）',
        '--language: one of {0}, not {1}': '--language：必须是 {0} 之一，而不是 {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot：用于以 Secure Boot 启动的 LibreELEC Hades：会检查它的密钥和证书，要求提供更新的已签名证明，并让这台电脑认识该驱动器。它不会开启 Secure Boot：那需要重新写入它的系统分区，而在这里只有“write”会这样做。',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot：以 Secure Boot 启动，使用这台电脑的密钥，该密钥在此生成，只保存在驱动器的存储中（需要 openssl 程序）。',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'LibreELEC Hades 已撤回的版本：不会写入',
        'An update is the .tar file of a release.': '更新是某个版本的 .tar 文件。',
        'Asking GitHub for the releases of LibreELEC Hades...': '正在向 GitHub 查询 LibreELEC Hades 的版本……',
        'Cancelled.': '已取消。',
        'Cancelled. Nothing was copied.': '已取消。未复制任何内容。',
        'Cancelled. Nothing was written.': '已取消。未写入任何内容。',
        'Cancelled: give the path of the file.': '已取消：请提供文件的路径。',
        'Checking {0}...': '正在检查 {0}……',
        'Checking: {0}% ({1} / {2})': '正在检查：{0}%（{1} / {2}）',
        'Checks a file against the signatures next to it.': '根据旁边的签名检查文件。',
        'CONTINUE': '继续',
        'Copying...': '正在复制……',
        'DEVICE': '设备',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': '完成：{0} 已写入该驱动器的更新文件夹，并已回读验证。请从该驱动器启动 LibreELEC Hades：它会安装更新并重新启动。',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': '完成：已写入 {0} 并回读，内容一致（SHA-256 {1}……）。',
        'Done: {0}, its size and SHA-256 those of the signed list.': '完成：{0}，其大小和 SHA-256 与已签名的列表一致。',
        'Downloading {0} ({1})...': '正在下载 {0}（{1}）……',
        'Downloading: {0}% ({1} / {2})': '正在下载：{0}%（{1} / {2}）',
        'Downloads a release from GitHub, checked against its signature.': '从 GitHub 下载某个版本，并根据其签名进行检查。',
        'Drives of this PC:': '此电脑的驱动器：',
        'Every release of the list has been withdrawn.': '列表中的所有版本均已被撤回。',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': '其上的所有内容都将丢失。请输入该驱动器的名称（{0}）以清除它并写入镜像：',
        'FILE': '文件',
        'FOLDER': '文件夹',
        'GitHub could not be asked: {0}': '无法向 GitHub 查询：{0}',
        'Give the file to check.': '请提供要检查的文件。',
        'IMAGE': '镜像',
        'It can be written.': '可以写入。',
        'It has no LibreELEC Hades.': '其中没有 LibreELEC Hades。',
        'It holds {0}.': '其中有 {0}。',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': '下次启动时它会自动安装 {0}：已签名的 {1} 会复制到更新文件旁边，系统会对其进行检查。',
        'It is a boot area of a memory chip.': '它是存储芯片的引导区。',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': '它是电脑内部的磁盘（{0}）：要安装到那里，请使用 Windows 版安装程序，或 LibreELEC Hades USB 驱动器的“Installer”条目。',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': '它是电脑内部的磁盘：要安装到那里，请使用 Windows 版安装程序，或 LibreELEC Hades USB 驱动器的“Installer”条目。',
        'It is not an image of a disk (its size).': '它不是磁盘镜像（根据其大小判断）。',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': '它不是带有 GPT 分区表的磁盘镜像，而 LibreELEC Hades 的镜像都是如此。',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': '未复制：LibreELEC Hades 不会安装已被撤回的版本。',
        'It is not used: what is signed next to it does not match it.': '不使用它：其旁边的签名与它不匹配。',
        'It is not written: what is signed next to it does not match it.': '未写入：其旁边的签名与它不匹配。',
        'It is read only.': '它是只读的。',
        'It is too small ({0}; the image needs {1}).': '它太小了（{0}；镜像需要 {1}）。',
        'Its partition table cannot be read.': '无法读取其分区表。',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades 已撤回此版本（{0}）：其策略不再允许安装它（很可能是存在安全问题）。请使用较新的版本。',
        'LibreELEC Hades installer for Linux {0}': '适用于 Linux 的 LibreELEC Hades 安装程序 {0}',
        'LibreELEC Hades on it: its version cannot be read here': '其中的 LibreELEC Hades：在此处无法读取其版本',
        'LibreELEC Hades on it: {0}': '其中的 LibreELEC Hades：{0}',
        'Next: sudo python3 {0} {1} "{2}"': '下一步：sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': '没有可用的驱动器。请插入 USB 驱动器或存储卡，等待几秒钟后再次运行。',
        'No image was found here: give its path, or download one first ("download").': '这里没有找到镜像：请提供其路径，或先下载一个（“download”）。',
        'No policy of the root keys is published yet: the keys written in this program are used.': '尚未发布根密钥的策略：使用写在本程序中的密钥。',
        'No update file was found here: give its path, or download one first ("download").': '这里没有找到更新文件：请提供其路径，或先下载一个（“download”）。',
        'Not offered: {0}': '不提供：{0}',
        'Not written: {0}': '未写入：{0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'LibreELEC Hades 没有签名为此文件作保。',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': '系统读取的已签名文件中没有提到此文件：下次启动时，LibreELEC Hades 会先在屏幕上询问，然后才安装它；启用 Secure Boot 时则不会安装它。',
        'Nothing was copied: the system would install one of those in place of this one.': '未复制：系统会安装其中之一，而不是这个文件。',
        'Number of the drive (Enter: cancel):': '驱动器编号（按 Enter：取消）：',
        'Number of the release (Enter: the newest):': '版本编号（按 Enter：最新版）：',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': '只有在你知道它的来源时才继续（例如你自己构建的镜像）。输入 {0} 继续：',
        'Only the keys written in this program are used.': '仅使用写在本程序中的密钥。',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': '根密钥策略 {0}：{1} 个密钥，下限 {2}，已撤回的版本：{3}。',
        'Reading: {0}% ({1} / {2})': '正在读取：{0}%（{1} / {2}）',
        'Releases (newest first):': '版本（最新的在前）：',
        'REMOVE': '移除',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': '这台电脑目前已关闭 Secure Boot：请在 BIOS 中开启它，才能以它启动 LibreELEC Hades。',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot 需要 openssl 程序，而此系统没有：请安装它（openssl 软件包）后重新运行，或者不带 --secure-boot 写入。未写入任何内容。',
        'Secure Boot: accept the key on the first start': 'Secure Boot：首次启动时接受密钥',
        'Secure Boot: one step the first time': 'Secure Boot：首次需要一个步骤',
        'serial {0}': '序列号 {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": '此文件旁边的 SHA256SUMS 和 SHA256SUMS.sig 不属于同一个版本，或其中之一已被更改。请把此文件所属版本的这两个文件放到它旁边（重新下载，放到单独的文件夹中），然后重新运行该命令。',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': '无法读取此文件旁边的 SHA256SUMS 或 SHA256SUMS.sig。',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': '此文件旁边的 SHA256SUMS.sig 不是 LibreELEC Hades 的签名。请重新下载该版本。',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': '此文件旁边的 SHA256SUMS.sig 不是用 LibreELEC Hades 的密钥生成的。请重新下载该版本。',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': '由 LibreELEC Hades 签名：SHA256SUMS 将其列为 {0}（密钥 {1}）。',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': '由 LibreELEC Hades 签名：{0} 提到了它（{1}，{2}）。',
        'Start with Secure Boot': '以 Secure Boot 启动',
        'Stopped.': '已停止。',
        'Stopped. The drive is left without a valid system: write it again.': '已停止。驱动器上没有有效的系统：请重新写入。',
        'Stopped. What came is kept: run the same download again to go on from there.': '已停止。已收到的内容会保留：再次运行同一个下载，即可从该处继续。',
        'The channel has no release to offer.': '该频道没有可提供的版本。',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': '诊断已开启：LibreELEC Hades 会把发现的内容保存在驱动器上名为 LIBREELEC 的部分的 hades-diag 文件夹中，不会向任何地方发送任何内容。要关闭它，请把那里的 DIAG-ON.TXT 文件重新命名为 DIAG-OFF.TXT。',
        'The download failed: {0}': '下载失败：{0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': '驱动器在准备过程中发生了变化。未写入任何内容：请重新开始。',
        'The drive gives another size than before. Nothing was written.': '驱动器给出的大小与之前不同。未写入任何内容。',
        'The drives of this PC, and which can be written.': '这台电脑的驱动器，以及哪些可以写入。',
        'The file changed while it was being copied. Nothing was left.': '文件在复制过程中发生了变化。未保留任何内容。',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': '这台电脑的固件没有 Linux 引导程序所使用的 Microsoft 证书（“Microsoft 3rd Party UEFI CA”），因此开启 Secure Boot 时 Hades 无法启动。请在 BIOS 中查找“Allow Microsoft 3rd Party UEFI CA”或类似选项，并将其开启。',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Hades 首次启动时会出现一个蓝色屏幕（这是正常的）。请选择“Enroll MOK”、“Continue”、“Yes”，输入安装程序完成时向你显示的 4 位数字代码，然后选择“Reboot”。这只需做一次；此后 Hades 启动时不再有任何提问。',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Hades 首次启动时会出现一个蓝色屏幕。请选择“Enroll MOK”、“Continue”、“Yes”，输入此代码，然后选择“Reboot”。只会询问一次。在此之前请保管好该代码。',
        'The image does not fit on the drive.': '镜像无法放入该驱动器。',
        'The image ended after {0} bytes, not {1}: it is not whole.': '镜像在 {0} 字节后就结束了，而不是 {1} 字节：它不完整。',
        'The image is larger than it says, or than the drive.': '镜像比它声明的大小或驱动器的容量都大。',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': '安装程序会生成一个只属于这台电脑的密钥。它只保存在 Hades 存储中，别处都没有。',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': '无法生成 Secure Boot 的密钥（{0}）。未写入任何内容。',
        'The key slot of this image cannot be used ({0}).': '此镜像的密钥槽无法使用（{0}）。',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': '此 LibreELEC Hades 保存的密钥与其证书的密钥不一致（{0}）。未做任何更改。请从 LibreELEC Hades 内部更新它。',
        'The language of the texts (else that of the system).': '文本的语言（否则使用系统的语言）。',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': '此驱动器上的 LibreELEC Hades 有 Secure Boot 证书，但它的密钥已不在其存储中，因此无法为它的更新签名。请用 --secure-boot 写入镜像（会清除驱动器），或者使用 Windows 版安装程序，它可以为其生成新密钥。未做任何更改。',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': '版本列表没有 LibreELEC Hades 的签名，因此不会下载任何内容：{0}',
        'The log, {0}, says why.': '原因见日志 {0}。',
        'The manifest is NOT signed by LibreELEC Hades: {0}': '清单没有 LibreELEC Hades 的签名：{0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': '那里的其他副本（例如 SHA256SUMS (1)）同样不属于此文件。',
        'The signed SHA256SUMS next to this file does not list it.': '此文件旁边的已签名 SHA256SUMS 中没有列出它。',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': '此文件旁边的已签名 SHA256SUMS 给出的此文件校验和不同：它被更改过。请重新下载。',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': '驱动器上 LibreELEC Hades 的存储只有 {0} 可用，而更新需要 {1}（文件本身，以及供系统解压的空间）。如果 LibreELEC Hades 从未在此驱动器上启动过，请先启动一次（首次启动会把存储扩大到驱动器的大小），或者释放其中的一些空间。',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': '此 Hades 的存储中还没有密钥槽。请用此版本启动一次 Hades，将其关机，然后再回来以 Secure Boot 方式更新。未做任何更改。',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': '此 Hades 的存储没有被正常关闭：请启动 Hades，将其关机，然后再次更新。未做任何更改。',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': '系统尚未显示此驱动器上的 LibreELEC Hades 分区：请拔出后重新插入。',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': '此文件旁边有 SHA256SUMS.sig，但没有 SHA256SUMS。',
        'There is no drive {0}.': '没有驱动器 {0}。',
        'There is no file {0}.': '没有文件 {0}。',
        'There is no room for three more entries in the folders of the image.': '镜像的文件夹中没有再容纳三个条目的空间。',
        'There is no SHA256SUMS.sig next to this file.': '此文件旁边没有 SHA256SUMS.sig。',
        'There is not enough room in the system partition of the image for Secure Boot.': '镜像的系统分区中没有足够的空间来支持 Secure Boot。',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': '更新文件夹中还有这些其他更新，系统会安装其中之一，而不是这个：{0}。输入 {1} 将它们移除：',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': '此驱动器将被整个清除，并仅留给 LibreELEC Hades 使用：',
        'This image cannot start with Secure Boot.': '此镜像无法以 Secure Boot 启动。',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': '此镜像无法以 Secure Boot 启动：它不含 Secure Boot 所需的程序（/secureboot 文件夹中的 shimx64.efi 和 mmx64.efi）。',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': '此镜像无法以 Secure Boot 启动：它已经含有 {0}，说明之前已被处理为以 Secure Boot 启动。请使用下载时的原始镜像。',
        'This image has its diagnostics on already: what is written from it has them on.': '此镜像已开启诊断：由它写入的内容也已开启诊断。',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': '此 LibreELEC Hades 镜像没有可开启的诊断：需要较新的镜像。未写入任何内容。',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': '此 LibreELEC Hades 不以 Secure Boot 启动，而更新不会开启它（那需要重新写入它的系统分区）。请用 --secure-boot 写入镜像（会清除驱动器），或者使用 Windows 版安装程序。未做任何更改。',
        'This Linux system uses it ({0}).': '此 Linux 系统正在使用它（{0}）。',
        'This needs the rights of root to write to a drive: run it with sudo.': '写入驱动器需要 root 权限：请使用 sudo 运行。',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': '无法让这台电脑认识该驱动器：以 Secure Boot 启动时，它可能会先在电脑上询问，然后才继续。',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': '这台电脑没有接受让蓝色屏幕自动提供密钥的请求。首次启动时，请选择“Enroll key from disk”，选择 Hades 的磁盘和文件 HADES-SB.CER，然后选择“Continue”、“Yes”和“Reboot”。不需要输入代码。',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': '这台电脑认识该驱动器：以 Secure Boot 启动时，它会证明自己就是这个驱动器，无需询问。',
        'This program is for Linux.': '此程序适用于 Linux。',
        'Unmounted {0}.': '已卸载 {0}。',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': '拔出驱动器，并从它启动电脑（电脑的引导菜单：F8、F11、F12 或 Esc，视厂商而定）。首次启动会把存储扩大到驱动器的大小。',
        'UPDATE': '更新',
        'Updates LibreELEC Hades on a drive, keeping its settings.': '更新驱动器上的 LibreELEC Hades，并保留其设置。',
        'Use {0}? (yes/no)': '使用 {0}？（是/否）',
        'VERSION': '版本',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'GitHub 返回的内容没有 LibreELEC Hades 的签名，因此不会下载任何内容：{0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': '它在完成时会向这台电脑的固件写入一次的内容：一个约 1 KB 的请求，要求 Hades 的引导程序（shim）在 Hades 下次启动时提供该密钥；以及此驱动器在这台电脑所启动的 Hades 驱动器列表（HadesDrives）中的条目，以便在首次启动时认出该驱动器。仅此而已：它不会更改电脑的 Secure Boot 列表（db、KEK、PK、dbx）、启动顺序或其他系统的启动，也不会有任何东西继续运行。',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': '回读的内容与镜像不一致：驱动器可能正在损坏。请不要使用它；请重新写入，或使用另一个驱动器。',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': '从驱动器回读的内容与文件不一致：驱动器可能正在损坏。未保留任何内容。',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': '以 Secure Boot 启动时，Hades 的引导程序（来自 Debian 13）会更新固件中的一个列表，该列表会阻止已知有缺陷的旧 Linux 引导加载程序（2025 年 2 月之前的）。如果这台电脑上还有另一个使用 Secure Boot 且此后没有更新过的 Linux，请先更新它。Windows 不受影响。',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': '使用 --secure-boot 时，更新旁边需要有其版本的已签名证明（SHA256SUMS 及其签名，或“download”随之保存的内容）：启用 Secure Boot 的 LibreELEC Hades 不会自行安装其他任何东西。未复制任何内容。',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': '已开启诊断：文件 DIAG-ON.TXT，以及镜像中的诊断内核行（{0} 处和 {1} 处，各应有 8 处）：系统从第一次启动之后就会开启它。',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': '已开启诊断：文件 DIAG-ON.TXT，以及其 8 个条目上的诊断内核行（initcall_debug=1 log_buf_len=1M），从第一次启动起就生效。',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': '把镜像写入 USB 驱动器或存储卡（会清除它）；--diagnostics：开启诊断。',
        'Writing failed: {0}. The drive is left without a valid system.': '写入失败：{0}。驱动器上没有有效的系统。',
        'Writing. Do not unplug the drive until this says it is done.': '正在写入。在这里显示完成之前，请不要拔出驱动器。',
        'Writing: {0}% ({1} / {2})': '正在写入：{0}%（{1} / {2}）',
        'yes': '是',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': '你的设置和附加组件会保留。输入 {0} 将更新复制到驱动器：',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '无法把 {0} 安装到驱动器上的 LibreELEC Hades 之上（驱动器上的版本太旧）：请改为写入它的镜像（“write”：它会清除驱动器）。',
        '{0} cannot be mounted: {1}': '无法挂载 {0}：{1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '无法单独打开 {0}（{1}）：仍有其他东西在使用它。未写入任何内容。',
        '{0} cannot be read as an image: {1}': '无法将 {0} 作为镜像读取：{1}',
        '{0} cannot be read: {1}': '无法读取 {0}：{1}',
        '{0} cannot be unmounted: {1}': '无法卸载 {0}：{1}',
        '{0} cannot be updated. {1}': '无法更新 {0}。{1}',
        '{0} cannot be written. {1}': '无法写入 {0}。{1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '无法卸载 {0}：{1}。请在拔出驱动器之前先卸载它。',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} 是一个文件夹：请手动删除它。',
        '{0} is mounted from it: unmount it first.': '{0} 是从它挂载的：请先卸载它。',
        '{0} is not a folder that can be written.': '{0} 不是可以写入的文件夹。',
        '{0} is not a folder.': '{0} 不是文件夹。',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} 不是有效的更新文件名（字母、数字、“.”、“_”和“-”，以 .tar 结尾）。',
        '{0} is not one of the releases offered.': '{0} 不是所提供的版本之一。',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} 不是最新版本。回退到它并不保证能保留较新版本保存的所有内容：只有较新版本才认识的设置可能会丢失或被忽略。',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} 比驱动器上的 LibreELEC Hades 更旧：不会根据手动放置的文件安装较旧的版本。要回退，请在 LibreELEC Hades 中使用 设置 > LibreELEC > 更新 > 可用版本，或者写入该版本的镜像（“write”：它会清除驱动器）。',
        '{0} is there already and is not that file: move it away first.': '{0} 已存在，而且不是该文件：请先把它移走。',
        '{0} is there already, whole.': '{0} 已存在，且完整。',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '此文件旁边的 {0} 未被采用：无法读取，或其 LibreELEC Hades 签名不符。',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '此文件旁边的 {0} 由 LibreELEC Hades 的根密钥签名：使用其策略 {1} 中的密钥。',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}、{1}',
        '{0}: {1}': '{0}：{1}',
    },
    'zh_tw': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '（早於 2.0 的 LibreELEC Hades 不會讀取該清單：它會先在畫面上詢問。）',
        '(the newest)': '（最新）',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '（系統尚未讀取到該磁碟機上的新分割區（{0}）：請拔除後再重新插入，即可看到它們。）',
        '(update file only)': '（僅更新檔）',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('（LibreELEC Hades 已撤回的 {0} 個版本不會提供。）',),
        '({0})': '（{0}）',
        '--language: one of {0}, not {1}': '--language：必須是 {0} 其中之一，而不是 {1}',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot：用於以 Secure Boot 啟動的 LibreELEC Hades：會檢查它的金鑰和憑證，要求提供更新的已簽署證明，並讓這台電腦認識該磁碟機。它不會開啟 Secure Boot：那需要重新寫入它的系統磁碟分割，而在這裡只有「write」會這樣做。',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot：以 Secure Boot 啟動，使用這台電腦的金鑰，該金鑰在此產生，只保存在磁碟機的儲存空間中（需要 openssl 程式）。',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'LibreELEC Hades 已撤回的版本：不會寫入',
        'An update is the .tar file of a release.': '更新檔就是某個版本的 .tar 檔案。',
        'Asking GitHub for the releases of LibreELEC Hades...': '正在向 GitHub 查詢 LibreELEC Hades 的版本……',
        'Cancelled.': '已取消。',
        'Cancelled. Nothing was copied.': '已取消。未複製任何內容。',
        'Cancelled. Nothing was written.': '已取消。未寫入任何內容。',
        'Cancelled: give the path of the file.': '已取消：請提供檔案的路徑。',
        'Checking {0}...': '正在檢查 {0}……',
        'Checking: {0}% ({1} / {2})': '正在檢查：{0}%（{1} / {2}）',
        'Checks a file against the signatures next to it.': '依據檔案旁邊的簽章檢查檔案。',
        'CONTINUE': '繼續',
        'Copying...': '正在複製……',
        'DEVICE': '裝置',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': '完成：{0} 已寫入磁碟機的更新資料夾，並已讀回驗證。請從該磁碟機啟動 LibreELEC Hades：它會安裝更新並重新啟動。',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': '完成：已寫入 {0} 並讀回，內容相同（SHA-256 {1}……）。',
        'Done: {0}, its size and SHA-256 those of the signed list.': '完成：{0}，其大小與 SHA-256 皆與已簽署的清單相符。',
        'Downloading {0} ({1})...': '正在下載 {0}（{1}）……',
        'Downloading: {0}% ({1} / {2})': '正在下載：{0}%（{1} / {2}）',
        'Downloads a release from GitHub, checked against its signature.': '從 GitHub 下載某個版本，並依其簽章進行檢查。',
        'Drives of this PC:': '這台電腦的磁碟機：',
        'Every release of the list has been withdrawn.': '清單中的所有版本都已被撤回。',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': '其中所有內容都會遺失。請輸入該磁碟機的名稱（{0}）以清除它並寫入映像檔：',
        'FILE': '檔案',
        'FOLDER': '資料夾',
        'GitHub could not be asked: {0}': '無法向 GitHub 查詢：{0}',
        'Give the file to check.': '請提供要檢查的檔案。',
        'IMAGE': '映像檔',
        'It can be written.': '可以寫入。',
        'It has no LibreELEC Hades.': '其中沒有 LibreELEC Hades。',
        'It holds {0}.': '其中有 {0}。',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': '下次啟動時它會自動安裝 {0}：已簽署的 {1} 會複製到更新檔旁邊，系統會對其進行檢查。',
        'It is a boot area of a memory chip.': '它是記憶體晶片的開機區。',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': '它是電腦內部的磁碟（{0}）：要安裝到那裡，請使用 Windows 版安裝程式，或 LibreELEC Hades USB 磁碟機的「Installer」項目。',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': '它是電腦內部的磁碟：要安裝到那裡，請使用 Windows 版安裝程式，或 LibreELEC Hades USB 磁碟機的「Installer」項目。',
        'It is not an image of a disk (its size).': '它不是磁碟映像檔（依其大小判斷）。',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': '它不是具有 GPT 分割表的磁碟映像檔，而 LibreELEC Hades 的映像檔皆是如此。',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': '未複製：LibreELEC Hades 不會安裝已被撤回的版本。',
        'It is not used: what is signed next to it does not match it.': '不使用它：其旁邊的簽章與它不相符。',
        'It is not written: what is signed next to it does not match it.': '未寫入：其旁邊的簽章與它不相符。',
        'It is read only.': '它是唯讀的。',
        'It is too small ({0}; the image needs {1}).': '它太小了（{0}；映像檔需要 {1}）。',
        'Its partition table cannot be read.': '無法讀取其分割表。',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades 已撤回此版本（{0}）：其原則不再允許安裝它（很可能是有安全性問題）。請使用較新的版本。',
        'LibreELEC Hades installer for Linux {0}': '適用於 Linux 的 LibreELEC Hades 安裝程式 {0}',
        'LibreELEC Hades on it: its version cannot be read here': '其中的 LibreELEC Hades：在此處無法讀取其版本',
        'LibreELEC Hades on it: {0}': '其中的 LibreELEC Hades：{0}',
        'Next: sudo python3 {0} {1} "{2}"': '下一步：sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': '沒有可用的磁碟機。請插入 USB 磁碟機或記憶卡，等待幾秒鐘後再執行一次。',
        'No image was found here: give its path, or download one first ("download").': '這裡找不到映像檔：請提供其路徑，或先下載一個（「download」）。',
        'No policy of the root keys is published yet: the keys written in this program are used.': '尚未發布根金鑰的原則：使用寫在本程式中的金鑰。',
        'No update file was found here: give its path, or download one first ("download").': '這裡找不到更新檔：請提供其路徑，或先下載一個（「download」）。',
        'Not offered: {0}': '不提供：{0}',
        'Not written: {0}': '未寫入：{0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': '沒有任何由 LibreELEC Hades 簽署的內容為此檔案作保。',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': '系統所讀取的已簽署內容中沒有提到此檔案：下次啟動時，LibreELEC Hades 會先在畫面上詢問，才會安裝它；啟用 Secure Boot 時則不會安裝它。',
        'Nothing was copied: the system would install one of those in place of this one.': '未複製：系統會安裝其中之一，而不是這個檔案。',
        'Number of the drive (Enter: cancel):': '磁碟機編號（按 Enter：取消）：',
        'Number of the release (Enter: the newest):': '版本編號（按 Enter：最新版）：',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': '只有在您知道它的來源時才繼續（例如您自己建置的映像檔）。輸入 {0} 即可繼續：',
        'Only the keys written in this program are used.': '僅使用寫在本程式中的金鑰。',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': '根金鑰原則 {0}：{1} 個金鑰，下限 {2}，已撤回的版本：{3}。',
        'Reading: {0}% ({1} / {2})': '正在讀取：{0}%（{1} / {2}）',
        'Releases (newest first):': '版本（最新的在前）：',
        'REMOVE': '移除',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': '這台電腦目前已關閉 Secure Boot：請在 BIOS 中開啟它，才能以它啟動 LibreELEC Hades。',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot 需要 openssl 程式，而此系統沒有：請安裝它（openssl 套件）後重新執行，或不加 --secure-boot 寫入。未寫入任何內容。',
        'Secure Boot: accept the key on the first start': 'Secure Boot：第一次啟動時接受金鑰',
        'Secure Boot: one step the first time': 'Secure Boot：第一次需要一個步驟',
        'serial {0}': '序號 {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": '此檔案旁邊的 SHA256SUMS 與 SHA256SUMS.sig 不屬於同一個版本，或其中之一已被變更。請把此檔案所屬版本的這兩個檔案放到它旁邊（重新下載，放到單獨的資料夾中），然後重新執行該命令。',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': '無法讀取此檔案旁邊的 SHA256SUMS 或 SHA256SUMS.sig。',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': '此檔案旁邊的 SHA256SUMS.sig 不是 LibreELEC Hades 的簽章。請重新下載該版本。',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': '此檔案旁邊的 SHA256SUMS.sig 不是以 LibreELEC Hades 的金鑰產生的。請重新下載該版本。',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': '由 LibreELEC Hades 簽署：SHA256SUMS 將其列為 {0}（金鑰 {1}）。',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': '由 LibreELEC Hades 簽署：{0} 提到了它（{1}，{2}）。',
        'Start with Secure Boot': '以 Secure Boot 啟動',
        'Stopped.': '已停止。',
        'Stopped. The drive is left without a valid system: write it again.': '已停止。磁碟機上沒有有效的系統：請重新寫入。',
        'Stopped. What came is kept: run the same download again to go on from there.': '已停止。已收到的內容會保留：再執行一次相同的下載，即可從該處繼續。',
        'The channel has no release to offer.': '該更新頻道沒有可提供的版本。',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': '診斷已開啟：LibreELEC Hades 會把發現的內容儲存在磁碟機上名為 LIBREELEC 的部分的 hades-diag 資料夾中，不會把任何內容傳送到任何地方。要關閉它，請把那裡的 DIAG-ON.TXT 檔案重新命名為 DIAG-OFF.TXT。',
        'The download failed: {0}': '下載失敗：{0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': '磁碟機在準備過程中發生了變動。未寫入任何內容：請重新開始。',
        'The drive gives another size than before. Nothing was written.': '磁碟機回報的大小與先前不同。未寫入任何內容。',
        'The drives of this PC, and which can be written.': '這台電腦的磁碟機，以及哪些可以寫入。',
        'The file changed while it was being copied. Nothing was left.': '檔案在複製過程中發生了變動。未保留任何內容。',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': '這台電腦的韌體沒有 Linux 開機程式所使用的 Microsoft 憑證（「Microsoft 3rd Party UEFI CA」），因此開啟 Secure Boot 時 Hades 無法啟動。請在 BIOS 中尋找「Allow Microsoft 3rd Party UEFI CA」或類似的選項，並將其開啟。',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Hades 第一次啟動時會出現藍色畫面（這是正常的）。請選擇「Enroll MOK」、「Continue」、「Yes」，輸入安裝程式完成時向您顯示的 4 位數代碼，然後選擇「Reboot」。這只需要做一次；之後 Hades 啟動時不會再有任何詢問。',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Hades 第一次啟動時會出現藍色畫面。請選擇「Enroll MOK」、「Continue」、「Yes」，輸入此代碼，然後選擇「Reboot」。只會詢問一次。在此之前請保管好該代碼。',
        'The image does not fit on the drive.': '映像檔放不進該磁碟機。',
        'The image ended after {0} bytes, not {1}: it is not whole.': '映像檔在 {0} 位元組後就結束了，而不是 {1} 位元組：它不完整。',
        'The image is larger than it says, or than the drive.': '映像檔比它宣告的大小或磁碟機的容量都大。',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': '安裝程式會產生一個只屬於這台電腦的金鑰。它只保存在 Hades 儲存空間中，別處都沒有。',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': '無法產生 Secure Boot 的金鑰（{0}）。未寫入任何內容。',
        'The key slot of this image cannot be used ({0}).': '此映像檔的金鑰槽無法使用（{0}）。',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': '此 LibreELEC Hades 保存的金鑰與其憑證的金鑰不一致（{0}）。未做任何變更。請從 LibreELEC Hades 內部更新它。',
        'The language of the texts (else that of the system).': '文字的語言（否則使用系統的語言）。',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': '此磁碟機上的 LibreELEC Hades 有 Secure Boot 憑證，但它的金鑰已不在其儲存空間中，因此無法為它的更新簽署。請用 --secure-boot 寫入映像檔（會清除磁碟機），或使用 Windows 版安裝程式，它可以為其產生新金鑰。未做任何變更。',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': '版本清單沒有 LibreELEC Hades 的簽署，因此不會下載任何內容：{0}',
        'The log, {0}, says why.': '原因請見記錄檔 {0}。',
        'The manifest is NOT signed by LibreELEC Hades: {0}': '資訊清單沒有 LibreELEC Hades 的簽署：{0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': '那裡的其他複本（例如 SHA256SUMS (1)）同樣不屬於此檔案。',
        'The signed SHA256SUMS next to this file does not list it.': '此檔案旁邊的已簽署 SHA256SUMS 中沒有列出它。',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': '此檔案旁邊的已簽署 SHA256SUMS 給出的此檔案總和檢查碼不同：它被變更過。請重新下載。',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': '磁碟機上 LibreELEC Hades 的儲存空間只剩 {0} 可用，而更新需要 {1}（檔案本身，以及供系統解壓縮的空間）。如果 LibreELEC Hades 從未在此磁碟機上啟動過，請先啟動一次（第一次啟動會把儲存空間擴大到磁碟機的大小），或釋出其中的一些空間。',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': '此 Hades 的儲存空間中還沒有金鑰槽。請用此版本啟動一次 Hades，將其關機，然後再回來以 Secure Boot 方式更新。未做任何變更。',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': '此 Hades 的儲存空間沒有被正常關閉：請啟動 Hades，將其關機，然後再更新一次。未做任何變更。',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': '系統尚未顯示此磁碟機上的 LibreELEC Hades 分割區：請拔除後再重新插入。',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': '此檔案旁邊有 SHA256SUMS.sig，但沒有 SHA256SUMS。',
        'There is no drive {0}.': '沒有磁碟機 {0}。',
        'There is no file {0}.': '沒有檔案 {0}。',
        'There is no room for three more entries in the folders of the image.': '映像檔的資料夾中沒有再容納三個項目的空間。',
        'There is no SHA256SUMS.sig next to this file.': '此檔案旁邊沒有 SHA256SUMS.sig。',
        'There is not enough room in the system partition of the image for Secure Boot.': '映像檔的系統分割區中沒有足夠的空間來支援 Secure Boot。',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': '更新資料夾中還有這些其他更新，系統會安裝其中之一，而不是這個：{0}。輸入 {1} 將它們移除：',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': '此磁碟機將被整個清除，並僅留給 LibreELEC Hades 使用：',
        'This image cannot start with Secure Boot.': '此映像檔無法以 Secure Boot 啟動。',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': '此映像檔無法以 Secure Boot 啟動：它不含 Secure Boot 所需的程式（/secureboot 資料夾中的 shimx64.efi 與 mmx64.efi）。',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': '此映像檔無法以 Secure Boot 啟動：它已經含有 {0}，表示先前已被處理為以 Secure Boot 啟動。請使用下載時的原始映像檔。',
        'This image has its diagnostics on already: what is written from it has them on.': '此映像檔已開啟診斷：由它寫入的內容也已開啟診斷。',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': '此 LibreELEC Hades 映像檔沒有可開啟的診斷：需要較新的映像檔。未寫入任何內容。',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': '此 LibreELEC Hades 不以 Secure Boot 啟動，而更新不會開啟它（那需要重新寫入它的系統磁碟分割）。請用 --secure-boot 寫入映像檔（會清除磁碟機），或使用 Windows 版安裝程式。未做任何變更。',
        'This Linux system uses it ({0}).': '此 Linux 系統正在使用它（{0}）。',
        'This needs the rights of root to write to a drive: run it with sudo.': '寫入磁碟機需要 root 權限：請使用 sudo 執行。',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': '無法讓這台電腦認識該磁碟機：以 Secure Boot 啟動時，它可能會先在電腦上詢問，然後才繼續。',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': '這台電腦沒有接受讓藍色畫面自動提供金鑰的要求。第一次啟動時，請選擇「Enroll key from disk」，選擇 Hades 的磁碟與檔案 HADES-SB.CER，然後選擇「Continue」、「Yes」與「Reboot」。不需要輸入代碼。',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': '這台電腦認識該磁碟機：以 Secure Boot 啟動時，它會證明自己就是這個磁碟機，無需詢問。',
        'This program is for Linux.': '此程式適用於 Linux。',
        'Unmounted {0}.': '已卸載 {0}。',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': '拔除磁碟機，並從它啟動電腦（電腦的開機選單：F8、F11、F12 或 Esc，視廠商而定）。第一次啟動會把儲存空間擴大到磁碟機的大小。',
        'UPDATE': '更新',
        'Updates LibreELEC Hades on a drive, keeping its settings.': '更新磁碟機上的 LibreELEC Hades，並保留其設定。',
        'Use {0}? (yes/no)': '使用 {0}？（是/否）',
        'VERSION': '版本',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'GitHub 傳回的內容沒有 LibreELEC Hades 的簽署，因此不會下載任何內容：{0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': '它在完成時會向這台電腦的韌體寫入一次的內容：一個約 1 KB 的要求，請 Hades 的開機程式（shim）在 Hades 下次啟動時提供該金鑰；以及此磁碟機在這台電腦所啟動的 Hades 磁碟機清單（HadesDrives）中的項目，以便在第一次啟動時認出該磁碟機。僅此而已：它不會變更電腦的 Secure Boot 清單（db、KEK、PK、dbx）、開機順序或其他系統的啟動，也不會有任何東西繼續執行。',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': '讀回的內容與映像檔不一致：磁碟機可能正在損壞。請不要使用它；請重新寫入，或使用另一個磁碟機。',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': '從磁碟機讀回的內容與檔案不一致：磁碟機可能正在損壞。未保留任何內容。',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': '以 Secure Boot 啟動時，Hades 的開機程式（來自 Debian 13）會更新韌體中的一份清單，該清單會封鎖已知有缺陷的舊 Linux 開機載入程式（2025 年 2 月以前的）。如果這台電腦上還有另一個使用 Secure Boot 且此後沒有更新過的 Linux，請先更新它。Windows 不受影響。',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': '使用 --secure-boot 時，更新旁邊需要有其版本的已簽署證明（SHA256SUMS 及其簽章，或「download」隨之保存的內容）：啟用 Secure Boot 的 LibreELEC Hades 不會自行安裝其他任何東西。未複製任何內容。',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': '已開啟診斷：檔案 DIAG-ON.TXT，以及映像檔中的診斷核心行（{0} 處與 {1} 處，各應有 8 處）：系統從第一次啟動之後就會開啟它。',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': '已開啟診斷：檔案 DIAG-ON.TXT，以及其 8 個項目上的診斷核心行（initcall_debug=1 log_buf_len=1M），從第一次啟動起就生效。',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': '將映像檔寫入 USB 磁碟機或記憶卡（會清除它）；--diagnostics：開啟診斷。',
        'Writing failed: {0}. The drive is left without a valid system.': '寫入失敗：{0}。磁碟機上沒有有效的系統。',
        'Writing. Do not unplug the drive until this says it is done.': '正在寫入。在這裡顯示完成之前，請不要拔除磁碟機。',
        'Writing: {0}% ({1} / {2})': '正在寫入：{0}%（{1} / {2}）',
        'yes': '是',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': '您的設定與附加元件會保留。輸入 {0} 將更新複製到磁碟機：',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '無法把 {0} 安裝到磁碟機上的 LibreELEC Hades 之上（磁碟機上的版本太舊）：請改為寫入它的映像檔（「write」：它會清除磁碟機）。',
        '{0} cannot be mounted: {1}': '無法掛載 {0}：{1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '無法單獨開啟 {0}（{1}）：仍有其他東西在使用它。未寫入任何內容。',
        '{0} cannot be read as an image: {1}': '無法將 {0} 當作映像檔讀取：{1}',
        '{0} cannot be read: {1}': '無法讀取 {0}：{1}',
        '{0} cannot be unmounted: {1}': '無法卸載 {0}：{1}',
        '{0} cannot be updated. {1}': '無法更新 {0}。{1}',
        '{0} cannot be written. {1}': '無法寫入 {0}。{1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '無法卸載 {0}：{1}。請在拔除磁碟機之前先卸載它。',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} 是一個資料夾：請手動刪除它。',
        '{0} is mounted from it: unmount it first.': '{0} 是從它掛載的：請先卸載它。',
        '{0} is not a folder that can be written.': '{0} 不是可以寫入的資料夾。',
        '{0} is not a folder.': '{0} 不是資料夾。',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} 不是有效的更新檔名稱（字母、數字、「.」、「_」與「-」，以 .tar 結尾）。',
        '{0} is not one of the releases offered.': '{0} 不是所提供的版本之一。',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} 不是最新版本。退回到它並不保證能保留較新版本儲存的所有內容：只有較新版本才認得的設定可能會遺失或被忽略。',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} 比磁碟機上的 LibreELEC Hades 更舊：不會根據手動放置的檔案安裝較舊的版本。要退回舊版，請在 LibreELEC Hades 中使用 設定 > LibreELEC > Updates > Available Versions，或寫入該版本的映像檔（「write」：它會清除磁碟機）。',
        '{0} is there already and is not that file: move it away first.': '{0} 已存在，而且不是該檔案：請先把它移走。',
        '{0} is there already, whole.': '{0} 已存在，且完整。',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '此檔案旁邊的 {0} 未被採用：無法讀取，或其 LibreELEC Hades 簽章不符。',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '此檔案旁邊的 {0} 由 LibreELEC Hades 的根金鑰簽署：使用其原則 {1} 中的金鑰。',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}、{1}',
        '{0}: {1}': '{0}：{1}',
    },
    'ja': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '（2.0 より前の LibreELEC Hades はこの一覧を読み取りません。先に画面で確認を求めます。）',
        '(the newest)': '（最新）',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '（システムはまだドライブの新しいパーティションを認識していません（{0}）。ドライブを取り外してもう一度接続すると表示されます。）',
        '(update file only)': '（更新ファイルのみ）',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('（LibreELEC Hades が取り下げた {0} 件のバージョンは表示されません。）',),
        '({0})': '（{0}）',
        '--language: one of {0}, not {1}': '--language: {0} のいずれかを指定してください（{1} は使えません）',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: Secure Boot で起動する LibreELEC Hades 用です。キーと証明書を確認し、更新の署名済みの証明を必須とし、この PC にドライブを認識させます。Secure Boot はオンになりません。それにはシステム パーティションを書き直す必要があり、ここでそれを行うのは「write」だけです。',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: Secure Boot で起動します。この PC のキーを使います。キーはここで作成され、ドライブのストレージにのみ保存されます（openssl プログラムが必要です）。',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'LibreELEC Hades が取り下げたリリースです。書き込まれません',
        'An update is the .tar file of a release.': '更新とは、リリースの .tar ファイルのことです。',
        'Asking GitHub for the releases of LibreELEC Hades...': 'GitHub に LibreELEC Hades のリリースを問い合わせています...',
        'Cancelled.': 'キャンセルしました。',
        'Cancelled. Nothing was copied.': 'キャンセルしました。何もコピーされていません。',
        'Cancelled. Nothing was written.': 'キャンセルしました。何も書き込まれていません。',
        'Cancelled: give the path of the file.': 'キャンセルしました。ファイルのパスを指定してください。',
        'Checking {0}...': '{0} を確認しています...',
        'Checking: {0}% ({1} / {2})': '確認中: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': 'ファイルを、隣にある署名と照合して確認します。',
        'CONTINUE': '続行',
        'Copying...': 'コピーしています...',
        'DEVICE': 'デバイス',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': '完了: {0} をドライブの更新フォルダーに書き込み、読み戻して確認しました。ドライブから LibreELEC Hades を起動してください。更新をインストールして、再び起動します。',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': '完了: {0} を書き込み、読み戻して、同一であることを確認しました（SHA-256 {1}...）。',
        'Done: {0}, its size and SHA-256 those of the signed list.': '完了: {0}。そのサイズと SHA-256 は、署名済みの一覧と一致しています。',
        'Downloading {0} ({1})...': '{0} ({1}) をダウンロードしています...',
        'Downloading: {0}% ({1} / {2})': 'ダウンロード中: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'GitHub からリリースをダウンロードし、署名と照合して確認します。',
        'Drives of this PC:': 'この PC のドライブ:',
        'Every release of the list has been withdrawn.': '一覧のすべてのリリースが取り下げられています。',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': 'その中のものはすべて失われます。消去してイメージを書き込むには、ドライブの名前（{0}）を入力してください:',
        'FILE': 'ファイル',
        'FOLDER': 'フォルダー',
        'GitHub could not be asked: {0}': 'GitHub に問い合わせできませんでした: {0}',
        'Give the file to check.': '確認するファイルを指定してください。',
        'IMAGE': 'イメージ',
        'It can be written.': '書き込めます。',
        'It has no LibreELEC Hades.': 'LibreELEC Hades が入っていません。',
        'It holds {0}.': '{0} が入っています。',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': '次回の起動時に、{0} が自動でインストールされます。署名済みの {1} が更新ファイルの隣にコピーされ、システムがそれを確認します。',
        'It is a boot area of a memory chip.': 'メモリチップのブート領域です。',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'PC 内部のディスクです（{0}）。そこにインストールするには、Windows 用のインストーラー、または LibreELEC Hades の USB ドライブの「Installer」エントリを使ってください。',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'PC 内部のディスクです。そこにインストールするには、Windows 用のインストーラー、または LibreELEC Hades の USB ドライブの「Installer」エントリを使ってください。',
        'It is not an image of a disk (its size).': 'ディスクのイメージではありません（サイズ）。',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'LibreELEC Hades のイメージのような GPT パーティションテーブルを持つディスクのイメージではありません。',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': 'コピーされません。LibreELEC Hades は、取り下げられたリリースをインストールしません。',
        'It is not used: what is signed next to it does not match it.': '使用されません。隣にある署名がこれと一致しません。',
        'It is not written: what is signed next to it does not match it.': '書き込まれません。隣にある署名がこれと一致しません。',
        'It is read only.': '読み取り専用です。',
        'It is too small ({0}; the image needs {1}).': '小さすぎます（{0}。イメージには {1} が必要です）。',
        'Its partition table cannot be read.': 'パーティションテーブルを読み取れません。',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades はこのリリース（{0}）を取り下げました。ポリシーによりインストールできなくなっています（おそらくセキュリティ上の問題です）。新しいものを使ってください。',
        'LibreELEC Hades installer for Linux {0}': 'Linux 用 LibreELEC Hades インストーラー {0}',
        'LibreELEC Hades on it: its version cannot be read here': 'その LibreELEC Hades: ここではバージョンを読み取れません',
        'LibreELEC Hades on it: {0}': 'その LibreELEC Hades: {0}',
        'Next: sudo python3 {0} {1} "{2}"': '次のコマンド: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': '使用できるドライブがありません。USB ドライブまたはメモリカードを接続し、数秒待ってからもう一度実行してください。',
        'No image was found here: give its path, or download one first ("download").': 'ここにはイメージが見つかりませんでした。パスを指定するか、先にダウンロードしてください（「download」）。',
        'No policy of the root keys is published yet: the keys written in this program are used.': 'ルートキーのポリシーはまだ公開されていません。このプログラムに書かれているキーを使用します。',
        'No update file was found here: give its path, or download one first ("download").': 'ここには更新ファイルが見つかりませんでした。パスを指定するか、先にダウンロードしてください（「download」）。',
        'Not offered: {0}': '表示されません: {0}',
        'Not written: {0}': '書き込まれません: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'このファイルは LibreELEC Hades による署名で保証されていません。',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'システムが読み取る署名済みの内容に、このファイルの名前がありません。次回の起動時、LibreELEC Hades はインストールする前に画面で確認します。Secure Boot が有効な場合はインストールしません。',
        'Nothing was copied: the system would install one of those in place of this one.': 'コピーされませんでした。システムはこれではなく、そのうちの 1 つをインストールしてしまいます。',
        'Number of the drive (Enter: cancel):': 'ドライブの番号（Enter: キャンセル）:',
        'Number of the release (Enter: the newest):': 'リリースの番号（Enter: 最新）:',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': '入手元がわかっている場合（たとえば自分でビルドしたもの）にのみ続けてください。続けるには {0} と入力してください:',
        'Only the keys written in this program are used.': 'このプログラムに書かれているキーだけを使用します。',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'ルートキーのポリシー {0}: キー {1} 個、下限 {2}、取り下げられたリリース: {3}。',
        'Reading: {0}% ({1} / {2})': '読み取り中: {0}% ({1} / {2})',
        'Releases (newest first):': 'リリース（新しい順）:',
        'REMOVE': '削除',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': 'この PC では現在 Secure Boot がオフです。Secure Boot で LibreELEC Hades を起動するには、BIOS でオンにしてください。',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot には openssl プログラムが必要ですが、このシステムにはありません。インストール（openssl パッケージ）してからもう一度実行するか、--secure-boot なしで書き込んでください。何も書き込まれていません。',
        'Secure Boot: accept the key on the first start': 'Secure Boot: 初回起動時にキーを受け入れる',
        'Secure Boot: one step the first time': 'Secure Boot: 初回のみ 1 つ手順があります',
        'serial {0}': 'シリアル番号 {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": 'このファイルの隣にある SHA256SUMS と SHA256SUMS.sig が同じリリースのものではないか、どちらかが変更されています。このファイルのリリースの 2 つを隣に置いてください（専用のフォルダーにダウンロードし直してください）。その後、コマンドをもう一度実行してください。',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': 'このファイルの隣にある SHA256SUMS または SHA256SUMS.sig を読み取れません。',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': 'このファイルの隣にある SHA256SUMS.sig は LibreELEC Hades の署名ではありません。リリースをダウンロードし直してください。',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': 'このファイルの隣にある SHA256SUMS.sig は LibreELEC Hades のキーで作成されたものではありません。リリースをダウンロードし直してください。',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'LibreELEC Hades が署名: SHA256SUMS ではこれを {0} として記載しています（キー {1}）。',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'LibreELEC Hades が署名: {0} がこれを示しています（{1}、{2}）。',
        'Start with Secure Boot': 'Secure Boot で起動',
        'Stopped.': '停止しました。',
        'Stopped. The drive is left without a valid system: write it again.': '停止しました。ドライブには有効なシステムがありません。もう一度書き込んでください。',
        'Stopped. What came is kept: run the same download again to go on from there.': '停止しました。受信済みの内容は保持されています。同じダウンロードをもう一度実行すると、続きから再開します。',
        'The channel has no release to offer.': 'このチャネルには、提供できるリリースがありません。',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': '診断はオンです。LibreELEC Hades は、見つけた内容をドライブの LIBREELEC という名前の部分にある hades-diag フォルダーに保存し、どこにも何も送信しません。オフにするには、そこにある DIAG-ON.TXT というファイルの名前を DIAG-OFF.TXT に戻してください。',
        'The download failed: {0}': 'ダウンロードに失敗しました: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': '準備中にドライブが変更されました。何も書き込まれていません。最初からやり直してください。',
        'The drive gives another size than before. Nothing was written.': 'ドライブが以前と異なるサイズを返しました。何も書き込まれていません。',
        'The drives of this PC, and which can be written.': 'この PC のドライブと、書き込み可能かどうか。',
        'The file changed while it was being copied. Nothing was left.': 'コピー中にファイルが変更されました。何も残されていません。',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': 'この PC のファームウェアには、Linux のブートプログラムが使う Microsoft の証明書（「Microsoft 3rd Party UEFI CA」）がないため、Secure Boot をオンにした状態では Hades は起動しません。BIOS で「Allow Microsoft 3rd Party UEFI CA」またはそれに類する項目を探し、オンにしてください。',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Hades の初回起動時に青い画面が表示されます（正常です）。「Enroll MOK」、「Continue」、「Yes」を選択し、完了時にこのインストーラーが表示する 4 桁のコードを入力して、「Reboot」を選択してください。操作は 1 回だけです。以降、Hades は何も尋ねずに起動します。',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Hades の初回起動時に青い画面が表示されます。「Enroll MOK」、「Continue」、「Yes」を選択し、このコードを入力して、「Reboot」を選択してください。求められるのは 1 回だけです。それまでコードを保管しておいてください。',
        'The image does not fit on the drive.': 'イメージがドライブに収まりません。',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'イメージは {1} バイトではなく {0} バイトで終わっています。完全ではありません。',
        'The image is larger than it says, or than the drive.': 'イメージが、申告されたサイズまたはドライブより大きくなっています。',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': 'インストーラーは、この PC だけのキーを作成します。キーは Hades のストレージにのみ保存され、他の場所には保存されません。',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Secure Boot のキーを作成できませんでした（{0}）。何も書き込まれていません。',
        'The key slot of this image cannot be used ({0}).': 'このイメージのキースロットは使用できません（{0}）。',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': 'この LibreELEC Hades が保持しているキーは、その証明書のキーではありません（{0}）。何も変更されていません。LibreELEC Hades の中から更新してください。',
        'The language of the texts (else that of the system).': 'テキストの言語（指定しない場合はシステムの言語）。',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': 'このドライブの LibreELEC Hades には Secure Boot の証明書がありますが、そのキーがストレージにもうないため、更新に署名できません。--secure-boot を付けてイメージを書き込む（ドライブは消去されます）か、新しいキーを作成できる Windows 用インストーラーを使ってください。何も変更されていません。',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'リリースの一覧は LibreELEC Hades によって署名されていないため、何もダウンロードしません: {0}',
        'The log, {0}, says why.': '理由はログ {0} に記録されています。',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'マニフェストは LibreELEC Hades によって署名されていません: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': 'そこにある他のコピー（SHA256SUMS (1) など）も、このファイルのものではありません。',
        'The signed SHA256SUMS next to this file does not list it.': 'このファイルの隣にある署名済みの SHA256SUMS に、このファイルが記載されていません。',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': 'このファイルの隣にある署名済みの SHA256SUMS が示すこのファイルのチェックサムが異なります。変更されています。ダウンロードし直してください。',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'ドライブ上の LibreELEC Hades のストレージの空きは {0} で、更新には {1} が必要です（ファイルと、システムが展開するための領域）。一度も起動していない場合は、このドライブで LibreELEC Hades を一度起動するか（初回起動でストレージがドライブいっぱいに拡張されます）、ストレージの空きを増やしてください。',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': 'この Hades のストレージには、まだキースロットがありません。このバージョンで Hades を一度起動してシャットダウンし、戻ってきて Secure Boot 付きで更新してください。何も変更されていません。',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': 'この Hades のストレージは正常にシャットダウンされていません。Hades を起動してシャットダウンし、もう一度更新してください。何も変更されていません。',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'システムはこのドライブの LibreELEC Hades のパーティションをまだ認識していません。ドライブを取り外して、もう一度接続してください。',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': 'このファイルの隣に SHA256SUMS.sig はありますが、SHA256SUMS がありません。',
        'There is no drive {0}.': 'ドライブ {0} はありません。',
        'There is no file {0}.': 'ファイル {0} はありません。',
        'There is no room for three more entries in the folders of the image.': 'イメージのフォルダーに、あと 3 つのエントリを追加する空きがありません。',
        'There is no SHA256SUMS.sig next to this file.': 'このファイルの隣に SHA256SUMS.sig がありません。',
        'There is not enough room in the system partition of the image for Secure Boot.': 'イメージのシステムパーティションに、Secure Boot 用の十分な空きがありません。',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': '更新フォルダーには、これ以外の更新もあります。システムはこれではなく、そのうちの 1 つをインストールします: {0}。削除するには {1} と入力してください:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'このドライブは全体が消去され、LibreELEC Hades 専用になります:',
        'This image cannot start with Secure Boot.': 'このイメージは Secure Boot では起動できません。',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': 'このイメージは Secure Boot では起動できません。Secure Boot に必要なプログラム（/secureboot フォルダーの shimx64.efi と mmx64.efi）が含まれていません。',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': 'このイメージは Secure Boot では起動できません。すでに {0} があり、以前に Secure Boot で起動するよう変更されています。ダウンロードしたままのイメージを使ってください。',
        'This image has its diagnostics on already: what is written from it has them on.': 'このイメージでは診断がすでにオンです。これから書き込まれるものも診断がオンになります。',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'この LibreELEC Hades のイメージには、オンにできる診断がありません。より新しいイメージが必要です。何も書き込まれていません。',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': 'この LibreELEC Hades は Secure Boot で起動せず、更新でもオンになりません（それにはシステム パーティションを書き直す必要があります）。--secure-boot を付けてイメージを書き込む（ドライブは消去されます）か、Windows 用インストーラーを使ってください。何も変更されていません。',
        'This Linux system uses it ({0}).': 'この Linux システムが使用しています（{0}）。',
        'This needs the rights of root to write to a drive: run it with sudo.': 'ドライブへの書き込みには root の権限が必要です。sudo を付けて実行してください。',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': 'この PC にドライブを認識させることができませんでした。Secure Boot で起動したとき、続行する前にコンピューターで確認を求める場合があります。',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': 'この PC は、青い画面が自動でキーを提示するようにする依頼を受け付けませんでした。初回起動時に「Enroll key from disk」を選択し、Hades のディスクとファイル HADES-SB.CER を選んでから、「Continue」、「Yes」、「Reboot」を選択してください。コードの入力は求められません。',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': 'この PC はドライブを認識しています。Secure Boot で起動したとき、確認なしでこのドライブであることを証明します。',
        'This program is for Linux.': 'このプログラムは Linux 用です。',
        'Unmounted {0}.': '{0} をアンマウントしました。',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'ドライブを取り外し、そこから PC を起動してください（PC のブートメニュー: メーカーにより F8、F11、F12、Esc）。初回起動でストレージがドライブいっぱいに拡張されます。',
        'UPDATE': '更新',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'ドライブ上の LibreELEC Hades を、設定を保持したまま更新します。',
        'Use {0}? (yes/no)': '{0} を使用しますか?（はい/いいえ）',
        'VERSION': 'バージョン',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'GitHub から返された内容は LibreELEC Hades によって署名されていないため、何もダウンロードしません: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': '完了時に、この PC のファームウェアに 1 回だけ書き込む内容: Hades の次回の起動時に、Hades のブートプログラム（shim）がそのキーを提示するようにする約 1 KB の依頼と、この PC が起動する Hades のドライブの一覧（HadesDrives）へのこのドライブの項目です。これにより、初回の起動時にドライブを認識します。それ以外は何もしません。PC の Secure Boot の一覧（db、KEK、PK、dbx）、起動順序、ほかのシステムの起動は変更せず、常駐するものもありません。',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': '読み戻した内容がイメージと一致しません。ドライブが故障しかけている可能性があります。使用せず、もう一度書き込むか、別のドライブを使ってください。',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'ドライブから読み戻した内容がファイルと一致しません。ドライブが故障しかけている可能性があります。何も残されていません。',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Secure Boot で起動すると、Hades のブートプログラム（Debian 13 のもの）は、既知の欠陥がある古い Linux ブートローダー（2025 年 2 月より前のもの）をブロックする一覧を、ファームウェア内で更新します。この PC に、それ以降更新していない Secure Boot 対応の別の Linux がある場合は、先に更新してください。Windows には影響しません。',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': '--secure-boot を付けた場合、更新の隣にそのリリースの署名済みの証明（SHA256SUMS とその署名、または「download」が一緒に保存するもの）が必要です。Secure Boot の LibreELEC Hades は、それ以外のものを自動でインストールしません。何もコピーされていません。',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': '診断がオンの場合: ファイル DIAG-ON.TXT と、イメージにある診断のカーネル行（{0} 箇所と {1} 箇所。それぞれ 8 箇所が想定）。システムは最初の起動の後から診断をオンにします。',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': '診断がオンの場合: ファイル DIAG-ON.TXT と、8 つのエントリすべてにある診断のカーネル行（initcall_debug=1 log_buf_len=1M）。最初の起動から有効です。',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': 'イメージを USB ドライブまたはメモリカードに書き込みます（消去されます）。--diagnostics: 診断をオンにします。',
        'Writing failed: {0}. The drive is left without a valid system.': '書き込みに失敗しました: {0}。ドライブには有効なシステムがありません。',
        'Writing. Do not unplug the drive until this says it is done.': '書き込み中です。完了と表示されるまで、ドライブを取り外さないでください。',
        'Writing: {0}% ({1} / {2})': '書き込み中: {0}% ({1} / {2})',
        'yes': 'はい',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': '設定とアドオンは保持されます。更新をドライブにコピーするには、{0} と入力してください:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0} は、ドライブ上の LibreELEC Hades に上書きしてインストールできません（ドライブ上のものが古すぎます）。代わりにそのイメージを書き込んでください（「write」: ドライブが消去されます）。',
        '{0} cannot be mounted: {1}': '{0} をマウントできません: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0} を単独で開けません（{1}）: まだ何かが使用しています。何も書き込まれていません。',
        '{0} cannot be read as an image: {1}': '{0} をイメージとして読み取れません: {1}',
        '{0} cannot be read: {1}': '{0} を読み取れません: {1}',
        '{0} cannot be unmounted: {1}': '{0} をアンマウントできません: {1}',
        '{0} cannot be updated. {1}': '{0} は更新できません。{1}',
        '{0} cannot be written. {1}': '{0} は書き込めません。{1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0} をアンマウントできませんでした: {1}。ドライブを取り外す前にアンマウントしてください。',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0} はフォルダーです。手動で削除してください。',
        '{0} is mounted from it: unmount it first.': '{0} がそこからマウントされています。先にアンマウントしてください。',
        '{0} is not a folder that can be written.': '{0} は書き込めるフォルダーではありません。',
        '{0} is not a folder.': '{0} はフォルダーではありません。',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0} は更新ファイルの名前として使えません（英数字、「.」、「_」、「-」で、末尾が .tar）。',
        '{0} is not one of the releases offered.': '{0} は、表示されているリリースのいずれでもありません。',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0} は最新のリリースではありません。そこに戻した場合、より新しいリリースが保存したものがすべて保持されることは確認されていません。新しいリリースだけが認識する設定は、失われたり無視されたりすることがあります。',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0} はドライブ上の LibreELEC Hades より古いものです。古いリリースは、手動で置いたファイルからはインストールされません。戻すには、LibreELEC Hades の 設定 > LibreELEC > 更新情報 > 入手可能なバージョン を使うか、そのリリースのイメージを書き込んでください（「write」: ドライブが消去されます）。',
        '{0} is there already and is not that file: move it away first.': '{0} がすでにありますが、そのファイルではありません。先に別の場所に移してください。',
        '{0} is there already, whole.': '{0} はすでにあり、完全です。',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': 'このファイルの隣にある {0} は使用しません。読み取れないか、LibreELEC Hades の署名が一致しません。',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': 'このファイルの隣にある {0} は LibreELEC Hades のルートキーで署名されています。そのポリシー {1} のキーを使用します。',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}、{1}',
        '{0}: {1}': '{0}: {1}',
    },
    'ko': {
        '(A LibreELEC Hades older than 2.0 does not read that list: it asks on its screen first.)': '(2.0 이전의 LibreELEC Hades는 이 목록을 읽지 않고, 먼저 화면에서 묻습니다.)',
        '(the newest)': '(최신)',
        '(The system did not read the new partitions of the drive yet ({0}): unplug it and plug it again to see them.)': '(시스템이 아직 드라이브의 새 파티션을 읽지 못했습니다({0}). 드라이브를 뺐다가 다시 연결하면 표시됩니다.)',
        '(update file only)': '(업데이트 파일만)',
        ('({0} withdrawn by LibreELEC Hades is not offered.)', '({0} withdrawn by LibreELEC Hades are not offered.)'): ('(LibreELEC Hades가 철회한 {0}개 버전은 표시되지 않습니다.)',),
        '({0})': '({0})',
        '--language: one of {0}, not {1}': '--language: {0} 중 하나여야 합니다({1}은(는) 안 됩니다)',
        '--secure-boot: for a LibreELEC Hades that starts with Secure Boot: its key and its certificate are checked, the signed proof of the update is required, and this PC is told about the drive. It does not turn Secure Boot on: that needs its system partition written again, which only write does here.': '--secure-boot: Secure Boot로 시작하는 LibreELEC Hades용입니다. 키와 인증서를 확인하고, 업데이트의 서명된 증명을 요구하며, 이 PC가 드라이브를 알게 합니다. Secure Boot를 켜지는 않습니다. 그러려면 시스템 파티션을 다시 써야 하며, 여기서는 “write”만 그렇게 합니다.',
        '--secure-boot: it starts with Secure Boot, with a key of this PC that is made here and kept only in the storage of the drive (this needs the program openssl).': '--secure-boot: Secure Boot로 시작하며, 여기서 만들어 드라이브의 저장소에만 보관하는 이 PC의 키를 사용합니다(openssl 프로그램이 필요합니다).',
        'A release that LibreELEC Hades has withdrawn: it is not written': 'LibreELEC Hades가 철회한 릴리스입니다: 쓰지 않습니다',
        'An update is the .tar file of a release.': '업데이트는 릴리스의 .tar 파일입니다.',
        'Asking GitHub for the releases of LibreELEC Hades...': 'GitHub에서 LibreELEC Hades 릴리스를 조회하는 중...',
        'Cancelled.': '취소했습니다.',
        'Cancelled. Nothing was copied.': '취소했습니다. 아무것도 복사하지 않았습니다.',
        'Cancelled. Nothing was written.': '취소했습니다. 아무것도 쓰지 않았습니다.',
        'Cancelled: give the path of the file.': '취소했습니다. 파일의 경로를 지정하세요.',
        'Checking {0}...': '{0} 확인 중...',
        'Checking: {0}% ({1} / {2})': '확인 중: {0}% ({1} / {2})',
        'Checks a file against the signatures next to it.': '파일을 옆에 있는 서명과 대조해 확인합니다.',
        'CONTINUE': '계속',
        'Copying...': '복사하는 중...',
        'DEVICE': '장치',
        'Done: {0} is in the folder of updates of the drive, written and read back. Start LibreELEC Hades from it: it installs the update and starts again.': '완료: {0}을(를) 드라이브의 업데이트 폴더에 쓰고 다시 읽어 확인했습니다. 이 드라이브로 LibreELEC Hades를 시작하세요. 업데이트를 설치한 뒤 다시 시작합니다.',
        'Done: {0} written and read back, identical (SHA-256 {1}...).': '완료: {0}을(를) 쓰고 다시 읽어 동일함을 확인했습니다(SHA-256 {1}...).',
        'Done: {0}, its size and SHA-256 those of the signed list.': '완료: {0}, 크기와 SHA-256이 서명된 목록과 일치합니다.',
        'Downloading {0} ({1})...': '{0}({1}) 다운로드 중...',
        'Downloading: {0}% ({1} / {2})': '다운로드 중: {0}% ({1} / {2})',
        'Downloads a release from GitHub, checked against its signature.': 'GitHub에서 릴리스를 다운로드하고 서명과 대조해 확인합니다.',
        'Drives of this PC:': '이 PC의 드라이브:',
        'Every release of the list has been withdrawn.': '목록의 모든 릴리스가 철회되었습니다.',
        'Everything on it is lost. Type the name of the drive ({0}) to erase it and write the image:': '그 안의 모든 것이 사라집니다. 지우고 이미지를 쓰려면 드라이브 이름({0})을 입력하세요:',
        'FILE': '파일',
        'FOLDER': '폴더',
        'GitHub could not be asked: {0}': 'GitHub에 조회할 수 없습니다: {0}',
        'Give the file to check.': '확인할 파일을 지정하세요.',
        'IMAGE': '이미지',
        'It can be written.': '쓸 수 있습니다.',
        'It has no LibreELEC Hades.': 'LibreELEC Hades가 없습니다.',
        'It holds {0}.': '{0}이(가) 들어 있습니다.',
        'It installs {0} at its next start, by itself: the signed {1} is copied next to the update file, and the system checks it.': '다음에 시작할 때 {0}을(를) 자동으로 설치합니다. 서명된 {1}이(가) 업데이트 파일 옆에 복사되고, 시스템이 이를 확인합니다.',
        'It is a boot area of a memory chip.': '메모리 칩의 부팅 영역입니다.',
        'It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'PC 내부의 디스크입니다({0}). 그곳에 설치하려면 Windows용 설치 프로그램이나 LibreELEC Hades USB 드라이브의 “Installer” 항목을 사용하세요.',
        'It is a disk inside the PC: use the installer for Windows, or the entry "Installer" of a USB drive of LibreELEC Hades, to install there.': 'PC 내부의 디스크입니다. 그곳에 설치하려면 Windows용 설치 프로그램이나 LibreELEC Hades USB 드라이브의 “Installer” 항목을 사용하세요.',
        'It is not an image of a disk (its size).': '디스크 이미지가 아닙니다(크기).',
        'It is not an image of a disk with a GPT partition table, as those of LibreELEC Hades are.': 'LibreELEC Hades의 이미지처럼 GPT 파티션 테이블이 있는 디스크 이미지가 아닙니다.',
        'It is not copied: LibreELEC Hades would not install a release that has been withdrawn.': '복사하지 않았습니다. LibreELEC Hades는 철회된 릴리스를 설치하지 않습니다.',
        'It is not used: what is signed next to it does not match it.': '사용하지 않습니다. 옆에 서명된 내용이 이 파일과 일치하지 않습니다.',
        'It is not written: what is signed next to it does not match it.': '쓰지 않았습니다. 옆에 서명된 내용이 이 파일과 일치하지 않습니다.',
        'It is read only.': '읽기 전용입니다.',
        'It is too small ({0}; the image needs {1}).': '너무 작습니다({0}, 이미지에는 {1} 필요).',
        'Its partition table cannot be read.': '파티션 테이블을 읽을 수 없습니다.',
        'LibreELEC Hades has WITHDRAWN this release ({0}): its policy no longer lets it be installed (a security problem, most likely). Use a newer one.': 'LibreELEC Hades가 이 릴리스({0})를 철회했습니다. 정책상 더 이상 설치할 수 없습니다(아마 보안 문제). 더 최신 릴리스를 사용하세요.',
        'LibreELEC Hades installer for Linux {0}': 'Linux용 LibreELEC Hades 설치 프로그램 {0}',
        'LibreELEC Hades on it: its version cannot be read here': '그 안의 LibreELEC Hades: 여기서는 버전을 읽을 수 없습니다',
        'LibreELEC Hades on it: {0}': '그 안의 LibreELEC Hades: {0}',
        'Next: sudo python3 {0} {1} "{2}"': '다음: sudo python3 {0} {1} "{2}"',
        'No drive can be used. Plug in the USB drive or the memory card, wait a few seconds and run this again.': '사용할 수 있는 드라이브가 없습니다. USB 드라이브나 메모리 카드를 연결하고 몇 초 기다린 뒤 다시 실행하세요.',
        'No image was found here: give its path, or download one first ("download").': '여기서 이미지를 찾지 못했습니다. 경로를 지정하거나 먼저 다운로드하세요(“download”).',
        'No policy of the root keys is published yet: the keys written in this program are used.': '루트 키의 정책이 아직 게시되지 않았습니다. 이 프로그램에 적힌 키를 사용합니다.',
        'No update file was found here: give its path, or download one first ("download").': '여기서 업데이트 파일을 찾지 못했습니다. 경로를 지정하거나 먼저 다운로드하세요(“download”).',
        'Not offered: {0}': '표시되지 않음: {0}',
        'Not written: {0}': '쓰지 않음: {0}',
        'Nothing signed by LibreELEC Hades vouches for this file.': 'LibreELEC Hades가 서명한 내용 중 이 파일을 보증하는 것이 없습니다.',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': '시스템이 읽는 서명된 내용 중 이 파일을 언급하는 것이 없습니다. 다음에 시작할 때 LibreELEC Hades는 설치하기 전에 화면에서 묻고, Secure Boot에서는 설치하지 않습니다.',
        'Nothing was copied: the system would install one of those in place of this one.': '복사하지 않았습니다. 시스템이 이 파일 대신 그중 하나를 설치하게 됩니다.',
        'Number of the drive (Enter: cancel):': '드라이브 번호(Enter: 취소):',
        'Number of the release (Enter: the newest):': '릴리스 번호(Enter: 최신):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': '출처를 아는 경우(예: 직접 빌드한 것)에만 계속하세요. 계속하려면 {0}을(를) 입력하세요:',
        'Only the keys written in this program are used.': '이 프로그램에 적힌 키만 사용합니다.',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': '루트 키의 정책 {0}: 키 {1}개, 하한 {2}, 철회된 릴리스: {3}.',
        'Reading: {0}% ({1} / {2})': '읽는 중: {0}% ({1} / {2})',
        'Releases (newest first):': '릴리스(최신순):',
        'REMOVE': '제거',
        'Secure Boot is off on this PC now: turn it on in the BIOS to start LibreELEC Hades with it.': '지금 이 PC에서 Secure Boot가 꺼져 있습니다. Secure Boot로 LibreELEC Hades를 시작하려면 BIOS에서 켜세요.',
        'Secure Boot needs the program openssl, which this system does not have: install it (the package openssl) and run this again, or write without --secure-boot. Nothing was written.': 'Secure Boot에는 openssl 프로그램이 필요한데 이 시스템에는 없습니다. 설치(openssl 패키지)한 다음 다시 실행하거나, --secure-boot 없이 쓰세요. 아무것도 쓰지 않았습니다.',
        'Secure Boot: accept the key on the first start': 'Secure Boot: 처음 시작할 때 키 수락',
        'Secure Boot: one step the first time': 'Secure Boot: 처음에만 한 단계',
        'serial {0}': '일련 번호 {0}',
        "SHA256SUMS and SHA256SUMS.sig next to this file are not of the same release, or one of them was changed. Put the two of this file's release next to it (download them again, into a folder of their own) and run the command again.": '이 파일 옆에 있는 SHA256SUMS와 SHA256SUMS.sig 파일이 같은 릴리스의 것이 아니거나 둘 중 하나가 변경되었습니다. 이 파일의 릴리스에 해당하는 둘을 옆에 두고(전용 폴더에 다시 다운로드) 명령을 다시 실행하세요.',
        'SHA256SUMS or SHA256SUMS.sig next to this file cannot be read.': '이 파일 옆에 있는 SHA256SUMS 또는 SHA256SUMS.sig 파일을 읽을 수 없습니다.',
        'SHA256SUMS.sig next to this file is not a signature of LibreELEC Hades. Download the release again.': '이 파일 옆에 있는 SHA256SUMS.sig 파일은 LibreELEC Hades의 서명이 아닙니다. 릴리스를 다시 다운로드하세요.',
        'SHA256SUMS.sig next to this file was not made with a key of LibreELEC Hades. Download the release again.': '이 파일 옆에 있는 SHA256SUMS.sig 파일은 LibreELEC Hades의 키로 만든 것이 아닙니다. 릴리스를 다시 다운로드하세요.',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'LibreELEC Hades가 서명: SHA256SUMS에 {0}(으)로 나열되어 있습니다(키 {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'LibreELEC Hades가 서명: {0}이(가) 이를 지정합니다({1}, {2}).',
        'Start with Secure Boot': 'Secure Boot로 시작',
        'Stopped.': '중지했습니다.',
        'Stopped. The drive is left without a valid system: write it again.': '중지했습니다. 드라이브에 유효한 시스템이 없습니다. 다시 쓰세요.',
        'Stopped. What came is kept: run the same download again to go on from there.': '중지했습니다. 받은 내용은 보관되어 있습니다. 같은 다운로드를 다시 실행하면 거기서부터 이어집니다.',
        'The channel has no release to offer.': '이 채널에는 제공할 릴리스가 없습니다.',
        'The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there DIAG-OFF.TXT again.': '진단이 켜져 있습니다. LibreELEC Hades는 찾은 내용을 드라이브의 LIBREELEC이라는 부분에 있는 hades-diag 폴더에 보관하며, 어디로도 보내지 않습니다. 끄려면 그곳의 파일 이름 “DIAG-ON.TXT”를 다시 “DIAG-OFF.TXT”로 바꾸세요.',
        'The download failed: {0}': '다운로드에 실패했습니다: {0}',
        'The drive changed while it was being prepared. Nothing was written: start again.': '준비하는 동안 드라이브가 변경되었습니다. 아무것도 쓰지 않았습니다. 처음부터 다시 시작하세요.',
        'The drive gives another size than before. Nothing was written.': '드라이브가 이전과 다른 크기를 알려 줍니다. 아무것도 쓰지 않았습니다.',
        'The drives of this PC, and which can be written.': '이 PC의 드라이브와 쓸 수 있는 드라이브.',
        'The file changed while it was being copied. Nothing was left.': '복사하는 동안 파일이 변경되었습니다. 아무것도 남기지 않았습니다.',
        'The firmware of this PC does not have the Microsoft certificate that Linux boot programs use (“Microsoft 3rd Party UEFI CA”), so Hades will not start with Secure Boot on. In the BIOS look for “Allow Microsoft 3rd Party UEFI CA” or similar, and turn it on.': '이 PC의 펌웨어에는 Linux 부팅 프로그램이 사용하는 Microsoft 인증서(“Microsoft 3rd Party UEFI CA”)가 없으므로, Secure Boot가 켜져 있으면 Hades가 시작되지 않습니다. BIOS에서 “Allow Microsoft 3rd Party UEFI CA” 또는 비슷한 항목을 찾아 켜세요.',
        'The first time Hades starts, a blue screen appears (it is normal). Choose “Enroll MOK”, “Continue”, “Yes”, type the 4-digit code that this installer shows you when it is done, and choose “Reboot”. It is done once; after that Hades starts with no questions.': 'Hades를 처음 시작하면 파란 화면이 나타납니다(정상입니다). “Enroll MOK”, “Continue”, “Yes”를 선택하고, 설치 프로그램이 완료 후 보여 주는 4자리 코드를 입력한 다음 “Reboot”를 선택하세요. 한 번만 하면 되며, 이후에는 Hades가 아무것도 묻지 않고 시작합니다.',
        'The first time Hades starts, a blue screen appears. Choose “Enroll MOK”, “Continue”, “Yes”, type this code and choose “Reboot”. It is asked only once. Keep the code until then.': 'Hades를 처음 시작하면 파란 화면이 나타납니다. “Enroll MOK”, “Continue”, “Yes”를 선택하고, 이 코드를 입력한 다음 “Reboot”를 선택하세요. 한 번만 묻습니다. 그때까지 코드를 보관하세요.',
        'The image does not fit on the drive.': '이미지가 드라이브에 들어가지 않습니다.',
        'The image ended after {0} bytes, not {1}: it is not whole.': '이미지가 {1}바이트가 아니라 {0}바이트 뒤에 끝났습니다. 완전하지 않습니다.',
        'The image is larger than it says, or than the drive.': '이미지가 선언된 크기나 드라이브보다 큽니다.',
        'The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere else.': '설치 프로그램은 이 PC에만 속하는 키를 만듭니다. 이 키는 Hades 저장소에만 보관되며 다른 곳에는 없습니다.',
        'The key of Secure Boot could not be made ({0}). Nothing was written.': 'Secure Boot 키를 만들 수 없었습니다({0}). 아무것도 쓰지 않았습니다.',
        'The key slot of this image cannot be used ({0}).': '이 이미지의 키 슬롯을 사용할 수 없습니다({0}).',
        'The key that this LibreELEC Hades keeps is not the one of its certificate ({0}). Nothing was changed. Update it from inside LibreELEC Hades.': '이 LibreELEC Hades가 보관한 키가 해당 인증서의 키가 아닙니다({0}). 아무것도 변경하지 않았습니다. LibreELEC Hades 안에서 업데이트하세요.',
        'The language of the texts (else that of the system).': '텍스트의 언어(지정하지 않으면 시스템의 언어).',
        'The LibreELEC Hades on this drive has a Secure Boot certificate, but its key is no longer in its storage, and its updates cannot be signed. Write the image with --secure-boot (it erases the drive), or use the installer for Windows, which can make it a new key. Nothing was changed.': '이 드라이브의 LibreELEC Hades에는 Secure Boot 인증서가 있지만, 그 키가 더 이상 저장소에 없어 업데이트에 서명할 수 없습니다. --secure-boot로 이미지를 쓰거나(드라이브가 지워집니다), 새 키를 만들어 줄 수 있는 Windows용 설치 프로그램을 사용하세요. 아무것도 변경하지 않았습니다.',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': '릴리스 목록이 LibreELEC Hades의 서명이 아니므로 아무것도 다운로드하지 않습니다: {0}',
        'The log, {0}, says why.': '이유는 로그 {0}에 기록되어 있습니다.',
        'The manifest is NOT signed by LibreELEC Hades: {0}': '매니페스트가 LibreELEC Hades의 서명이 아닙니다: {0}',
        'The other copies of them there (such as SHA256SUMS (1)) are not of this file either.': '그곳에 있는 다른 사본(예: SHA256SUMS (1))도 이 파일의 것이 아닙니다.',
        'The signed SHA256SUMS next to this file does not list it.': '이 파일 옆에 있는 서명된 SHA256SUMS에 이 파일이 없습니다.',
        'The signed SHA256SUMS next to this file gives it another checksum: it was changed. Download it again.': '이 파일 옆에 있는 서명된 SHA256SUMS가 이 파일에 다른 체크섬을 지정합니다. 변경되었습니다. 다시 다운로드하세요.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': '드라이브에 있는 LibreELEC Hades의 저장소에는 {0}이(가) 남아 있고, 업데이트에는 {1}이(가) 필요합니다(파일과 시스템이 압축을 풀 공간). 한 번도 시작한 적이 없다면 이 드라이브에서 LibreELEC Hades를 한 번 시작하거나(처음 시작하면 저장소가 드라이브 크기만큼 커집니다), 저장소의 공간을 확보하세요.',
        'The storage of this Hades does not have its key slot yet. Start Hades once with this version, shut it down, and come back to update with Secure Boot. Nothing was changed.': '이 Hades의 저장소에는 아직 키 슬롯이 없습니다. 이 버전으로 Hades를 한 번 시작해 종료한 다음, 돌아와서 Secure Boot로 업데이트하세요. 아무것도 변경하지 않았습니다.',
        'The storage of this Hades was not shut down cleanly: start Hades, shut it down, and update again. Nothing was changed.': '이 Hades의 저장소가 정상적으로 종료되지 않았습니다. Hades를 시작해 종료한 다음 다시 업데이트하세요. 아무것도 변경하지 않았습니다.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': '시스템이 아직 이 드라이브의 LibreELEC Hades 파티션을 표시하지 않습니다. 드라이브를 뺐다가 다시 연결하세요.',
        'There is a SHA256SUMS.sig next to this file, but no SHA256SUMS.': '이 파일 옆에 SHA256SUMS.sig 파일은 있지만 SHA256SUMS 파일이 없습니다.',
        'There is no drive {0}.': '드라이브 {0}이(가) 없습니다.',
        'There is no file {0}.': '파일 {0}이(가) 없습니다.',
        'There is no room for three more entries in the folders of the image.': '이미지의 폴더에 항목 세 개를 더 넣을 공간이 없습니다.',
        'There is no SHA256SUMS.sig next to this file.': '이 파일 옆에 SHA256SUMS.sig 파일이 없습니다.',
        'There is not enough room in the system partition of the image for Secure Boot.': '이미지의 시스템 파티션에 Secure Boot용 공간이 충분하지 않습니다.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': '업데이트 폴더에 다음과 같은 다른 업데이트가 있으며, 시스템은 이 파일 대신 그중 하나를 설치하게 됩니다: {0}. 제거하려면 {1}을(를) 입력하세요:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': '이 드라이브는 전체가 지워지고 LibreELEC Hades 전용으로 남습니다:',
        'This image cannot start with Secure Boot.': '이 이미지는 Secure Boot로 시작할 수 없습니다.',
        'This image cannot start with Secure Boot: it does not carry the programs that Secure Boot needs (shimx64.efi and mmx64.efi, in the folder /secureboot).': '이 이미지는 Secure Boot로 시작할 수 없습니다. Secure Boot에 필요한 프로그램(/secureboot 폴더의 shimx64.efi 및 mmx64.efi)이 들어 있지 않습니다.',
        'This image cannot start with Secure Boot: it has {0} already, so it was made to start with Secure Boot before. Use the image as it was downloaded.': '이 이미지는 Secure Boot로 시작할 수 없습니다. 이미 {0} 파일이 있어, 이전에 Secure Boot로 시작하도록 만들어진 것입니다. 다운로드한 그대로의 이미지를 사용하세요.',
        'This image has its diagnostics on already: what is written from it has them on.': '이 이미지는 이미 진단이 켜져 있습니다. 이 이미지에서 쓴 것도 진단이 켜져 있습니다.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': '이 LibreELEC Hades 이미지에는 켤 수 있는 진단이 없습니다. 더 최신 이미지가 필요합니다. 아무것도 쓰지 않았습니다.',
        'This LibreELEC Hades does not start with Secure Boot, and an update does not turn it on (that needs its system partition written again). Write the image with --secure-boot (it erases the drive), or use the installer for Windows. Nothing was changed.': '이 LibreELEC Hades는 Secure Boot로 시작하지 않으며, 업데이트로는 켜지지 않습니다(그러려면 시스템 파티션을 다시 써야 합니다). --secure-boot로 이미지를 쓰거나(드라이브가 지워집니다), Windows용 설치 프로그램을 사용하세요. 아무것도 변경하지 않았습니다.',
        'This Linux system uses it ({0}).': '이 Linux 시스템이 사용 중입니다({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': '드라이브에 쓰려면 root 권한이 필요합니다. sudo로 실행하세요.',
        'This PC could not be told about the drive: when it starts with Secure Boot, it may ask at the computer before it goes on.': '이 PC에 드라이브를 알릴 수 없었습니다. Secure Boot로 시작할 때 계속하기 전에 컴퓨터에서 물어볼 수 있습니다.',
        'This PC did not take the request that makes the blue screen offer the key by itself. On the first start choose “Enroll key from disk”, the disk of Hades, the file HADES-SB.CER, then “Continue”, “Yes” and “Reboot”. No code is asked for.': '이 PC는 파란 화면이 키를 자동으로 제시하게 하는 요청을 받아들이지 않았습니다. 처음 시작할 때 “Enroll key from disk”를 선택하고, Hades의 디스크와 HADES-SB.CER 파일을 고른 다음 “Continue”, “Yes”, “Reboot”를 선택하세요. 코드는 요구되지 않습니다.',
        'This PC knows the drive: when it starts with Secure Boot, it proves that it is this drive, without asking.': '이 PC는 드라이브를 알고 있습니다. Secure Boot로 시작할 때 묻지 않고 이 드라이브임을 증명합니다.',
        'This program is for Linux.': '이 프로그램은 Linux용입니다.',
        'Unmounted {0}.': '{0}을(를) 마운트 해제했습니다.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': '드라이브를 빼고 그 드라이브로 PC를 시작하세요(PC의 부팅 메뉴: 제조사에 따라 F8, F11, F12 또는 Esc). 처음 시작하면 저장소가 드라이브 크기만큼 커집니다.',
        'UPDATE': '업데이트',
        'Updates LibreELEC Hades on a drive, keeping its settings.': '드라이브의 LibreELEC Hades를 설정을 유지한 채 업데이트합니다.',
        'Use {0}? (yes/no)': '{0}을(를) 사용할까요? (예/아니요)',
        'VERSION': '버전',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'GitHub가 준 내용은 LibreELEC Hades의 서명이 아니므로 아무것도 다운로드하지 않습니다: {0}',
        'What it writes in the firmware of this PC, once, when it is done: a request of about 1 KB for the boot program of Hades (shim) to offer that key at the next start of Hades, and the entry of this drive in the list of the drives of Hades that this PC starts (HadesDrives), so that it knows the drive at its first start. Nothing else: it does not change the Secure Boot lists of the PC (db, KEK, PK, dbx), its boot order or the start of another system, and nothing of it stays running.': '완료될 때 이 PC의 펌웨어에 한 번 쓰는 내용: Hades의 다음 시작 때 Hades의 부팅 프로그램(shim)이 그 키를 제시하게 하는 약 1 KB의 요청과, 이 PC가 시작하는 Hades 드라이브 목록(HadesDrives)에 들어갈 이 드라이브의 항목입니다. 이 항목으로 첫 시작 때 드라이브를 알아봅니다. 그 외에는 아무것도 하지 않습니다. PC의 Secure Boot 목록(db, KEK, PK, dbx), 부팅 순서, 다른 시스템의 시작은 바꾸지 않으며, 계속 실행되는 것도 없습니다.',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': '다시 읽은 내용이 이미지와 일치하지 않습니다. 드라이브가 고장 나는 중일 수 있습니다. 사용하지 말고 다시 쓰거나 다른 드라이브를 사용하세요.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': '드라이브에서 다시 읽은 내용이 파일과 일치하지 않습니다. 드라이브가 고장 나는 중일 수 있습니다. 아무것도 남기지 않았습니다.',
        'When it starts with Secure Boot, the boot program of Hades (it comes from Debian 13) updates, in the firmware, a list that blocks old Linux boot loaders with known faults (from before February 2025). If this PC has another Linux with Secure Boot that has not been updated since then, update it first. Windows is not affected.': 'Secure Boot로 시작하면 Hades의 부팅 프로그램(Debian 13에서 온 것)이 알려진 결함이 있는 오래된 Linux 부트 로더(2025년 2월 이전)를 차단하는 목록을 펌웨어에서 업데이트합니다. 이 PC에 그 이후 업데이트하지 않은 Secure Boot 사용 Linux가 따로 있다면 먼저 업데이트하세요. Windows는 영향을 받지 않습니다.',
        'With --secure-boot the update needs the signed proof of its release next to it (SHA256SUMS and its signature, or what "download" keeps with it): LibreELEC Hades with Secure Boot installs nothing else by itself. Nothing was copied.': '--secure-boot를 쓰면 업데이트 옆에 해당 릴리스의 서명된 증명(SHA256SUMS와 그 서명, 또는 “download”가 함께 보관하는 것)이 있어야 합니다. Secure Boot를 쓰는 LibreELEC Hades는 그 밖의 것을 스스로 설치하지 않습니다. 아무것도 복사하지 않았습니다.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics as the image has it ({0} and {1} places, 8 of each expected): the system turns it on from the start after the first one.': '진단이 켜진 상태: DIAG-ON.TXT 파일과 이미지에 있는 진단의 커널 줄({0}곳과 {1}곳, 각각 8곳이 예상됨). 시스템은 첫 시작 이후부터 진단을 켭니다.',
        'With the diagnostics on: the file DIAG-ON.TXT, and the kernel line of the diagnostics on its 8 entries (initcall_debug=1 log_buf_len=1M), from the very first start.': '진단이 켜진 상태: DIAG-ON.TXT 파일과 8개 항목 모두의 진단 커널 줄(initcall_debug=1 log_buf_len=1M), 첫 시작부터 적용됩니다.',
        'Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.': '이미지를 USB 드라이브나 메모리 카드에 씁니다(지워집니다). --diagnostics: 진단을 켭니다.',
        'Writing failed: {0}. The drive is left without a valid system.': '쓰기에 실패했습니다: {0}. 드라이브에 유효한 시스템이 없습니다.',
        'Writing. Do not unplug the drive until this says it is done.': '쓰는 중입니다. 완료되었다고 표시될 때까지 드라이브를 빼지 마세요.',
        'Writing: {0}% ({1} / {2})': '쓰는 중: {0}% ({1} / {2})',
        'yes': '예',
        'Your settings and add-ons are kept. Type {0} to copy the update to the drive:': '설정과 애드온은 유지됩니다. 업데이트를 드라이브에 복사하려면 {0}을(를) 입력하세요:',
        '{0} B': '{0} B',
        '{0} cannot be installed over the LibreELEC Hades on the drive (it is too old for it): write its image instead ("write": it erases the drive).': '{0}을(를) 드라이브의 LibreELEC Hades 위에 설치할 수 없습니다(드라이브의 것이 너무 오래되었습니다). 대신 그 이미지를 쓰세요(“write”: 드라이브를 지웁니다).',
        '{0} cannot be mounted: {1}': '{0}을(를) 마운트할 수 없습니다: {1}',
        '{0} cannot be opened for itself alone ({1}): something still uses it. Nothing was written.': '{0}을(를) 단독으로 열 수 없습니다({1}): 아직 다른 것이 사용 중입니다. 아무것도 쓰지 않았습니다.',
        '{0} cannot be read as an image: {1}': '{0}을(를) 이미지로 읽을 수 없습니다: {1}',
        '{0} cannot be read: {1}': '{0}을(를) 읽을 수 없습니다: {1}',
        '{0} cannot be unmounted: {1}': '{0}을(를) 마운트 해제할 수 없습니다: {1}',
        '{0} cannot be updated. {1}': '{0}을(를) 업데이트할 수 없습니다. {1}',
        '{0} cannot be written. {1}': '{0}에 쓸 수 없습니다. {1}',
        '{0} could not be unmounted: {1}. Unmount it before unplugging the drive.': '{0}을(를) 마운트 해제하지 못했습니다: {1}. 드라이브를 빼기 전에 마운트 해제하세요.',
        '{0} GB': '{0} GB',
        '{0} is a folder: remove it by hand.': '{0}은(는) 폴더입니다. 직접 제거하세요.',
        '{0} is mounted from it: unmount it first.': '{0}이(가) 그곳에서 마운트되어 있습니다. 먼저 마운트 해제하세요.',
        '{0} is not a folder that can be written.': '{0}은(는) 쓸 수 있는 폴더가 아닙니다.',
        '{0} is not a folder.': '{0}은(는) 폴더가 아닙니다.',
        '{0} is not a name of an update file (letters, digits, ".", "_" and "-", ending in .tar).': '{0}은(는) 업데이트 파일 이름으로 쓸 수 없습니다(영문자, 숫자, “.”, “_”, “-”이며 .tar로 끝나야 함).',
        '{0} is not one of the releases offered.': '{0}은(는) 제공된 릴리스 중 하나가 아닙니다.',
        '{0} is not the newest release. Going back to it is not verified to keep everything that a newer release saved: settings that only a newer release knows may be lost or ignored.': '{0}은(는) 최신 릴리스가 아닙니다. 그 버전으로 돌아갈 때 더 새로운 릴리스가 저장한 것이 모두 유지되는지는 확인되지 않았습니다. 새 릴리스만 아는 설정은 사라지거나 무시될 수 있습니다.',
        '{0} is older than the LibreELEC Hades on the drive: an older release is not installed from a file placed by hand. To go back, use Settings > LibreELEC > Updates > Available Versions in LibreELEC Hades, or write the image of that release ("write": it erases the drive).': '{0}은(는) 드라이브의 LibreELEC Hades보다 오래된 것입니다. 오래된 릴리스는 직접 둔 파일로는 설치되지 않습니다. 돌아가려면 LibreELEC Hades에서 설정 > LibreELEC > 업데이트 > 사용가능한 버전을 사용하거나, 그 릴리스의 이미지를 쓰세요(“write”: 드라이브를 지웁니다).',
        '{0} is there already and is not that file: move it away first.': '{0}이(가) 이미 있으며 그 파일이 아닙니다. 먼저 다른 곳으로 옮기세요.',
        '{0} is there already, whole.': '{0}이(가) 이미 있으며 완전합니다.',
        '{0} MB': '{0} MB',
        '{0} next to this file is not taken: it cannot be read, or it does not hold its signature of LibreELEC Hades.': '이 파일 옆에 있는 {0} 파일은 사용하지 않습니다. 읽을 수 없거나 LibreELEC Hades의 서명이 맞지 않습니다.',
        '{0} next to this file is signed by a root key of LibreELEC Hades: the keys of its policy {1} are used.': '이 파일 옆에 있는 {0} 파일은 LibreELEC Hades의 루트 키로 서명되어 있습니다. 해당 정책 {1}의 키를 사용합니다.',
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: {1}': '{0}: {1}',
    },
}
# ---- end of TEXTS

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
