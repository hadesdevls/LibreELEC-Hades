// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The settings of picture, sound and subtitles, all of them, as Kodi has them: read from it each time, so one that is
// new in Kodi is here already. It is not one of the sections below: the rows of Picture, Sound and The PC come here.
import {el, set, fill, button, say, hide} from './dom.js';
import {state, pull, order} from './link.js';
import {page, row, cap, sure} from './kit.js';
import {copies} from './copies.js';
import {setting, control, putSetting, help} from './setting.js';
import {t} from './text.js';

/** What Kodi says of every setting in a line, once: which there are, where, and which are not as they come */
let all = null, allOf = -1;
export async function settingsList() {
  if (all && allOf === state.set?.n)
    return all;
  const n = state.set?.n, came = await pull('settingsfind');
  if (!came?.all)
    return all;
  allOf = n;
  return all = came;
}
export const forget = () => all = null;

/** Undo and do again, of what this page changed */
export function steps() {
  const back = button({name: t('undo'), icon: 'undo', bare: true, class: 'round', run: () => go(-1)});
  const again = button({name: t('redo'), icon: 'redo', bare: true, class: 'round', run: () => go(1)});
  const go = async n => {
    if (await order('step', n) === 'question')
      say(t('set.waits'));
  };
  return {node: el('div', {class: 'steps2'}, back, again), update() {
    set(back, {disabled: !state.set?.back});
    set(again, {disabled: !state.set?.again});
  }};
}

const EVERY_MS = 500; // a finger that moves a control changes it many times a second: what there is of it is read twice, and at the end

/** A category whole; id: the setting to go to. Picture tuning has the same, one beside the other */
export function category(name, id) {
  const node = el('div', {class: 'cat'}), more = el('div', {class: 'more', hidden: true});
  let shown = [], asked = null, at = -Infinity, everything = false, ready = null;
  const paint = told => {
    const beyond = told.groups.flatMap(g => g.s).filter(s => s.l > told.level).length;
    const wanted = id && told.groups.some(g => g.s.some(s => s.id === id && s.l > told.level));
    everything ||= wanted;
    const groups = told.groups.map(g => ({n: g.n, s: g.s.filter(s => everything || s.l <= told.level)})).filter(g => g.s.length);
    // (made again only when it has others, or one of them offers something else: a finger may be on one of them)
    fill(node, groups.map(g => [g.n, g.s.map(s => [s.id, s.n, s.k, s.o, s.min, s.max])]), () => {
      shown = [];
      return groups.map(g => el('section', {}, el('h2', {text: g.n, dir: 'auto', hidden: !g.n || g.n === told.n}),
        el('div', {class: 'group sets'}, ...g.s.map(s => {
          const one = setting(s);
          shown.push(one);
          return one.node;
        }))));
    });
    for (const g of groups)
      for (const s of g.s)
        shown.find(one => one.id === s.id)?.set(s);
    hide(more, !beyond);
    fill(more, [beyond, everything], () => button({name: everything ? t('set.fewer') : t('set.more', {n: beyond}), class: 'btn wide', run: () => {
      everything = !everything;
      id = null;
      paint(told);
    }}));
    ready?.(told);
    if (id) {
      const one = shown.find(s => s.id === id);
      id = null;
      one?.node.scrollIntoView({block: 'center'});
      one?.node.classList.add('found');
      one?.node.querySelector('input, button')?.focus({preventScroll: true});
    }
  };
  return {nodes: [node, more], told: fn => ready = fn, async update() {
    // (asked for again when a setting is another, from here or from the TV)
    const now = `${state.set?.n}`;
    if (asked === now || state.lost || performance.now() - at < EVERY_MS)
      return; // (the page comes here every half a second)
    asked = now;
    at = performance.now();
    const told = await pull('settings', [name]);
    if (told?.groups)
      paint(told);
    else
      asked = null;
  }};
}

/** Some of a category, called as people do: names: {id: [name, help]}. For a section that is about something else, too */
export function only(name, names) {
  const node = el('div', {class: 'group sets'});
  let shown = [], asked = null, at = -Infinity;
  return {node, async update() {
    const now = `${state.set?.n}`;
    if (asked === now || state.lost || performance.now() - at < EVERY_MS)
      return;
    asked = now;
    at = performance.now();
    const told = await pull('settings', [name]);
    if (!told?.groups)
      return asked = null;
    const some = told.groups.flatMap(g => g.s).filter(s => names[s.id]);
    fill(node, some.map(s => [s.id, s.o]), () => (shown = some.map(s => {
      const [title, why] = names[s.id], one = control(s, v => putSetting(s.id, v), title);
      return {id: s.id, one, node: el('div', {class: 'set', 'data-id': s.id}, one.node, why && help(why))};
    })).map(s => s.node));
    for (const s of some)
      shown.find(m => m.id === s.id).one.set(s);
    hide(node, !some.length);
  }};
}

function index(shell) {
  const list = el('div', {class: 'group'}), undo = steps();
  const looks = el('div', {class: 'group'}, row({icon: 'palette', name: t('theme'), help: t('theme.short'), run: () => shell.open('looks')}).node);
  let of = null;
  return {node: page(t('settings'), el('p', {class: 'lead', text: t('settings.what')}),
    button({name: t('find.setting'), icon: 'search', class: 'btn wide', run: shell.find}), looks, list,
    el('div', {class: 'tools'}, el('span', {class: 'small', text: t('undo.what')}), undo.node),
    el('div', {class: 'group'}, row({icon: 'copies', name: t('pc.copies'), help: t('pc.copies.short'), run: copies}).node)), async update() {
    undo.update();
    hide(looks, !state.theme);
    if (of === state.set?.n)
      return;
    of = state.set?.n;
    const told = await settingsList();
    if (!told)
      return of = null;
    // (a television has none until one is connected at the TV)
    fill(list, [told.cats, told.all.map(s => s[5])], () => told.cats.map(([name, label], i) => {
      const mine = told.all.filter(s => s[1] === i), changed = mine.filter(s => s[5]).length;
      if (!mine.length && name === 'system.television')
        return null;
      return row({name: label, help: changed ? t('settings.changed', {n: changed}) : t('settings.normal'), value: '',
        run: () => shell.open('settings', name)}).node;
    }).filter(Boolean));
  }};
}

export default function settings(shell, arg) {
  if (!arg)
    return index(shell);
  const [name, id] = arg.split('/'), some = category(name, id), undo = steps(), title = el('h1', {dir: 'auto'});
  const back = button({name: t('settings'), icon: 'left', class: 'btn back', run: () => shell.open('settings')});
  const normal = button({name: t('set.all'), class: 'btn wide', run: () =>
    sure(t('set.all'), t('set.all.sure', {name: title.textContent}), t('set.all.yes'), async () => {
      const came = await order('settingsnormal', [name]);
      if (came === 'nothing' || came === 'question')
        say(came === 'nothing' ? t('set.all.none') : t('set.waits'));
    })});
  some.told(told => set(title, {text: told.n}));
  const node = el('div', {class: 'page pad narrow'}, el('div', {class: 'tools'}, back, undo.node), title, ...some.nodes,
    el('section', {}, normal, cap(t('set.names'))));
  return {node, update() {
    undo.update();
    some.update();
  }};
}
