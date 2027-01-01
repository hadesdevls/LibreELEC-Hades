// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The correction of the room: the filters that a microphone and its program made for each speaker. Its files are looked
// at here first, for what can be said before anything is sent: how large, how long, for which rate, and which ones are
// missing. The player says then what they do (WebRoom.cpp), and it is seen before it is heard.
import {el, set, fill, hide, button, icon, sheet, isOver, say} from './dom.js';
import {state, order, pull, send} from './link.js';
import {row, toggle, pills, opener, note, cap, num, size, list, question, pickFiles, copy} from './kit.js';
import {response, rate} from './curve.js';
import {speaker, done} from './speakers.js';
import {advanced} from './look.js';
import {follow} from './tracks.js';
import {t} from './text.js';

// (as Kodi takes them: Orders.h, AERoomFile.h and WebRoom.cpp)
const MOST = 64 << 20, MOST_ALL = 128 << 20, MANY = 64, SECONDS = 3, MOST_TEXT = 256 << 10;
const TAKES = '.wav,.cfg,.txt,audio/wav,audio/x-wav,text/plain';
const names = text => list(text.split(' ').map(speaker));
const same = (a, b) => a.toLowerCase() === b.toLowerCase();

// ------------------------------------------------------------------------------------------- what one does

/** What it does to each speaker, as the player tells it: its curve, and the rest in words */
function does(told) {
  const some = told.speakers.filter(s => s.curve), plain = told.speakers.filter(s => !s.curve).map(s => s.n).join(' ');
  if (!told.fits || !some.length)
    return note(t('room.not.here'));
  let i = 0;
  const who = pills(t('speakers'), n => {
    i = n;
    show();
  });
  const drawn = response(() => some, () => i, undefined, null, {most: 5, least: -25, name: t('room.curve')}), one = cap('');
  const show = () => {
    const {n, points, from = []} = some[i], others = from.filter(f => !n.split(' ').includes(f));
    who.set(some.map((s, k) => [k, names(s.n)]), i);
    set(one, {text: [t('room.points', {n: num(points), rate: rate(told.used)}),
      others.length > 0 && t('room.from', {list: names(from.join(' '))})].filter(Boolean).join(' ')});
    drawn.tell(`${t('room.curve')}: ${names(n)}`);
    drawn.paint();
  };
  show();
  hide(who.node, some.length < 2 && !plain);
  const fact = (name, value) => value && el('div', {}, el('dt', {text: name}), el('dd', {text: value, dir: 'auto'}));
  return el('div', {class: 'does'}, who.node, drawn.node, one, told.refused && note(t('room.refused', {rate: rate(told.rate)})),
    el('dl', {class: 'facts num'},
      fact(t('room.volume'), told.lowered > .05 ? t('room.lower', {n: t('db', {n: num(told.lowered, 1)})}) : t('room.equal')),
      fact(t('room.late'), !told.refused && t('room.ms', {n: num(told.delay)})), fact(t('room.for'), list(told.rates.map(rate))),
      fact(t('room.plain'), plain && names(plain))));
}

// ------------------------------------------------------------------------------------------- the files, looked at here

const letters = (view, at) => String.fromCharCode(...[0, 1, 2, 3].map(i => view.getUint8(at + i)));
const part = async (file, from, to) => new DataView(await file.slice(from, to).arrayBuffer());
/** What a WAV file says of itself: {channels, rate, points}, or {why} */
async function wave(file) {
  let one = {};
  for (let at = 12, n = 0; at + 8 <= file.size && n < 100; ++n) {
    const v = await part(file, at, at + 24), kind = letters(v, 0), long = v.getUint32(4, true);
    if (kind === 'fmt ' && v.byteLength === 24)
      one = {channels: v.getUint16(10, true), rate: v.getUint32(12, true), frame: v.getUint16(20, true)};
    if (kind === 'data') {
      const points = one.frame ? Math.floor(Math.min(long, file.size - at - 8) / one.frame) : 0;
      return !one.rate || !points ? {why: 'wave'} : points > SECONDS * one.rate ? {why: 'long'} : {channels: one.channels, rate: one.rate, points};
    }
    at += 8 + long + long % 2;
  }
  return {why: 'wave'};
}
const LISTED = /\.(wav|cfg|txt)$/i, bare = name => name.slice(Math.max(name.lastIndexOf('/'), name.lastIndexOf('\\')) + 1);
/** A text for Convolver, or a list of files: which ones it names, or null if it is something else */
export function named(text) {
  const lines = text.split('\n').map(line => line.trim()).filter(Boolean), some = lines.filter(line => LISTED.test(line)).map(bare);
  return /^\d{4,6}\s+\d+\s+\d+(\s+(0x)?[\da-f]+)?$/i.test(lines[0] || '') || some.length && some.length === lines.length ? some : null;
}
/** Of a file: {name, size, bytes()}, and rate, channels and points, or names, or why it is of no use */
async function look(file) {
  const name = file.name.normalize('NFC'), one = {name, size: file.size, bytes: async () => new Uint8Array(await file.arrayBuffer())};
  if (file.size > MOST)
    return {...one, why: 'large'};
  if (file.size >= 12 && letters(await part(file, 0, 12), 0) === 'RIFF')
    return {...one, ...await wave(file)};
  if (/\.wav$/i.test(name) || file.size > MOST_TEXT)
    return {...one, why: /\.wav$/i.test(name) ? 'wave' : 'other'};
  const bytes = await one.bytes();
  let text;
  try {
    text = new TextDecoder('utf-8', {fatal: true}).decode(bytes);
  } catch {
    text = new TextDecoder('windows-1252').decode(bytes);
  }
  const names = named(text = text.normalize('NFC'));
  return names ? {...one, names, bytes: async () => new TextEncoder().encode(text)} : {...one, why: 'other'};
}

// (as programs name them, and people in the languages of half the world)
const WORDS = {left: ['l', 'left', 'fl', 'lf', 'sl', 'ls', 'lss', 'bl', 'lb', 'rl', 'sbl', 'lrs', 'izquierdo', 'izquierda', 'izq', 'links', 'gauche',
  'sinistra', 'esquerda', 'esquerdo'],
  right: ['r', 'right', 'fr', 'rf', 'sr', 'rs', 'rss', 'br', 'rb', 'rr', 'sbr', 'rrs', 'derecho', 'derecha', 'der', 'rechts', 'droite', 'destra',
    'direita', 'direito'],
  centre: ['c', 'fc', 'cen', 'center', 'centre', 'central', 'centro', 'mitte', 'centrale'], sub: ['sub', 'lfe', 'sw', 'subwoofer'],
  side: ['sl', 'sr', 'ls', 'rs', 'lss', 'rss', 'surround', 'side', 'lateral'],
  back: ['bl', 'br', 'lb', 'rb', 'rl', 'rr', 'sbl', 'sbr', 'lrs', 'rrs', 'back', 'rear', 'trasero', 'trasera']};
/** The speaker that the name of a file seems to say, of those that there are, or '' */
export function guess(name, present) {
  const words = name.replace(LISTED, '').normalize('NFD').replace(/\p{M}/gu, '').replace(/([a-z])([A-Z])/g, '$1 $2').toLowerCase().split(/[^a-z]+/);
  const has = kind => words.some(w => WORDS[kind].includes(w)), side = has('left') === has('right') ? '' : has('left') ? 'L' : 'R';
  const of = has('sub') ? 'LFE' : side && has('back') ? `B${side}` : side && has('side') ? `S${side}` : side ? `F${side}` : has('centre') ? 'FC' : '';
  // (with two behind, some call them side and others back)
  const other = {SL: 'BL', SR: 'BR', BL: 'SL', BR: 'SR'}[of];
  return present.includes(of) ? of : present.includes(other) ? other : '';
}

// The speakers in the order of a WAV file, and their bits
const BITS = {FL: 1, FR: 2, FC: 4, LFE: 8, BL: 0x10, BR: 0x20, BC: 0x100, SL: 0x200, SR: 0x400};
/** The text that gives each speaker its file */
export function convolver(hertz, files, present) {
  const all = Object.keys(BITS).filter(n => present.includes(n)), zeros = all.map(() => 0).join(' ');
  return [`${hertz} ${all.length} ${all.length} ${all.reduce((sum, n) => sum | BITS[n], 0).toString(16).toUpperCase()}`, zeros, zeros,
    ...files.flatMap(f => [f.name, 0, `${all.indexOf(f.to)}.0`, `${all.indexOf(f.to)}.0`])].join('\n') + '\n';
}
const written = (name, text) => {
  const bytes = new TextEncoder().encode(text);
  return {name, size: bytes.length, bytes: async () => bytes, made: true};
};
/** What the names have in common, for somebody to know it again */
function common(files) {
  const all = files.map(f => f.name.replace(LISTED, ''));
  let n = 0;
  while (n < all[0].length && all.every(name => name[n] === all[0][n]))
    ++n;
  const name = all[0].slice(0, n).replace(/[\s_.,([{-]+$/, '');
  return name.length > 2 ? name : t('room');
}
/**
 * What to do with some files: {files, main}: these are sent, and the main one says the rest; or what has to be known
 * before: {missing: names}, {two: rate} (two files for the same rate), or {ask: files}: which speaker each one is for
 */
export function plan(all, present) {
  const has = name => all.some(f => same(f.name, name)), texts = all.filter(f => f.names);
  if (texts.length) {
    const called = texts.flatMap(f => f.names), missing = called.filter((n, i) => !has(n) && called.findIndex(m => same(m, n)) === i);
    if (missing.length)
      return {missing};
    const first = texts.filter(f => !called.some(n => same(n, f.name))), tops = first.length ? first : texts.slice(0, 1);
    const files = all.filter(f => tops.includes(f) || called.some(n => same(n, f.name)));
    const main = tops.length === 1 ? tops[0] : written(common(tops), tops.map(f => f.name).join('\n') + '\n');
    return {files: files.includes(main) ? files : [...files, main], main: main.name};
  }
  const rates = [...new Set(all.map(f => f.rate))], parts = [], more = [], ask = [];
  for (const hertz of rates) {
    const files = all.filter(f => f.rate === hertz);
    if (files.length === 1)
      parts.push(files[0].name);
    else if (files.some(f => f.channels > 1))
      return {two: hertz};
    else {
      const text = written(rates.length > 1 ? `${common(files)} ${hertz}.txt` : common(files), convolver(hertz, files, present));
      ask.push(...files);
      parts.push(text.name);
      more.push(text);
    }
  }
  if (parts.length > 1)
    more.push(written(common(all), parts.join('\n') + '\n'));
  const files = [...all, ...more];
  return {files, main: parts.length > 1 ? more.at(-1).name : parts[0], ...ask.length && {ask}};
}

// ------------------------------------------------------------------------------------------- the ones that come

const WHY = {large: () => t('room.why.large', {most: size(64e6)}), wave: () => t('room.why.wave'), long: () => t('room.why.long', {n: num(SECONDS)}),
  other: () => t('room.why.other'), damaged: () => t('room.why.damaged'), silent: () => t('room.why.silent'),
  speakers: () => t('room.why.speakers'), line: c => t('room.why.line', {line: num(c.line)}),
  missing: c => c.name ? t('room.why.missing', {name: c.name, line: num(c.line)}) : t('file.no'), stopped: () => t('file.no')};
let tray = null; // {files, sent: names, step: 'files', 'sending', 'reading', 'seen' or 'wrong', part, of, told, why}
const follows = new Set();
const tell = (one, more) => {
  if (one === tray)
    tray = {...one, ...more};
  follows.forEach(f => f());
  return tray;
};
const forget = () => {
  tray = null;
  follows.forEach(f => f());
};
const present = () => (state.speakers?.at || []).map(s => s.n);
const busy = () => ['sending', 'reading'].includes(tray?.step);
const pause = ms => new Promise(next => setTimeout(next, ms));

/** Whoever closed the panel is told that it goes on, and how it ends */
const end = (one, more, word) => {
  tell(one, more);
  if (!follows.size)
    say(word);
};
/** What came of an order that is not of a finger, in words */
const fails = came => ({level: t('no.level'), busy: t('room.full', {most: size(128e6), n: num(MANY)}), not: t('room.why.other')})[came] ??
  t('lost');

/** Sends what is not there yet, and asks what it does */
async function go(anew = false) {
  const {files, main} = plan(good(), present());
  let one = tell(tray, {step: 'sending', part: 0, of: '', told: null, why: ''});
  const sent = anew ? [] : one.sent.filter(name => files.some(f => f.name === name)), left = files.filter(f => f.made || !sent.includes(f.name));
  const all = left.reduce((sum, f) => sum + f.size, 0) || 1;
  let gone = 0;
  const wrong = (why, there = []) => end(one, {step: 'wrong', why, sent: there}, why);
  for (const f of left) {
    let came;
    try {
      came = await send('roomfile', await f.bytes(), [sent.length ? 'next' : 'first', f.name], p => {
        // (somebody thought better of it: the rest of it does not go)
        if (one !== tray)
          throw new Error('left');
        one = tell(one, {part: (gone + p * f.size) / all, of: f.name});
      });
    } catch {
      return one === tray && wrong(t('file.no'));
    }
    if (one !== tray)
      return;
    if (came !== 'done')
      return wrong(fails(came));
    gone += f.size;
    sent.push(f.name);
  }
  one = tell(one, {step: 'reading', sent});
  let came = await pull('roomlook', main);
  // (the player keeps them for some minutes only, and of one phone at a time)
  if (came === 'nothing' && !anew)
    return one === tray && go(true);
  for (const from = performance.now(); one === tray && ['done', 'busy', 'lost'].includes(came) && performance.now() - from < 90000;) {
    await pause(250);
    came = await pull('roomlook', '');
  }
  if (one !== tray)
    return;
  if (came?.now)
    return end(one, {step: 'seen', told: came.now}, t('room.ready'));
  wrong(came?.why ? WHY[came.why]?.(came) || t('file.no') : fails(came), came?.why ? sent : []);
}
const good = () => tray.files.filter(f => !f.why);
/** With nothing left to ask, on it goes */
const next = () => {
  const p = good().length && plan(good(), present());
  if (p && !p.missing && !p.two && !p.ask)
    go();
};
/** Files that somebody brought. They go with those of before, if these were waiting for something */
export async function bring(some) {
  if (busy())
    return say(t('no.busy'));
  const came = await Promise.all(some.slice(0, MANY).map(look)).catch(() => null);
  if (!came)
    return say(t('file.no'));
  const waits = tray && (tray.step === 'files' || tray.step === 'wrong' && came.some(f => tray.files.some(o => same(o.name, f.name))));
  const kept = waits ? tray.files.filter(o => !o.why && !came.some(f => same(f.name, o.name))) : [];
  // (of two with the same name, the last one)
  const files = [...kept, ...came].filter((f, i, all) => !all.some((o, k) => k > i && same(o.name, f.name))), here = present();
  for (const f of files)
    if (f.channels === 1 && !f.to) {
      const to = guess(f.name, here);
      f.to = files.some(o => o !== f && o.rate === f.rate && o.to === to) ? '' : to;
    }
  tray = {files, sent: waits ? tray.sent.filter(name => kept.some(f => f.name === name)) : [], step: 'files'};
  if (files.reduce((sum, f) => sum + (f.why ? 0 : f.size), 0) > MOST_ALL || files.length > MANY)
    tray = {...tray, step: 'wrong', why: fails('busy')};
  else
    next();
  follows.forEach(f => f());
}

/** The panel's part of them */
function coming() {
  const node = el('div', {role: 'status'});
  const about = f => f.why ? WHY[f.why]() : f.names ? t('room.names', {n: num(f.names.length)})
    : [rate(f.rate), t('room.long', {n: num(f.points)}), f.channels > 1 && t('room.channels', {n: num(f.channels)})].filter(Boolean).join(', ');
  const use = async () => {
    const place = state.room?.place || '', mine = tray, came = await order('roomdo', ['use', place]);
    // (it was too long ago: once more, that is all)
    if (came === 'nothing' && state.room?.place === place && mine === tray)
      return go(true);
    if (!done(came))
      return;
    forget();
    say(t('room.used'));
  };
  const more = () => button({name: t('room.add'), icon: 'send', class: 'btn', run: () => pickFiles(TAKES, bring)});
  const line = (f, p) => {
    const here = present(), of = p?.ask?.includes(f), taken = to => p.ask.some(o => o !== f && o.rate === f.rate && o.to === to);
    const which = of && el('select', {'aria-label': t('room.whose', {name: f.name}), on: {change: () => {
      f.to = which.value;
      tell(tray);
    }}}, el('option', {value: '', text: t('room.which'), selected: !f.to}),
    ...here.map(n => el('option', {value: n, text: speaker(n), selected: f.to === n, disabled: taken(n)})));
    return el('div', {class: 'row'}, el('span', {class: 'm'}, el('b', {text: f.name, dir: 'auto'}), el('small', {text: about(f)})), which,
      button({name: t('room.leave', {name: f.name}), icon: 'x', bare: true, class: 'round', run: () => {
        const files = tray.files.filter(o => o !== f);
        if (!files.length)
          return forget();
        tell(tray, {files, step: 'files'});
        next();
      }}));
  };
  return {node, update() {
    const c = tray, waits = c?.step === 'files' || c?.step === 'wrong', p = waits && good().length ? plan(good(), present()) : null;
    fill(node, [c?.step, c?.files.map(f => [f.name, f.why, f.to]), c?.why, p?.missing, p?.two, state.room?.place, present()], () => {
      if (!c)
        return null;
      if (c.step === 'sending' || c.step === 'reading')
        return el('div', {class: 'came'}, el('b', {dir: 'auto'}), el('progress', {max: 1}), el('div', {class: 'acts'},
          button({name: t('cancel'), class: 'btn', run: forget})));
      if (c.step === 'seen')
        return el('div', {class: 'came'}, el('b', {text: c.told.name, dir: 'auto'}), does(c.told), el('div', {class: 'acts'},
          c.told.fits && button({name: state.room?.place ? t('room.use', {name: state.room.place}) : t('room.use.it'), class: 'btn on', run: use}),
          button({name: c.told.fits ? t('lut.later') : t('close'), class: 'btn', run: forget})));
      const ready = p?.ask?.every(f => f.to);
      return el('div', {class: 'came'}, c.why && note(c.why), el('div', {class: 'files'}, ...c.files.map(f => line(f, p))),
        p?.missing && note(t('room.missing', {list: list(p.missing.slice(0, 8))})), p?.two && note(t('room.two', {rate: rate(p.two)})),
        p?.ask && el('p', {class: 'soft', text: t('room.ask')}),
        el('div', {class: 'acts'}, p?.ask && button({name: t('room.see'), class: 'btn on', disabled: !ready, run: () => go()}), more(),
          button({name: t('cancel'), class: 'btn', run: forget})));
    });
    const bar = node.querySelector('progress');
    if (!bar)
      return;
    set(node.querySelector('b'), {text: c.step === 'reading' ? t('room.reading') : t('lut.sending', {name: c.of || c.files[0]?.name || ''})});
    if (c.step === 'reading')
      bar.removeAttribute('value');
    else
      bar.value = c.part;
  }};
}

// ------------------------------------------------------------------------------------------- the panel, and its part of Sound

/** What the player says of the one in use, asked for again when it is another one or for another output: paint(told) */
function used(paint) {
  let v = null;
  return async () => {
    const r = state.room;
    if (!r || r.v === v)
      return;
    const mine = v = r.v, came = r.name === undefined ? {} : await pull('room');
    if (mine !== v)
      return;
    if (typeof came === 'string') // (it could not be asked: once more, later)
      return v = null;
    paint(came.now || null);
  };
}
const ask = async what => done(await order('roomdo', [what, state.room?.place || '']));

const EXAMPLE = ['48000 6 6 3F', '0 0 0 0 0 0', '0 0 0 0 0 0', 'Left.wav', '0', '0.0', '0.0', 'Right.wav', '0', '1.0', '1.0'].join('\n');

let shown = null;
/** \param files those that somebody let go on the page */
export function correction(shell, files) {
  // (it is open, and it may be waiting for these)
  if (files && shown && isOver(shown))
    return bring(files);
  const rests = el('div'), told = el('div'), mine = el('section', {hidden: true}), came = coming();
  const on = toggle({name: t('room.on'), run: yes => ask(yes ? 'on' : 'off')});
  const undo = button({name: t('undo'), icon: 'undo', class: 'btn', run: () => ask('undo')});
  const sure = el('div'), out = button({name: t('room.out'), icon: 'x', class: 'btn', run: () =>
    question(sure, t('room.out.sure'), t('room.out.yes'), () => ask('out'))});
  const title = el('b', {dir: 'auto'}), again = el('div', {class: 'acts'}, undo);
  mine.append(el('div', {class: 'came'}, title, told), el('div', {class: 'group'}, on.node), el('div', {class: 'acts'}, out), sure);
  const drop = el('button', {type: 'button', class: 'drop', on: {click: () => pickFiles(TAKES, bring)}}, icon('send'),
    el('b', {text: t('room.drop')}), el('small', {text: t('room.drop.what')}),
    el('small', {text: t('room.drop.most', {most: size(64e6), n: num(SECONDS)})}));
  const more = button({name: '', class: 'link', run: () => {
    advanced.use(!advanced.on());
    paint();
  }});
  const deep = el('div', {}, opener(t('room.text'), t('room.text.help'), el('p', {class: 'cap', text: t('room.text.why')}),
    el('pre', {class: 'log', dir: 'ltr', text: EXAMPLE}), button({name: t('copy'), class: 'btn', run: () => copy(EXAMPLE)}),
    el('p', {class: 'cap', text: t('room.text.rates')})));
  const update = used(now => fill(told, now, () => now && does(now)));
  function paint() {
    const r = state.room || {}, has = r.name !== undefined;
    fill(rests, !!state.sound?.asis, () => state.sound?.asis && note(t('room.asis')));
    hide(mine, !has);
    if (!has)
      fill(sure, '', () => null);
    set(title, {text: r.name || ''});
    on.set({on: r.on, help: t('room.of', {name: r.place || ''})});
    hide(again, !r.undo);
    // (while some are here, they say what is next)
    hide(drop, !!tray);
    set(drop, {disabled: r.can === false});
    set(more, {'aria-expanded': String(advanced.on())});
    set(more.lastChild, {text: advanced.on() ? t('advanced.less') : t('advanced')});
    hide(deep, !advanced.on());
    came.update();
    update();
  }
  const node = shown = sheet(t('room'), [el('p', {class: 'soft', text: t('room.what')}), rests, mine, again, came.node, drop,
    opener(t('room.how'), '', el('p', {class: 'cap', text: t('room.how.why')})), more, deep], () => {
    follows.delete(paint);
    if (tray && !busy())
      tray = null;
  });
  follows.add(paint);
  follow(node, paint);
  if (files)
    bring(files);
}

export function room(shell) {
  const on = el('button', {type: 'button', role: 'switch', 'aria-checked': 'false', 'aria-label': t('room.on'), class: 'only',
    on: {click: () => ask(state.room?.on ? 'off' : 'on')}}, el('span', {class: 'sw'}));
  const what = el('p', {class: 'cap', dir: 'auto'}), told = el('div'), open = button({name: '', class: 'btn', run: () => shell.room()});
  const measure = button({name: t('measure.open'), icon: 'sound', class: 'btn', run: () => shell.measure()});
  const node = el('section', {}, el('div', {class: 'h2r'}, el('h2', {text: t('room')}), on), told, what, el('div', {class: 'acts'}, measure, open));
  const update = used(now => fill(told, now, () => {
    const some = now?.fits ? now.speakers.filter(s => s.curve) : [];
    return some.length > 0 && response(() => some, () => 0, undefined, null, {most: 5, least: -25, name: t('room.curve')}).node;
  }));
  return {node, update() {
    const r = state.room, has = r?.name !== undefined;
    hide(node, !r?.can);
    hide(measure, !state.measure?.can);
    hide(on, !has);
    set(on, {'aria-checked': String(!!r?.on)});
    set(what, {text: has ? r.name : t('room.what')});
    // (off, what it would do rests)
    set(told, {class: r?.on ? null : 'rests'});
    set(open.lastChild, {text: has ? t('room.open') : t('room.bring')});
    update();
  }};
}
