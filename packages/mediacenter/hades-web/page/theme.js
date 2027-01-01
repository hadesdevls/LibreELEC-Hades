// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The page in the colours of the TV: they come with what the TV says of itself (WebTheme.cpp), and page.css takes them by
// name. On dark, on light or as the phone is, which is of this phone. What there was the last time is there from the first
// moment, before the TV answers (start.js). A TV with another skin has no look to give: the page is as it was.
import {THEMES, lookOf, pageColors, hex} from './palette.js';
import {state, watch} from './link.js';

const CLEAR = ['bg', 'light', 'ink', 'up', 'shade', 'cold', 'low', 'mark']; // what page.css lets the rest be seen through
export const HADES = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0]; // the look as it comes
const TRYING_MS = 2500; // for so long, what a finger asked for is what there is, whatever the TV still says
/** What the drawings of the page are made with: always on dark. mark: a limit or a mean that was measured,
 *  other: the other of two readings; the same in every look */
export const INK = {paper: '#F7F6F2', ash: '#9CA1AB', light: '#FFDEB3', mark: '#FFDEB3', other: '#7FA6EE', grid: '#ffffff14', quiet: '#ffffff70'};

/** What this phone remembers for itself; none of it is needed */
function kept(name, good) {
  try {
    const it = JSON.parse(localStorage.getItem(`hades-web-${name}`));
    return good(it) ? it : null;
  } catch {
    return null;
  }
}
function keep(name, value) {
  try {
    localStorage.setItem(`hades-web-${name}`, JSON.stringify(value));
  } catch { /* (only until it is closed) */ }
}

const bright = matchMedia('(prefers-color-scheme: light)');
const isStyle = it => Array.isArray(it) && it.length === 10 && it.every(Number.isInteger) && it[0] in THEMES;
let tried = null, until = 0, late = 0, shows = '';
const painted = new Set();

/** 'dark', as it comes; 'light'; 'auto', as this phone is */
export const SCHEMES = ['dark', 'light', 'auto'];
export let scheme = kept('scheme', it => SCHEMES.includes(it)) || SCHEMES[0];
export function setScheme(one) {
  scheme = one;
  keep('scheme', one);
  paint();
}

/** What there is on the TV, or what a finger asks for while it is on its way: {style, film}; null: another skin */
export const now = () => performance.now() < until && tried || state.theme || null;
/** Colours the page at once with what was asked for: the TV says it a moment later */
export function trying(style) {
  tried = {style, film: null};
  until = performance.now() + TRYING_MS;
  clearTimeout(late);
  late = setTimeout(paint, TRYING_MS + 100);
  paint();
}
/** Told when the colours change: what is drawn, and is not of page.css, is drawn again */
export const onPaint = fn => painted.add(fn);

function look() {
  const of = now(), style = of ? of.style : kept('look', isStyle) || HADES, film = of?.film;
  if (of && !film)
    keep('look', style);
  const [theme, own, hue, vivid] = style;
  return lookOf(THEMES[theme] || THEMES[0], film ? [film[0], film[1] / 100] : own ? [hue, vivid / 100] : null);
}
/** The colours as page.css has them: whole, and as what an alpha goes with */
function named(colors, before) {
  const all = {};
  for (const [name, color] of Object.entries(colors)) {
    const grey = /^g[0-9a-f]{6}$/.test(name);
    if (!grey)
      all[before + name] = hex(color);
    if (grey || CLEAR.includes(name))
      all[before + name + (grey ? '' : 'c')] = color.join(' ');
  }
  return all;
}

export function paint() {
  // (what is drawn is on dark in both: page.css has those colours as --d-)
  const white = scheme === 'light' || scheme === 'auto' && bright.matches, is = look(), dark = pageColors(is);
  const colors = white ? {...named(pageColors(is, true), ''), ...named(dark, 'd-')} : named(dark, '');
  const said = JSON.stringify([white, colors]), root = document.documentElement;
  if (said === shows)
    return;
  shows = said;
  root.dataset.scheme = white ? 'light' : 'dark';
  for (const [name, value] of Object.entries(colors))
    root.style.setProperty(`--${name}`, value);
  document.querySelector('meta[name=theme-color]')?.setAttribute('content', colors.bg);
  document.querySelector('meta[name=color-scheme]')?.setAttribute('content', root.dataset.scheme);
  keep('colors', {scheme: root.dataset.scheme, colors});
  Object.assign(INK, {paper: hex(dark.paper), ash: hex(dark.ash), light: hex(dark.light)});
  for (const fn of painted)
    fn();
}

watch(paint);
bright.addEventListener('change', paint);
paint();
