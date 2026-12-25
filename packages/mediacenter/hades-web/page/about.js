// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// This phone: what it may do here, the language of the page, the keys of a keyboard, and how to take it off the TV.
import {el, button, icon, sheet, shut, shortcutsNow} from './dom.js';
import {state, keyed, level, leave} from './link.js';
import {until} from './now.js';
import {canBeWhole, wanted, whole} from './whole.js';
import {t, languages, language, choose, computer} from './text.js';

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

// A browser that can install the page itself says so once, before anybody asks (only where it comes over https or from
// this very computer); in the rest it is in the menu of the browser, and the page can only say where
let offer = null;
addEventListener('beforeinstallprompt', event => {
  event.preventDefault();
  offer = event;
});
addEventListener('appinstalled', () => offer = null);
const installed = () => matchMedia('(display-mode: standalone)').matches || navigator.standalone === true;
/** To have it as an app: with the browser's own question where there is one, else with the way to it. An iPhone keeps what
 *  the app knows apart from what Safari does, so the TV has to let it in too */
async function install() {
  const asked = offer;
  offer = null;
  if (asked)
    return shut(), asked.prompt();
  sheet(t(asApp() ? 'install' : 'icon'), [el('p', {class: 'soft', text: t(apple ? 'install.ios' : asApp() ? 'install.how' : 'icon.how')})]);
}
/** In the hand, a browser installs only what comes over https; an iPhone, whatever it is. The rest get an icon that opens
 *  the page in the browser, and are not told that it is an app */
const apple = 'standalone' in navigator; // (only its Safari has it)
const asApp = () => apple || isSecureContext || computer();
/** ... and all of the screen for it, which is what an app would have had */
function screen() {
  const node = el('button', {type: 'button', class: 'row', role: 'switch', 'aria-checked': String(wanted()), on: {click: () => {
    const on = node.ariaChecked !== 'true';
    whole(on);
    node.ariaChecked = String(on);
  }}}, el('span', {class: 'm'}, el('b', {text: t('screen.whole')})), el('span', {class: 'sw'}));
  return node;
}

export function about(shell) {
  const mine = el('div', {class: 'group'},
    el('div', {class: 'row'}, el('span', {class: 'm'}, el('b', {text: keyed ? t('key') : levelName(level())}),
      el('small', {text: keyed ? t('key.may') : levelText(level())}), el('small', {text: t(keyed ? 'key.whole' : 'about.change')}))),
    el('button', {type: 'button', class: 'row', on: {click: () => tongues(shell)}}, el('span', {class: 'm'}, el('b', {text: t('language')}),
      el('small', {text: languages().find(l => l.code === language.code)?.name, dir: 'auto'})), icon('globe')),
    !installed() && el('button', {type: 'button', class: 'row', on: {click: install}}, el('span', {class: 'm'},
      el('b', {text: t(asApp() ? 'install' : 'icon')}), asApp() && el('small', {text: t('install.why')})), icon('plus')),
    !asApp() && canBeWhole() && screen());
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
