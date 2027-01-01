// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// One setting of Kodi, as Kodi tells it (WebSettings.cpp, Told()): the control that fits it, its value in words, whether
// it is as it comes, and its help. Nothing here knows any setting by its name: a new one of Kodi has its control already.
import {el, set, fill, button, sheet, say} from './dom.js';
import {row, toggle, slider, num, signed, choose} from './kit.js';
import {order, state} from './link.js';
import {t} from './text.js';

const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const digits = step => (String(step).split('.')[1] || '').length;
/** A list of figures that grow (100 nits, 200 nits...) is moved as one; the first may be a word (As the film) */
const ladder = o => o.length > 4 && o.every((one, i) => !i || +one[0] > +o[i - 1][0]) &&
  o.filter(one => !/^[^\p{L}\d]*\d/u.test(one[1])).length < 2;

/** A value in words */
export function words(told, v = told.v) {
  switch (told.k) {
    case 'bool':
      return v === 'true' ? t('yes') : t('no.it');
    case 'slide':
      return figure(told, +v);
    case 'color':
      return `#${String(v).slice(-6)}`;
    case 'many':
      return v.map(one => told.o.find(o => o[0] === one)?.[1] || one).join(', ') || t('none');
  }
  return told.o.find(o => o[0] === v)?.[1] || String(v);
}
function figure(told, v) {
  const [before, after, places, plus] = told.say || [];
  return places === undefined ? num(v, digits(told.step)) : before + (plus ? signed : num)(v, places) + after;
}

function many(told, put) {
  let now = [...told.v];
  const rows = told.o.map(([value, name]) => {
    const one = toggle({name, run: on => {
      now = on ? [...now, value] : now.filter(v => v !== value);
      one.set({on});
      put(now.join(told.sep));
    }});
    one.set({on: now.includes(value)});
    return one.node;
  });
  sheet(told.n, [el('div', {class: 'group'}, ...rows)]);
}

/** The colour of Kodi has its opacity in front: it stays as it was */
function color(told, put) {
  const input = el('input', {type: 'color', 'aria-label': told.n}), line = row({name: told.n});
  let front = 'FF';
  line.node.append(input);
  input.addEventListener('change', () => put(front + input.value.slice(1).toUpperCase()));
  return {node: line.node, set(one) {
    front = String(one.v).slice(0, -6) || 'FF';
    input.value = `#${String(one.v).slice(-6)}`;
    set(input, {disabled: !!one.off});
    line.set({value: words(one)});
  }};
}

/**
 * The control: put(value): the text that Kodi keeps. name and help: other words than those of Kodi.
 * What it can be (told.o) comes again with set(), so a list that changes is another list.
 */
export function control(first, put, name = first.n) {
  let told = first;
  if (first.k === 'bool') {
    const one = toggle({name, run: on => put(String(on))});
    return {node: one.node, set(now) {
      one.set({on: now.v === 'true', off: !!now.off});
    }};
  }
  if (first.k === 'slide') {
    const one = slider({name, min: first.min, max: first.max, step: first.step, words: v => figure(told, v),
      zero: first.min < 0 && first.max > 0 ? 0 : undefined, run: v => put(digits(first.step) ? v.toFixed(digits(first.step)) : String(v))});
    return {node: one.node, set(now) {
      told = now;
      one.set({value: +now.v, off: !!now.off});
    }};
  }
  if (first.k === 'color')
    return color({...first, n: name}, put);
  if (first.k === 'pick' && ladder(first.o)) {
    const at = v => Math.max(0, told.o.findIndex(o => o[0] === v));
    const one = slider({name, min: 0, max: first.o.length - 1, words: i => told.o[i]?.[1] || '', run: i => put(told.o[i][0])});
    return {node: one.node, set(now) {
      told = now;
      one.set({value: at(now.v), off: !!now.off, min: 0, max: now.o.length - 1});
    }};
  }
  const one = row({name, value: words(first), run: () => told.k === 'many' ? many({...told, n: name}, put)
    : choose(name, told.o.map(([value, label]) => [value, label, value === told.d ? t('set.comes') : '']), told.v, put)});
  return {node: one.node, set(now) {
    told = now;
    one.set({value: words(now), disabled: !!now.off});
  }};
}

/** What came of changing one, said where it could not be */
export async function putSetting(id, value) {
  const came = value === null ? await order('settingnormal', [id]) : await order('settingto', [id, value]);
  const word = {question: t('set.waits'), nothing: t('set.off'), not: t('set.not'), busy: t('no.busy'), level: t('no.level')}[came];
  if (word)
    say(word);
  return came;
}

/** The help of Kodi, that is long: two lines of it, and the rest when somebody wants it */
export function help(text) {
  const node = el('button', {type: 'button', class: 'help', 'aria-expanded': 'false', text, dir: 'auto', on: {click: () =>
    set(node, {'aria-expanded': String(node.getAttribute('aria-expanded') !== 'true')})}});
  return node;
}

/** Those that change the line of the light, as the player draws it (WebHand.cpp): what they do can be seen (what.js) */
const LIGHT = ['hdr10brightness', 'dvexpand', 'dvbrighterstart', 'dvbrighteramount', 'dvllcurve', 'dvhdr10curve', 'dvsdrcurve',
  'mapstart', 'mapshoulder', 'mapmidtones', 'mapshadows', 'raisedblack'];
/** now(): the setting as the player tells it, with the value that it has now in v; put: as in control() */
export const seeIt = (id, name, now, put) => LIGHT.includes(id.replace('videoscreen.hades', '')) && button({name: t('what.see'), icon: 'eye',
  class: 'link see', run: () => import('./what.js').then(m => m.whatItDoes(now(), name, put), () => say(t('part.no')))});

/** The setting whole, as in its page: the control, its help, and what is worth knowing of its value now */
export function setting(first) {
  const put = async value => {
    const came = await putSetting(first.id, value);
    // The question can reach this phone before the reply to the command.
    if (came === 'done' && first.tv && value === 'true' && !state.set?.trial)
      say(t('set.tv.now'), 'set.tv.now');
    return came;
  }, one = control(first, put), from = el('div', {class: 'from'});
  let is = first;
  const node = el('div', {class: 'set', 'data-id': first.id}, one.node, first.h && help(first.h), seeIt(first.id, first.n, () => is, put), from);
  return {node, id: first.id, level: first.l, set(told) {
    is = told;
    const changed = !same(told.v, told.d);
    one.set(told);
    set(node, {'data-changed': changed ? 'yes' : null});
    fill(from, [changed, told.d, told.now, told.by, !!told.off, !!told.black, !!told.tv], () => [
      told.now !== undefined && el('p', {text: told.by ? t('set.by', {name: told.by, value: words(told, told.now)})
        : t('set.try', {value: words(told, told.now)})}),
      told.off && el('p', {text: t('set.off')}),
      told.black && el('p', {text: t('set.black')}),
      told.tv && !changed && el('p', {text: t('set.tv')}),
      changed && !told.off && button({name: t('set.normal', {value: words(told, told.d)}), icon: 'undo', class: 'link', run: () => put(null)}),
    ]);
  }};
}
