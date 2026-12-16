#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# harden_check.py: the x86-64 ELF files of an image's system tree, read from their own headers (no tool of the host).
#
#   harden_check.py elf <system tree> <exceptions.tsv>
#       every dynamic executable is position-independent (PIE: ET_DYN with an interpreter), and every dynamic executable
#       and shared library binds its symbols at load with its relocated data read-only (full RELRO: DT_BIND_NOW,
#       DF_BIND_NOW or DF_1_NOW, and PT_GNU_RELRO)
#   harden_check.py loader <system tree> <res-d> <res-r> <exceptions.tsv> [<mutant executable>...]
#       what the image's loader said of each file (run-harden.sh: "undefined symbol" lines binding data only, as ldd -d,
#       and binding everything at load, as ldd -r): no executable leaves a symbol unresolved or a library unfound when
#       everything is bound at load; a module may leave symbols to the program that loads it only where some ELF of the
#       tree defines them. The mutant executables (not in the tree) must be found doing so.
#   harden_check.py census <system tree>
#       what each dynamic ELF is: path, kind, pie, now, relro
#
# The exceptions (tab-separated: a glob of the path, what the file is exempt from: pie, now, both or loader, and why)
# are counted apart; one that matches no file that needs it fails as stale. One line FAIL per finding; exit 1 if any.
import fnmatch, os, re, struct, sys

ET_DYN = 3
PT_DYNAMIC, PT_INTERP, PT_GNU_RELRO = 2, 3, 0x6474e552
DT_NULL, DT_BIND_NOW, DT_FLAGS, DT_FLAGS_1 = 0, 24, 30, 0x6ffffffb
DF_BIND_NOW, DF_1_NOW = 0x8, 0x1
SHT_DYNSYM = 11


def read_elf(path, want_defs=False):
    """None for a file that is not a 64-bit little-endian x86-64 ELF with a dynamic section; else what is checked"""
    try:
        with open(path, 'rb') as f:
            h = f.read(64)
            if len(h) < 64 or h[:4] != b'\x7fELF' or h[4] != 2 or h[5] != 1:
                return None
            e_type, e_machine = struct.unpack_from('<HH', h, 16)
            if e_machine != 62:
                return None
            e_phoff, e_shoff = struct.unpack_from('<QQ', h, 32)
            e_phentsize, e_phnum, e_shentsize, e_shnum = struct.unpack_from('<HHHH', h, 54)
            f.seek(e_phoff)
            ph = f.read(e_phentsize * e_phnum)
            interp = relro = False
            dyn = None
            for i in range(e_phnum):
                p_type, _, p_offset, _, _, p_filesz = struct.unpack_from('<IIQQQQ', ph, i * e_phentsize)
                if p_type == PT_INTERP:
                    interp = True
                elif p_type == PT_GNU_RELRO:
                    relro = True
                elif p_type == PT_DYNAMIC:
                    dyn = (p_offset, p_filesz)
            if dyn is None:
                return None
            f.seek(dyn[0])
            d = f.read(dyn[1])
            now = False
            for j in range(0, len(d) - 15, 16):
                tag, val = struct.unpack_from('<qQ', d, j)
                if tag == DT_NULL:
                    break
                if tag == DT_BIND_NOW or (tag == DT_FLAGS and val & DF_BIND_NOW) or (tag == DT_FLAGS_1 and val & DF_1_NOW):
                    now = True
            defs = set()
            if want_defs and e_shoff and e_shnum:
                f.seek(e_shoff)
                sh = f.read(e_shentsize * e_shnum)
                secs = [struct.unpack_from('<IIQQQQIIQQ', sh, i * e_shentsize) for i in range(e_shnum)]
                for s in secs:
                    if s[1] != SHT_DYNSYM or s[6] >= len(secs):
                        continue
                    f.seek(s[4])
                    syms = f.read(s[5])
                    st = secs[s[6]]
                    f.seek(st[4])
                    strs = f.read(st[5])
                    for k in range(0, len(syms) - 23, 24):
                        st_name, st_info, _, st_shndx = struct.unpack_from('<IBBH', syms, k)
                        if st_shndx != 0 and st_info >> 4 != 0 and st_name:
                            defs.add(strs[st_name:strs.index(b'\0', st_name)].decode('ascii', 'replace'))
    except (OSError, struct.error, ValueError):
        return None
    kind = 'executable' if interp else 'library' if e_type == ET_DYN else None
    if kind is None:
        return None
    return {'kind': kind, 'pie': kind == 'executable' and e_type == ET_DYN, 'now': now, 'relro': relro, 'defs': defs}


def walk(root, want_defs=False):
    for d, dirs, files in os.walk(root):
        dirs.sort()
        for n in sorted(files):
            p = os.path.join(d, n)
            if os.path.islink(p) or not os.path.isfile(p):
                continue
            e = read_elf(p, want_defs)
            if e:
                yield os.path.relpath(p, root), e


def load_exceptions(path):
    exc = []
    for line in open(path):
        line = line.rstrip('\n')
        if not line or line.startswith('#'):
            continue
        glob, what, why = line.split('\t', 2)
        if what not in ('pie', 'now', 'both', 'loader'):
            raise SystemExit('FAIL exceptions: %r is none of pie, now, both, loader (%s)' % (what, glob))
        exc.append([glob, what, why, 0])
    return exc


def exempt(exc, rel, what):
    for x in exc:
        if fnmatch.fnmatchcase(rel, x[0]) and (x[1] == what or (x[1] == 'both' and what in ('pie', 'now'))):
            x[3] += 1
            return True
    return False


def stale(exc, kinds):
    n = 0
    for glob, what, why, used in exc:
        if not used and (what in kinds or (what == 'both' and 'pie' in kinds)):
            n += 1
            print('FAIL exceptions: %s (%s) matches no file that needs it: stale' % (glob, what))
    return n


def cmd_elf(root, exc_file):
    exc = load_exceptions(exc_file)
    n = {'executable': 0, 'library': 0}
    ok = {'pie': 0, 'now': 0}
    ex = {'pie': 0, 'now': 0}
    fails = 0
    for rel, e in walk(root):
        n[e['kind']] += 1
        for what in (['pie', 'now'] if e['kind'] == 'executable' else ['now']):
            good = e['pie'] if what == 'pie' else e['now'] and e['relro']
            if good:
                ok[what] += 1
            elif exempt(exc, rel, what):
                ex[what] += 1
            else:
                fails += 1
                print('FAIL %s: %s %s' % (rel, e['kind'], 'not PIE' if what == 'pie' else
                                           'without BIND_NOW' if not e['now'] else 'BIND_NOW without RELRO'))
    fails += stale(exc, ('pie', 'now'))
    print('executables %d: PIE %d, exempt %d; dynamic ELF %d: full RELRO %d, exempt %d; %d failed'
          % (n['executable'], ok['pie'], ex['pie'], n['executable'] + n['library'], ok['now'], ex['now'], fails))
    return 1 if fails else 0


UND = re.compile(r'^(\S+)\tundefined symbol: ([^\s,]+)')
NF = re.compile(r'^(\S+)\t\s*(\S+) => not found')


def read_res(path):
    und, nf = {}, {}
    for line in open(path, errors='replace'):
        m = UND.match(line)
        if m:
            und.setdefault(m.group(1), set()).add(m.group(2))
            continue
        m = NF.match(line)
        if m:
            nf.setdefault(m.group(1), set()).add(m.group(2))
    return und, nf


def cmd_loader(root, res_d, res_r, exc_file, mutants):
    exc = load_exceptions(exc_file)
    kinds, defined = {}, set()
    for rel, e in walk(root, True):
        kinds['/' + rel] = e['kind']
        defined |= e['defs']
    und_d, _ = read_res(res_d)
    und_r, nf_r = read_res(res_r)
    fails = 0
    found = {m: False for m in mutants}
    n_exe = sum(1 for k in kinds.values() if k == 'executable')
    hosted = ex = 0
    for path in sorted(set(und_r) | set(nf_r)):
        kind = 'executable' if path in mutants else kinds.get(path)
        only_now = und_r.get(path, set()) - und_d.get(path, set())
        if kind == 'executable':
            if und_r.get(path) or nf_r.get(path):
                if path in mutants:
                    found[path] = True
                    continue
                if exempt(exc, path.lstrip('/'), 'loader'):
                    ex += 1
                    continue
                fails += 1
                print('FAIL %s: executable, bound at load: %d undefined (%s), %d not found (%s)'
                      % (path, len(und_r.get(path, ())), ' '.join(sorted(und_r.get(path, ()))[:3]),
                         len(nf_r.get(path, ())), ' '.join(sorted(nf_r.get(path, ()))[:3])))
        elif kind == 'library':
            # (a library that another one finds only by the path of the program that loads it, as the JRE's find
            # libjvm.so, is "not found" traced alone, bound at load or not: that is not looked at here)
            nowhere = sorted(s for s in only_now if s not in defined)
            if not nowhere:
                if only_now:
                    hosted += 1
                continue
            if exempt(exc, path.lstrip('/'), 'loader'):
                ex += 1
                continue
            fails += 1
            print('FAIL %s: library, bound at load: %d symbols defined by no ELF of the tree (%s)'
                  % (path, len(nowhere), ' '.join(nowhere[:3])))
    for m, f in found.items():
        if not f:
            fails += 1
            print('FAIL mutant %s: its symbol left unresolved when bound at load is not found' % m)
    fails += stale(exc, ('loader',))
    print('executables %d: none leaves a symbol unresolved bound at load unless failed here; modules that take symbols '
          'from the program that loads them: %d; exempt %d; mutants found %d of %d; %d failed'
          % (n_exe, hosted, ex, sum(found.values()), len(found), fails))
    return 1 if fails else 0


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == 'census':
        for rel, e in walk(a[1]):
            print('%s\t%s\tpie=%d\tnow=%d\trelro=%d' % (rel, e['kind'], e['pie'], e['now'], e['relro']))
        return 0
    if len(a) == 3 and a[0] == 'elf':
        return cmd_elf(a[1], a[2])
    if len(a) >= 5 and a[0] == 'loader':
        return cmd_loader(a[1], a[2], a[3], a[4], a[5:])
    print('usage: harden_check.py elf <tree> <exceptions> | loader <tree> <res-d> <res-r> <exceptions> [<mutant>...] '
          '| census <tree>')
    return 2


if __name__ == '__main__':
    sys.exit(main())
