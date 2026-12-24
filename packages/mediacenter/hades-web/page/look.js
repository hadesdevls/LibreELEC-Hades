// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// How the picture of this film is fitted: its profiles, the controls of a profile, and what is being tried. The section
// Picture and Picture tuning are made of this. A change is tried in what plays, and stays only if somebody saves it.
import {el, set, fill, button, sheet, shut, say, buzz, hide} from './dom.js';
import {state, pull, order} from './link.js';
import {row, pills, seg, named, kept, keep} from './kit.js';
import {control, putSetting, help} from './setting.js';
import {t} from './text.js';

// What everybody sees first, in words of everyday; each one where it can do something (a film takes one of the ways)
const FIRST = {
  hadesdvblacklift: () => [t('look.dark'), t('look.dark.why')],
  hadeshdr10brightness: () => [t('look.light'), t('look.light.why')],
  hadesdvbrighter: () => [t('look.up'), t('look.up.why')],
  hadesdvexpand: () => [t('look.up.dv'), t('look.up.why')],
  hadeshdr10highlights: () => [t('look.high'), t('look.high.why')],
};
const short = id => id.replace(/^videoscreen\./, '');
export const plain = c => FIRST[short(c.id)]?.()[0] || c.n;

/** The profiles as Kodi has them, asked for again when they are others; told(profiles) */
export function profiles(node, told) {
  let of = null, now = null;
  return {now: () => now, async update() {
    const p = state.pic || {}, key = JSON.stringify([p.v, p.try, p.profile, p.route, p.can, p.held, state.set?.n]);
    if (of === key)
      return;
    of = key;
    const came = await pull('profiles');
    if (came?.controls) {
      now = came;
      told(came);
    } else
      of = null;
  }, again: () => now && told(now)};
}

/** What has a page of its own (hand.js), and is not among the rest */
export const byHand = id => /^videoscreen\.hades(map|scene(rise|fall)|filmpeak|raisedblack|curve|sat|hue)/.test(id);

const PARTS = {curve: 'hand.part.curve', speed: 'hand.part.speed', peak: 'hand.part.peak', colour: 'hand.part.colour',
  black: 'hand.part.black', fine: 'hand.part.fine', greys: 'hand.part.greys', colours: 'hand.part.colours', screen: 'hand.part.screen'};
/** What of it is not in the middle, in a line: for the rows that go there */
export const inUse = () => {
  const on = Object.keys(PARTS).filter(of => state.lut?.hand?.[of]);
  return on.length ? t('hand.on', {what: on.map(of => t(PARTS[of])).join(', ')}) : '';
};

/** Tries a value in this film; with none on (or with the profiles off), it is the setting itself, for every film */
export async function put(one, value) {
  if (!state.pic?.can)
    return putSetting(one.id, value);
  const came = await order('try', [one.id, value === 'true' ? '1' : value === 'false' ? '0' : value]);
  if (came === 'nothing')
    say(t('look.wait'));
  return came;
}

export const SOURCE = {try: () => t('from.try'), profile: () => t('from.profile', {name: state.pic?.name || ''}), set: () => t('from.set'),
  normal: () => t('from.normal')};
/** The controls of a profile. groups: ['first'], ['more'] or both; from: whether each says where its value comes from */
export function controls(which, from = false) {
  const node = el('div', {class: 'group sets'});
  let made = [];
  return {node, set(told) {
    // (an SDR film has few of them, and none in those words: all at once. One that is only of the profiles needs a film)
    const some = told.controls.filter(c => !byHand(c.id) && which(short(c.id) in FIRST || c.here && told.film?.f === 'sdr', c.here) &&
      (!c.only || state.pic?.can));
    fill(node, some.map(c => [c.id, c.n, c.o]), () => (made = some.map(c => {
      const [name, why] = FIRST[short(c.id)]?.() || [c.n, c.h], one = control(c, value => put(c, value), name);
      const says = el('p', {class: 'from'});
      return {id: c.id, one, says, node: el('div', {class: 'set', 'data-id': c.id}, one.node, why && help(why), from && says)};
    })).map(m => m.node));
    hide(node, !some.length);
    for (const c of some) {
      const m = made.find(m => m.id === c.id);
      m.one.set({...c, v: c.k === 'bool' ? String(!!c.use) : String(c.use)});
      set(m.node, {'data-from': c.from});
      set(m.says, {text: SOURCE[c.from]()});
    }
  }};
}
export const isFirst = c => short(c.id) in FIRST;

/** The profiles to choose from, for this film */
export function chips(shell) {
  const all = pills(t('profile'), async id => {
    const came = await order('profile', id);
    if (came === 'nothing')
      say(state.now?.s === 'none' ? t('look.none') : t('look.off'));
  });
  const word = el('p', {class: 'cap'});
  const first = button({name: t('look.make'), icon: 'plus', class: 'btn first', run: () => shell.open('picture', 'rules')});
  const node = el('div', {}, all.node, word, first);
  return {node, set(told) {
    const p = state.pic || {}, plays = p.profile !== undefined;
    all.set([[-1, t('look.rules')], [-2, t('look.without')], ...told.list.map((one, i) => [i, one.n])],
      p.by === 'rule' || !plays ? -1 : p.profile >= 0 ? p.profile : -2);
    hide(all.node, !told.list.length);
    hide(first, !!told.list.length);
    set(word, {text: !told.list.length ? t('look.noprofiles') : !told.on ? t('look.off') : !plays ? t('look.none')
      : p.by === 'folder' ? t('look.folder', {name: p.name}) : p.profile < 0 ? t('look.is.none')
        : p.by === 'rule' ? t('look.is.rule', {name: p.name}) : t('look.is.hand', {name: p.name})});
  }};
}

/** While it is held, the TV shows the film as it is without what is tried, or without its profile */
export function hold(short = false) {
  let again = 0;
  const start = async () => {
    if (again)
      return;
    buzz(12);
    node.classList.add('held');
    // (it lets go by itself if this phone goes away: said again while the finger is there)
    again = setInterval(() => order('original', 1), 2000);
    if (await order('original', 1) === 'nothing') {
      stop();
      say(state.now?.s === 'none' ? t('look.none') : t('look.same'));
    }
  };
  const stop = () => {
    if (!again)
      return;
    clearInterval(again);
    again = 0;
    node.classList.remove('held');
    order('original', 0);
  };
  const node = el('button', {type: 'button', class: 'btn hold', text: short ? t('look.hold.short') : t('look.hold'), on: {
    pointerdown: e => {
      node.setPointerCapture(e.pointerId);
      start();
    }, pointerup: stop, pointercancel: stop, blur: stop, contextmenu: e => e.preventDefault(),
    keydown: e => {
      if ((e.key === ' ' || e.key === 'Enter') && !e.repeat)
        start();
    }, keyup: stop,
  }});
  return node;
}

/** Two tries of the same film, that Kodi keeps apart: one is in use, and the other as it was left */
export function tries() {
  const side = seg(t('tuning.tries'), [[0, t('tuning.a')], [1, t('tuning.b')]],
    n => order('tryside', n).then(came => came !== 'done' && say(t('look.wait'))), 0);
  return {node: side.node, update: () => side.set(state.pic?.side || 0)};
}

export function save(told) {
  // (a curve that was drawn and that nobody named: Kodi keeps it with the rest, and gives it a name)
  const drawn = state.pic?.try?.['videoscreen.hadescurve'] >= 800;
  const alone = told?.controls.find(c => c.only && c.id in (state.pic?.try || {}));
  const at = state.pic?.profile ?? -1, name = state.pic?.name, close = async (...what) => {
    shut();
    const came = await order('trysave', what);
    say(came === 'done' ? t('save.done') : came === 'busy' ? t('save.full', {most: told?.most ?? ''}) : came === 'question' ? t('set.waits')
      : t('save.no'));
  };
  sheet(t('save.where'), [el('div', {class: 'group'},
    ...at >= 0 ? [row({icon: 'save', name: t('save.in', {name}), help: t('save.in.why'), run: () => close('profile', '')}).node] : [],
    row({icon: 'plus', name: t('save.new'), help: t('save.new.why'), run: () => {
      shut();
      named(t('save.name'), '', '', t('save'), n => close('new', n));
    }}).node,
    !alone && row({icon: 'screen', name: t('save.all'), help: t('save.all.why'), run: () => close('all', '')}).node),
  alone && el('p', {class: 'cap', text: t('save.all.not', {name: alone.n})}), drawn && el('p', {class: 'cap', text: t('hand.save.with')})]);
}
/** What says that something is being tried, with its two ways out */
export function saving(told) {
  const node = el('div', {class: 'save', role: 'status', hidden: true}, el('span', {text: t('trying')}),
    el('div', {class: 'ways'}, button({name: t('undo'), class: 'btn', run: () => order('trydrop')}),
      button({name: t('save'), class: 'btn on', run: () => save(told())})));
  return {node, update() {
    hide(node, !Object.keys(state.pic?.try || {}).length);
  }};
}

// ------------------------------------------------------------------------------------------- the rows of a profile

/** When a profile is used, in words */
export function when(p) {
  const words = [p.fn];
  if (p.pn)
    words.push(p.pn);
  if (p.vn)
    words.push(p.vn);
  if (p.dn)
    words.push(p.dn);
  return words.join(', ');
}

/** The way that this film takes to the TV, in a sentence: what can be fitted depends on it */
export const route = () => ({asis: t('route.asis'), kodi: t('route.kodi'), dvtv: t('route.dvtv'), dvll: t('route.dvll'), dvhdr10: t('route.dvhdr10'),
  dvsdr: t('route.dvsdr'), hdr10: t('route.hdr10'), hdrsdr: t('route.hdrsdr')})[state.pic?.route] || '';
export const advanced = {
  on: () => kept('advanced', false),
  use: on => keep('advanced', on),
};
