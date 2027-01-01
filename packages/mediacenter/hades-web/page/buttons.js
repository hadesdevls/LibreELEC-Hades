// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What a phone does on the TV with one touch while a film plays, each button with how it is now: to hear again what was
// said, the next episode, the menu of the picture, the analyser, the technical panel, the headphones, and to keep a scene.
// As tiles on Now, with the stop before them and those of one's own; as a line of them under the remote control.
import {el, set, fill, hide, button, say, snug, snugly} from './dom.js';
import {state, level, order, expect} from './link.js';
import {act} from './act.js';
import {plays, plain, opens} from './now.js';
import {t} from './text.js';

const SECONDS = 20;
const NOT_KEPT = {full: 'scene.full', place: 'scene.place', locked: 'scene.locked', none: 'scene.none'};
/** The scene that is on the TV, among those of one's own (scenes.js) */
export async function keepScene() {
  const came = await order('scenedo', ['keep', '']);
  say(came?.id ? t('scene.kept') : t(NOT_KEPT[came?.why] || 'no.busy'));
}

export const again = () => act('again', SECONDS);
/** What it opens or turns on is seen as done at once, and goes back if the player does not say so */
const turn = (name, op, arg) => () =>
  expect('buttons', {...state.buttons, [name]: !state.buttons?.[name]}, act(op, typeof arg === 'function' ? arg() : arg));
/** [what the player calls it, icon, name, more for who asks, the permission, what it does]; a name with a state is lit by it */
const ALL = () => [
  ['again', 'again', t('pc.tv.again'), t('pc.tv.again.why', {n: SECONDS}), 2, again],
  ['menu', 'tune', t('pc.tv.menu'), t('pc.tv.menu.why'), 3, turn('menu', 'tvshow', 2)],
  ['scopes', 'scope', t('pc.tv.scopes'), t('pc.tv.scopes.why'), 3, turn('scopes', 'tvshow', 1)],
  ['info', 'report', t('pc.tv.info'), t('pc.tv.info.why'), 2, turn('info', 'tvinfo')],
  ['ears', 'headset', t('pc.tv.ears'), t('pc.tv.ears.why'), 2, turn('ears', 'headphones', () => state.buttons?.ears ? 0 : 1)],
  ['keep', 'mark', t('pc.tv.keep'), t('pc.tv.keep.why'), 3, keepScene],
].filter(one => level() >= one[4]);

export async function next() {
  const title = plain(state.buttons?.next);
  if (await act('nextepisode') === 'done' && title)
    opens(title, null);
}

/** Whole lines of as many as there may be: seven are four and three, never a lonely one */
export function inLines(n, most) {
  const lines = Math.ceil(n / most);
  return Array.from({length: n}, (_, i) => {
    const line = [...Array(lines).keys()].find(l => i < Math.ceil((l + 1) * n / lines));
    return Math.ceil((line + 1) * n / lines) - Math.ceil(line * n / lines);
  });
}

/** What is under the keys of the film on Now: to stop it, away from the pause (nobody stops a film who only wanted to
 *  pause it), those of one's own (own() gives them, moments.js) and those of the TV. Beside the remote control, which has
 *  the rest, only those of one's own */
export function tiles(own) {
  const row = el('div', {class: 'tiles', role: 'group', 'aria-label': t('pc.tv')});
  const title = el('small', {dir: 'auto'}), after = button({name: t('pc.tv.next'), icon: 'next', class: 'after', run: next});
  after.append(title);
  const node = el('div', {class: 'onscreen'}, snugly(row), after);
  let shown = [];
  const update = () => {
    const is = state.buttons || {}, on = plays(), beside = !!node.closest('.docked');
    hide(node, !on);
    if (!on)
      return;
    const mine = own();
    const all = [...beside ? [] : [['stop', 'stop', t('stop'), `${t('stop')}. ${t('stop.more')}`, () => act('stop')]],
      ...mine.map(([id, drawn, name, run, lit]) => [`own ${id}`, drawn, name, name, run, lit]),
      ...beside ? [] : ALL().filter(([id]) => id === 'keep' || is[id] !== undefined).map(([id, drawn, name, title, , run]) =>
        [id, drawn, name, `${name}. ${title}`, run, id !== 'keep' && (() => is[id])])];
    // (four in a line where their names have room)
    const most = row.clientWidth >= 320 ? 4 : 3, spans = inLines(all.length, most);
    if (fill(row, [most, all.map(one => one.slice(0, 3))], () => shown = all.map(([, drawn, name, title, run], i) =>
      button({name, icon: drawn, title, 'data-in': spans[i], run}))))
      snug(row);
    all.forEach(([, , , , , lit], i) => set(shown[i], {'aria-pressed': lit ? String(!!lit()) : null}));
    hide(row, !all.length);
    hide(after, !is.next);
    set(title, {text: plain(is.next)});
  };
  new ResizeObserver(update).observe(row);
  return {node, update};
}

/** ... and under the remote control, in one line that moves */
export function buttons() {
  const all = ALL().map(([id, drawn, name, title, , run]) => ({id, node: button({name, icon: drawn, title: `${name}. ${title}`, run})}));
  const node = el('div', {class: 'chips', role: 'group', 'aria-label': t('pc.tv')}, ...all.map(one => one.node));
  const title = el('small', {dir: 'auto'}), after = button({name: t('pc.tv.next'), icon: 'next', class: 'after', run: next});
  after.append(title);
  node.prepend(after); // (beside a page it is at the foot already: desk.js)
  return {node, update() {
    const is = state.buttons || {}, on = plays();
    hide(node, !on);
    if (!on)
      return;
    for (const one of all) {
      hide(one.node, one.id !== 'keep' && is[one.id] === undefined);
      set(one.node, {'aria-pressed': one.id === 'keep' ? null : String(!!is[one.id])});
    }
    hide(after, !is.next);
    set(title, {text: plain(is.next)});
  }};
}
