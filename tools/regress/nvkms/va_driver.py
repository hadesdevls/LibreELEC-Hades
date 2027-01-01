# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# nvidia-vaapi-driver of the image (packages/multimedia/nvidia-vaapi-driver) over a card made in va_driver_test.c:
#   va_driver.py check <tree>      its parts on the tree
#   va_driver.py mutants <tree>    the tree with one rule changed, again and again: the part that knows of it has to tell
#   va_driver.py before <tree>     on the driver as published, without the patches: what is told has to fail, and what a
#                                  card with memory gets has to be the same
# HADES_VA_INC: the headers it is built with (va, ffnvcodec, EGL, KHR, libdrm); HADES_VA_OBJ: a folder for what it builds.
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import uuid

HERE = Path(__file__).resolve().parent
PARTS = ('missing', 'blit', 'grain', 'all', 'policy', 'fit', 'grow', 'stuck')
VA, DIRECT = 'src/vabackend.c', 'src/direct/direct-export-buf.c'
FLAGS = ['-std=gnu11', '-g', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all']

# name: (the part that must fail, [(file, before, after)])
MUTANTS = {
    # a copy that failed is taken for a picture
    'copy-ignored': ('missing', [(DIRECT, '    if (!copied) {\n        return false;\n    }\n\n    //notify', '    //notify')]),
    # only the last plane counts
    'one-plane': ('missing', [(DIRECT, 'copied = !CHECK_CUDA_RESULT(result) && copied;', 'copied = !CHECK_CUDA_RESULT(result);')]),
    # it is not said that a picture is awaited
    'not-awaited': ('missing', [(VA, '    setSurfacePictureMissing(surface, true);\n    setSurfaceResolving(surface, true);\n\n    memset',
                                 '    setSurfaceResolving(surface, true);\n\n    memset')]),
    # the wait of a picture that was not copied does not end
    'left-waiting': ('missing', [(VA, 'was not copied to its surface %p", surface->pictureIdx, surface);\n            setSurfaceResolving(surface, false);',
                                  'was not copied to its surface %p", surface->pictureIdx, surface);')]),
    # nor of one given up before it was queued
    'given-up-waiting': ('missing', [(VA, '        nvCtx->codec->abortPicture(nvCtx);\n    }\n    setSurfaceResolving(nvCtx->renderTarget, false);\n',
                                      '        nvCtx->codec->abortPicture(nvCtx);\n    }\n')]),
    # nobody is told
    'silent': ('missing', [(VA, '    if (isSurfacePictureMissing(surface)) {\n        return VA_STATUS_ERROR_DECODING_ERROR;', '    if (false) {\n        return VA_STATUS_ERROR_DECODING_ERROR;')]),
    # what is not there is read
    'read-anyway': ('missing', [(VA, '    if (synced != VA_STATUS_SUCCESS) {', '    if (false) {')]),
    # a copy between surfaces that fails, and one of a missing picture
    'blit-ignored': ('blit', [(VA, '            setSurfacePictureMissing(renderTarget, true);\n', '')]),
    'blit-of-missing': ('blit', [(VA, 'dst->pictureMissing = isSurfacePictureMissing(src);', 'dst->pictureMissing = false;')]),
    # the surface with the grain gets no index, or the clean one is told to be missing
    'grain-unseen': ('grain', [('src/av1.c', 'distinct && nvAcquirePictureIdx(ctx, display)', 'distinct && display->pictureIdx >= 0')]),
    'clean-missing': ('grain', [(VA, '        setSurfacePictureMissing(nvCtx->renderTarget, false);\n', '')]),
    # every card
    'everywhere': ('policy', [(VA, '(3584ULL * 1024 * 1024)', '(8192ULL * 1024 * 1024)')]),
    'unknown-memory': ('policy', [(VA, 'return totalVram > 0 && totalVram < SMALL_VRAM_BYTES;', 'return totalVram < SMALL_VRAM_BYTES;')]),
    'deaf': ('policy', [(VA, 'strcmp(value, "all") == 0', 'strcmp(value, "ALL") == 0')]),
    # an index is taken while there is a better one to wait for, or the wrong one is waited for
    'no-wait': ('fit', [(VA, '    if (holder == NULL || !isSurfaceResolving(holder)', '    if (true || !isSurfaceResolving(holder)')]),
    'another': ('fit', [(VA, 'if (oldest == NULL || holder->pictureIdxLastUsed < oldest->pictureIdxLastUsed) {', 'if (oldest == NULL) {')]),
    'no-margin': ('fit', [(VA, '#define DECODE_SURFACES_IN_FLIGHT 4', '#define DECODE_SURFACES_IN_FLIGHT 0')]),
    # more than the client asked for
    'no-limit': ('fit', [(VA, '    if (wanted > nvCtx->surfaceLimit) {', '    if (false) {')]),
    # what the stream says is not heard, or where it cannot be
    'no-growth': ('fit', [(VA, 'if (wanted <= nvCtx->surfaceCount || nvCtx->pictureHasReferences) {', 'if (true) {')]),
    'any-picture': ('grow', [(VA, 'if (wanted <= nvCtx->surfaceCount || nvCtx->pictureHasReferences) {', 'if (wanted <= nvCtx->surfaceCount) {')]),
    # the decoder is changed under the resolve thread
    'no-drain': ('grow', [(VA, '    waitResolverIdle(nvCtx);\n    VAStatus status', '    VAStatus status')]),
    'still-mapped': ('grow', [(VA, 'while (nvCtx->resolverBusy || (', 'while (false || (')]),
    # without room: tried at each picture, and with fewer than the stream holds
    'tries-again': ('grow', [(VA, '        nvCtx->surfaceLimit = before;\n', '')]),
    'too-few': ('grow', [(VA, 'status != VA_STATUS_SUCCESS && before > (int) nvCtx->dpbSize', 'status != VA_STATUS_SUCCESS')]),
    # what never comes is not waited for
    'hasty': ('stuck', [(VA, '#define PICTURE_IDX_WAIT_MS 1000', '#define PICTURE_IDX_WAIT_MS 1')]),
}


class NotBuilt(Exception):
    pass


def build(tree, edits=(), flags=()):
    """The binary for a tree with some edits, from objects that are kept by what they are made of."""
    inc, store = os.environ['HADES_VA_INC'], Path(os.environ['HADES_VA_OBJ'])
    store.mkdir(parents=True, exist_ok=True)
    changed = {}
    for name, before, after in edits:
        text = changed.get(name, (tree / name).read_text())
        if text.count(before) != 1:
            raise NotBuilt(f'{before[:60]!r} is {text.count(before)} times in {name}')
        changed[name] = text.replace(before, after)
    units = {HERE / 'va_driver_test.c': [VA], HERE / 'va_driver_direct.c': [DIRECT]}
    units.update({tree / f'src/{n}.c': [f'src/{n}.c'] for n in
                  ('list', 'stats', 'hevc', 'h264', 'av1', 'kernels', 'backend-common')})
    units[tree / 'src/direct/nv-driver.c'] = ['src/direct/nv-driver.c']
    common = FLAGS + list(flags) + [f'-I{tree}/src', f'-I{tree}', f'-I{tree}/nvidia-include', f'-I{inc}', f'-I{inc}/libdrm']
    headers = b''.join(p.read_bytes() for p in sorted((tree / 'src').rglob('*.h')))

    # (the sources whole, with the edits in place, in front of the tree in the search)
    over = None
    if changed:
        over = store / hashlib.sha256(repr(sorted(changed.items())).encode()).hexdigest()[:16]
        shutil.copytree(tree / 'src', over / 'src', dirs_exist_ok=True)
        for name, text in changed.items():
            (over / name).write_text(text)

    def unit(item):
        source, parts = item
        key = hashlib.sha256(repr(FLAGS + list(flags)).encode() + source.name.encode() + headers)
        first = []
        if over and any(name in changed for name in parts):
            first = [f'-I{over}/src']
            if source.is_relative_to(tree):
                source = over / source.relative_to(tree)
        for name in parts:
            key.update((over if first else tree).joinpath(name).read_bytes())
        key.update(source.read_bytes())
        out = store / (key.hexdigest() + '.o')
        if not out.is_file():
            part = store / f'{key.hexdigest()}.{uuid.uuid4().hex}'
            done = subprocess.run(['gcc', *first, *common, '-c', source, '-o', part], capture_output=True, text=True)
            if done.returncode:
                raise NotBuilt(done.stderr[:1500])
            part.rename(out)
        return out

    with ThreadPoolExecutor(4) as pool:
        objects = list(pool.map(unit, units.items()))
    binary = store / f't.{uuid.uuid4().hex}'
    done = subprocess.run(['gcc', '-fsanitize=address,undefined', *objects, '-o', binary, '-lpthread', '-ldl', '-lm'],
                          capture_output=True, text=True)
    if done.returncode:
        raise NotBuilt(done.stderr[:1500])
    return binary


def run(binary, parts):
    """What each part says; they are mostly waiting, so they run at once."""
    def one(part):
        done = subprocess.run([binary, part], capture_output=True, text=True, env={'PATH': os.environ['PATH']})
        # (a machine without a card says so at the start)
        errors = '\n'.join(line for line in done.stderr.splitlines() if line != 'Cannot load libcuda.so.1')
        words = (done.stdout.strip().splitlines() or [''])[-1].split()
        total = (int(words[2]), int(words[4])) if words[:2] == ['driver', part + ':'] and len(words) == 6 else None
        return part, done.returncode, done.stdout, errors, total
    try:
        with ThreadPoolExecutor(4) as pool:
            return list(pool.map(one, parts))
    finally:
        binary.unlink()


def check(tree):
    total = bad = 0
    for part, code, out, errors, got in run(build(tree), PARTS):
        print(out, end='')
        if errors:
            print(errors)
        if got is None or code != (got[1] > 0) or errors:
            print(f'FAILED {part} ends with {code}')
            bad += 1
        if got:
            total += got[0]
            bad += got[1]
    print(f'va driver: {total} checks, {bad} failed')
    return bad == 0


def before(tree):
    said = {part: (code, out) for part, code, out, _, _ in run(build(tree, flags=['-DBEFORE']), ('missing', 'grain', 'all'))}
    good = said['all'][0] == 0
    for part, want in (('missing', 'an old picture passed for the one to show'), ('grain', 'the picture shown has its grain')):
        found = [line for line in said[part][1].splitlines() if line.startswith('FAILED ' + want)]
        good &= said[part][0] == 1 and bool(found)
        print(found[0] if found else f'nothing is told of {part}')
    print(said['all'][1].strip().splitlines()[-1])
    print('before: as expected' if good else 'before: NOT as expected')
    return good


def mutants(tree):
    def one(name):
        part, edits = MUTANTS[name]
        try:
            _, code, out, errors, _ = run(build(tree, edits), (part,))[0]
        except NotBuilt as error:
            return False, f'{name}: not built: {error}'
        told = [line for line in out.splitlines() if line.startswith('FAILED ')]
        if code != 1 or not told or errors:
            return False, f'{name}: NOT CAUGHT by {part} ({code}): {(errors or out)[-300:]}'
        return True, f'{name}: {told[0][7:]}'
    with ThreadPoolExecutor(3) as pool:
        said = list(pool.map(one, MUTANTS))
    for _, line in said:
        print(line)
    caught = sum(good for good, _ in said)
    print(f'va driver mutants: {caught} of {len(MUTANTS)} caught')
    return caught == len(MUTANTS)


if __name__ == '__main__':
    try:
        sys.exit(0 if {'check': check, 'before': before, 'mutants': mutants}[sys.argv[1]](Path(sys.argv[2]).resolve()) else 1)
    except NotBuilt as error:
        sys.exit(f'not built: {error}')
