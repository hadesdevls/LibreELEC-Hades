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

// Each icon, in 24 x 24: lines (M...), filled (*M...), dots (.M...), a circle (o x y r), a rectangle (r x y w h round)
const ICONS = {
  now: ['o 12 12 8.6', '*M10 8.6v6.8l5.4-3.4z'],
  remote: ['o 12 12 8.6', 'o 12 12 2.6', '.M12 5.8v.01M12 18.2v.01M5.8 12h.01M18.2 12h.01'],
  play: ['*M8 5.2v13.6l11-6.8z'],
  pause: ['*M7.4 5.4h3v13.2h-3zM13.6 5.4h3v13.2h-3z'],
  stop: ['*r 6.6 6.6 10.8 10.8 1.6'],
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
  speaker: ['M4 9.6v4.8h3.4L12 18.4V5.6L7.4 9.6z', 'M15.4 9a4.2 4.2 0 0 1 0 6M18 6.6a7.6 7.6 0 0 1 0 10.8'],
  globe: ['o 12 12 8.6', 'M3.8 12h16.4M12 3.6c5 5 5 11.8 0 16.8M12 3.6c-5 5-5 11.8 0 16.8'],
  lock: ['r 5.4 10.6 13.2 9 2.4', 'M8.4 10.6V8a3.6 3.6 0 0 1 7.2 0v2.6'],
  phone: ['r 6.6 2.8 10.8 18.4 2.6', '.M12 18.1v.01'],
  screen: ['r 3.2 5 17.6 11 2.6', 'M6.4 19.4h11.2'],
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
  return svg('svg', {class: 'i', viewBox: '0 0 24 24', 'aria-hidden': 'true'}, ...shapes);
}

/** A button: an icon with its name under it, beside it, or only for who does not see it (bare) */
export function button({name, icon: drawn, bare = false, run, ...more}) {
  return el('button', {type: 'button', 'aria-label': bare && name, ...more, on: {click: e => {
    // (a click with a pointer does not keep the keyboard for this button: the arrows and the space stay the TV's)
    if (e.detail > 0)
      e.currentTarget.blur();
    run(e);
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
  if (history.state?.over) {
    leaving = true;
    history.back();
  }
}
addEventListener('popstate', () => {
  if (leaving)
    leaving = false;
  else
    shut();
});

/** A panel with a title and its way out */
export function sheet(title, inside, closed) {
  const head = el('h2', {text: title, id: 'sheet-title'});
  const node = el('div', {class: 'veil', on: {click: e => e.target === node && shut()}},
    el('div', {class: 'sheet', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'sheet-title'},
      el('div', {class: 'top'}, head, button({name: t('close'), icon: 'x', bare: true, class: 'round x', run: shut})),
      ...inside));
  over(node, closed);
  return node;
}

const notice = document.getElementById('say');
let gone = 0;
export function say(text) {
  clearTimeout(gone);
  notice.textContent = text;
  notice.classList.add('on');
  gone = setTimeout(() => notice.classList.remove('on'), 2500 + text.length * 45);
}

// ------------------------------------------------------------------------------------------- the keyboard

const shortcuts = [];
/** keys: as KeyboardEvent.key has them, in lower case; when: whether it is for now; name: for the list of them */
export const shortcut = one => shortcuts.push(one);
export const shortcutsNow = () => shortcuts.filter(s => s.when());
addEventListener('keydown', e => {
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
