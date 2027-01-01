// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// To go back: the versions of LibreELEC Hades that there are, with the settings of when each one was left; the whole copies
// that this PC keeps; and a copy of the settings that this phone keeps. The TV asks before anything is put, and the PC does
// it by its own way, that looks at who signed it (WebCopies.cpp).
import {el, fill, hide, button, sheet, say} from './dom.js';
import {state, level, pull, order, send} from './link.js';
import {row, note, cap, size, ago, every, keepFile, pickFile, sure, choose, num} from './kit.js';
import {follow} from './tracks.js';
import {t, locale} from './text.js';

const MOST = 512 * 1024, WAIT_MS = 9000;
const ANSWERS = {question: () => t('ask.tv'), level: () => t('no.level'), busy: () => t('no.busy'), lost: () => t('lost')};
const said = (came, nothing) => say(ANSWERS[came]?.() || nothing || t('pc.not'));
const DAY = {day: 'numeric', month: 'long', year: 'numeric', hour: 'numeric', minute: '2-digit'};
const day = when => new Date(when * 1000).toLocaleString(locale(), DAY);
/** In a list: in one line on a narrow phone, and the year only where it is another one */
const short = when => {
  const at = new Date(when * 1000);
  return at.toLocaleString(locale(), {...DAY, month: 'short', year: at.getFullYear() === new Date().getFullYear() ? undefined : 'numeric'});
};

/** What the settings of the system have, that take a moment to look: it is asked for once, and then each time that it is another */
function told(op, node, paint) {
  let now = null, turn = -1, since = performance.now(), going = false;
  const look = async first => {
    going = true;
    turn = state.back?.[op];
    const came = await pull(op, first ? 1 : 0);
    going = false;
    if (came?.state)
      now = came;
    else if (first)
      now = {state: 'unknown', all: []}, since = 0; // (nobody there to look for them)
    paint(now, performance.now() - since > WAIT_MS);
  };
  look(true);
  every(1000, node, () => {
    if (!going && (state.back?.[op] !== turn || now?.state === 'unknown' && since && performance.now() - since < WAIT_MS + 2000))
      look(false);
  });
  return {look: () => (since = performance.now(), look(true)), now: () => now};
}

// ------------------------------------------------------------------------------------------- the versions

const KIND = {newer: () => t('pc.versions.newer'), older: () => t('pc.versions.older'), same: () => t('pc.versions.same'),
  reinstall: () => t('pc.versions.again')};
/** \param isSafe whether a link of the list is one to follow (pc.js) */
export function versions(isSafe) {
  const inside = el('div', {class: 'versions'});
  const go = one => {
    const put = async copy => {
      const came = await order('versiongo', copy ? `${one.v}/copy` : one.v);
      said(came);
    };
    if (one.k === 'older' && one.copy)
      return choose(t('pc.versions.back', {version: one.v}), [['', t('pc.versions.keep'), t('pc.versions.keep.why')],
        ['copy', t('pc.versions.copy'), t('pc.versions.copy.why', {when: day(one.copy)})]], null, put);
    sure(one.k === 'older' ? t('pc.versions.back', {version: one.v}) : t('update.newer', {version: one.v}),
      one.k !== 'older' ? t('update.newer.why') : t(one.here ? 'pc.versions.here.why' : 'pc.versions.back.why'),
      one.k === 'older' ? t('pc.versions.go') : t('update.install'), () => put(false));
  };
  sheet(t('pc.versions'), [el('p', {class: 'soft', text: t('pc.versions.why')}), inside]);
  const from = told('versions', inside, (now, late) => fill(inside, [now, late], () => {
    const all = now.all || [];
    if (now.state === 'looking' || now.state === 'unknown' && !late)
      return [el('p', {class: 'waits', role: 'status'}, el('span', {class: 'spin'}), t('update.looking'))];
    if (now.state === 'waiting')
      return [note(t('update.waiting'))];
    if (now.state === 'locked')
      return [note(t('pc.locked'))];
    return [now.state !== 'ready' && note(now.why || t('pc.versions.none')),
      all.length > 0 && el('div', {class: 'group'}, ...all.map(one => row({icon: one.k === 'same' ? 'tick' : one.k === 'newer' ? 'up' : 'restart',
        name: one.v, help: [KIND[one.k](), one.here && t('pc.versions.here'), one.k === 'older' && one.copy && t('pc.versions.has')]
          .filter(Boolean).join('. '),
        'aria-current': one.k === 'same' ? 'true' : null,
        value: ['newer', 'older'].includes(one.k) ? t('pc.versions.pick') : '', go: false,
        run: ['newer', 'older'].includes(one.k) && now.state === 'ready' ? () => go(one) : undefined}).node)),
      all.some(one => isSafe(one.notes)) && el('p', {class: 'links'}, ...all.filter(one => isSafe(one.notes)).slice(0, 3).map(one =>
        el('a', {class: 'link', href: one.notes, target: '_blank', rel: 'noopener noreferrer', text: t('update.notes', {version: one.v})}))),
      now.state !== 'ready' && button({name: t('retry'), class: 'btn wide', run: () => from.look()}), cap(t('update.why'))];
  }));
}

// ------------------------------------------------------------------------------------------- the copies

/** The one of this phone: some settings and profiles in a small file */
function ofPhone() {
  let n = state.brought?.n || 0;
  const node = el('section', {}, el('h3', {text: t('pc.copies.phone')}), el('p', {class: 'soft', text: t('pc.copies.phone.why')}));
  const after = el('div'), undo = row({icon: 'restart', name: t('undo'), help: t('pc.copies.phone.undo'), run: async () => {
    const came = await order('settingsback');
    if (came !== 'done')
      came === 'question' ? say(t('set.waits')) : said(came, t('pc.copies.undo.no'));
  }});
  node.append(el('div', {class: 'group'},
    row({icon: 'save', name: t('pc.copies.keep'), help: t('pc.copies.keep.why'), run: async () => {
      const came = await pull('settingsout');
      if (typeof came?.text !== 'string')
        return said(came);
      keepFile(`hades-settings-${new Date().toISOString().slice(0, 10)}.json`, [came.text], 'application/json');
      say(t('pc.copies.kept'));
    }}).node,
    row({icon: 'send', name: t('pc.copies.bring'), help: t('pc.copies.bring.why'), run: () => pickFile('.json,application/json', MOST, async file => {
      const came = await send('settingsin', file);
      said(came, came === 'nothing' ? t('pc.copies.same') : came === 'not' ? t('pc.copies.not') : '');
    })}).node, undo.node), after, cap(t('pc.copies.out')));
  return {node, update() {
    const is = state.brought || {};
    hide(undo.node, !is.undo);
    if (is.n > n) {
      n = is.n;
      fill(after, is, () => note(is.how === 'no' ? t('pc.copies.no') : is.how === 'undone' ? t('pc.copies.undone')
        : [t('pc.copies.put', {n: is.changed}), is.left > 0 && t('pc.copies.left', {n: is.left})].filter(Boolean).join(' ')));
    }
  }};
}

/** Those of this PC: all of the settings, the add-ons and the library, as they were */
function ofPc() {
  const inside = el('div'), node = el('section', {}, el('h3', {text: t('pc.copies.here')}),
    el('p', {class: 'soft', text: t('pc.copies.here.why')}), inside);
  let asked = 0;
  const make = async () => {
    const came = await order('copydo', ['make', '']);
    if (came !== 'done')
      return said(came);
    // (it says that it makes one, at once; if not, the settings of the system are at something else)
    asked = performance.now();
    setTimeout(() => {
      if (inside.isConnected && asked && from.now()?.state !== 'making')
        say(t('no.busy'));
    }, 6000);
  };
  const back = one => sure(t('pc.copies.back'), t('pc.copies.back.why', {when: day(one.when), version: one.v}), t('pc.copies.back.yes'),
    async () => said(await order('copydo', ['back', one.id])));
  const from = told('copies', inside, (now, late) => {
    if (now.state === 'making' || asked && now.state === 'room')
      asked = 0;
    fill(inside, [now, late], () => {
      if (now.state === 'looking' || now.state === 'unknown' && !late)
        return [el('p', {class: 'waits', role: 'status'}, el('span', {class: 'spin'}), t('update.looking'))];
      if (now.state === 'waiting' || now.state === 'locked' || now.state === 'clean')
        return [note(now.state === 'waiting' ? t('pc.copies.waiting') : now.state === 'locked' ? t('pc.locked') : t('pc.copies.clean'))];
      const making = now.state === 'making';
      return [making && el('div', {role: 'status'}, el('p', {text: t('pc.copies.making')}), el('progress')),
        now.state === 'room' && note(t('pc.copies.room', {size: size(now.missing * 1e6)})),
        ['failed', 'unknown'].includes(now.state) && note(t('pc.copies.failed')),
        now.all.length > 0 && el('div', {class: 'group'}, ...now.all.map(one => row({icon: 'copies', name: short(one.when),
          help: [one.hand ? t('pc.copies.hand') : t('pc.copies.update'), one.v, size(one.bytes)].join(', '), value: making ? '' : t('pc.copies.pick'),
          go: false, run: making ? undefined : () => back(one)}).node)),
        now.undo && !making && el('div', {class: 'group'}, row({icon: 'restart', name: t('pc.copies.undo.here'),
          help: t('pc.copies.undo.why', {when: day(now.undo)}),
          run: async () => said(await order('copydo', ['undo', '']), t('pc.copies.undo.no'))}).node),
        !making && button({name: t('pc.copies.make'), icon: 'plus', class: 'btn wide', run: make}), cap(t('pc.copies.two'))];
    });
  });
  return node;
}

export function copies() {
  const mine = ofPhone();
  const node = sheet(t('pc.copies'), [mine.node, level() >= 4 && ofPc()]);
  follow(mine.node, mine.update);
  return node;
}
