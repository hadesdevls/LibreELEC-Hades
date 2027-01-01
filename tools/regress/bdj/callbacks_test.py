#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The end of a BD-J application while its callbacks run (CallbacksTest.java), with the build JDK: the queues and the
thread group of the patched reader, and the part of BDJXletContext that takes callbacks and ends them. Each change of
MUTANTS must fail it."""

from pathlib import Path
import re
import shutil
import subprocess
import sys

REAL = ('BDJAction.java', 'BDJActionQueue.java', 'BDJThreadGroup.java')
CONTEXT = '''package org.videolan;
class BDJXletContext {
    static BDJXletContext getCurrentContext() { return null; }
    BDJXletContext(String name) {
        threadGroup = BDJThreadGroup.create(name, this);
        callbackQueue = BDJActionQueue.create(threadGroup, "CallbackQueue");
        mediaQueue = BDJActionQueue.create(threadGroup, "MediaQueue");
        userEventQueue = BDJActionQueue.create(threadGroup, "UserEventQueue");
        group = threadGroup;
    }
    Thread start(final BDJAction work) {
        Thread t = new Thread(threadGroup, null, "other") { public void run() { work.process(); } };
        t.setDaemon(true);
        t.start();
        return t;
    }
    int threads() { return group.activeCount(); }
    boolean isReleased() { return threadGroup == null; }
    private final BDJThreadGroup group;
    private BDJThreadGroup threadGroup;
    private BDJActionQueue callbackQueue, userEventQueue, mediaQueue;
    private static final Logger logger = Logger.getLogger("context");
    private final Object cbLock = new Object();
/* callbacks */
    void release() {
/* release */
        threadGroup = null;
    }
}
'''
LOGGER = '''package org.videolan;
class Logger {
    static Logger getLogger(String name) { return new Logger(); }
    static String dumpStack() { return ""; }
    static String dumpStack(Throwable e) { return ""; }
    void info(String s) {}
    void error(String s) { System.err.println(s); }
}
'''
# what each change must say, one line of the test at least
MUTANTS = [
    ('without-limit', 'BDJActionQueue.java',
     'while (worker.isAlive() && (left = end - System.nanoTime()) > 0)',
     'while (worker.isAlive() && (left = Math.max(1, end - System.nanoTime())) > 0)', None),
    ('a-time-each', 'BDJActionQueue.java', '            long left;\n',
     '            long left;\n            end = System.nanoTime() + timeout * 1000000L;\n', 'all of them together'),
    ('the-rest-begins', 'BDJActionQueue.java', '                queues[i].abandon();\n', '', 'does not begin'),
    ('the-rest-is-lost', 'BDJActionQueue.java', '                if (action != null)\n                    action.abort();\n',
     '', 'nobody waits for it'),
    ('no-time', 'BDJXletContext.java', 'CALLBACKS_TIMEOUT = 2000;', 'CALLBACKS_TIMEOUT = 0;', 'what is queued is done'),
    ('interruption-lost', 'BDJActionQueue.java',
     '        if (interrupted)\n            Thread.currentThread().interrupt();\n        return done;\n',
     '        return done;\n', 'waits, and is told'),
    ('waits-for-itself', 'BDJActionQueue.java',
     '            if (Thread.currentThread() == worker)\n                continue;\n', '', 'does not wait for itself'),
]


def one(pattern, source):
    parts = re.findall(pattern, source, re.M | re.S)
    if len(parts) != 1:
        raise ValueError('expected one match for ' + pattern)
    return parts[0]


def sources(java):
    files = {name: (java / 'org/videolan' / name).read_text() for name in REAL}
    context = (java / 'org/videolan/BDJXletContext.java').read_text()
    parts = [one(r'^    private boolean callbacksClosing;\n(?:    /\*.*?\*/\n    private static final int \w+ = \d+;\n)?', context)]
    parts += [one(r'^    \w+ boolean ' + name + r'\(.*?^    }$', context)
              for name in ('putCallbackImpl', 'putCallback', 'putMediaCallback', 'putUserEvent')]
    body = one(r'^    protected void release\(\) \{\n(.*?)^    }$', context)
    end = one(r'^        // Stop accepting callbacks.*?(?=^        synchronized \(cbLock\) \{\n            if \(tvTimer)', body)
    end += one(r'^        threadGroup\.stopAll\(\d+\);\n', body)
    files['BDJXletContext.java'] = CONTEXT.replace('/* callbacks */', '\n'.join(parts)).replace('/* release */', end)
    files['Logger.java'] = LOGGER
    return files


def check(work, java, jdk, classpath, label, files, says):
    src = work / 'src'
    shutil.rmtree(src, ignore_errors=True)
    src.mkdir(parents=True)
    for name, text in files.items():
        (src / name).write_text(text)
    porting = java.parent / 'java-j2se/org/videolan/PortingHelper.java'
    subprocess.run([jdk / 'bin/javac', '-proc:none', '-encoding', 'UTF-8', '-nowarn', '-source', '8', '-target', '8',
                    '-Xlint:-options,-removal', '-bootclasspath', classpath, '-d', src / 'classes', porting,
                    Path(__file__).with_name('CallbacksTest.java'), *sorted(src.glob('*.java'))],
                   cwd=work, timeout=60, check=True, capture_output=True)
    try:
        run = subprocess.run([jdk / 'bin/java', '-XX:-UsePerfData', '-cp', src / 'classes', 'org.videolan.CallbacksTest'],
                             cwd=work, capture_output=True, text=True, timeout=40)
        out, code = run.stdout, run.returncode
    except subprocess.TimeoutExpired:
        out, code = '', None
    lines = out.splitlines()
    print(label, code, len(lines) - 1, *(lines[-1:] if says == '' else lines[:1]), flush=True)
    good = code == 0 and lines[-1].startswith('CALLBACKS PASSED: ') if says == '' else \
        code is None if says is None else code == 1 and any(says in x for x in lines[:-1])
    if not good:
        raise SystemExit(f'{label}: unexpected result\n{out[-1500:]}')


if __name__ == '__main__':
    tree, folder, build_jdk = map(Path, sys.argv[1:4])
    real = sources(tree)
    check(folder, tree, build_jdk, sys.argv[4], 'callbacks', real, '')
    for name, file, old, new, text in MUTANTS:
        if real[file].count(old) != 1:
            raise SystemExit('missing code for ' + name)
        check(folder, tree, build_jdk, sys.argv[4], name, {**real, file: real[file].replace(old, new)}, text)
    print(f'ALL PASSED: the end of callbacks and {len(MUTANTS)} negative controls')
