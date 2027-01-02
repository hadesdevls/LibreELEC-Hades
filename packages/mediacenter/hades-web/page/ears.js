// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The head that the headphones play with, chosen by ear: a sound goes around who listens, and the drawing says where it
// should be heard. The player has the sound and the heads, and reads the file of measurements that somebody brings
// (WebEars.cpp); what is said of each one is here.
import {el, set, fill, hide, button, icon, sheet, say} from './dom.js';
import {state, order, send} from './link.js';
import {note, cap, num, size, radios, radio, pickFiles, question, opener, row, toggle} from './kit.js';
import {putSetting} from './setting.js';
import {done} from './speakers.js';
import {follow} from './tracks.js';
import {t} from './text.js';

const MOST = 64 << 20; // bytes of a file (Orders.h: MOST_UPLOAD)
const SETTING = 'audiooutput.hadesbinaural';
const OWN = [() => t('ears.own'), () => t('ears.own.small'), () => t('ears.own.large')];
const ABOUT = [() => t('ears.first.why'), () => t('ears.small.why'), () => t('ears.large.why')];
/** The room around who listens (AE::EARS::ROOMS) */
const ROOMS = [() => t('ears.room.off'), () => t('ears.room.soft'), () => t('ears.room.wide')];
const ROOM_WHY = [() => t('ears.room.off.why'), () => t('ears.room.soft.why'), () => t('ears.room.wide.why')];
const WHY = {other: () => t('ears.why.other'), unknown: () => t('ears.why.unknown'), large: () => t('ears.why.large'),
  nohead: () => t('ears.why.nohead'), few: () => t('ears.why.few'), wrong: () => t('ears.why.wrong'), full: () => t('ears.why.full'),
  write: () => t('save.no')};
/** The number of one of the people's heads that the player has (AEHeadStore.cpp: IdOf), or nothing */
const numbered = id => /^hades-(\d+)$/.exec(id)?.[1];
const named = (id = state.ears?.now) => numbered(id) ? t('ears.head', {n: num(+numbered(id))})
  : OWN[id]?.() || state.ears?.heads?.find(h => h.id === id)?.name || '';

// The way of the sound (AEHead.cpp: WALK): once around, to the right first, and then over the head, a place each quarter
// of a second. [degrees to the right, degrees up]
const OVER = [[0, 20], [0, 40], [0, 60], [0, 90], [180, 60], [180, 40], [180, 0]], EACH = .25;
/** Where it is after so many seconds: {x, y: from -1 to 1, up: from 0 to 1, word}, or null */
export function where(at) {
  const step = Math.round(at / EACH - 1), around = Math.min(Math.max(step, 0), 24) * 15;
  if (at < 0 || step > 24 + OVER.length)
    return null;
  return spot(...step <= 24 ? [around, 0] : OVER[Math.min(step - 25, OVER.length - 1)]);
}
/** ... and of so many degrees to the right, and up */
function spot(to, up) {
  const side = (to + 360) % 360, turn = Math.PI / 180, away = Math.min(side, 360 - side);
  const word = up >= 60 ? 'above' : away <= 45 ? up >= 30 ? 'high' : 'front' : away >= 135 ? 'behind' : side < 180 ? 'right' : 'left';
  return {x: Math.sin(side * turn) * Math.cos(up * turn), y: -Math.cos(side * turn) * Math.cos(up * turn), up: Math.sin(up * turn), word};
}
const WORDS = {front: () => t('ears.front'), right: () => t('ears.right'), behind: () => t('ears.behind'), left: () => t('ears.left'),
  above: () => t('ears.above'), high: () => t('ears.high')};

/** Who listens, from above, and the sound */
function around() {
  const dot = el('i'), word = el('p', {class: 'lead', role: 'status'});
  const ring = el('div', {class: 'ears', dir: 'ltr', 'aria-hidden': 'true'}, el('span', {class: 'head'}), dot);
  return {node: el('div', {}, ring, word), update() {
    const {at = -1, guide} = state.ears || {};
    const there = !guide?.question ? where(at) : guide.side === undefined ? null : spot(guide.side, guide.up);
    ring.classList.toggle('on', !!there);
    if (there) {
      dot.style.setProperty('--x', there.x.toFixed(3));
      dot.style.setProperty('--y', there.y.toFixed(3));
      dot.style.setProperty('--up', there.up.toFixed(3));
    }
    set(word, {text: there ? WORDS[there.word]() : ''});
  }};
}

/** The questions that end with the head of whoever answers them (HadesEars.h: CFinding): the same sound with two of them,
 *  and at the end the one that was found beside the one that there was. Then, the room around it. To touch a card is to hear it */
function finding() {
  const tell = async (name, text = '') => done(await order('earsdo', [name, String(text)]));
  const step = el('p', {class: 'cap', role: 'status'}), ask = el('p', {class: 'lead'}), cards = el('div');
  const best = button({name: '', icon: 'tick', class: 'btn on wide', run: () => tell('say', state.ears.guide.hears)});
  const none = button({name: t('ears.find.none'), class: 'btn', run: () => tell('say', 2)});
  const back = button({name: '', icon: 'undo', class: 'btn', run: () => tell('back')});
  const node = el('div', {hidden: true}, step, ask, cards, best, el('div', {class: 'acts'}, none, back));
  return {node, update() {
    const g = state.ears?.guide, ends = g && !g.question, same = ends && !g.rooms && g.found === g.had;
    hide(node, !g);
    if (!g)
      return;
    set(step, {text: ends ? '' : t('ears.find.step', {n: num(g.question), of: num(g.of)})});
    hide(step, ends);
    set(ask, {text: !ends ? t('ears.find.ask') : g.rooms ? t('ears.find.room') : g.none ? t('ears.find.any')
      : t('ears.find.end', {name: named(g.found)})});
    fill(cards, ends && [g.found, g.had, g.none, g.rooms], () => {
      const had = [named(g.had), t('ears.find.had')];
      const all = !ends ? [[num(1)], [num(2)]] : g.rooms ? ROOMS.map((name, i) => [name(), i === g.had && t('ears.find.had')])
        : same ? [had] : [[named(g.found), !g.none && t('ears.find.found')], had];
      const two = radios(t('ears'), all.map(([name, help], i) => el('button', {type: 'button', role: 'radio',
        on: {click: () => tell('hear', i)}}, el('b', {text: name, dir: 'auto'}), help && el('small', {text: help}))));
      two.className = g.rooms ? 'duel three' : 'duel';
      return two;
    });
    cards.querySelectorAll('button').forEach((one, i) => set(one, {'aria-checked': String(i === g.hears)}));
    set(best.lastChild, {text: !ends || g.rooms ? t('ears.find.best') : t('ears.find.keep', {name: named(g.hears ? g.had : g.found)})});
    hide(none, ends);
    set(back.lastChild, {text: t(g.question === 1 ? 'cancel' : 'back')});
  }};
}

let sending = null; // the name of the file that goes, and how much of it has gone
/** The measurements of a head, in a file of this phone */
export async function bring([file], paint = () => {}) {
  if (sending)
    return say(t('no.busy'));
  if (file.size > MOST)
    return say(t('file.large', {most: size(64e6)}));
  sending = {name: file.name, part: 0};
  paint();
  let came;
  try {
    came = await send('earsin', new Uint8Array(await file.arrayBuffer()), ['head', file.name.normalize('NFC')], part => {
      sending = {name: file.name, part};
      paint();
    });
  } catch {
    came = null;
  }
  sending = null;
  paint();
  if (came?.id)
    return say(t('ears.added'));
  if (came?.why)
    return sheet(t('ears.not'), [el('p', {text: WHY[came.why]?.() || t('file.no')}), cap(t('ears.same'))]);
  say(came === 'busy' ? t('no.busy') : came === 'level' ? t('no.level') : t('file.no'));
}

/** The panel. \param files those that somebody let go on the page */
export function ears(shell, files) {
  const drawn = around(), asks = finding(), film = el('div'), all = el('div'), room = el('div');
  const coming = el('div', {role: 'status'}), sure = el('div');
  const listen = button({name: t('ears.listen'), icon: 'speaker', class: 'btn on wide', run: async () =>
    done(await order('earsdo', [state.ears?.at >= 0 ? 'stop' : 'listen', '']))});
  const find = button({name: t('ears.find'), icon: 'ears', class: 'btn wide', run: async () => done(await order('earsdo', ['find', '']))});
  const use = async id => done(await order('earsdo', ['use', String(id)]));
  const add = button({name: t('ears.add'), icon: 'send', class: 'btn', run: () => pickFiles('.sofa', some => bring(some, paint), false)});
  const out = button({name: t('ears.out'), icon: 'x', class: 'btn', run: () => question(sure, t('ears.out.sure', {name: named()}),
    t('ears.out.yes'), async () => done(await order('earsdo', ['out', state.ears.now])))});
  function paint() {
    const e = state.ears || {}, on = e.at >= 0;
    drawn.update();
    asks.update();
    for (const one of rest)
      hide(one, !!e.guide);
    fill(film, !!e.film, () => e.film && note(t('ears.film')));
    hide(listen, !!e.film || !!e.guide);
    hide(finds, !!e.film || !!e.guide);
    hide(drawn.node, !!e.film);
    set(listen.lastChild, {text: on ? t('ears.stop') : t('ears.listen')});
    // (the other sizes of the first one, only for who has one of them: AE::EARS::SIZES)
    const own = [0, 1, 2].filter(i => !i || e.now === String(i)), ours = Array.from({length: e.ours || 0}, (_, i) => `hades-${i + 1}`);
    fill(all, [e.now, e.ours, e.heads], () => radios(t('ears'), [
      ...own.map(i => radio({name: OWN[i](), help: ABOUT[i](), on: e.now === String(i), run: () => use(i)})),
      ...ours.map((id, i) => radio({name: named(id), help: t(i ? 'ears.head.why' : 'ears.head.first'), on: e.now === id, run: () => use(id)})),
      ...(e.heads || []).map(h => radio({name: h.name, help: [h.about, !h.up && t('ears.flat')].filter(Boolean).join('. '), on: e.now === h.id,
        run: () => use(h.id)}))]));
    fill(room, e.room, () => e.room !== undefined && [el('h2', {text: t('ears.room')}), cap(t('ears.room.why')), radios(t('ears.room'),
      ROOMS.map((name, i) => radio({name: name(), help: ROOM_WHY[i](), on: e.room === i,
        run: async () => done(await order('earsdo', ['room', String(i)]))})))]);
    hide(out, !e.heads?.some(h => h.id === e.now));
    fill(coming, sending?.name, () => sending && el('div', {class: 'came'}, el('b', {text: t('lut.sending', {name: sending.name}), dir: 'auto'}),
      el('progress', {max: 1})));
    const bar = coming.querySelector('progress');
    // (once all of it is there, it is read, and there is nothing to say of how long)
    if (bar && sending.part < 1)
      bar.value = sending.part;
    else
      bar?.removeAttribute('value');
    set(add, {disabled: !!sending});
  }
  const finds = el('div', {}, find, cap(t('ears.find.why')));
  const rest = [el('p', {class: 'soft', text: t('ears.what')}), all, coming, el('div', {class: 'acts'}, add, out), sure, room,
    el('div', {}, opener(t('ears.sofa'), '', cap(t('ears.sofa.why')), cap(t('ears.from'))))];
  const node = sheet(t('ears'), [rest[0], film, drawn.node, asks.node, listen, finds, ...rest.slice(1)], () => {
    if (state.ears?.at >= 0 || state.ears?.guide)
      order('earsdo', ['stop', '']);
  });
  follow(node, paint);
  if (files)
    bring(files, paint);
}

/** Its part of the section Sound */
export function headphones(shell) {
  const on = toggle({name: t('ears.on'), help: t('ears.on.why'), icon: 'ears', run: yes => putSetting(SETTING, String(yes))});
  const which = row({icon: 'tuning', name: t('ears'), run: () => shell.ears()});
  const node = el('section', {}, el('h2', {text: t('ears.title')}), el('div', {class: 'group'}, on.node, which.node));
  return {node, update() {
    const e = state.ears;
    hide(node, !e?.can);
    on.set({on: !!e?.on});
    which.set({value: named()});
    hide(which.node, !e?.on);
  }};
}
