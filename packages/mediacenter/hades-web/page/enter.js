// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Before the page: letting this phone in, with the number that both show, and what is said when it cannot be.
import {el, button} from './dom.js';
import {state, ask, enter, begin, isKnown, hurry} from './link.js';
import {levelName, levelText} from './about.js';
import {t} from './text.js';

/** What this phone calls itself on the TV, until somebody there calls it something else */
function ownName() {
  const a = navigator.userAgent, touch = navigator.maxTouchPoints > 1;
  const what = /iPhone/.test(a) ? 'iPhone' : /iPad/.test(a) || (/Macintosh/.test(a) && touch) ? 'iPad'
    : /Android/.test(a) ? t(/Mobile/.test(a) ? 'phone.android' : 'phone.tablet') : /Windows/.test(a) ? t('phone.windows')
      : /Macintosh/.test(a) ? 'Mac' : t('phone.computer');
  const by = /SamsungBrowser/.test(a) ? 'Samsung Internet' : /Firefox|FxiOS/.test(a) ? 'Firefox' : /Edg/.test(a) ? 'Edge'
    : /OPR|Opera/.test(a) ? 'Opera' : /Chrome|CriOS/.test(a) ? 'Chrome' : /Safari/.test(a) ? 'Safari' : '';
  return by ? `${what}, ${by}` : what;
}

/** The code on the TV comes after the # of the address, that a browser sends nobody; it is taken off the address at once */
function code() {
  const text = location.hash.slice(1);
  if (!/^[\w-]{22}$/.test(text))
    return null;
  history.replaceState(null, '', location.pathname);
  return Uint8Array.from(atob(text.replace(/-/g, '+').replace(/_/g, '/') + '=='), c => c.charCodeAt(0));
}

export function start() {
  const secret = code();
  if (secret)
    return ask(secret, ownName());
  return isKnown() ? enter() : ask(null, ownName());
}
const again = () => ask(null, ownName());
addEventListener('hashchange', () => {
  const secret = code();
  if (secret)
    ask(secret, ownName());
});

const digits = text => `${text.slice(0, 3)} ${text.slice(3)}`;
/** The page of each phase that is not the page itself */
export function gate() {
  const box = (title, texts, ...more) => [el('h1', {text: title}), ...texts.map(text => el('p', {text})), ...more];
  const go = (name, run, cls = 'btn on') => button({name: t(name), class: cls, run});
  const steps = () => el('ol', {class: 'steps'}, ...['how.1', 'how.2', 'how.3'].map(k => el('li', {text: t(k)})));
  const inside = {
    start: () => state.lost ? box(t('lost.none'), [t('lost.why')], go('retry', hurry)) : [el('p', {class: 'sr', text: t('start')})],
    asking: () => [el('p', {text: t('start')})],
    number: () => [el('p', {text: t('number.same')}), el('div', {class: 'code num', dir: 'ltr', role: 'img', text: digits(state.digits),
      'aria-label': state.digits.split('').join(' ')}), el('p', {text: t('number.choose')})],
    welcome: () => box(t('in'), [`${levelName(state.me?.level)}. ${levelText(state.me?.level)}`.trim(), t('in.next')], go('in.start', begin)),
    closed: () => box(t('closed'), [t('closed.why')], steps(), go('closed.ready', again)),
    busy: () => box(t('wait'), [t('wait.why')], go('retry', again)),
    silent: () => box(t('lost.none'), [t('lost.why')], go('retry', start)),
    no: () => box(t('no'), [t('no.why')], go('again', again)),
    unknown: () => box(t('unknown'), [t('unknown.why')], steps(), go('closed.ready', again), go('retry', enter, 'btn')),
    removed: () => box(t('removed'), [t('removed.why')], steps(), go('closed.ready', again)),
    ended: () => box(t('ended'), [t('ended.why')], steps(), go('closed.ready', again)),
    left: () => box(t('gone'), [t('gone.why')], go('again', again, 'btn')),
    strange: () => box(t('strange'), [t('strange.why')], go('again', again, 'btn')),
    other: () => box(t('other'), [t('other.why')], go('other.here', enter)),
  }[state.phase]();
  return el('main', {class: `pair ${state.phase}`, tabindex: -1}, el('span', {class: 'ecl big'}), ...inside);
}
