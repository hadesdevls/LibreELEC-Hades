#!/bin/bash
# tsan-kodi.sh: a kodi.bin compiled with ThreadSanitizer, for the race checks of tools/regress/conc in QEMU.
#
# Made from a copy of the Kodi build of the build folder, which is only read: every object of kodi.bin is compiled
# again with the build folder's own command (ninja -t commands kodi.bin) changed to -fsanitize=thread -O1 -g1
# -fno-omit-frame-pointer without LTO, and the archives and kodi.bin are linked again with theirs (the link keeps
# -flto for the archives of libdvdcss/libdvdread/libdvdnav, built by Kodi's own external projects, which are not
# compiled again). kodi.bin finds the toolchain's libtsan.so.2 in /storage/tsan (rpath) and writes its reports to
# /storage/tsan/race.<pid> (tsan_options.c, built in).
#
#   tsan-kodi.sh <kodi tree> <list of files> <work dir> full     the copy is made and everything is compiled
#   tsan-kodi.sh <kodi tree> <list of files> <work dir>          only what changed since the last run in <work dir>
#
# <list of files>: the files of <kodi tree> that may differ from the commit the build folder was built from (for
# example `git diff --name-only <that commit>` in the tree); each one that differs from the copy is copied in. In
# "full", the build folder's version of each listed file that exists there must be that commit's (checked by
# SHA256 against BASE in the tree's repository, if the tree is a git worktree). The result: <work dir>/kodi.bin
# (and its SHA256 in <work dir>/kodi.bin.sha256). A listed source that the build folder does not have (one the tree
# adds) is compiled with the command of a unit of its folder and goes into that unit's archive; the tree's
# CMakeLists.txt of that folder must name it. A library that the tree's CMake adds is not in that command nor in the
# link: such a source is compiled as in an image built without that library (HdrGainMap.cpp without
# HAVE_LIBULTRAHDR).
#
# REGRESS_LE_BUILD: the build folder (required). TSAN_JOBS: compile jobs (default 4). TSAN_KODI_INC: a folder of
# headers searched before the sysroot's, for a tree whose series changed headers that the build folder installed
# before (libplacebo's: the tree's libplacebo-9100 adds pl_color_map_params.target_gain, which dvbridge_render.c
# reads); the kodi.bin made with them is for the bench (guiinfo.sh), or for an image built from that tree.
# TSAN_KODI_PLAIN=1: the same
# build without ThreadSanitizer, with the build folder's optimisation (-O3, only LTO left out), to measure how long a
# call takes (guiinfo.sh measure); <work dir>/mode says which ("thread" or "plain"), and a work dir keeps its mode.
# Cost: README.md.
set -euo pipefail
trap 'echo "STOPPED at line $LINENO"' ERR
TREE=${1:?kodi tree} LIST=${2:?list of files} W=${3:?work dir} MODE=${4:-incr}
JOBS=${TSAN_JOBS:-4}
KIND=thread
[ "${TSAN_KODI_PLAIN:-0}" = 1 ] && KIND=plain
BF=${REGRESS_LE_BUILD:?REGRESS_LE_BUILD: the build folder}
SRC0=$(ls -d "$BF"/build/kodi-[0-9a-f]* | grep -v -- '-theme' | head -1)
BLD0=$SRC0/.x86_64-libreelec-linux-gnu
NINJA=$BF/toolchain/bin/ninja
CC=$BF/toolchain/bin/x86_64-libreelec-linux-gnu-gcc
SRC=$W/src
BLD=$SRC/.x86_64-libreelec-linux-gnu
export LC_ALL=C PATH=$BF/toolchain/bin:$PATH
case "$W" in /?*/?*) ;; *) echo "refuse work dir $W (an absolute path below a folder)"; exit 1 ;; esac
[ -d "$TREE" ] && [ -f "$LIST" ] || { echo "no tree or list"; exit 1; }
mkdir -p "$W"
echo "== $MODE $KIND $(date -u +%T) tree=$TREE"
if [ "$MODE" != full ]; then
  [ "$(cat "$W/mode" 2> /dev/null || echo thread)" = "$KIND" ] ||
    { echo "$W is a $(cat "$W/mode" 2> /dev/null || echo thread) build: run with full, or with its mode"; exit 1; }
fi

if [ "$MODE" = full ]; then
  case "$SRC" in "$W"/src) rm -rf -- "$SRC" ;; *) exit 1 ;; esac
  cp -a "$SRC0" "$SRC"
  # the commands of the copy: kodi.bin and everything it needs
  "$NINJA" -C "$BLD0" -t commands kodi.bin > "$W/commands0.txt"
  : > "$W/state-files.txt"
  echo "$KIND" > "$W/mode"
fi
[ -d "$BLD" ] || { echo "no copy: run with full first"; exit 1; }
# the build folder's version of each listed file is the one of BASE (BASE_REPO: a repository that has it)
if [ "$MODE" = full ] && [ -n "${BASE_REPO:-}" ] && [ -n "${BASE:-}" ]; then
  differ=0
  while read -r f; do
    if git -C "$BASE_REPO" cat-file -e "$BASE:$f" 2> /dev/null; then
      [ -f "$SRC0/$f" ] && [ "$(git -C "$BASE_REPO" show "$BASE:$f" | sha256sum)" = "$(sha256sum < "$SRC0/$f")" ] ||
        { echo "BASE DIFFERS: $f"; differ=1; }
    fi
  done < "$LIST"
  [ $differ = 0 ] || exit 1
  echo "the build folder has BASE's version of the listed files"
fi

echo "== files $(date -u +%T)"
python3 -I - "$TREE" "$LIST" "$SRC" "$W" "$MODE" << 'PY'
import hashlib, os, shutil, sys
tree, lst, src, w, mode = sys.argv[1:6]
files = sorted(set(l.strip() for l in open(lst) if l.strip()))
changed = []
for f in files:
    a, b = os.path.join(tree, f), os.path.join(src, f)
    if os.path.isfile(a):
        if not os.path.isfile(b) or open(a, 'rb').read() != open(b, 'rb').read():
            os.makedirs(os.path.dirname(b), exist_ok=True)
            shutil.copyfile(a, b)
            changed.append(f)
    elif os.path.isfile(b) and not os.path.isfile(a):
        os.remove(b)
        changed.append(f)
open(os.path.join(w, 'changed.txt'), 'w').write(''.join(c + '\n' for c in changed))
print('listed', len(files), 'copied or removed', len(changed))
PY

echo "== objects $(date -u +%T)"
"$NINJA" -C "$BLD0" -t deps > "$W/deps0.txt"
python3 -I - "$W" "$SRC0" "$SRC" "$MODE" "$KIND" "$TREE" "$LIST" << 'PY'
import os, re, shlex, sys
w, src0, src, mode, kind, tree, lst = sys.argv[1:8]
bld0 = src0 + '/.x86_64-libreelec-linux-gnu'
lines = open(os.path.join(w, 'commands0.txt')).read().splitlines()
comp, arch, link = {}, [], None
for line in lines:
    if ' -o kodi.bin ' in line:
        link = line
    elif '-gcc-ar" qc ' in line:
        arch.append(line)
    elif (' -c ' in line and ' -o ' in line and
          ('-linux-gnu-g++ ' in line or '-linux-gnu-gcc ' in line)):
        # (a command of the top build directory has no "cd ... && " in front)
        if not line.startswith('cd '):
            line = 'cd ' + shlex.quote(bld0) + ' && ' + line
        a = shlex.split(line.split(' && ', 1)[1])
        comp[a[a.index('-o') + 1]] = line
# the sources that the tree adds since the build folder's commit (listed, in the tree, not in the build folder) have
# no command here: each one is compiled with the command of a unit of its folder that kodi.bin links (only the source
# and the object change) and goes into that unit's archive, where the tree's CMakeLists.txt of that folder, which
# must name it, puts it
src_of = {}
for o, line in comp.items():
    a = shlex.split(line.split(' && ', 1)[1])
    if '-c' in a:
        src_of[a[a.index('-c') + 1]] = o
added = []
for f in sorted(set(l.strip() for l in open(lst) if l.strip())):
    if (not f.endswith(('.c', '.cpp')) or not os.path.isfile(os.path.join(tree, f)) or
            os.path.exists(os.path.join(src0, f))):
        continue
    full = os.path.join(src0, f)
    sibs = sorted(s for s in src_of if os.path.dirname(s) == os.path.dirname(full) and
                  os.path.splitext(s)[1] == os.path.splitext(f)[1])
    if not sibs:
        print('added, not in kodi.bin:', f)
        continue
    try:
        cm = open(os.path.join(tree, os.path.dirname(f), 'CMakeLists.txt'), encoding='utf-8').read()
    except OSError:
        cm = ''
    if not re.search(r'(^|\s)' + re.escape(os.path.basename(f)) + r'(\s|\)|$)', cm, re.M):
        sys.exit('STOP: ' + f + ' is in a folder of kodi.bin but its CMakeLists.txt does not name it')
    so = src_of[sibs[0]]
    no = os.path.join(os.path.dirname(so), os.path.basename(f) + '.o')
    libs = [i for i, l in enumerate(arch) if ' ' + so + ' ' in l]
    if len(libs) != 1:
        sys.exit('STOP: the unit beside ' + f + ' is in ' + str(len(libs)) + ' archives of kodi.bin')
    arch[libs[0]] = arch[libs[0]].replace(' ' + so + ' ', ' ' + so + ' ' + no + ' ', 1)
    comp[no] = comp[so].replace(so, no).replace(sibs[0], full)
    added.append(no)
    print('added:', f, '(with the command of', os.path.relpath(sibs[0], src0) + ')')
# what to compile: everything (full), or the objects that read a changed file
if mode == 'full':
    todo = set(comp)
else:
    changed = set(os.path.join(src0, l.strip()) for l in open(os.path.join(w, 'changed.txt')) if l.strip())
    todo, cur, hit = set(), None, False
    for line in open(os.path.join(w, 'deps0.txt')):
        if not line.startswith(' ') and ':' in line:
            if cur and hit:
                todo.add(cur)
            cur, hit = line.split(':')[0], False
        elif line.strip():
            p = line.strip()
            if not os.path.isabs(p):
                p = os.path.normpath(os.path.join(bld0, p))
            if p in changed:
                hit = True
    if cur and hit:
        todo.add(cur)
    todo &= set(comp)
    # (the added sources, whose dependencies the build folder does not know, are compiled each time)
    todo |= set(added)
    # a changed source that is not in the dependencies of the build folder (a new file) has no object here, and
    # the objects that read a new header are only those that read a changed file of the build folder
    known = set()
    for line in open(os.path.join(w, 'deps0.txt')):
        if line.startswith(' ') and line.strip():
            p = line.strip()
            known.add(p if os.path.isabs(p) else os.path.normpath(os.path.join(bld0, p)))
    for f in sorted(changed - known):
        if f.endswith(('.h', '.hpp')):
            print('NEW HEADER (its readers are compiled only through a changed file they read too):',
                  os.path.relpath(f, src0))

def fullscreen_unit():
    # Promote just the existing diagnostic after the opening write. Leave the
    # original source (even in this build copy) and the global log level alone.
    import hashlib, json
    from pathlib import Path
    base = Path(src)
    if base != Path(w) / 'src' or base.resolve(strict=True) != base:
        sys.exit('STOP: expected a private source copy')
    for original in (Path(tree).resolve(strict=True), Path(src0).resolve(strict=True)):
        if base == original or original in base.parents or base in original.parents:
            sys.exit('STOP: use a separate work directory for the instrumented copy')

    # The old player logged right after the call. The current one samples
    # the viewport inside the graphics lock, on the opening path only.
    message = b'CVideoPlayer::OpenStream: m_bFullScreenVideo set pre-Configure, '
    matches = []
    for f, context in (
        ('xbmc/windowing/GraphicContext.cpp',
         b'if (bOnOff && abortEvent && m_bFullScreenVideo)\n  {\n    const CRect view = GetViewWindow();\n    '),
        ('xbmc/cores/VideoPlayer/VideoPlayer.cpp',
         b'gfx.SetFullScreenVideo(true, &GetStopEvent());\n        const CRect view = gfx.GetViewWindow();\n        '),
    ):
        source = base / f
        if source.resolve(strict=True) != source or not source.is_file() or source.stat().st_nlink != 1:
            sys.exit('STOP: expected a private regular file for ' + f)
        data = source.read_bytes()
        if message not in data:
            continue
        prefix = context + b'CLog::Log(LOGDEBUG,\n'
        if (data.count(message) != 1 or data.count(prefix) != 1 or
                not data.split(prefix, 1)[1].lstrip().startswith(b'"' + message) or
                data != (Path(tree) / f).read_bytes()):
            sys.exit('STOP: check the opening diagnostic in ' + f)
        body = data.replace(prefix, prefix.replace(b'LOGDEBUG', b'LOGINFO'))
        matches.append((f, source, body))

    if len(matches) != 1:
        sys.exit('STOP: expected one full-screen opening diagnostic')
    f, source, body = matches[0]
    obj = src_of[os.path.join(src0, f)]
    # Same directory for quoted includes, same file and lines in reports.
    body = ('#line 1 ' + json.dumps(str(source)) + '\n').encode('ascii') + body
    probe = source.with_name('cq-' + hashlib.sha256(body).hexdigest() + '.cpp')
    if probe.is_symlink():
        sys.exit('STOP: a full-screen probe must not be a link')
    if not probe.exists():
        with probe.open('xb') as out:
            out.write(body)
    if (probe.resolve(strict=True) != probe or not probe.is_file() or
            probe.stat().st_nlink != 1 or probe.read_bytes() != body):
        sys.exit('STOP: expected a private full-screen probe')
    print('opening diagnostic at info:', f, probe.name)
    return obj, str(probe)


probe_obj = None
if kind == 'thread':
    probe_obj, probe_source = fullscreen_unit()
    todo.add(probe_obj)

drop = {'-flto=16', '-flto', '-fno-fat-lto-objects', '-s'}
if kind == 'thread':
    drop |= {'-fomit-frame-pointer', '-O3', '-O2', '-Os'}
out = []
for o in sorted(todo):
    d, cmd = comp[o].split(' && ', 1)
    a = [t for t in shlex.split(cmd) if t not in drop]
    if kind == 'thread':
        a[1:1] = ['-O1', '-g1', '-fno-omit-frame-pointer', '-fsanitize=thread']
    if o == probe_obj:
        a[a.index('-c') + 1] = probe_source
    if os.environ.get('TSAN_KODI_INC'):
        a[1:1] = ['-isystem', os.environ['TSAN_KODI_INC']]
    line = d + ' && ' + ' '.join(shlex.quote(t) for t in a)
    out.append(line.replace(src0, src))
open(os.path.join(w, 'compile.sh'), 'w').write('\n'.join(out) + '\n')
# every archive, made again from the objects of the copy (a run that stopped before its archives leaves some of
# the build folder's), and the link
arch_out = [l.replace(src0, src) for l in arch]
open(os.path.join(w, 'archive.sh'), 'w').write('\n'.join(arch_out) + '\n')
d, cmd = link.split(' && ', 1)
tail = ''
if cmd.endswith(' && :'):
    cmd, tail = cmd[:-len(' && :')], ' && :'
a = [t for t in shlex.split(cmd) if t != '-s']
i = a.index('-o')
if kind == 'thread':
    a[i:i] = ['-fsanitize=thread', '-g1', '-Wl,-rpath,/storage/tsan', os.path.join(w, 'tsan_options.o')]
open(os.path.join(w, 'link.sh'), 'w').write(
    (d + ' && ' + ' '.join(shlex.quote(t) for t in a) + tail).replace(src0, src) + '\n')
print('objects to compile', len(out), 'of', len(comp), 'archives', len(arch_out))
PY

cat > "$W/tsan_options.c" << 'C'
/* ThreadSanitizer's options for the TSan kodi.bin of tools/regress/conc */
const char *__tsan_default_options(void);
const char *__tsan_default_options(void)
{
  return "log_path=/storage/tsan/race:halt_on_error=0:report_thread_leaks=0:die_after_fork=0:"
         "report_signal_unsafe=0:second_deadlock_stack=1:exitcode=0";
}
C
"$CC" -O1 -c -o "$W/tsan_options.o" "$W/tsan_options.c"

echo "== compile $(date -u +%T): $(wc -l < "$W/compile.sh") objects, $JOBS at a time"
rc=0
systemd-run --user --scope -q -p MemoryMax=6G -p MemorySwapMax=0 \
  xargs -a "$W/compile.sh" -d '\n' -P "$JOBS" -I{} nice -n 19 bash -c '{}' > "$W/compile.log" 2>&1 < /dev/null || rc=$?
echo "compile exit $rc; errors: $(grep -c 'error:' "$W/compile.log" || true); warnings: $(grep -c 'warning:' "$W/compile.log" || true)"
[ $rc = 0 ] || { grep -m20 -B2 -A6 'error:' "$W/compile.log" || true; exit 1; }

echo "== archives and link $(date -u +%T)"
( cd "$BLD" && bash -e "$W/archive.sh" ) > "$W/archive.log" 2>&1 < /dev/null
systemd-run --user --scope -q -p MemoryMax=6G -p MemorySwapMax=0 \
  bash -c "cd '$BLD' && nice -n 19 bash '$W/link.sh'" > "$W/link.log" 2>&1 < /dev/null
cp "$BLD/kodi.bin" "$W/kodi.bin"
sha256sum < "$W/kodi.bin" | cut -d' ' -f1 > "$W/kodi.bin.sha256"
ls -l "$W/kodi.bin"
"$BF/toolchain/bin/x86_64-libreelec-linux-gnu-readelf" -d "$W/kodi.bin" | grep -E 'NEEDED.*tsan|RPATH|RUNPATH' || true
echo "TSAN-KODI-DONE $(date -u +%T) $(cat "$W/kodi.bin.sha256")"
