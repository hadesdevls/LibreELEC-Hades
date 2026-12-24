// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The texts of the page, in the language of the phone (not of the TV) or in the one chosen in it: only that one is
// downloaded. All of them are in lang/, one file for each language; lang/index.json says which there are, the name that
// each one gives itself, whether it is written from right to left, and what other regions read it.
const STORE = 'hades-web-language';
const ENGLISH = 'en_gb';
let texts = {}, list = [{code: ENGLISH, name: 'English'}];

export let language = list[0];
export const languages = () => list;

/** Whether this is a computer and not something in the hand: a few texts have another way to call it (key.pc) */
export const computer = () => matchMedia('(hover: hover) and (pointer: fine)').matches;
/** The text of a key, with what goes in its {marks} */
export const t = (key, more = {}) => (computer() && texts[`${key}.pc`] || (texts[key] ?? key)).replace(/\{(\w+)\}/g,
  (all, mark) => more[mark] ?? all);
/** Whether there is a text for something that the player says in codes of its own */
export const has = key => key in texts;
/** As the dates and the reading of screens want its name: es-ES */
export const locale = () => language.code.split('@')[0].replace(/_(\w+)/, (all, region) => '-' + region.toUpperCase());
/** A mode as the player writes it, 3840x2160 @ 60.000 Hz, in the figures of the language: half of them would read sixty
 *  thousand there */
export const mode = text => (text || '').replace(/(\d)x(\d)/g, '$1 × $2').replace(/ @ (\d+(?:\.\d+)?)/, (all, rate) =>
  `, ${new Intl.NumberFormat(locale(), {maximumFractionDigits: 3, useGrouping: false}).format(rate)}`);

const get = async path => (await fetch(path, {credentials: 'omit'})).json();

/** The best of the list for what the browser asks for: the same region, one that reads it too, the same language */
export function best(wanted, all) {
  for (const one of wanted.map(w => w.toLowerCase())) {
    const [name] = one.split('-'), region = one.split('-').slice(1).filter(r => r.length !== 4).join('_');
    const found = (region && all.find(l => l.code === `${name}_${region}`)) || all.find(l => l.also?.includes(one)) ||
      all.find(l => l.code.split('_')[0] === name);
    if (found)
      return found;
  }
  return all.find(l => l.code === ENGLISH);
}

export async function begin() {
  let chosen = null;
  try {
    chosen = localStorage.getItem(STORE);
  } catch { /* (nothing is kept) */ }
  list = await get('/lang/index.json').catch(() => list);
  await use(list.find(l => l.code === chosen) || best(navigator.languages || [navigator.language || 'en'], list));
}

async function use(one) {
  texts = await get(`/lang/${one.code}.json`);
  language = one;
  document.documentElement.lang = locale();
  document.documentElement.dir = one.rtl ? 'rtl' : 'ltr';
}

export async function choose(code) {
  await use(list.find(l => l.code === code));
  try {
    localStorage.setItem(STORE, code);
  } catch { /* (only until it is closed) */ }
}
