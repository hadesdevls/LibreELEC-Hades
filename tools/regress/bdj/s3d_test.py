#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""s3d_test.py <classes of the library> <its folder bdj> <work folder> <build JDK> <Java to run> <bootclasspath>

The menus of a 3D disc (S3dTest.java, s3d_natives.c), with the classes of the library in the modules java.base and
java.desktop of the Java that runs them, as bdj.c puts them there. Each change of MUTANTS must fail it."""

from pathlib import Path
import os
import shutil
import subprocess
import sys

DRAW, GRAPHICS, BACKGROUND, MODE, OF_GRAPHICS = (
    'java/org/blurayx/s3d/ui/DirectDrawS3D.java', 'java/org/havi/ui/HGraphicsDevice.java',
    'java/org/havi/ui/HBackgroundDevice.java', 'java/org/havi/ui/S3DMode.java',
    'java/org/blurayx/s3d/ui/HGraphicsConfigurationS3D.java')
# (name, file, old, new, what the test says of it)
MUTANTS = [
    ('no-drawing', DRAW, 'return instance;', 'return null;', 'drawing: there is one'),
    ('blended', DRAW, '        g.setComposite(AlphaComposite.Src);\n', '', 'a part: transparent'),
    ('always-whole', DRAW, 'if (areas == null || areas.length == 0)', 'if (true)', 'a part: after it'),
    ('only-of-the-plane', DRAW, 'if (x != 0 || y != 0)', 'if (false)', 'small: its area in itself'),
    ('the-right-one', DRAW, 'draw((Graphics2D)g, leftImages[i], leftXs[i], leftYs[i], leftUpdateAreas)',
     'draw((Graphics2D)g, rightImages[i], rightXs[i], rightYs[i], rightUpdateAreas)', 'drawing: the left picture'),
    ('only-the-first', DRAW, 'i < leftImages.length', 'i < 1', 'several: the last'),
    ('graphics-without-mode', GRAPHICS, 'return getS3DConfiguration(hgc, hgct);\n    }\n\n    public', 'return hgc;\n    }\n\n    public',
     'graphics: it says two planes'),
    ('graphics-plain', GRAPHICS, 'is_p6 || !is_p5 ?', 'true ?', 'graphics: a configuration of a 3D player'),
    ('graphics-3d-for-all', GRAPHICS, 'is_p6 || !is_p5 ?', 'is_p6 ?', 'no 3D player: the graphics as they were'),
    ('graphics-new-each-time', GRAPHICS, '            s3dConfigurations.put(mode, s3dHgc);\n', '', 'graphics: the same one again'),
    ('background-kept', BACKGROUND, '((HBackgroundConfiguration)it.next()).resetBackground();', 'it.next();',
     'background: nothing of a title in the next one'),
    ('background-without-mode', BACKGROUND, 'if (mode == null)', 'if (true)', 'background: it says two planes'),
    ('mode-of-any-size', MODE, 'return new S3DMode(i, mode);', 'return new S3DMode(0, mode);', 'graphics: one plane, at 1280x720'),
    ('mode-not-wanted', MODE, 'if (mode == null ||', 'if (mode == null) return null; if (false &&',
     'graphics: a mode that is not wanted is not taken'),
    ('offset-lost', OF_GRAPHICS, 'this.offset = offset;', '', 'graphics: the offset that was set'),
]
EXPORTS = ('org.havi.ui', 'org.blurayx.s3d.ui', 'org.dvb.ui', 'org.videolan')


def modules(classes, work):
    # the two jars of the image, as folders: java/awt and sun in one, the rest in the other
    base, desktop = work / 'base', work / 'desktop'
    shutil.copytree(classes, base)
    desktop.mkdir()
    (desktop / 'java').mkdir()
    (base / 'java/awt').rename(desktop / 'java/awt')
    (base / 'sun').rename(desktop / 'sun')
    for only_to_build in [*(desktop / 'sun/awt').glob('CausedFocusEvent*'),
                          *(desktop / 'java/awt/event').glob('FocusEvent*')]:
        only_to_build.unlink()
    return base, desktop


def compile_java(jdk, classpath, out, files, *more):
    out.mkdir(parents=True, exist_ok=True)
    done = subprocess.run([jdk / 'bin/javac', '-proc:none', '-encoding', 'UTF-8', '-nowarn', '-source', '8', '-target', '8',
                           '-Xlint:-options,-removal', '-XDignore.symbol.file', '-bootclasspath', classpath, *more, '-d', out,
                           *files], capture_output=True, text=True, timeout=120)
    if done.returncode:
        raise SystemExit('not built: ' + done.stdout + done.stderr)


def run(java, base, desktop, test, natives, profile):
    options = ['--enable-native-access=ALL-UNNAMED', '-Dawt.toolkit=java.awt.BDToolkit', '-Djava.awt.graphicsenv=java.awt.BDGraphicsEnvironment',
               '-Djava.awt.headless=false', '-Xms256M', '-Xmx256M', '-Xss2048k', '-XX:-UsePerfData',
               f'--patch-module=java.base={base}', f'--patch-module=java.desktop={desktop}',
               '--add-reads=java.base=java.desktop', '--add-reads=java.base=java.rmi', '--add-reads=java.base=java.xml',
               '--add-opens=java.base/org.videolan=java.desktop', '--add-exports=java.base/org.dvb.ui=java.desktop',
               '--add-exports=java.desktop/sun.awt.image=java.base',
               *(f'--add-exports=java.base/{package}=ALL-UNNAMED' for package in EXPORTS)]
    done = subprocess.run([java / 'bin/java', *options, '-cp', test, 'S3dTest', natives, profile], capture_output=True,
                          text=True, timeout=120)
    return done.returncode, done.stdout, done.stderr


def main():
    classes, tree, work, jdk, java, classpath = (Path(a) if i < 5 else a for i, a in enumerate(sys.argv[1:7]))
    here = Path(__file__).parent
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    base, desktop = modules(classes, work)
    natives = work / 'natives.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-O1', '-Wall', '-Wextra', '-Werror', '-I', jdk / 'include', '-I',
                    jdk / 'include/linux', here / 's3d_natives.c', '-o', natives], check=True)
    compile_java(jdk, os.pathsep.join((str(base), str(desktop), classpath)), work / 'test', [here / 'S3dTest.java'])
    for profile in ('3d', '2d'):
        code, out, err = run(java, base, desktop, work / 'test', natives, profile)
        print(out, end='', flush=True)
        if code or 'ALL PASSED' not in out:
            raise SystemExit(f'{profile}: exit {code}\n{err[-1500:]}')
    for name, file, old, new, says in MUTANTS:
        source = (tree / file).read_text()
        if source.count(old) != 1:
            raise SystemExit(f'{name}: its code is there {source.count(old)} times')
        folder = work / 'mutant'
        shutil.rmtree(folder, ignore_errors=True)
        changed = folder / 'src' / Path(file).name
        changed.parent.mkdir(parents=True)
        changed.write_text(source.replace(old, new))
        compile_java(jdk, os.pathsep.join((str(base), str(desktop), classpath)), folder / 'classes', [changed])
        out = ''.join(run(java, f'{folder / "classes"}:{base}', desktop, work / 'test', natives, profile)[1]
                      for profile in ('3d', '2d'))
        if 'FAIL: ' + says not in out:
            raise SystemExit(f'{name}: not seen\n{out}')
        print(name, out.count('FAIL: '), flush=True)
    print(f'ALL PASSED: the menus of a 3D disc and {len(MUTANTS)} negative controls')


if __name__ == '__main__':
    main()
