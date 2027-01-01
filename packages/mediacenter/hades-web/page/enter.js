// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Before the page: letting this phone in, with the number that both show, and what is said when it cannot be.
import {el, button} from './dom.js';
import {state, keyed, ask, enter, begin, isKnown, hurry, choose} from './link.js';
import {codeIn, unpack, wayToApp} from './app.js';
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
  const found = codeIn(location.hash);
  if (!found)
    return null;
  history.replaceState(null, '', location.pathname);
  app = found.app ? found.secret : null;
  return unpack(found.secret.replace(/-/g, '+').replace(/_/g, '/') + '==');
}
let app = null; // the letters of the code, where this phone may go on in the app

let tried = null; // the code that this phone came with
/** texts: when they are there. Only a phone that says how it is called needs them: the others are on their way already */
export async function start(texts) {
  if (!keyed && location.hash === '#reconnect') {
    history.replaceState(null, '', location.pathname);
    tried = null;
    if (!isKnown())
      await texts;
    return enter();
  }
  const secret = tried = code();
  if (secret || !isKnown())
    await texts;
  // (a key is for once, and its code may be read twice: the phone that is in goes on in)
  if (secret && keyed && isKnown())
    return enter(() => ask(secret, ownName()));
  // (nothing of it is used yet: a code is for one)
  if (secret && app)
    return choose();
  if (secret)
    return ask(secret, ownName());
  return isKnown() ? enter() : ask(null, ownName());
}
const again = () => ask(keyed ? tried : null, ownName());
addEventListener('hashchange', () => {
  if (location.hash.length > 1)
    start();
});

const digits = text => `${text.slice(0, 3)} ${text.slice(3)}`;
/** The page of each phase that is not the page itself */
export function gate() {
  const box = (title, texts, ...more) => [el('h1', {text: title}), ...texts.map(text => el('p', {text})), ...more];
  const go = (name, run, cls = 'btn on') => button({name: t(name), class: cls, run});
  const steps = () => el('ol', {class: 'steps'}, ...['how.1', 'how.2', 'how.3'].map(k => el('li', {text: t(k)})));
  // (one that came with a key has no TV to look at: what is said is not about it)
  const over = () => box(t('key.over'), [t('key.over.why')], tried && go('retry', again));
  const byKey = {
    start: () => state.lost ? box(t('lost.none'), [t('key.lost')], go('retry', hurry)) : [el('p', {class: 'sr', text: t('start')})],
    busy: () => box(t('key'), [t('no.busy')], go('retry', again)),
    silent: () => box(t('lost.none'), [t('key.lost')], go('retry', tried ? again : start)),
    closed: over, no: over, unknown: over, removed: over, ended: over, left: over,
  };
  const inside = (keyed && byKey[state.phase] || {
    start: () => state.lost ? box(t('lost.none'), [t('lost.why')], go('retry', hurry)) : [el('p', {class: 'sr', text: t('start')})],
    asking: () => [el('p', {text: t('start')})],
    number: () => [el('p', {text: t('number.same')}), el('div', {class: 'code num', dir: 'ltr', role: 'img', text: digits(state.digits),
      'aria-label': state.digits.split('').join(' ')}), el('p', {text: t('number.choose')})],
    welcome: () => box(t('in'), [`${levelName(state.me?.level)}. ${levelText(state.me?.level)}`.trim(), t('in.next')], go('in.start', begin)),
    choose: () => box(t('closed'), [t('app.why')], el('a', {class: 'btn on', href: wayToApp(app), text: t('app.open')}),
      go('other.here', () => ask(tried, ownName()), 'btn')),
    closed: () => box(t('closed'), [t('closed.why')], steps(), go('closed.ready', again)),
    busy: () => box(t('wait'), [t('wait.why')], go('retry', again)),
    silent: () => box(t('lost.none'), [t('lost.why')], go('retry', start)),
    no: () => box(t('no'), [t('no.why')], go('again', again)),
    full: () => box(t('full'), [t('full.why')], go('again', again)),
    unknown: () => box(t('unknown'), [t('unknown.why')], steps(), go('closed.ready', again), go('retry', () => enter(), 'btn')),
    removed: () => box(t('removed'), [t('removed.why')], steps(), go('closed.ready', again)),
    ended: () => box(t('ended'), [t('ended.why')], steps(), go('closed.ready', again)),
    left: () => box(t('gone'), [t('gone.why')], go('again', again, 'btn')),
    strange: () => box(t('strange'), [t('strange.why')], go('again', again, 'btn')),
    other: () => box(t('other'), [t('other.why')], go('other.here', () => enter())),
  }[state.phase])();
  return el('main', {class: `pair ${state.phase}`, tabindex: -1}, el('span', {class: 'ecl big'}), ...inside);
}
