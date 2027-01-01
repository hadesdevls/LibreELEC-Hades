// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The speakers, where they are in the room: a sound in each one, how loud it is, how far, and what it does with the bass.
// All of it is of the output that the sound goes to now, and the player does nothing if it is another one by then
// (WebSpeakers.cpp).
import {el, set, fill, hide, button, say, buzz} from './dom.js';
import {state, order} from './link.js';
import {row, slider, toggle, choose, sure, cap, num, last} from './kit.js';
import {plays} from './now.js';
import {db} from './curve.js';
import {roomView, spots, inOrder} from './roomview.js';
import {t} from './text.js';

const SPEAKERS = {FL: () => t('spk.fl'), FR: () => t('spk.fr'), FC: () => t('spk.fc'), LFE: () => t('spk.lfe'), SL: () => t('spk.sl'),
  SR: () => t('spk.sr'), BL: () => t('spk.bl'), BR: () => t('spk.br'), BC: () => t('spk.bc'), TFL: () => t('spk.tfl'), TFR: () => t('spk.tfr'),
  TBL: () => t('spk.tbl'), TBR: () => t('spk.tbr')};
const ZONES = {front: () => t('heard.zone.front'), sides: () => t('heard.zone.sides'), back: () => t('heard.zone.back'),
  above: () => t('heard.zone.above'),
  bass: () => t('heard.zone.bass'), other: () => t('heard.zone.other')};
export const zoneName = zone => ZONES[zone]();
/** Its name; one that few rooms have, by the part of the room that it is in */
export const speaker = name => SPEAKERS[name]?.() || (([{short, zone}]) => `${zoneName(zone)} (${short})`)(spots([name]));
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

export function speakers(shell) {
  let mine = null, turn = 0, metres = METRES;
  const now = () => state.speakers || {}, one = () => now().at?.find(s => s.n === mine);
  const put = async (name, value, goes = false) => done(await order('speakerto', [name, `${value} ${+goes} ${now().place || ''}`]));
  const all = async what => done(await order('speakersdo', [what, now().place || '']));

  // ---- where they are
  const says = el('p', {class: 'cap', role: 'status'}), goes = last((name, metres, more) => put(`${name.toLowerCase()}.metres`, metres, more));
  const place = n => n && pickOne(n), box = roomView({pick: place, move: (name, metres, more) => {
    set(howFar, {text: t('spk.m', {n: num(metres, 1)})});
    goes(name, metres, more);
  }, above: true, corner: false, snap: m => METRES.reduce((best, one) => Math.abs(one - m) < Math.abs(best - m) ? one : best)});
  // (over the drawing, where the hand that is on it does not cover them: the one that is chosen, how far and how loud)
  const who = el('h3', {dir: 'auto'}), howFar = el('span', {class: 'num'}), howLoud = el('span', {class: 'num'});
  const isSo = el('p', {class: 'so'}, howFar, howLoud), stage = el('div', {class: 'place'}, el('div', {class: 'told'},
    el('div', {}, who, isSo, says), box.top), box.node), scene = el('div', {class: 'roomy'}, stage);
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
  const pickOne = n => {
    mine = n;
    ++turn;
    paint();
    hear(now().at.findIndex(s => s.n === n));
  };
  const title = el('h3', {dir: 'auto'});
  const loud = slider({name: t('spk.level'), min: -MOST_DB, max: MOST_DB, step: .5, zero: 0, words: db,
    run: v => put(`${mine.toLowerCase()}.db`, v, louder())}), louder = further(loud.input);
  const away = slider({name: t('spk.far'), help: t('spk.far.why'), min: 0, max: METRES.length - 1, words: i => far(metres[i]),
    run: i => put(`${mine.toLowerCase()}.metres`, metres[i], farther())}), farther = further(away.input);
  const turned = toggle({name: t('measure.turn'), help: t('measure.turn.why'), run: on => put(`${mine.toLowerCase()}.turned`, +on)});
  const hand = el('div', {class: 'group'}, title, loud.node, away.node, turned.node);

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
  // (how far and how loud each one is, is what the microphone of a phone tells)
  const measured = button({name: t('measure.open'), icon: 'sound', class: 'btn', run: () => shell.measure()});
  const normal = button({name: t('spk.normal'), class: 'btn', run: () => sure(t('spk.normal'), t('spk.normal.sure'), t('spk.normal.yes'),
    () => all('normal'))});
  const lowered = cap(''), nosub = cap(t('spk.nosub')), whose = cap('');
  // (how each one is, where they are not all alike)
  const each = el('div', {class: 'group'}, el('div', {class: 'each', role: 'group', 'aria-label': t('speakers')}));
  const values = el('div', {}, hand, each, bass, nosub, lowered, el('div', {class: 'acts'}, normal), whose);

  // (what a finger moves in the room, it can take back right there)
  const node = el('section', {}, el('div', {class: 'h2r'}, el('h2', {text: t('speakers')}), on), scene,
    el('div', {class: 'acts'}, test, undo, measured), values);
  let rests = false;
  function paint() {
    hide(measured, !state.measure?.can);
    const {at = [], cuts = [], speaks = -1, sub} = now(), playing = plays(), i = at.findIndex(s => s.n === mine);
    const all = inOrder(at.map(s => s.n)).map(n => at.find(s => s.n === n)), metre = s => t('spk.m', {n: num(s.m, 1)});
    box.set({chosen: mine, list: all.map(s => ({n: s.n, name: speaker(s.n), metres: now().can && !rests ? s.m : 0}))});
    hide(who, i < 0);
    hide(isSo, i < 0 || !now().can);
    set(says, {class: i < 0 ? 'cap' : 'cap sr'});
    set(stage, {class: now().on ? 'place' : 'place rests'});
    if (i >= 0) {
      set(who, {text: speaker(mine)});
      if (!box.held())
        set(howFar, {text: metre(at[i])});
      set(howLoud, {text: db(at[i].db)});
    }
    hide(each, !all.some(s => s.db || s.m !== at[0].m));
    fill(each.firstChild, all.map(s => s.n), () => spots(all.map(s => s.n)).map(({n, short}) =>
      el('button', {type: 'button', 'data-n': n, on: {click: () => place(n)}}, el('b', {text: short}),
        el('span', {class: 'num'}), el('span', {class: 'num'}))));
    all.forEach((s, k) => {
      const one = each.firstChild.children[k];
      set(one, {'aria-label': `${speaker(s.n)}, ${metre(s)}, ${db(s.db)}`, 'aria-pressed': String(s.n === mine)});
      set(one.children[1], {text: metre(s)});
      set(one.children[2], {text: db(s.db)});
    });
    box.speaks(at[speaks]?.n ?? null);
    set(says, {text: playing ? t('spk.over') : speaks >= 0 && at[speaks] ? t('spk.now', {name: speaker(at[speaks].n)}) : t('spk.tap')});
    hide(test, playing || !at.length);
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
      turned.set({on: !!at[i].turned});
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
    hide(undo, !now().undo || !now().can || rests);
    hide(test.parentNode, (playing || !at.length) && undo.hidden);
    hide(normal.parentNode, !now().any);
    set(whose, {text: t('spk.whose', {name: now().place || ''})});
  }
  return {node, choose(n) {
    mine = n;
    paint();
    node.scrollIntoView({behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth', block: 'start'});
  }, update(asis = false) {
    rests = asis;
    hide(node, !state.speakers);
    paint();
  }};
}
