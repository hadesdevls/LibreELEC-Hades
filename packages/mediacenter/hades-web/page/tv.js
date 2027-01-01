// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The television's own controls: its picture, its volume, its input and its power, and what goes with each kind of film.
// What it has, how each thing is called and what it can be come from the player (WebTv.cpp), which has it from the
// television itself. What is changed in its picture goes back by itself after some seconds unless somebody keeps it: the
// player counts them, so it goes back too if this page is closed.
import {el, set, fill, hide, button, icon, sheet, say} from './dom.js';
import {order, pull} from './link.js';
import {every, note, cap, question} from './kit.js';
import {control} from './knobs.js';
import {only} from './settings.js';
import {follow} from './tracks.js';
import {t} from './text.js';

const ID = 'videoscreen.hadestv';
const WAITS_MS = 15000; // what was asked for is in sight until the player says what became of it, or for this long
const words = came => ({level: t('no.level'), busy: t('no.busy'), nothing: t('tv.none'), not: t('set.not'), late: ''})[came] ?? t('lost');

export function television() {
  let now = null, rest = 0;
  const asked = new Map(); // {value, n: the number that the player gave it, till}
  const busy = () => asked.size > 0;
  /** The player says what became of it with its number (told below) */
  const ask = async (op, name, value) => {
    const came = await order(op, name === null ? value : [name, value]);
    rest = 0;
    if (came?.n === undefined && came !== 'done')
      say(words(came));
    return came?.n;
  };
  const put = item => async value => {
    const mine = {value, till: performance.now() + WAITS_MS};
    asked.set(item.id, mine);
    paint();
    mine.n = await ask('tvset', item.id, value);
    if (mine.n === undefined && asked.get(item.id) === mine) {
      asked.delete(item.id);
      paint();
    }
  };
  const press = async what => {
    const mine = {till: performance.now() + WAITS_MS};
    asked.set('', mine);
    mine.n = await ask('tvdo', null, what);
    if (mine.n === undefined && asked.get('') === mine)
      asked.delete('');
  };

  const facts = el('dl', {class: 'facts'}), state = el('div'), cards = el('div', {class: 'cards'});
  const list = () => ({node: el('div'), shown: []});
  const picture = list(), sound = list();
  const show = (place, some) => {
    fill(place.node, some.map(i => [i.id, i.n, i.values, i.least, i.most]), () => {
      place.shown = some.map(i => ({id: i.id, one: control(i.id === 'mute' ? {...i, sw: ['off', 'on']} : i, put(i))}));
      return place.shown.map(s => s.one.node);
    });
    for (const i of some) {
      const mine = asked.get(i.id)?.value;
      place.shown.find(s => s.id === i.id).one
        .set(mine === undefined ? i.v : i.least === undefined ? mine : +mine, mine === undefined ? i.t : undefined);
    }
  };
  const card = (title, ...inside) => el('section', {}, el('h3', {text: title}), ...inside);

  // ---- what is on trial: the player counts, and this is where one says that it stays
  const left = el('b', {class: 'num'});
  const trial = el('div', {class: 'note', hidden: true}, icon('timer'), el('span', {}, left, el('div', {class: 'acts'},
    button({name: t('tv.keep'), class: 'btn on', run: () => press('keep')}),
    button({name: t('tv.films'), class: 'btn', run: () => press('films')}),
    button({name: t('tv.back'), class: 'btn', run: () => press('back')}))));
  // ---- its power
  const askOff = el('div');
  const off = button({name: t('tv.off'), icon: 'power', class: 'btn wide',
    run: () => question(askOff, t('tv.off.sure'), t('tv.off'), () => press('off'))});
  const on = button({name: t('tv.on'), icon: 'power', class: 'btn wide', run: () => press('on')});
  const here = button({name: t('tv.here'), icon: 'screen', class: 'btn wide', run: () => press('here')});
  // ---- the settings of Hades: with each kind of film, and with the PC
  const names = {};
  for (const [id, name] of [['sdr', 'SDR'], ['hdr', 'HDR'], ['dv', 'Dolby Vision']])
    Object.assign(names, {[`${ID}mode${id}`]: [t('tv.kind.mode', {kind: name}), ''], [`${ID}light${id}`]: [t('tv.kind.light', {kind: name}), '']});
  const kinds = only('system.television', names);
  const own = only('system.television', {[`${ID}poweron`]: [t('tv.with.on'), ''], [`${ID}poweroff`]: [t('tv.with.off'), t('tv.with.off.why')],
    [`${ID}toinput`]: [t('tv.with.input'), ''], [`${ID}volume`]: [t('tv.with.volume'), t('tv.with.volume.why')]});
  const all = {picture: card(t('tv.picture'), picture.node, cap(t('tv.trial.why'))), sound: card(t('volume'), sound.node),
    kinds: card(t('tv.kinds'), cap(t('tv.kinds.why')), kinds.node), power: card(t('tv.power'), here, on, off, askOff, own.node)};
  cards.append(...Object.values(all));

  function paint() {
    if (!now)
      return;
    const of = sounds => now.items.filter(i => ['volume', 'mute'].includes(i.id) === sounds);
    fill(facts, [now.name, now.state, now.problem, now.facts], () => [[now.brand || t('tv.title'), now.name],
      !now.problem && [t('tv.now'), now.state], ...now.facts].filter(Boolean).map(([name, value]) =>
      el('div', {}, el('dt', {text: name}), el('dd', {text: value, dir: 'auto'}))));
    fill(state, [now.problem && now.state, now.asking, now.notes, now.code], () => [now.problem && note(now.state),
      now.asking && el('p', {class: 'soft', role: 'status'}, el('span', {class: 'spin'}), now.state),
      ...now.notes.map(one => note(one)), now.code && note(t('tv.code'))]);
    hide(trial, !now.trial);
    if (now.trial)
      set(left, {text: t('tv.trial', {n: now.trial.left})});
    show(picture, of(false));
    show(sound, of(true));
    hide(here, !now.here);
    hide(on, !now.on);
    hide(off, !now.off);
    if (!now.off)
      fill(askOff, '', () => null);
    hide(all.picture, !of(false).length);
    hide(all.sound, !of(true).length);
    hide(all.kinds, kinds.node.hidden);
  }

  const node = sheet(t('tv.title'), [el('p', {class: 'soft', text: t('tv.what')}), facts, state, trial, cards]);
  node.classList.add('large', 'beam');
  hide(cards, true);
  follow(cards, () => {
    kinds.update();
    own.update();
  });
  every(400, cards, async () => {
    // (all the time while it waits for something, or something is on trial; otherwise now and then)
    if (rest-- > 0)
      return;
    const came = await pull('television');
    if (came === 'nothing') {
      now = null;
      fill(state, 'none', () => note(t('tv.none')));
      fill(facts, 'none', () => null);
      hide(trial, true);
      hide(cards, true);
      return;
    }
    if (!came?.items)
      return;
    hide(cards, false);
    now = came;
    for (const [id, mine] of asked)
      if (mine.n !== undefined && now.last.n >= mine.n || performance.now() > mine.till) {
        asked.delete(id);
        if (mine.n === now.last.n && now.last.text)
          say(now.last.text);
      }
    paint();
    rest = busy() || now.trial || now.asking ? 0 : 4;
  });
}
