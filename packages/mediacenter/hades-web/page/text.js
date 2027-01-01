// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The texts of the page, in the language of the phone (not of the TV) or in the one chosen in it: only that one is
// downloaded. All of them are in lang/, one file for each language; lang/index.json says which there are, the name that
// each one gives itself, whether it is written from right to left, and what else a browser may ask for that it is for:
// other regions, other letters, and the language alone where there are several of it.
const STORE = 'hades-web-language', LAST = 'hades-web-language-last'; // the one chosen here; the one that there was
const ENGLISH = 'en_gb';
let texts = {}, list = [{code: ENGLISH, name: 'English'}];

export let language = list[0];
export const languages = () => list;

/** Whether this is a computer and not something in the hand: a few texts have another way to call it (key.pc) */
export const computer = () => matchMedia('(hover: hover) and (pointer: fine)').matches;
/** Whether it is an iPhone or an iPad (only what they browse with has it) */
export const apple = 'standalone' in navigator;
/** The text of a key, with what goes in its {marks} */
export const t = (key, more = {}) => (computer() && texts[`${key}.pc`] || (texts[key] ?? key)).replace(/\{(\w+)\}/g,
  (all, mark) => more[mark] ?? all);
/** Whether there is a text for something that the player says in codes of its own */
export const has = key => key in texts;
/** As the reading of screens wants its name: es-ES, sr-Latn-RS */
const tag = code => code.replace(/^(\w+?)_(\w+)(@latin)?$/, (all, name, region, latin) => `${name}${latin ? '-Latn' : ''}-${region.toUpperCase()}`);
/** As the dates and the figures want it: these with the digits of the TV and of what the player says, in every language */
export const locale = () => tag(language.code) + '-u-nu-latn';
/** A mode as the player writes it, 3840x2160 @ 60.000 Hz, in the figures of the language: half of them would read sixty
 *  thousand there */
export const mode = text => (text || '').replace(/(\d)x(\d)/g, '$1 × $2').replace(/ @ (\d+(?:\.\d+)?)/, (all, rate) =>
  `, ${new Intl.NumberFormat(locale(), {maximumFractionDigits: 3, useGrouping: false}).format(rate)}`);

const get = async path => (await fetch(path, {credentials: 'same-origin'})).json(); // (as the rest of the files: link.js)

/** The best of the list for what the browser asks for: one that says so, the same region, the same language */
export function best(wanted, all) {
  for (const one of wanted.map(w => w.toLowerCase())) {
    const [name] = one.split('-'), region = one.split('-').slice(1).filter(r => r.length !== 4).join('_');
    const found = all.find(l => l.also?.includes(one)) || (region && all.find(l => l.code === `${name}_${region}`)) ||
      all.find(l => l.also?.includes(name)) || all.find(l => l.code.split('_')[0] === name);
    if (found)
      return found;
  }
  return all.find(l => l.code === ENGLISH);
}

const file = code => get(`/lang/${code}.json`);
let begun = null;
/** Once, whoever asks first; and again if they did not come */
export const begin = () => begun ||= first().catch(error => {
  begun = null;
  throw error;
});
async function first() {
  let chosen = null, last = null;
  try {
    chosen = localStorage.getItem(STORE);
    last = chosen || localStorage.getItem(LAST);
  } catch { /* (nothing is kept) */ }
  // (it is almost always the one of the last time: both files at once)
  const soon = last && /^[\w@]+$/.test(last) && file(last).catch(() => null);
  list = await get('/lang/index.json').catch(() => list);
  const one = list.find(l => l.code === chosen) || best(navigator.languages || [navigator.language || 'en'], list);
  await use(one, one.code === last && await soon);
}

async function use(one, came) {
  texts = came || await file(one.code);
  try {
    localStorage.setItem(LAST, one.code);
  } catch { /* (it is asked for after the list) */ }
  language = one;
  document.documentElement.lang = tag(one.code);
  document.documentElement.dir = one.rtl ? 'rtl' : 'ltr';
}

export async function choose(code) {
  await use(list.find(l => l.code === code));
  try {
    localStorage.setItem(STORE, code);
  } catch { /* (only until it is closed) */ }
}
