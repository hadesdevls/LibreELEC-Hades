#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
'''tools_client.py <installer> <command> <disk> [answer=<text>]... [<value>=<text>]...: what the window of the installer for Linux
does, without its pages: it starts the half that has the rights (Half), for that disk as the window would show it, answers
what it asks with the answers in their order (+<text>: with what is offered with that question turned on), and prints what it
tells, a line each. shown.<field>=<text>: the disk is shown
with that field changed, as if another one had been put in its place. Gives back the exit status of the half.'''
import importlib.util
import queue
import sys

spec = importlib.util.spec_from_file_location('installer', sys.argv[1])
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
command, name = sys.argv[2:4]
answers, args, shown = [], {'to': name}, None
d = next(x for x in m.list_disks(()) if x.name == name)
shown = m.disk_shown(d)
for a in sys.argv[4:]:
    k, v = a.split('=', 1)
    if k == 'answer':
        answers.append(v)
    elif k.startswith('shown.'):
        shown[k[6:]] = v
    else:
        args[k] = v
told, parts = queue.Queue(), 0
half = m.Half(command, args, shown, told.put)
while True:
    said = told.get(timeout=900)
    if 'part' in said:
        parts += 1
        continue
    if 'card' in said:
        said = {'card': said['card']['model'], 'gone': [n for n, gone in said['card']['parts'] if gone]}
    print(said, flush=True)
    if 'ask' in said:
        answer = answers.pop(0) if answers else ''
        half.answer(answer[answer[:1] == '+':], answer[:1] == '+')
    if 'end' in said or 'refused' in said or 'cannot' in said:
        print(f'{parts} steps of its progress')
        sys.exit(said.get('end', 99))
