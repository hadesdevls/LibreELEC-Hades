// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The speakers, where they are in the room: a sound in each one, how loud it is, how far, and what it does with the bass.
// All of it is of the output that the sound goes to now, and the player does nothing if it is another one by then
// (WebSpeakers.cpp).
import {el, set, fill, hide, button, say, buzz} from './dom.js';
import {state, order} from './link.js';
import {row, slider, toggle, choose, sure, cap, num} from './kit.js';
import {plays} from './now.js';
import {db} from './curve.js';
import {t} from './text.js';

const SPEAKERS = {FL: () => t('spk.fl'), FR: () => t('spk.fr'), FC: () => t('spk.fc'), LFE: () => t('spk.lfe'), SL: () => t('spk.sl'),
  SR: () => t('spk.sr'), BL: () => t('spk.bl'), BR: () => t('spk.br'), BC: () => t('spk.bc')};
export const speaker = name => SPEAKERS[name]?.() || name;
const PLACES = {FL: [13, 23], FR: [87, 23], FC: [50, 16], LFE: [31, 17], SL: [11, 50], SR: [89, 50], BL: [24, 77], BR: [76, 77], BC: [50, 78]};
const LETTERS = {FL: 'L', FR: 'R', FC: 'C', LFE: 'SUB', SL: 'SL', SR: 'SR', BL: 'BL', BR: 'BR', BC: 'BC'};
const GROUPS = {front: () => t('spk.front'), centre: () => t('spk.fc'), side: () => t('spk.side'), back: () => t('spk.back')};

// (as on the TV, and as far as Kodi takes them: HadesSpeakers.cpp)
const MOST_DB = 12, CUTS = [40, 50, 60, 70, 80, 90, 100, 110, 120, 150, 200], USUAL = 80;
/** The distances that a finger goes through: near ones a step at a time, and far ones faster */
const steps = (from, to, by) => Array.from({length: Math.round((to - from) / by)}, (_, i) => +(from + i * by).toFixed(1));
const METRES = [...steps(.3, 6, .1), ...steps(6, 10, .2), ...steps(10, 20.5, .5)];
/** 2.4 m, 7.9 ft, 7.0 ms: what the sound takes to come */
const far = m => t('spk.far.is', {m: num(m, 1), ft: num(m / .3048, 1), ms: num(m / .343, 1)});
const TURN_MS = 2000; // each one, when all of them sound in turn: less than what the player goes on by itself

const words = {level: () => t('no.level'), busy: () => t('no.busy'), nothing: () => t('sound.else'), not: () => t('set.not'), late: () => ''};
/** What came of something of an output; 'nothing': the sound goes to another one by now */
export function done(came) {
  if (came === 'done')
    return true;
  const word = words[came] ? words[came]() : t('lost');
  if (word)
    say(word);
  return false;
}

/** Whether a value goes on with the change before: since a finger came down, or with the keys of a moment */
function further(input) {
  let since = -Infinity, held = false;
  input.addEventListener('pointerdown', () => {
    since = -Infinity;
    held = true;
  });
  for (const end of ['pointerup', 'pointercancel'])
    input.addEventListener(end, () => held = false);
  return () => {
    const now = performance.now(), same = now - since < 1500 || held && since > 0;
    since = now;
    return same;
  };
}

export function speakers() {
  let mine = null, turn = 0, metres = METRES;
  const now = () => state.speakers || {}, one = () => now().at?.find(s => s.n === mine);
  const put = async (name, value, goes = false) => done(await order('speakerto', [name, `${value} ${+goes} ${now().place || ''}`]));
  const all = async what => done(await order('speakersdo', [what, now().place || '']));

  // ---- where they are
  const box = el('div', {class: 'room', dir: 'ltr'}), says = el('p', {class: 'cap', role: 'status'});
  const hear = async i => {
    if (plays())
      return false;
    buzz(8);
    const came = await order('speaker', i);
    // (something began to play meanwhile)
    if (came === 'nothing')
      say(t('spk.busy'));
    else
      done(came);
    return came === 'done';
  };
  const hush = () => {
    ++turn;
    paint();
  };
  const round = async () => {
    const my = ++turn;
    for (let i = 0; i < (now().at?.length || 0) && my === turn && node.isConnected; ++i) {
      mine = now().at[i].n;
      around = my;
      paint();
      if (!await hear(i))
        break;
      await new Promise(next => setTimeout(next, TURN_MS));
    }
    if (my === turn)
      hush();
  };
  let around = -1;
  const test = button({name: '', icon: 'speaker', class: 'btn', run: () => {
    if (around !== turn)
      return round();
    hush();
    order('speaker', -1);
  }});

  // ---- the one that somebody chose
  const title = el('h3', {dir: 'auto'});
  const loud = slider({name: t('spk.level'), min: -MOST_DB, max: MOST_DB, step: .5, zero: 0, words: db,
    run: v => put(`${mine.toLowerCase()}.db`, v, louder())}), louder = further(loud.input);
  const away = slider({name: t('spk.far'), help: t('spk.far.why'), min: 0, max: METRES.length - 1, words: i => far(metres[i]),
    run: i => put(`${mine.toLowerCase()}.metres`, metres[i], farther())}), farther = further(away.input);
  const hand = el('div', {class: 'group'}, title, loud.node, away.node);

  // ---- the bass
  const groups = Object.entries(GROUPS).map(([id, name], i) => {
    const line = row({name: name(), run: () => {
      const cut = now().cuts[i], some = CUTS.includes(cut) || !cut ? CUTS : [...CUTS, cut].sort((a, b) => a - b);
      choose(name(), [[0, t('spk.large'), t('spk.large.why')],
        ...some.map(n => [n, t('spk.small', {n: num(n)}), n === USUAL ? t('spk.small.usual') : ''])], cut, n => put(`${id}.cut`, n),
      cap(t('spk.bass.why')));
    }});
    return {id, line, set: cut => line.set({help: cut ? t('spk.small', {n: num(cut)}) : t('spk.large')})};
  });
  const ten = toggle({name: t('spk.ten'), help: t('spk.ten.why'), run: on => put('louder', +on)});
  const bass = el('div', {class: 'group'}, el('h3', {text: t('spk.bass')}), ...groups.map(g => g.line.node), ten.node);

  // ---- all of them
  const on = el('button', {type: 'button', role: 'switch', 'aria-checked': 'false', 'aria-label': t('spk.use'), class: 'only',
    on: {click: () => all(now().on ? 'off' : 'on')}}, el('span', {class: 'sw'}));
  const undo = button({name: t('undo'), icon: 'undo', class: 'btn', run: () => all('undo')});
  const normal = button({name: t('spk.normal'), class: 'btn', run: () => sure(t('spk.normal'), t('spk.normal.sure'), t('spk.normal.yes'),
    () => all('normal'))});
  const lowered = cap(''), nosub = cap(t('spk.nosub')), whose = cap('');
  const values = el('div', {}, hand, bass, nosub, lowered, el('div', {class: 'acts'}, undo, normal), whose);

  const node = el('section', {}, el('div', {class: 'h2r'}, el('h2', {text: t('speakers')}), on), box, says, el('div', {class: 'acts'}, test), values);
  let rests = false;
  function paint() {
    const {at = [], cuts = [], speaks = -1, sub} = now(), playing = plays(), i = at.findIndex(s => s.n === mine);
    const uneven = at.some(s => s.m !== at[0].m);
    fill(box, at.map(s => s.n), () => [el('span', {class: 'tv'}), el('span', {class: 'me', text: t('spk.you')}), ...at.map(({n}) => {
      const [x, y] = PLACES[n] || [50, 68];
      const one = el('button', {type: 'button', class: 'spk', 'aria-label': speaker(n), on: {click: () => {
        mine = n;
        ++turn;
        paint();
        hear(now().at.findIndex(s => s.n === n));
      }}}, el('span', {text: LETTERS[n] || n}), el('small'));
      one.style.left = x + '%';
      one.style.top = y + '%';
      return one;
    })]);
    box.querySelectorAll('.spk').forEach((spot, k) => {
      set(spot, {'aria-pressed': String(k === i), 'data-speaks': k === speaks});
      // (how it is, where it is not as it comes; off, it rests)
      set(spot.lastChild, {class: now().on ? null : 'rests',
        text: [at[k].db && db(at[k].db), uneven && t('spk.m', {n: num(at[k].m, 1)})].filter(Boolean).join('\n')});
    });
    set(says, {text: playing ? t('spk.over') : speaks >= 0 && at[speaks] ? t('spk.now', {name: speaker(at[speaks].n)}) : t('spk.tap')});
    hide(test.parentNode, playing || !at.length);
    set(test.lastChild, {text: around === turn ? t('spk.stop') : t('spk.all')});
    hide(on, !now().any);
    set(on, {'aria-checked': String(!!now().on), disabled: rests});
    hide(values, !now().can);
    set(values, {class: rests ? 'rests' : null, inert: rests});
    hide(hand, i < 0);
    if (i >= 0) {
      set(title, {text: speaker(mine)});
      loud.set({value: at[i].db});
      // (one that the TV has between two of them is one more)
      if (!away.held())
        metres = METRES.includes(at[i].m) ? METRES : [...METRES, at[i].m].sort((a, b) => a - b);
      away.set({min: 0, max: metres.length - 1, value: metres.indexOf(at[i].m)});
    }
    hide(bass, !sub);
    hide(nosub, sub);
    groups.forEach((g, k) => {
      hide(g.line.node, !at.some(s => s.g === g.id));
      g.set(cuts[k]);
    });
    hide(ten.node, !now().bass);
    ten.set({on: now().louder});
    set(lowered, {text: now().on && now().lowered > .05 ? t('eq.lowered', {n: t('db', {n: num(now().lowered, 1)})}) : ''});
    hide(lowered, !lowered.textContent);
    hide(undo, !now().undo);
    hide(normal, !now().any);
    set(whose, {text: t('spk.whose', {name: now().place || ''})});
  }
  return {node, update(asis = false) {
    rests = asis;
    hide(node, !state.speakers);
    paint();
  }};
}
