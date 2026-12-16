#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
# This file is part of LibreELEC Hades.

'''LibreELEC Hades installer for Linux: writes an image of LibreELEC Hades to a USB drive or a memory card, updates
LibreELEC Hades on a drive with the update file of a release (.tar), keeping its settings, and downloads a release.

  sudo python3 LibreELEC-Hades-Installer.py write  [IMAGE] [--to DEVICE] [--diagnostics]
  sudo python3 LibreELEC-Hades-Installer.py update [FILE.tar] [--to DEVICE]
       python3 LibreELEC-Hades-Installer.py download [--version VERSION] [--update-file] [--folder FOLDER] [--list]
       python3 LibreELEC-Hades-Installer.py verify FILE
       python3 LibreELEC-Hades-Installer.py list
       python3 LibreELEC-Hades-Installer.py --selftest FOLDER

Every command takes --language LANGUAGE: en, es, de, fr, it, pt_br, pt_pt, nl, pl, ru, tr, zh_cn, zh_tw, ja or ko (a
locale such as pt_BR.UTF-8 too). Without it the program speaks the language of the system, as gettext reads it
(LANGUAGE, unless the locale is C; then LC_ALL, LC_MESSAGES, LANG), and English where it has no translation of a text.
What it did is written to LibreELEC-Hades-Installer.log, next to the program (in the current folder where it cannot
write there): what it was asked, the file and the drive, and how it ended.

Only Python 3.8 or newer and its standard library; the programs mount, umount and (for an update) the file systems
ext4, vfat and squashfs of the kernel. Nothing runs in the background and nothing is installed: the program does what
it is asked, says it, and ends. It goes to the network only for "download", and only to the release page of
LibreELEC Hades on GitHub (over HTTPS, following redirects only to GitHub's hosts of the files of a release; through
the HTTPS proxy that the environment names, https_proxy, when it names one).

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
    one, LibreELEC Hades asks on its screen before it installs it (and does not install it with Secure Boot).
'''

import base64
import binascii
import calendar
import errno
import fcntl
import gzip
import hashlib
import http.client
import json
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
# in the current folder where it cannot be written there; a line, with the time, for each thing done to a drive and each
# download, in English (it is for a report). Run by root for someone (sudo), a log that root makes is theirs. A name there
# that is a link, or a file that is not a plain one with one name, is not written: root would write where it leads.
LOG_NAME = 'LibreELEC-Hades-Installer.log'
_LOG = []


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
        _LOG[:] = [fd]
        return path
    return None


def log(text):
    '''A line in the log, with the time (nothing where no log is open).'''
    if _LOG:
        try:
            os.write(_LOG[0], (time.strftime('%Y-%m-%d %H:%M:%S') + '  ' + text + '\n').encode('utf-8', 'replace'))
        except OSError:
            pass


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
    name that the list gives the file, why (in English, for the tests), the list and signature that verified when they
    are copies of a second download, and whether there were other copies.'''

    def __init__(self, result, what, why, key=0, line=''):
        self.result, self.what, self.why, self.key, self.line = result, what, why, key, line
        self.files, self.other_copies = '', False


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
    "download" keeps) when a root key signs it, else the keys written above. note says what was used, or why a policy
    there was not taken (then nothing next to it is trusted more than the keys written above).'''
    roots = key_map(ROOT_KEYS) if roots is None else roots
    try:
        pair = _read_pair(folder, POLICY_NAME, POLICY_MAX)
        if pair is None:
            return pinned_trust(), None
        t = accept_policy(pair[0], pair[1], roots)
        return t, f'policy {t.policy} of the root keys (next to it)'
    except (OSError, Untrusted) as e:
        return pinned_trust(), f'the policy next to it was not taken: {e}'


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
    if not v.signed:
        if v.sums.result == NO_MATCH:
            lines.append(F('The signature next to it does NOT hold: {0}. Download it again.', v.sums.why))
        else:
            lines.append(F('Nothing signed by LibreELEC Hades vouches for it (no SHA256SUMS and SHA256SUMS.sig of its '
                           'release next to it, or they do not list it: {0}).', v.sums.why))
    for p, problem in v.proofs:
        if problem is not None:
            lines.append(F('{0}: not taken: {1}', p.how, problem))
    if v.note:
        lines.append(v.note)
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
        if self.transport:
            bits.append(self.transport.upper())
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
        return F('It is a disk inside the PC ({0}): use the installer for Windows, or the entry "Installer" of a USB drive of '
                 'LibreELEC Hades, to install there.', d.transport or '?')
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


def scan_image(image, progress=None):
    '''ImageScan of an image (Image), read through once, whole. Its system partition is the first partition of its GPT
    that has a Linux partition right after it (within 16 MiB), and its storage that one. The diagnostics where the system
    partition is a FAT with the label of LibreELEC Hades (is_hades_system()): the switch in the root directory, and the
    two words of the kernel line of the diagnostics. The identifiers: the boot sector, where the menus name the boot
    partition and the storage, the superblocks of the storage, the two copies of the GPT. Raises Stop for an image that
    is not as long as it says.'''
    plan = ImageScan()
    diag, ids = plan.diag, plan.ids
    gpt = read_gpt(lambda o, n: image.head[o:o + n]) or []
    pair = next(((a, b) for a, b in zip(gpt, gpt[1:]) if b[0] == LINUX_TYPE and b[1] >= a[1] + a[2] and
                 b[1] - (a[1] + a[2]) <= 16 * 1024 * 1024), None)
    if pair is None:
        return plan
    ids.system, ids.storage = pair[0][1:], pair[1][1:]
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
    image_arg, to = args.get('file'), args.get('to')
    need_root()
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
    plan = scan_image(image, Progress())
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
    disks = list_disks((path, os.path.abspath(__file__)))
    d = choose_disk(disks, lambda d: writable_problem(d, image.size), to,
                    lambda path, p: F('{0} cannot be written. {1}', path, p))
    say()
    say(T('This drive will be ERASED, whole, and left for LibreELEC Hades alone:'))
    show_disk(d)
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
            (f'; diagnostics on ({len(diag.line)} and {len(diag.buffer)} places of their kernel line)' if diag_on else ''))
        try:
            written, back, n = write_image(image, fd, capacity, Progress(), patches=patches)
        except (KeyboardInterrupt, Cancelled):
            raise Stop(T('Stopped. The drive is left without a valid system: write it again.'))
        except OSError as e:
            raise Stop(F('Writing failed: {0}. The drive is left without a valid system.', e))
    finally:
        os.close(fd)
    log(f'write: {n} bytes written, SHA-256 {written}; read back {back}')
    reread(d.path)
    if written != back:
        raise Stop(T('What was read back does NOT match the image: the drive may be failing. Do not use it; write it '
                     'again, or use another drive.'))
    say(F('Done: {0} written and read back, identical (SHA-256 {1}...).', human(n), written[:16]))
    if diag_on:
        say(T('The diagnostics are on: LibreELEC Hades keeps what it finds in the folder hades-diag, on the part of the '
              'drive named LIBREELEC, and sends nothing anywhere. To turn them off, name the file DIAG-ON.TXT there '
              'DIAG-OFF.TXT again.'))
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
    tar_arg, to = args.get('file'), args.get('to')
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
            for word in ('CONTINUE', 'UPDATE', 'REMOVE'):
                if not 0 < len(T(word)) <= 20 or '\n' in T(word):
                    long.append(f'{lang} {T(word)!r}')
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
        t.check('language: a text with no translation is said in English, with what goes into it',
                T('A text that no catalog has') == 'A text that no catalog has' and F('{0} of {1}', 1, 2) == '1 of 2')
    finally:
        for n, v in kept_env.items():
            if v is None:
                os.environ.pop(n, None)
            else:
                os.environ[n] = v
        LANGUAGE = kept_language


def selftest(folder):
    os.makedirs(folder, exist_ok=True)
    t = SelfTest(os.path.abspath(folder))
    for part in (selftest_ed25519, selftest_sums, selftest_channel, selftest_proofs, selftest_drives, selftest_write,
                 selftest_download, selftest_diag, selftest_ids, selftest_log, selftest_language):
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
             f'  sudo python3 {me} write [{image}] [--to {device}] [--diagnostics]',
             '      ' + T('Writes an image to a USB drive or a memory card (it erases it); --diagnostics: with the diagnostics on.'),
             f'  sudo python3 {me} update [{file}.tar] [--to {device}]',
             '      ' + T('Updates LibreELEC Hades on a drive, keeping its settings.'),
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
        if a in ('--to', '--version', '--folder', '--language', '--lang', '--selftest'):
            args['language' if a == '--lang' else a[2:]] = next(it, None)
        elif a in ('--list', '--update-file', '--keys', '--diagnostics'):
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
    if command in (command_write, command_update, command_download):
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
        '--language: one of {0}, not {1}': '--language: uno de {0}, no {1}',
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
        'Nothing signed by LibreELEC Hades vouches for it (no SHA256SUMS and SHA256SUMS.sig of its release next to it, or they do not list it: {0}).': 'Nada firmado por LibreELEC Hades lo respalda (no hay junto a él SHA256SUMS y SHA256SUMS.sig de su versión, o no lo incluyen: {0}).',
        'Nothing signed that the system reads names this file: at its next start LibreELEC Hades asks on its screen before it installs it, and with Secure Boot it does not install it.': 'Nada firmado que el sistema lea nombra este archivo: en su próximo arranque LibreELEC Hades pregunta en su pantalla antes de instalarlo, y con Secure Boot no lo instala.',
        'Nothing was copied: the system would install one of those in place of this one.': 'No se copió nada: el sistema instalaría uno de esos en lugar de este.',
        'Number of the drive (Enter: cancel):': 'Número de la unidad (Intro: cancelar):',
        'Number of the release (Enter: the newest):': 'Número de la versión (Intro: la más nueva):',
        'Only continue if you know where it comes from (your own build, for one). Type {0} to go on:': 'Continúa solo si sabes de dónde viene (una compilación tuya, por ejemplo). Escribe {0} para seguir:',
        'Policy {0} of the root keys: {1} keys, floor {2}, releases withdrawn: {3}.': 'Política {0} de las claves raíz: {1} claves, suelo {2}, versiones retiradas: {3}.',
        'Reading: {0}% ({1} / {2})': 'Leyendo: {0} % ({1} / {2})',
        'Releases (newest first):': 'Versiones (la más nueva primero):',
        'REMOVE': 'QUITAR',
        'serial {0}': 'serie {0}',
        'Signed by LibreELEC Hades: SHA256SUMS lists it as {0} (key {1}).': 'Firmado por LibreELEC Hades: SHA256SUMS lo incluye como {0} (clave {1}).',
        'Signed by LibreELEC Hades: {0} names it ({1}, {2}).': 'Firmado por LibreELEC Hades: {0} lo nombra ({1}, {2}).',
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
        'The image does not fit on the drive.': 'La imagen no cabe en la unidad.',
        'The image ended after {0} bytes, not {1}: it is not whole.': 'La imagen terminó a los {0} bytes, no a los {1}: no está entera.',
        'The image is larger than it says, or than the drive.': 'La imagen es más grande de lo que declara, o que la unidad.',
        'The language of the texts (else that of the system).': 'El idioma de los textos (si no, el del sistema).',
        'The list of releases is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'La lista de versiones NO está firmada por LibreELEC Hades, y no se descarga nada: {0}',
        'The manifest is NOT signed by LibreELEC Hades: {0}': 'El manifiesto NO está firmado por LibreELEC Hades: {0}',
        'The signature next to it does NOT hold: {0}. Download it again.': 'La firma que hay junto a él NO coincide: {0}. Vuelve a descargarlo.',
        'The storage of LibreELEC Hades on the drive has {0} free, and the update needs {1} (the file, and room for the system to unpack it). Start LibreELEC Hades once on this drive if it has never started (its first start makes the storage as large as the drive), or free some space in it.': 'El almacenamiento de LibreELEC Hades de la unidad tiene {0} libres, y la actualización necesita {1} (el archivo y sitio para que el sistema lo desempaquete). Arranca LibreELEC Hades una vez desde esta unidad si nunca ha arrancado (su primer arranque hace el almacenamiento tan grande como la unidad), o libera espacio en él.',
        'The system does not show the partitions of LibreELEC Hades on this drive yet: unplug it and plug it again.': 'El sistema aún no muestra las particiones de LibreELEC Hades de esta unidad: desconéctala y vuelve a conectarla.',
        'There is no drive {0}.': 'No hay ninguna unidad {0}.',
        'There is no file {0}.': 'No existe el archivo {0}.',
        'These other updates are in its folder of updates, and the system would install one of them in place of this one: {0}. Type {1} to remove them:': 'En su carpeta de actualizaciones hay estas otras, y el sistema instalaría una de ellas en lugar de esta: {0}. Escribe {1} para quitarlas:',
        'This drive will be ERASED, whole, and left for LibreELEC Hades alone:': 'Esta unidad se BORRARÁ entera y quedará solo para LibreELEC Hades:',
        'This image has its diagnostics on already: what is written from it has them on.': 'Esta imagen ya tiene el diagnóstico encendido: lo que se escriba con ella lo tendrá encendido.',
        'This image of LibreELEC Hades has no diagnostics to turn on: a more recent one is needed. Nothing was written.': 'Esta imagen de LibreELEC Hades no tiene diagnóstico que encender: hace falta una más reciente. No se escribió nada.',
        'This Linux system uses it ({0}).': 'Este sistema Linux la usa ({0}).',
        'This needs the rights of root to write to a drive: run it with sudo.': 'Para escribir en una unidad hacen falta permisos de root: ejecútalo con sudo.',
        'This program is for Linux.': 'Este programa es para Linux.',
        'Unmounted {0}.': 'Desmontado {0}.',
        'Unplug the drive and start the PC from it (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker). The first start makes the storage as large as the drive.': 'Desconecta la unidad y arranca el PC desde ella (el menú de arranque del PC: F8, F11, F12 o Esc, según el fabricante). El primer arranque hace el almacenamiento tan grande como la unidad.',
        'UPDATE': 'ACTUALIZAR',
        'Updates LibreELEC Hades on a drive, keeping its settings.': 'Actualiza LibreELEC Hades en una unidad, conservando sus ajustes.',
        'Use {0}? (yes/no)': '¿Usar {0}? (sí/no)',
        'VERSION': 'VERSIÓN',
        'What GitHub gave is NOT signed by LibreELEC Hades, and nothing is downloaded: {0}': 'Lo que dio GitHub NO está firmado por LibreELEC Hades, y no se descarga nada: {0}',
        'What was read back does NOT match the image: the drive may be failing. Do not use it; write it again, or use another drive.': 'Lo que se leyó de vuelta NO coincide con la imagen: puede que la unidad esté fallando. No la uses; vuelve a escribirla o usa otra unidad.',
        'What was read back from the drive does NOT match the file: the drive may be failing. Nothing was left.': 'Lo que se leyó de vuelta de la unidad NO coincide con el archivo: puede que esté fallando. No se dejó nada.',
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
        '{0} TB': '{0} TB',
        '{0}, {1}': '{0}, {1}',
        '{0}: not taken: {1}': '{0}: no se acepta: {1}',
        '{0}: {1}': '{0}: {1}',
    },
    'de': {
    },
    'fr': {
    },
    'it': {
    },
    'pt_br': {
    },
    'pt_pt': {
    },
    'nl': {
    },
    'pl': {
    },
    'ru': {
    },
    'tr': {
    },
    'zh_cn': {
    },
    'zh_tw': {
    },
    'ja': {
    },
    'ko': {
    },
}
# ---- end of TEXTS

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
