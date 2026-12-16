#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# harden_check.py: the x86-64 ELF files of an image's system tree, read from their own headers (no tool of the host).
#
#   harden_check.py elf <system tree> <exceptions.tsv>
#       every dynamic executable is position-independent (PIE: ET_DYN with an interpreter), and every dynamic executable
#       and shared library binds its symbols at load with its relocated data read-only (full RELRO: DT_BIND_NOW,
#       DF_BIND_NOW or DF_1_NOW, and a PT_GNU_RELRO whose pages, as the loader makes them read-only, hold the dynamic
#       section and the GOT whole)
#   harden_check.py loader <system tree> <res-d> <res-r> <exceptions.tsv> [<traced path>=<ELF file>...]
#       what the image's loader said of each file (run-harden.sh: every line it wrote, and its exit status, binding data
#       only, as ldd -d, and binding everything at load, as ldd -r, each line after the traced path and a tab): every
#       file of the tree is traced once each way, and the loader ends well and says nothing but the libraries it loads,
#       the symbols it leaves unresolved and the libraries it does not find; no executable leaves a symbol unresolved
#       or a library unfound when everything is bound at load; a module may leave symbols to the program that loads it
#       only where some ELF of the tree defines them: those it leaves only when everything is bound, or, for one bound
#       at load by its own flag (which the loader binds at load in both traces), every one it leaves. The mutants (not
#       in the tree, each read from its own file for what it is) must be found doing so.
#   harden_check.py ifunc <system tree> <exceptions.tsv>
#       every executable, and every library that some ELF of the tree needs (what a program loads at its start, bound
#       at load), takes each function that a library of the tree defines as an IFUNC (chosen by a resolver when it is
#       bound) from a library it needs, itself or through the ones it needs: otherwise nothing ties the order in which
#       the loader relocates the two, and binding it may run the resolver of a library not yet relocated (glibc says
#       "Relink ... for IFUNC symbol" and the program can die), which a trace of the loader never shows, as it skips
#       the resolvers. Read from the section headers of each file (its dynamic symbols and the libraries it needs).
#       The modules, which no ELF of the tree needs and the loader opens when the program that loads them is already
#       relocated, are left out.
#   harden_check.py census <system tree>
#       what each dynamic ELF is: path, kind, pie, now, relro (or path, "error", why it cannot be read)
#
# The exceptions (tab-separated: a glob of the path, what the file is exempt from: pie, now, both, loader or ifunc, and
# why)
# are counted apart, each for what it exempts from; one that matches no file that needs it (for both: as a PIE and as
# bound at load) fails as stale. A file that is, or may be, such an ELF and cannot be read whole, and a folder that
# cannot be listed, fail: nothing leaves the census unnoticed. One line FAIL per finding; exit 1 if any.
import fnmatch, os, re, struct, sys

ET_DYN = 3
PT_DYNAMIC, PT_INTERP, PT_GNU_RELRO = 2, 3, 0x6474e552
DT_NULL, DT_PLTRELSZ, DT_PLTGOT, DT_BIND_NOW, DT_FLAGS, DT_FLAGS_1 = 0, 2, 3, 24, 30, 0x6ffffffb
DF_BIND_NOW, DF_1_NOW = 0x8, 0x1
SHT_DYNSYM = 11
SHT_DYNAMIC = 6
DT_NEEDED, DT_SONAME = 1, 14
STT_GNU_IFUNC = 10
PAGE = 4096


class ElfError(Exception):
    """a file that is, or may be, an x86-64 ELF with a dynamic section, and cannot be read whole"""


def need(f, off, size, what):
    f.seek(off)
    b = f.read(size)
    if len(b) != size:
        raise ElfError('%s cut short: %d of %d bytes at %d' % (what, len(b), size, off))
    return b


def read_elf(path, want_defs=False):
    """None for a file that is not a 64-bit little-endian x86-64 executable or shared library with a dynamic section
    (nothing to check); ElfError for one that is, or may be, and cannot be read whole; else what is checked"""
    try:
        with open(path, 'rb') as f:
            h = f.read(64)
            if h[:4] != b'\x7fELF':
                return None
            if len(h) < 64:
                raise ElfError('an ELF cut short: %d bytes' % len(h))
            if h[4] != 2 or h[5] != 1:
                return None
            e_type, e_machine = struct.unpack_from('<HH', h, 16)
            if e_machine != 62:
                return None
            e_phoff, e_shoff = struct.unpack_from('<QQ', h, 32)
            e_phentsize, e_phnum, e_shentsize, e_shnum = struct.unpack_from('<HHHH', h, 54)
            if e_phnum and e_phentsize < 56:
                raise ElfError('program headers of %d bytes' % e_phentsize)
            ph = need(f, e_phoff, e_phentsize * e_phnum, 'program headers')
            interp = False
            relro = dyn = None
            for i in range(e_phnum):
                p_type, _, p_offset, p_vaddr, _, p_filesz, p_memsz = struct.unpack_from('<IIQQQQQ', ph, i * e_phentsize)
                if p_type == PT_INTERP:
                    interp = True
                elif p_type == PT_GNU_RELRO:
                    relro = (p_vaddr, p_memsz)
                elif p_type == PT_DYNAMIC:
                    dyn = (p_offset, p_filesz, p_vaddr, p_memsz)
            kind = 'executable' if interp else 'library' if e_type == ET_DYN else None
            if dyn is None or kind is None:
                return None
            d = need(f, dyn[0], dyn[1], 'dynamic section')
            now = ended = False
            pltgot = None
            pltrelsz = 0
            for j in range(0, len(d) - 15, 16):
                tag, val = struct.unpack_from('<qQ', d, j)
                if tag == DT_NULL:
                    ended = True
                    break
                if tag == DT_BIND_NOW or (tag == DT_FLAGS and val & DF_BIND_NOW) or (tag == DT_FLAGS_1 and val & DF_1_NOW):
                    now = True
                elif tag == DT_PLTGOT:
                    pltgot = val
                elif tag == DT_PLTRELSZ:
                    pltrelsz = val
            if not ended:
                raise ElfError('a dynamic section with no end (DT_NULL)')
            # what the loader makes read-only: from the page of the start of PT_GNU_RELRO to the page of its end, which
            # must hold the dynamic section and the GOT whole (its three reserved entries and one per PLT relocation)
            if relro is None:
                why = 'no PT_GNU_RELRO'
            elif not relro[1]:
                why = 'a PT_GNU_RELRO of 0 bytes'
            else:
                lo, hi = relro[0] & ~(PAGE - 1), (relro[0] + relro[1]) & ~(PAGE - 1)
                if not lo <= dyn[2] <= dyn[2] + dyn[3] <= hi:
                    why = 'a PT_GNU_RELRO that leaves the dynamic section writable'
                elif pltgot is not None and not lo <= pltgot <= pltgot + (3 + pltrelsz // 24) * 8 <= hi:
                    why = 'a PT_GNU_RELRO that leaves the GOT writable'
                else:
                    why = ''
            defs = set()
            if want_defs and e_shoff and e_shnum:
                if e_shentsize < 64:
                    raise ElfError('section headers of %d bytes' % e_shentsize)
                sh = need(f, e_shoff, e_shentsize * e_shnum, 'section headers')
                secs = [struct.unpack_from('<IIQQQQIIQQ', sh, i * e_shentsize) for i in range(e_shnum)]
                for s in secs:
                    if s[1] != SHT_DYNSYM:
                        continue
                    if s[6] >= len(secs):
                        raise ElfError('dynamic symbols whose names are in section %d of %d' % (s[6], len(secs)))
                    syms = need(f, s[4], s[5], 'dynamic symbols')
                    st = secs[s[6]]
                    strs = need(f, st[4], st[5], 'names of the dynamic symbols')
                    for k in range(0, len(syms) - 23, 24):
                        st_name, st_info, _, st_shndx = struct.unpack_from('<IBBH', syms, k)
                        if st_shndx != 0 and st_info >> 4 != 0 and st_name:
                            end = strs.find(b'\0', st_name)
                            if end < 0:
                                raise ElfError('the name of a dynamic symbol out of its section')
                            defs.add(strs[st_name:end].decode('ascii', 'replace'))
    except OSError as x:
        raise ElfError('it cannot be read: %s' % (x.strerror or x))
    except struct.error as x:
        raise ElfError('it cannot be read whole: %s' % x)
    return {'kind': kind, 'pie': kind == 'executable' and e_type == ET_DYN, 'now': now, 'relro': not why,
            'relro_why': why, 'defs': defs}


def walk(root, want_defs=False):
    """(path relative to root, what read_elf says) for each ELF, or (path, {'error': why}) for a file that cannot be
    read whole or a folder that cannot be listed"""
    errs = []
    for d, dirs, files in os.walk(root, onerror=errs.append):
        dirs.sort()
        for n in sorted(files):
            p = os.path.join(d, n)
            if os.path.islink(p) or not os.path.isfile(p):
                continue
            rel = os.path.relpath(p, root)
            try:
                e = read_elf(p, want_defs)
            except ElfError as x:
                yield rel, {'error': str(x)}
                continue
            if e and ('\t' in rel or '\n' in rel):
                yield rel, {'error': 'a tab or a new line in its path, which a trace of the loader cannot carry'}
            elif e:
                yield rel, e
    for x in errs:
        yield (os.path.relpath(x.filename, root) if x.filename else '.'), {'error': 'it cannot be listed: %s'
                                                                            % (x.strerror or x)}


def read_links(path):
    """what a dynamic ELF asks for and gives, from its section headers: (its SONAME or None, the libraries it needs, the
    symbols it takes from others, the ones it defines as an IFUNC, all it defines); ElfError when it cannot be read
    whole"""
    def name(strs, off):
        end = strs.find(b'\0', off)
        if end < 0:
            raise ElfError('a name out of its section')
        return strs[off:end].decode('ascii', 'replace')
    soname, needed, und, ifunc, defs = None, [], set(), set(), set()
    try:
        with open(path, 'rb') as f:
            h = need(f, 0, 64, 'ELF header')
            e_shoff, = struct.unpack_from('<Q', h, 40)
            e_shentsize, e_shnum = struct.unpack_from('<HH', h, 58)
            if not e_shoff or not e_shnum or e_shentsize < 64:
                raise ElfError('no section headers to read its dynamic symbols from')
            sh = need(f, e_shoff, e_shentsize * e_shnum, 'section headers')
            secs = [struct.unpack_from('<IIQQQQIIQQ', sh, i * e_shentsize) for i in range(e_shnum)]
            dynamic = False
            for s in secs:
                if s[1] not in (SHT_DYNAMIC, SHT_DYNSYM):
                    continue
                if s[6] >= len(secs):
                    raise ElfError('a section whose names are in section %d of %d' % (s[6], len(secs)))
                data = need(f, s[4], s[5], 'dynamic section' if s[1] == SHT_DYNAMIC else 'dynamic symbols')
                strs = need(f, secs[s[6]][4], secs[s[6]][5], 'names of the dynamic section or symbols')
                if s[1] == SHT_DYNAMIC:
                    dynamic = True
                    for j in range(0, len(data) - 15, 16):
                        tag, val = struct.unpack_from('<qQ', data, j)
                        if tag == DT_NULL:
                            break
                        if tag == DT_NEEDED:
                            needed.append(name(strs, val))
                        elif tag == DT_SONAME:
                            soname = name(strs, val)
                    continue
                for k in range(24, len(data) - 23, 24):     # (entry 0 is the null symbol)
                    st_name, st_info, _, st_shndx = struct.unpack_from('<IBBH', data, k)
                    if not st_name or st_info >> 4 == 0:      # no name, or local
                        continue
                    n = name(strs, st_name)
                    if st_shndx == 0:
                        und.add(n)
                    else:
                        defs.add(n)
                        if st_info & 0xf == STT_GNU_IFUNC:
                            ifunc.add(n)
            if not dynamic:
                raise ElfError('no dynamic section among its section headers')
    except OSError as x:
        raise ElfError('it cannot be read: %s' % (x.strerror or x))
    except struct.error as x:
        raise ElfError('it cannot be read whole: %s' % x)
    return soname, needed, und, ifunc, defs


def load_exceptions(path):
    exc = []
    for line in open(path):
        line = line.rstrip('\n')
        if not line or line.startswith('#'):
            continue
        glob, what, why = line.split('\t', 2)
        if what not in ('pie', 'now', 'both', 'loader', 'ifunc'):
            raise SystemExit('FAIL exceptions: %r is none of pie, now, both, loader, ifunc (%s)' % (what, glob))
        exc.append([glob, what, why, {}])
    return exc


def exempt(exc, rel, what):
    for x in exc:
        if fnmatch.fnmatchcase(rel, x[0]) and (x[1] == what or (x[1] == 'both' and what in ('pie', 'now'))):
            x[3][what] = x[3].get(what, 0) + 1
            return True
    return False


def stale(exc, kinds):
    """an exception that no file needed, for each thing it exempts from (both: as a PIE and as bound at load)"""
    n = 0
    for glob, what, why, used in exc:
        for k in (('pie', 'now') if what == 'both' else (what,)):
            if k in kinds and not used.get(k):
                n += 1
                print('FAIL exceptions: %s (%s) matches no file that needs it%s: stale'
                      % (glob, what, ' to be exempt from ' + k if what == 'both' else ''))
    return n


def cmd_elf(root, exc_file):
    exc = load_exceptions(exc_file)
    n = {'executable': 0, 'library': 0}
    ok = {'pie': 0, 'now': 0}
    ex = {'pie': 0, 'now': 0}
    fails = unread = 0
    for rel, e in walk(root):
        if 'error' in e:
            unread += 1
            fails += 1
            print('FAIL %s: %s' % (rel, e['error']))
            continue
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
                                           'without BIND_NOW' if not e['now'] else 'BIND_NOW with ' + e['relro_why']))
    fails += stale(exc, ('pie', 'now'))
    print('executables %d: PIE %d, exempt %d; dynamic ELF %d: full RELRO %d, exempt %d; not read whole %d; %d failed'
          % (n['executable'], ok['pie'], ex['pie'], n['executable'] + n['library'], ok['now'], ex['now'], unread, fails))
    return 1 if fails else 0


def cmd_ifunc(root, exc_file):
    exc = load_exceptions(exc_file)
    links, kind = {}, {}
    fails = unread = 0
    for rel, e in walk(root):
        if 'error' not in e:
            try:
                links[rel] = read_links(os.path.join(root, rel))
                kind[rel] = e['kind']
                continue
            except ElfError as x:
                e = {'error': str(x)}
        unread += 1
        fails += 1
        print('FAIL %s: %s' % (rel, e['error']))
    by = {}
    for rel in sorted(links):
        by.setdefault(links[rel][0] or os.path.basename(rel), rel)
    for rel in sorted(links):
        by.setdefault(os.path.basename(rel), rel)
    needed = {by[n] for v in links.values() for n in v[1] if n in by}
    ifuncs = {}
    for rel, v in links.items():
        for s in v[3]:
            ifuncs.setdefault(s, set()).add(v[0] or os.path.basename(rel))
    start = sorted(r for r in links if kind[r] == 'executable' or r in needed)
    taking = ex = 0
    for rel in start:
        take = links[rel][2] & ifuncs.keys()
        if not take:
            continue
        taking += 1
        seen, todo = set(), [rel]
        while todo:
            for n in links[todo.pop()][1]:
                if n in by and by[n] not in seen:
                    seen.add(by[n])
                    todo.append(by[n])
        bad = sorted(s for s in take if not any(s in links[d][4] for d in seen))
        if not bad:
            continue
        if exempt(exc, rel, 'ifunc'):
            ex += 1
            continue
        fails += 1
        print('FAIL %s: takes %s from no library it needs'
              % (rel, ', '.join('%s (an IFUNC of %s)' % (s, ', '.join(sorted(ifuncs[s]))) for s in bad)))
    fails += stale(exc, ('ifunc',))
    print('loaded at start %d (executables %d), taking an IFUNC name of the tree %d; modules left out %d; IFUNC names %d; '
          'exempt %d; not read whole %d; %d failed'
          % (len(start), sum(kind[r] == 'executable' for r in start), taking, len(links) - len(start), len(ifuncs), ex,
             unread, fails))
    return 1 if fails else 0


# what the loader says of a file it loads well (each line after the traced path and a tab), and the end of each trace
FOUND = re.compile(r'\t\S+ => \S.* \(0x[0-9a-f]+\)|\t\S+ \(0x[0-9a-f]+\)|\tstatically linked')
UND = re.compile(r'undefined symbol: ([^\s,]+)(?:, version \S+)?\t\(.+\)')
NF = re.compile(r'\t(\S+) => not found')
END = re.compile(r'@exit ([0-9]+)')


def read_res(path):
    """per traced path: the symbols left unresolved, the libraries not found, the exit statuses of its traces and the
    other lines of the loader; and the lines that name no traced path"""
    und, nf, ends, other, stray = {}, {}, {}, {}, []
    for line in open(path, errors='replace'):
        line = line.rstrip('\n')
        f, tab, rest = line.partition('\t')
        if not tab or not f.startswith('/'):
            stray.append(line)
            continue
        m = END.fullmatch(rest)
        if m:
            ends.setdefault(f, []).append(int(m.group(1)))
            continue
        m = UND.fullmatch(rest)
        if m:
            und.setdefault(f, set()).add(m.group(1))
            continue
        m = NF.fullmatch(rest)
        if m:
            nf.setdefault(f, set()).add(m.group(1))
            continue
        if not FOUND.fullmatch(rest):
            other.setdefault(f, []).append(rest)
    return und, nf, ends, other, stray


def cmd_loader(root, res_d, res_r, exc_file, mutants):
    exc = load_exceptions(exc_file)
    kinds, nows, defined = {}, {}, set()
    fails = 0
    for rel, e in walk(root, True):
        if 'error' in e:
            fails += 1
            print('FAIL %s: %s' % (rel, e['error']))
            continue
        kinds['/' + rel] = e['kind']
        nows['/' + rel] = e['now']
        defined |= e['defs']
    n_exe = sum(1 for k in kinds.values() if k == 'executable')
    found = {}
    for m in mutants:
        path, sep, f = m.partition('=')
        try:
            e = read_elf(f) if sep and os.path.isfile(f) else None
        except ElfError:
            e = None
        if not e:
            raise SystemExit('FAIL mutant %s: not <traced path>=<ELF file>' % m)
        kinds[path], nows[path], found[path] = e['kind'], e['now'], False
    res_d, res_r = read_res(res_d), read_res(res_r)
    und_d = res_d[0]
    und_r, nf_r = res_r[0], res_r[1]
    hosted = ex = 0
    for line in res_d[4] + res_r[4]:
        fails += 1
        print('FAIL a line of the traces that names no traced path: %s' % line[:160])
    # every file of the tree and every mutant traced once each way, the loader ending well and saying nothing else
    problems = {}
    for how, (und, nf, ends, other, _) in (('binding data only', res_d), ('binding at load', res_r)):
        for path in sorted((set(und) | set(nf) | set(ends) | set(other)) - set(kinds)):
            fails += 1
            print('FAIL %s: traced %s, but no ELF of the tree nor a mutant' % (path, how))
        for path in kinds:
            e = ends.get(path, [])
            if len(e) != 1:
                problems.setdefault(path, []).append('traced %d times %s' % (len(e), how))
            elif e[0]:
                problems.setdefault(path, []).append('the loader ended with %d %s' % (e[0], how))
            if other.get(path):
                problems.setdefault(path, []).append('the loader said, %s, %d lines like: %s'
                                                     % (how, len(other[path]), other[path][0][:160]))
    for path in sorted(problems):
        if path in found:
            found[path] = True
            print('mutant %s: found (%s)' % (path, '; '.join(problems[path])))
        elif exempt(exc, path.lstrip('/'), 'loader'):
            ex += 1
        else:
            fails += 1
            print('FAIL %s: %s' % (path, '; '.join(problems[path])))
    for path in sorted(set(und_r) | set(nf_r)):
        kind = kinds.get(path)
        if kind == 'executable':
            if und_r.get(path) or nf_r.get(path):
                if path in found:
                    found[path] = True
                    print('mutant %s: found (executable, bound at load: %d undefined)' % (path, len(und_r.get(path, ()))))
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
            # One bound at load by its own flag is bound at load binding data only too: all it leaves counts.
            if nows.get(path):
                left = und_r.get(path, set())
            else:
                left = und_r.get(path, set()) - und_d.get(path, set())
            nowhere = sorted(s for s in left if s not in defined)
            if not nowhere:
                if left:
                    hosted += 1
                continue
            if path in found:
                found[path] = True
                print('mutant %s: found (library%s: %d symbols defined by no ELF of the tree: %s)'
                      % (path, ', bound at load by its own flag' if nows[path] else '', len(nowhere), ' '.join(nowhere[:3])))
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
            print('FAIL mutant %s: what it was made for is not found' % m)
    fails += stale(exc, ('loader',))
    print('executables %d: none leaves a symbol unresolved bound at load unless failed here; files traced each way %d; '
          'modules that take symbols from the program that loads them: %d; exempt %d; mutants found %d of %d; %d failed'
          % (n_exe, len(kinds), hosted, ex, sum(found.values()), len(found), fails))
    return 1 if fails else 0


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == 'census':
        rc = 0
        for rel, e in walk(a[1]):
            if 'error' in e:
                rc = 1
                print('%s\terror\t%s' % (rel, e['error']))
            else:
                print('%s\t%s\tpie=%d\tnow=%d\trelro=%d' % (rel, e['kind'], e['pie'], e['now'], e['relro']))
        return rc
    if len(a) == 3 and a[0] == 'elf':
        return cmd_elf(a[1], a[2])
    if len(a) == 3 and a[0] == 'ifunc':
        return cmd_ifunc(a[1], a[2])
    if len(a) >= 5 and a[0] == 'loader':
        return cmd_loader(a[1], a[2], a[3], a[4], a[5:])
    print('usage: harden_check.py elf <tree> <exceptions> | loader <tree> <res-d> <res-r> <exceptions> '
          '[<traced path>=<ELF file>...] '
          '| ifunc <tree> <exceptions> | census <tree>')
    return 2


if __name__ == '__main__':
    sys.exit(main())
