// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What the page is made of: elements (never from text: what comes from the TV is only ever text), the icons, the panel
// over the page, and the notices.
import {t} from './text.js';

/** An element: {text, on: {event: fn}, any attribute (true: there; false, null or undefined: not)} and what is in it */
export function el(tag, more = {}, ...inside) {
  const node = document.createElement(tag);
  set(node, more);
  node.append(...inside.filter(one => one));
  return node;
}
export function set(node, more) {
  for (const [name, value] of Object.entries(more)) {
    if (name === 'on')
      for (const [event, fn] of Object.entries(value))
        node.addEventListener(event, fn);
    else if (name === 'text') {
      if (node.textContent !== value)
        node.textContent = value;
    } else if (value === false || value === null || value === undefined)
      node.removeAttribute(name);
    else if (node.getAttribute(name) !== String(value === true ? '' : value))
      node.setAttribute(name, value === true ? '' : value);
  }
  return node;
}

/** Hidden or not, touched only when it changes: a screen reader may say again what is written again, though it is the same */
export const hide = (node, yes) => node.hidden !== !!yes && (node.hidden = !!yes);

const shows = new WeakMap();
/** What is in it, made again only when the key is another: what does not change is not touched, nor read out again */
export function fill(node, key, make) {
  const now = typeof key === 'string' ? key : JSON.stringify(key);
  if (shows.get(node) === now)
    return false;
  const inside = [make()].flat(9).filter(one => one);
  shows.set(node, now); // (after it is made: what could not be is tried again)
  node.replaceChildren(...inside);
  return true;
}
const lists = new WeakMap();
/** A list, one by one: what is there already and has not changed stays as it is, with its picture, its focus and its place */
export function each(node, items, make) {
  const had = lists.get(node) || new Map(), now = new Map();
  for (const one of items) {
    let key = JSON.stringify(one);
    while (now.has(key))
      key += ' '; // (the same one twice)
    now.set(key, had.get(key) || make(one));
  }
  lists.set(node, now);
  const left = node.scrollLeft, made = [...now.values()];
  for (const one of [...node.children])
    if (!made.includes(one))
      one.remove();
  made.forEach((one, i) => node.children[i] !== one && node.insertBefore(one, node.children[i] || null));
  if (node.scrollLeft !== left)
    node.scrollLeft = left;
}
/**
 * Names that have a place of a size: where a language has a word that is wider than its place, the letters of all of them
 * are made smaller, the same for each (page.css: --snug), and never less than what the bars of the phones themselves have:
 * what is wider yet goes on in another line, and is not cut.
 */
const LEAST = 10;
export function snug(box, which = 'button') {
  const names = [...box.querySelectorAll(which)].map(b => b.querySelector('span:not(.i)') || b).filter(n => n.clientWidth);
  box.style.removeProperty('--snug');
  set(box, {'data-snug': 'measured'}); // (its words whole: page.css)
  const [most, name] = names.reduce((all, n) => n.scrollWidth / n.clientWidth > all[0] ? [n.scrollWidth / n.clientWidth, n] : all, [1]);
  if (!name)
    return set(box, {'data-snug': null});
  const least = LEAST / parseFloat(getComputedStyle(name).fontSize), wanted = Math.floor(98 / most) / 100;
  box.style.setProperty('--snug', Math.max(least, wanted));
  set(box, {'data-snug': wanted < least ? 'least' : null});
}
/** ... each time that the box has another size, and once the letter of the page is there */
export function snugly(box, which) {
  new ResizeObserver(() => snug(box, which)).observe(box);
  document.fonts.ready.then(() => snug(box, which));
  return box;
}
/**
 * A title in big letters with a word that is wider than its place: smaller, so that the word is not cut in two. Not less
 * than six tenths of its size: the name of a file may be one word without end, and that goes on in another line.
 */
export function entire(title) {
  title.style.fontSize = '';
  title.style.overflowWrap = 'normal';
  const wide = title.scrollWidth / title.clientWidth;
  title.style.overflowWrap = '';
  if (wide > 1)
    title.style.fontSize = `${Math.floor(parseFloat(getComputedStyle(title).fontSize) * Math.max(.6, .98 / wide))}px`;
}
/** The icon of something that has one already */
export const draw = (node, name) => shows.get(node) !== name && (shows.set(node, name), node.querySelector('svg.i').replaceWith(icon(name)));

// Each icon, in 24 x 24: lines (M...), filled (*M...), dots (.M...), a circle (o x y r), a rectangle (r x y w h round)
const ICONS = {
  now: ['o 12 12 8.6', '*M10 8.6v6.8l5.4-3.4z'],
  remote: ['o 12 12 8.6', 'o 12 12 2.6', '.M12 5.8v.01M12 18.2v.01M5.8 12h.01M18.2 12h.01'],
  play: ['*M8 5.2v13.6l11-6.8z'],
  pause: ['*M7.4 5.4h3v13.2h-3zM13.6 5.4h3v13.2h-3z'],
  stop: ['*r 6.6 6.6 10.8 10.8 1.6'],
  halves: ['r 3.4 5.4 17.2 13.2 2.6', 'M12 3v18', '*M5 7.6h5.4v8.8H5z'],
  above: ['M3.4 16 12 11.8l8.6 4.2-8.6 4.2z', 'M12 2.8v5.4M9.2 5.6 12 8.4l2.8-2.8'],
  back10: ['M5.2 8.2A8 8 0 1 1 4 12.6', 'M4.6 4.4v4.2h4.2'],
  on10: ['M18.8 8.2A8 8 0 1 0 20 12.6', 'M19.4 4.4v4.2h-4.2'],
  prev: ['*M18 5.8v12.4L9.4 12z', 'M6.6 6v12'],
  next: ['*M6 5.8v12.4l8.6-6.2z', 'M17.4 6v12'],
  up: ['m6.5 14.5 5.5-5.5 5.5 5.5'],
  down: ['m6.5 9.5 5.5 5.5 5.5-5.5'],
  left: ['m14.5 6.5-5.5 5.5 5.5 5.5'],
  right: ['m9.5 6.5 5.5 5.5-5.5 5.5'],
  back: ['M9 4 4.4 8.6 9 13.2', 'M4.8 8.6h9.4a5 5 0 0 1 0 10H12'],
  home: ['m4 11.4 8-7 8 7', 'M6.2 10v9h11.6v-9'],
  options: ['M5 7.4h14M5 12h14M5 16.6h9'],
  info: ['o 12 12 8.6', 'M12 11v5', '.M12 7.9v.01'],
  key: ['r 2.8 6 18.4 12 2.6', '.M6.4 9.8h.01M10 9.8h.01M13.8 9.8h.01M17.4 9.8h.01', 'M8 14.2h8'],
  moon: ['M19.4 14.4A8 8 0 0 1 9.6 4.6a8 8 0 1 0 9.8 9.8z'],
  minus: ['M6 12h12'],
  plus: ['M6 12h12M12 6v12'],
  x: ['m6.6 6.6 10.8 10.8M17.4 6.6 6.6 17.4'],
  tick: ['m5.4 12.6 4.4 4.4 8.8-10'],
  grip: ['.M9 6.8v.01M15 6.8v.01M9 12v.01M15 12v.01M9 17.2v.01M15 17.2v.01'],
  ears: ['M4.8 14v-1.8a7.2 7.2 0 0 1 14.4 0V14', '*r 3.4 13 4.2 6.6 1.9', '*r 16.4 13 4.2 6.6 1.9'],
  speaker: ['M4 9.6v4.8h3.4L12 18.4V5.6L7.4 9.6z', 'M15.4 9a4.2 4.2 0 0 1 0 6M18 6.6a7.6 7.6 0 0 1 0 10.8'],
  silent: ['M4 9.6v4.8h3.4L12 18.4V5.6L7.4 9.6z', 'm15.6 9.6 4.8 4.8M20.4 9.6l-4.8 4.8'],
  globe: ['o 12 12 8.6', 'M3.8 12h16.4M12 3.6c5 5 5 11.8 0 16.8M12 3.6c-5 5-5 11.8 0 16.8'],
  lock: ['r 5.4 10.6 13.2 9 2.4', 'M8.4 10.6V8a3.6 3.6 0 0 1 7.2 0v2.6'],
  phone: ['r 6.6 2.8 10.8 18.4 2.6', '.M12 18.1v.01'],
  laptop: ['r 5 5.2 14 9.8 2', 'M2.8 18.4h18.4'],
  screen: ['r 3.2 5 17.6 11 2.6', 'M6.4 19.4h11.2'],
  person: ['o 12 8.2 3.7', 'M4.8 19.8a7.2 7.2 0 0 1 14.4 0'],
  library: ['r 3.2 5 17.6 11 2.6', 'M6.4 19.4h11.2'],
  picture: ['M3.6 18.4c5-.4 6-3.2 8.2-6.8s4.2-6 8.6-6', '*o 11.6 11.8 2.1'],
  sound: ['M4 9.6v4.8M8 6.6v10.8M12 3.8v16.4M16 7.6v8.8M20 10v4'],
  pc: ['r 3.6 4.4 16.8 6.2 2', 'r 3.6 13.4 16.8 6.2 2', '.M7 7.5h.01M7 16.5h.01'],
  tuning: ['M4.6 6.4h14.8M4.6 12h14.8M4.6 17.6h14.8', '*o 9 6.4 2.3', '*o 15.4 12 2.3', '*o 7.6 17.6 2.3'],
  subs: ['r 3 5.4 18 13.2 2.6', 'M6.6 12h5M14.4 12h3M6.6 15.2h3M12.4 15.2h5'],
  timer: ['o 12 13 7.4', 'M12 9v4l2.6 1.8M9.6 3.4h4.8'],
  search: ['o 11 11 6.4', 'm16 16 4.4 4.4'],
  queue: ['M4 6.6h16M4 11.6h9M4 16.6h9', '*M16 11.4v7.4l5.4-3.7z'],
  send: ['M12 15.6V4.6M7.6 8.6 12 4.2l4.4 4.4', 'M4.6 15v3.4c0 1 .8 1.8 1.8 1.8h11.2c1 0 1.8-.8 1.8-1.8V15'],
  save: ['M12 4.2v11M7.6 11.2 12 15.6l4.4-4.4', 'M4.6 15v3.4c0 1 .8 1.8 1.8 1.8h11.2c1 0 1.8-.8 1.8-1.8V15'],
  power: ['M12 3.8v8', 'M7.4 6.4a7.4 7.4 0 1 0 9.2 0'],
  restart: ['M5.2 8.2A8 8 0 1 1 4 12.6', 'M4.6 4.4v4.2h4.2'],
  shield: ['M12 3.6 5 6.2v5.4c0 4.2 2.8 7.2 7 8.8 4.2-1.6 7-4.6 7-8.8V6.2z', 'm9 11.8 2.2 2.2 3.8-4.2'],
  report: ['M6 3.8h8l4 4v12.4H6z', 'M9 12h6M9 15.6h6M13.6 4v4.2H18'],
  star: ['M12 4.4 14 9.8l5.6.2-4.4 3.4 1.6 5.4-4.8-3.2-4.8 3.2 1.6-5.4L4.4 10l5.6-.2z'],
  freeze: ['M12 3.6v16.8M4.7 7.8l14.6 8.4M19.3 7.8 4.7 16.2'],
  beam: ['r 3 9 8 7 1.8', 'M11 11l9.6-5M11 14l9.6 5'],
  bulb: ['M9.4 17.6h5.2M10.2 20.4h3.6M8.6 14.6a6 6 0 1 1 6.8 0c-.6.6-.8 1.6-.8 3H9.4c0-1.4-.2-2.4-.8-3z'],
  link: ['M9.8 14.2a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1', 'M14.2 9.8a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1'],
  palette: ['M12 3.4c3.9 4.4 6 7.5 6 10.4a6 6 0 0 1-12 0c0-2.9 2.1-6 6-10.4z', 'M9 13.8a3 3 0 0 0 3 3'],
  undo: ['M8.6 4.2 4.4 8.4l4.2 4.2', 'M4.8 8.4h9a5.4 5.4 0 0 1 0 10.8h-3'],
  redo: ['m15.4 4.2 4.2 4.2-4.2 4.2', 'M19.2 8.4h-9a5.4 5.4 0 0 0 0 10.8h3'],
  warn: ['M12 4.4 3.4 19.2h17.2z', 'M12 10v4.4', '.M12 16.9v.01'],
  go: ['m9.5 6 6 6-6 6'],
  tune: ['M5 7.4h8M17 7.4h2M5 16.6h2M11 16.6h8', 'o 15 7.4 2', 'o 9 16.6 2'],
  full: ['M4.4 9V5.6c0-.7.5-1.2 1.2-1.2H9M15 4.4h3.4c.7 0 1.2.5 1.2 1.2V9M19.6 15v3.4c0 .7-.5 1.2-1.2 1.2H15M9 19.6H5.6c-.7 0-1.2-.5-1.2-1.2V15'],
  window: ['r 3.6 5 16.8 14 2.6', 'M3.6 9.2h16.8'],
  meter: ['r 3.2 6 17.6 11.4 2.6', 'o 12 12 2.7', 'M12 9.3V2.8M8 20.4h8'],
  again: ['M5.4 5.2h13.2a2 2 0 0 1 2 2v7.4a2 2 0 0 1-2 2h-6.8L7.6 20v-3.4H5.4a2 2 0 0 1-2-2V7.2a2 2 0 0 1 2-2z',
    'M10.4 8.2 8 10.4l2.4 2.2M8.4 10.4h5a2 2 0 0 1 2 2v.6'],
  scope: ['r 3.2 4.8 17.6 14.4 2.6', 'M6.2 15.2c1.7 0 1.9-6.6 3.8-6.6s1.8 4.6 3.4 4.6 1.6-2.6 4.4-2.6'],
  headset: ['M4.6 14.6v-2.4a7.4 7.4 0 0 1 14.8 0v2.4', '*r 3.6 13.4 4 6.2 1.7', '*r 16.4 13.4 4 6.2 1.7'],
  mark: ['M7.2 4.2h9.6c.7 0 1.2.5 1.2 1.2v14.4l-6-4.2-6 4.2V5.4c0-.7.5-1.2 1.2-1.2z'],
  copies: ['r 3.8 8 12.2 12.2 2.4', 'M8.2 4.6h9.4a2.6 2.6 0 0 1 2.6 2.6v9'],
  bin: ['M5 7.2h14M9.4 7V5.2c0-.6.4-1 1-1h3.2c.6 0 1 .4 1 1V7M6.8 7.2l.8 11.4c0 .7.6 1.2 1.3 1.2h6.2c.7 0 1.3-.5 1.3-1.2l.8-11.4'],
  eye: ['M3 12c2.4-4 5.4-6 9-6s6.6 2 9 6c-2.4 4-5.4 6-9 6s-6.6-2-9-6z', 'o 12 12 2.7'],
  wifi: ['M4 9.4a12 12 0 0 1 16 0M6.8 12.6a7.8 7.8 0 0 1 10.4 0M9.6 15.8a3.6 3.6 0 0 1 4.8 0', '.M12 18.8v.01'],
};
const SVG = 'http://www.w3.org/2000/svg';
export function svg(tag, more, ...inside) {
  const node = document.createElementNS(SVG, tag);
  set(node, more);
  node.append(...inside);
  return node;
}
export function icon(name) {
  const shapes = ICONS[name].map(shape => {
    const full = shape[0] === '*', dots = shape[0] === '.', what = full || dots ? shape.slice(1) : shape;
    const [kind, ...n] = what.split(' ');
    const more = full ? {class: 'f'} : dots ? {'stroke-width': 2.2} : {};
    if (kind === 'o')
      return svg('circle', {cx: n[0], cy: n[1], r: n[2], ...more});
    if (kind === 'r')
      return svg('rect', {x: n[0], y: n[1], width: n[2], height: n[3], rx: n[4], ...more});
    return svg('path', {d: what, ...more});
  });
  return svg('svg', {class: 'i', 'data-icon': name, viewBox: '0 0 24 24', 'aria-hidden': 'true'}, ...shapes);
}

const GOES_MS = 250; // what is there sooner needs no word
const goes = new WeakMap(); // how many things each one is waiting for
/** What does something: while what it does is on its way, and that takes longer than a moment, it is seen in it (page.css) */
export const runs = run => e => {
  const node = e.currentTarget, came = run(e);
  if (!came?.finally)
    return;
  let seen = false;
  const count = by => goes.set(node, (goes.get(node) || 0) + by).get(node), late = setTimeout(() => {
    seen = true;
    count(1);
    node.dataset.goes = '';
  }, GOES_MS);
  came.finally(() => {
    clearTimeout(late);
    if (seen && !count(-1))
      delete node.dataset.goes;
  });
};
/** A button: an icon with its name under it, beside it, or only for who does not see it (bare) */
export function button({name, icon: drawn, bare = false, run, ...more}) {
  const press = runs(run);
  return el('button', {type: 'button', 'aria-label': bare && name, ...more, on: {click: e => {
    // (a click with a pointer does not keep the keyboard for this button: the arrows and the space stay the TV's)
    if (e.detail > 0)
      e.currentTarget.blur();
    press(e);
  }}}, drawn && icon(drawn), !bare && el('span', {text: name}));
}

export const buzz = ms => {
  try {
    navigator.vibrate?.(ms);
  } catch { /* (it cannot) */ }
};

// ------------------------------------------------------------------------------------------- over the page

const app = document.getElementById('app'), place = document.getElementById('over');
let top = null, leaving = false;
export const covered = () => top !== null;
export const isOver = node => top?.node === node;

/** Puts something over the page, in the place of what was there; closed: called when it goes. Back closes it */
export function over(node, closed = () => {}) {
  const from = top ? top.from : document.activeElement;
  if (top)
    drop();
  top = {node, closed, from};
  place.append(node);
  app.inert = true;
  if (!history.state?.over)
    history.pushState({over: true}, '');
  (node.querySelector('[autofocus]') || node.querySelector('button, input') || node).focus({preventScroll: true});
}
function drop() {
  const {node, closed} = top;
  top = null;
  node.remove();
  closed();
}
export function shut() {
  if (!top)
    return;
  const {from} = top;
  app.inert = false;
  drop();
  if (from?.isConnected && from !== document.body)
    from.focus({preventScroll: true});
  if (history.state?.over && !leaving) {
    leaving = true;
    history.back();
  }
}
addEventListener('popstate', () => {
  if (!leaving)
    return shut();
  leaving = false;
  // (what was opened just after the other one was closed had no place of its own yet: Back would leave the page)
  if (top && !history.state?.over)
    history.pushState({over: true}, '');
});

/** On a phone a panel goes away with the finger that takes it down by its title; what was written in it is not lost that way */
function drags(e, panel, stays) {
  if (e.pointerType !== 'touch' || !e.isPrimary || e.target.closest('button') || stays() || !matchMedia('(max-width:759px)').matches)
    return;
  const from = e.clientY, at = e.timeStamp, ways = new AbortController();
  let far = 0;
  const on = (type, run) => addEventListener(type, one => one.pointerId === e.pointerId && run(one), {signal: ways.signal});
  const end = closes => {
    ways.abort();
    panel.style.transition = '';
    panel.style.translate = '';
    if (closes)
      shut();
  };
  on('pointermove', one => {
    far = Math.max(0, one.clientY - from);
    panel.style.transition = 'none';
    panel.style.translate = `0 ${far}px`;
  });
  on('pointerup', one => end(far > 110 || far > 36 && far / (one.timeStamp - at) > .6));
  on('pointercancel', () => end(false));
}

/** A panel with a title and its way out. A touch beside it closes it: one that began there, and not over something written */
export function sheet(title, inside, closed) {
  const head = el('h2', {text: title, id: 'sheet-title'});
  let beside = false, written = false;
  const bar = el('div', {class: 'top', on: {pointerdown: e => drags(e, bar.parentNode, () => written)}}, head,
    button({name: t('close'), icon: 'x', bare: true, class: 'round x', run: shut}));
  const node = el('div', {class: 'veil', on: {
    pointerdown: e => beside = e.target === node,
    input: e => written ||= !e.target.matches('[type=search], [type=range], [type=file]'),
    click: e => e.target === node && beside && !written && shut(),
  }}, el('div', {class: 'sheet', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'sheet-title'},
      bar, ...inside));
  over(node, closed);
  return node;
}

const notice = document.getElementById('say');
let gone = 0, topic = '';
export function dismissNotice(key) {
  if (!key || topic !== key)
    return;
  clearTimeout(gone);
  topic = '';
  notice.classList.remove('on');
  notice.textContent = '';
}

export function say(text, key = '') {
  clearTimeout(gone);
  topic = key;
  notice.textContent = text;
  notice.classList.add('on');
  gone = setTimeout(() => notice.classList.remove('on'), 2500 + text.length * 45);
}

// ------------------------------------------------------------------------------------------- the keyboard

// Accepting a candidate, moving between candidates and dismissing them belong to the input method.
const composing = new WeakMap();
addEventListener('compositionstart', e => composing.set(e.target, true), true);
for (const end of ['compositionend', 'blur'])
  addEventListener(end, e => composing.delete(e.target), true);
export const composingKey = e => e.isComposing || e.keyCode === 229 || composing.has(e.target);

const shortcuts = [];
/** keys: as KeyboardEvent.key has them, in lower case; when: whether it is for now; name: for the list of them */
export const shortcut = one => shortcuts.push(one);
export const shortcutsNow = () => shortcuts.filter(s => s.when());
addEventListener('keydown', e => {
  if (composingKey(e))
    return;
  if (e.key === 'Escape' && top) {
    e.preventDefault();
    return shut();
  }
  const on = e.target;
  if (e.ctrlKey || e.metaKey || e.altKey || on.matches?.('input, select, textarea, [role=slider]') ||
      ((e.key === 'Enter' || e.key === ' ') && on.matches?.('button, a')))
    return;
  const found = shortcuts.find(s => s.keys.includes(e.key.toLowerCase()) && s.when());
  if (!found)
    return;
  e.preventDefault();
  if (!e.repeat || found.repeats)
    found.run(e);
});
