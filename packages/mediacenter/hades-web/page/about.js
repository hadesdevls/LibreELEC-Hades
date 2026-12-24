// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// This phone: what it may do here, the language of the page, the keys of a keyboard, and how to take it off the TV.
import {el, button, icon, sheet, shut, shortcutsNow} from './dom.js';
import {state, keyed, level, leave} from './link.js';
import {until} from './now.js';
import {t, languages, language, choose} from './text.js';

const NAMES = ['', 'guest', 'remote', 'picture', 'administer'];
export const levelName = l => l ? t(`level.${NAMES[l]}`) : '';
/** What a permission may do; of a guest, with when it ends, once that is known: nothing is said by halves */
export const levelText = (l, end = state.me?.until) => l === 1 ? state.me?.soon ? '' : `${t('guest.may')} ${until(end)}`.trim() : l
  ? t(`level.${NAMES[l]}.may`) : '';

/** The languages, each one in its own words, with the one of now in sight */
export function tongues({rebuild}) {
  const rows = languages().map(l => el('button', {type: 'button', class: 'row', lang: l.code.replace(/_.*/, ''),
    'aria-current': l.code === language.code ? 'true' : null, autofocus: l.code === language.code,
    on: {click: async () => {
      await choose(l.code);
      shut();
      rebuild();
    }}}, el('span', {class: 'm'}, el('b', {text: l.name, dir: 'auto'})), icon('tick')));
  sheet(t('language'), [el('div', {class: 'group'}, ...rows)]);
  rows.find(row => row.ariaCurrent)?.scrollIntoView({block: 'center'});
}

export function about(shell) {
  const mine = el('div', {class: 'group'},
    el('div', {class: 'row'}, el('span', {class: 'm'}, el('b', {text: keyed ? t('key') : levelName(level())}),
      el('small', {text: keyed ? t('key.may') : levelText(level())}), el('small', {text: t(keyed ? 'key.whole' : 'about.change')}))),
    el('button', {type: 'button', class: 'row', on: {click: () => tongues(shell)}}, el('span', {class: 'm'}, el('b', {text: t('language')}),
      el('small', {text: languages().find(l => l.code === language.code)?.name, dir: 'auto'})), icon('globe')));
  const keys = matchMedia('(hover: hover) and (pointer: fine)').matches && el('section', {},
    el('h3', {text: t('keys')}), el('dl', {class: 'keysl'}, ...[...new Map(shortcutsNow().map(s => [s.name, s])).values()].map(s =>
      el('div', {}, el('dt', {text: t(s.name)}), el('dd', {}, el('kbd', {text: s.shows}))))));
  let sure = false;
  const out = button({name: t('leave'), class: 'btn wide', run: e => {
    if (sure)
      return shut(), leave();
    sure = true;
    e.currentTarget.lastChild.textContent = t('leave.sure');
  }});
  // (the list of the phones is the player's: while it does not answer nobody could take this one off it)
  sheet(t('about'), [mine, keys, (keyed || !state.rescue) && el('section', {}, out)]);
}
