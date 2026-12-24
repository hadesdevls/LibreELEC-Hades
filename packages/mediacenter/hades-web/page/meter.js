// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The guide that calibrates the screen with a colour meter, here too. There is one guide, that of the TV: each of its
// screens comes whole from the player (its texts, its numbers and what can be chosen: WebMeter.cpp), and what is pressed
// here is what would be pressed there. So one begins on the TV and goes on here, or the other way round. What is only of
// the page is what a remote control cannot give: a file; and what a TV cannot keep: a report.
import {el, set, fill, hide, button, icon, sheet, shut, say} from './dom.js';
import {state, order, pull, send} from './link.js';
import {row, note, cap, size, pickFile, readFile, keepFile, copy, question} from './kit.js';
import {follow} from './tracks.js';
import {t} from './text.js';

// (as Kodi takes them: a correction of a meter, MeterLink.h; the file of the codes, Orders.h, MOST_METER)
const MOST = 1 << 20, MOST_CODES = 8 << 20;
/** One of a list; and a value that goes on to the next, or what is for few: a line each. The others are buttons */
const LIST = ['pick', 'file'], VALUES = ['undo', 'colours', 'window', 'gamma', 'adapt', 'advanced', 'forget'];
const among = (names, c) => names.includes(c.d.split('.')[0]);
const NOT = {level: 'no.level', busy: 'no.busy', lost: 'lost'};
const why = {read: 'meter.file.not', many: 'lut.why.many', bad: 'meter.codes.not', write: 'save.no'};
/** What came of a file: true, or it has been said why not */
const taken = came => {
  if (came?.ok)
    return true;
  say(t(why[came?.why] || NOT[came] || 'save.no'));
  return false;
};

/** \param first a correction that was let go on the page */
export function meter(shell, first) {
  let has = null, asked = '', now = null, was = false, left = 0, busy = false;

  // ---- what is pressed
  const press = async one => {
    // (its first screen, while the guide is closed: there is nothing to close on the TV)
    if (!state.meter?.sheet && one.d === 'back.0')
      return shut();
    if (busy)
      return;
    busy = true;
    left = one.d === 'back.0' ? performance.now() : 0;
    const undone = !state.meter?.sheet && one.d.startsWith('undo');
    const came = await order('meterdo', [`${now.n}.${one.d}`, one.f || '']);
    busy = false;
    // (nothing, or not that: the TV went on meanwhile, and what it shows now is here already)
    if (NOT[came])
      say(t(NOT[came]));
    else if (undone && came === 'done')
      say(t('meter.undone'));
  };

  // ---- a screen of the guide
  const text = el('div', {class: 'text', dir: 'auto'}), more = el('p', {class: 'cap', dir: 'auto'}), both = cap(t('meter.both'));
  const part = el('div'), numbers = el('div'), choices = el('div'), gives = el('div'), keeps = el('div');
  const screen = el('section', {role: 'status', 'aria-live': 'polite'}, text, part);
  const rest = el('section', {}, numbers, choices, keeps, more, gives);
  const line = c => row({name: c.n, help: c.h, value: c.v, disabled: !c.can, 'aria-current': c.is ? 'true' : null,
    class: c.is ? 'row sel' : c.can ? 'row' : 'row why', go: c.can && among(LIST, c), run: () => press(c)}).node;
  // ("142 cd/m² → 129 cd/m²": what both are in is said once)
  const change = (before, after) => {
    const unit = / \D+$/.exec(after)?.[0];
    return !after ? before : `${unit && before.endsWith(unit) ? before.slice(0, -unit.length) : before} → ${after}`;
  };
  const paint = sheetNow => {
    const other = now?.n !== sheetNow.n, here = rest.contains(document.activeElement);
    now = sheetNow;
    set(node.querySelector('h2'), {text: now.title || t('meter')});
    fill(text, now.text, () => now.text.split('\n').filter(Boolean).map(line => el('p', {text: line})));
    set(more, {text: now.note.replaceAll('\n', ' '), hidden: !now.note || now.wants === 'codes'});
    // (while it measures there are only colours on the TV)
    hide(both, !state.meter?.sheet || now.choices.length < 2);
    const waits = !now.choices.length;
    fill(part, [waits, now.part !== undefined], () => (waits || now.part !== undefined) && el('progress', {max: 100, 'aria-label': now.title}));
    if (part.firstChild && now.part !== undefined)
      set(part.firstChild, {value: now.part});
    fill(numbers, now.numbers, () => now.numbers.length && el('div', {class: 'group'}, ...now.numbers.map(([name, before, after]) =>
      row({name, value: change(before, after)}).node)));
    const made = fill(choices, [now.n, now.choices], () => {
      const group = names => {
        const some = now.choices.filter(c => among(names, c));
        return some.length > 0 && el('div', {class: 'group'}, ...some.map(line));
      };
      const main = now.choices[now.first], buttons = now.choices.filter(c => !among(LIST, c) && !among(VALUES, c));
      return [group(LIST), group(VALUES), el('div', {class: 'acts'}, ...buttons.map(c => button({name: c.n,
        class: c === main && c.d !== 'back.0' ? 'btn on' : 'btn', disabled: !c.can, run: () => press(c)})))];
    });
    // (the keyboard goes on where it was: in the first thing that can be done)
    if (made && here)
      rest.querySelector('button:not(:disabled)')?.focus({preventScroll: true});
    if (other)
      node.querySelector('.sheet').scrollTo(0, 0);
    fill(keeps, [now.report], () => now.report && button({name: t('meter.report.keep'), icon: 'save', class: 'btn wide',
      run: () => keepReport(now.report)}));
    giving();
  };

  // ---- what is given to it from here
  const progress = el('div', {role: 'status'});
  const sending = async (name, bytes, what) => {
    fill(progress, name, () => [el('p', {text: t('lut.sending', {name}), dir: 'auto'}), el('progress', {max: 1, value: 0})]);
    const came = await send('metergive', bytes, [what, what === 'codes' ? '' : name], done => {
      if (progress.lastChild)
        progress.lastChild.value = done;
    });
    fill(progress, '', () => null);
    return taken(came) && came;
  };
  const correction = async (bytes, name) => {
    const came = await sending(name, bytes, 'correction');
    if (came)
      say(t('meter.file.there', {name: came.f}));
  };
  const codes = async (bytes, name) => await sending(name, bytes, 'codes') && say(t('meter.codes.there'));
  const fileOf = () => pickFile('.ccss,.ccmx', MOST, correction);
  const giving = () => fill(gives, [now.wants, has?.codes.from], () => {
    if (now.wants === 'correction')
      return el('div', {class: 'group'}, row({icon: 'plus', name: t('meter.file'), help: t('meter.file.why'), run: fileOf}).node);
    if (now.wants !== 'codes' || !has)
      return null;
    const {from, size: bytes} = has.codes;
    return el('div', {class: 'came'}, el('b', {text: t('meter.codes')}), el('small', {text: t('meter.codes.why', {size: size(bytes)})}),
      el('a', {href: from, target: '_blank', rel: 'noopener noreferrer', text: from, dir: 'ltr', class: 'far'}), el('div', {class: 'acts'},
        button({name: t('meter.codes.give'), icon: 'send', class: 'btn', run: () => pickFile('.xz', MOST_CODES, codes)}),
        button({name: t('meter.copy'), class: 'btn', run: () => copy(from)})));
  });

  // ---- its files
  const keepReport = async name => {
    const came = await pull('meterreport', name);
    if (!came?.text)
      return say(t(NOT[came] || 'report.cut'));
    keepFile(name, [came.text], 'text/plain');
    say(t('report.kept'));
  };
  const files = el('div', {class: 'group'}), all = el('section', {hidden: true}, el('h3', {text: t('lut.files')}), files);
  const file = (name, report) => {
    const ask = el('div'), inside = el('div', {class: 'opens', hidden: true}, el('div', {class: 'acts'},
      report && button({name: t('report.keep'), icon: 'save', class: 'btn', run: () => keepReport(name)}),
      button({name: t('lut.out'), icon: 'x', class: 'btn', run: () => question(ask, t('lut.out.sure'), t('lut.out'), async () => {
        const came = await order('meterout', name);
        if (came !== 'done')
          say(t(NOT[came] || 'save.no'));
      })})), ask);
    const head = row({name, help: t(report ? 'meter.report' : 'meter.file.is'), 'aria-expanded': 'false', run: () => {
      set(head.node, {'aria-expanded': String(inside.hidden)});
      hide(inside, !inside.hidden);
    }});
    return el('div', {class: 'opener'}, head.node, inside);
  };

  const other = el('div', {class: 'group'}, row({icon: 'picture', name: t('lut.title'), help: t('test.lut.why'), run: () => {
    shut();
    shell.calibration();
  }}).node);
  const body = el('div', {}, progress, screen, rest, both, all, other);
  let node = null;
  const show = async () => {
    const m = state.meter;
    if (!m || state.lost)
      return;
    if (m.sheet)
      paint(m.sheet);
    // (closed where it was left from here: there is nothing more to see)
    else if (was && left && performance.now() - left < 4000)
      return shut();
    else if (has)
      paint(has.sheet);
    was = !!m.sheet;
    hide(other, was);
    hide(all, was || !has || !has.corrections.length && !has.reports.length);
    const key = String(m.n);
    if (key === asked)
      return;
    asked = key;
    const told = await pull('meter');
    if (!told?.sheet)
      return asked = '';
    has = told;
    fill(files, [has.corrections, has.reports], () => [has.reports.map(name => file(name, true)), has.corrections.map(name => file(name, false))]);
    show();
  };
  node = sheet(t('meter'), [body]);
  node.classList.add('meter');
  follow(body, show);
  if (first)
    readFile(first, MOST, correction);
}
