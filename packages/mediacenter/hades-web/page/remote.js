// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The remote control: what has the focus on the TV, the disc (arrows, OK, and the volume around it) and the keys. It is
// a section of its own, and stays beside the others on a wide screen.
import {el, set, svg, button, icon, shortcut, covered, draw, hide, snug, snugly} from './dom.js';
import {state, level, order, picture, isBusy} from './link.js';
import {act} from './act.js';
import {plain, plays} from './now.js';
import {t} from './text.js';

const ANGLE = {up: 0, right: 90, down: 180, left: 270};
const rings = new Set(); // what turns to where one went: the disc, and the ring of the dark
const words = new Set(); // the same, in words (the dark)

/** An arrow or OK */
export function press(op) {
  for (const {node, turns} of rings) {
    if (!node.isConnected)
      continue;
    clearTimeout(node.back);
    if (op === 'ok') {
      node.classList.add('hit');
      node.back = setTimeout(() => node.classList.remove('hit'), 180);
    } else {
      turns.style.setProperty('--a', ANGLE[op] + 'deg');
      node.back = setTimeout(() => turns.style.removeProperty('--a'), 1100);
    }
  }
  return act(op);
}
export function ring(node, turns = node) {
  rings.add({node, turns});
}
export const tell = fn => words.add(fn);

/** The volume by a finger or a key: +1, -1 */
export function louder(by) {
  const {form, level: at = 0} = state.vol || {};
  if (form === 'level') {
    // (shown at once; the player says after what it really is)
    state.vol = {...state.vol, muted: by > 0 ? false : state.vol.muted, level: Math.max(0, Math.min(100, at + by * 2))};
    for (const fn of words)
      fn();
  }
  return act('volumeby', form === 'level' ? by * 2 : by);
}
export function volumeWord() {
  const {form, muted, level: at} = state.vol || {};
  return !form ? '' : muted ? t('muted') : form === 'level' ? t('volume.at', {level: at}) : t(form === 'steps' ? 'volume.receiver' : 'volume.theirs');
}

/** Repeats while it is held, no faster than the TV answers */
function held(node, run, {after = 420, every = 130} = {}) {
  node.addEventListener('pointerdown', e => {
    if (e.button)
      return;
    let times = 0;
    const timer = setInterval(() => {
      if (performance.now() - since > after && !isBusy()) {
        ++times;
        run();
      }
    }, every), since = performance.now();
    const end = () => {
      clearInterval(timer);
      for (const what of ['pointerup', 'pointercancel', 'pointerleave', 'hades-swipe'])
        node.removeEventListener(what, end);
      if (times)
        node.addEventListener('click', stopped, {once: true, capture: true});
      setTimeout(() => node.removeEventListener('click', stopped, {capture: true}), 60);
    };
    const stopped = click => click.stopImmediatePropagation();
    for (const what of ['pointerup', 'pointercancel', 'pointerleave', 'hades-swipe'])
      node.addEventListener(what, end);
  });
  return node;
}

const at = v => {
  const a = (135 + 270 * v) * Math.PI / 180;
  return [160 + 150 * Math.cos(a), 160 + 150 * Math.sin(a)];
};
const arc = v => `M${at(0)}A150 150 0 ${270 * v > 180 ? 1 : 0} 1 ${at(v)}`;

export function disc() {
  const drawn = svg('svg', {viewBox: '0 0 320 320', 'aria-hidden': 'true'}), says = el('span', {class: 'vols num'}), sun = el('span', {class: 'sun'});
  const key = (cls, op, name) => held(button({name: t(name), icon: op, bare: true, class: cls, run: () => press(op)}), () => press(op));
  const ok = el('button', {type: 'button', class: 'o', text: t('ok'), on: {click: e => {
    if (e.detail > 0)
      e.currentTarget.blur();
    press('ok');
  }}});
  const hub = snugly(el('div', {class: 'hub', role: 'group', 'aria-label': t('arrows')},
    key('u', 'up', 'up'), key('r', 'right', 'right'), key('d', 'down', 'down'), key('l', 'left', 'left'), ok));
  const vol = (cls, by, name, drawing) =>
    held(button({name: t(name), icon: drawing, bare: true, class: `volk ${cls}`, run: () => louder(by)}), () => louder(by));
  const less = vol('a', -1, 'volume.down', 'minus'), more = vol('b', 1, 'volume.up', 'plus');
  const node = el('div', {class: 'disc', dir: 'ltr'}, drawn, hub, sun, less, more, says);
  ring(node, sun);
  let shown = '', until = 0, local = 0;
  const paint = () => {
    const {form = 'theirs', muted, level: now = 0} = state.vol || {}, v = (performance.now() < until ? local : now) / 100;
    const key = [form, muted, v, volumeWord()].join();
    if (key === shown)
      return;
    shown = key;
    const base = {fill: 'none', 'stroke-width': 5, 'stroke-linecap': 'round'}, [x, y] = at(form === 'steps' ? 0.5 : v);
    drawn.replaceChildren(
      svg('path', {d: arc(0.9999), class: `rail-${form}`, ...base, 'stroke-dasharray': form === 'steps' ? '1 15' : null}),
      ...form === 'level' ? [svg('path', {d: arc(Math.max(0.001, v)), class: muted ? 'mutes' : 'sounds', ...base})] : [],
      ...form !== 'theirs' ? [svg('circle', {cx: x, cy: y, r: 17, class: 'halo'}), svg('circle', {cx: x, cy: y, r: 10.5, class: 'knob'})] : []);
    hide(less, form === 'theirs');
    hide(more, form === 'theirs');
    says.textContent = volumeWord();
  };
  words.add(() => {
    until = 0;
    paint();
  });

  // A finger over the disc is an arrow for each stretch that it goes; on the ring, it turns the volume
  let swiped = -Infinity;
  node.addEventListener('click', e => {
    if (performance.now() - swiped < 350)
      e.stopImmediatePropagation();
  }, {capture: true});
  node.addEventListener('pointerdown', e => {
    if (e.button || e.target.closest('.volk'))
      return;
    const r = node.getBoundingClientRect(), cx = r.left + r.width / 2, cy = r.top + r.height / 2;
    let move, up = () => {};
    if (Math.hypot(e.clientX - cx, e.clientY - cy) / r.width > 0.375) {
      if (state.vol?.form !== 'level')
        return;
      const angle = q => (Math.atan2(q.clientY - cy, q.clientX - cx) * 180 / Math.PI - 135 + 720) % 360;
      let before = angle(e), v = state.vol.level, moved = 0;
      move = q => {
        const a = angle(q), step = (a - before + 540) % 360 - 180;
        before = a;
        moved += Math.abs(step);
        v = Math.max(0, Math.min(100, v + step / 2.7));
        if (moved < 2)
          return;
        local = Math.round(v);
        until = performance.now() + 1200;
        state.vol.muted = false;
        paint();
        says.textContent = t('volume.at', {level: local});
        order('volumeto', local);
      };
      up = () => moved < 2 && louder(before / 2.7 > state.vol.level ? 1 : -1);
    } else {
      let n = 0;
      move = q => {
        const dx = q.clientX - e.clientX, dy = q.clientY - e.clientY, far = Math.max(Math.abs(dx), Math.abs(dy)), s = Math.floor((far + 12) / 46);
        if (far <= 30 || s <= n)
          return;
        n = s;
        swiped = performance.now();
        e.target.closest('button')?.dispatchEvent(new Event('hades-swipe'));
        press(Math.abs(dx) > Math.abs(dy) ? dx > 0 ? 'right' : 'left' : dy > 0 ? 'down' : 'up');
      };
      up = () => n && (swiped = performance.now());
    }
    const mine = fn => q => q.pointerId === e.pointerId && fn(q), moves = mine(move);
    const end = mine(() => {
      removeEventListener('pointermove', moves);
      removeEventListener('pointerup', end);
      removeEventListener('pointercancel', end);
      up();
    });
    addEventListener('pointermove', moves);
    addEventListener('pointerup', end);
    addEventListener('pointercancel', end);
  });
  return {node, update: paint};
}

/** What has the focus on the TV, in two lines: where, and what */
export function focusWords() {
  const f = state.focus, needs = f && f.needs > level();
  if (state.ask)
    return {icon: 'key', small: t('write.asks'), big: plain(state.ask.head) || t('write')};
  if (!f)
    return {icon: 'screen', small: '', big: ''};
  if (f.question)
    return {icon: 'lock', small: t('focus.on', {window: plain(f.window)}), big: t('no.question')};
  if (f.full && plays())
    return {cover: true, icon: 'play', small: t('focus.plays'), big: plain(state.now.title)};
  if (needs)
    return {icon: 'lock', small: t('focus.on', {window: plain(f.window)}), big: t(f.needs === 3 ? 'focus.picture' : 'focus.settings')};
  const window = plain(f.window), text = plain(f.text);
  return text ? {icon: 'screen', small: t('focus.on', {window}), big: text} : {icon: 'screen', small: t('focus.tv'), big: window};
}
export function focusBox() {
  const pic = el('span', {class: 'ph'}), small = el('small'), big = el('b');
  small.dir = big.dir = 'auto';
  const node = el('div', {class: 'focus'}, pic, el('div', {class: 'm', 'aria-live': 'polite'}, small, big));
  let shown = '';
  const update = () => {
    const words = focusWords(), url = words.cover ? picture(update) : null, key = words.icon + url;
    set(small, {text: words.small});
    set(big, {text: words.big});
    if (key !== shown)
      pic.replaceChildren(url ? el('img', {src: url, alt: ''}) : icon(words.icon));
    shown = key;
  };
  return {node, update};
}

export function keys({write, dark}) {
  const key = (name, drawn, run, more = {}) => button({name: t(name), icon: drawn, run, ...more});
  const pp = key('play', 'play', () => act('playpause')), mute = key('mute', 'speaker', () => act('mute'));
  const node = snugly(el('div', {class: 'keys'},
    key('back', 'back', () => act('back')), key('home', 'home', () => act('home')),
    key('options', 'options', () => act('options')), key('info', 'info', () => act('info')),
    pp, key('keyboard', 'key', () => write(true)), mute, key('dark', 'moon', dark)));
  return {node, update() {
    const on = state.now?.s === 'play', name = on ? t('pause') : t('play');
    draw(pp, on ? 'pause' : 'play');
    if (pp.lastChild.textContent !== name) {
      set(pp.lastChild, {text: name});
      snug(node);
    }
    set(pp, {disabled: !plays()});
    set(mute, {'aria-pressed': String(!!state.vol?.muted)});
    set(mute, {disabled: state.vol?.form === 'theirs'});
  }};
}

export function remote(shell) {
  const parts = [focusBox(), disc(), keys(shell)];
  return {node: el('div', {class: 'remote'}, ...parts.map(p => p.node)), update: () => parts.forEach(p => p.update())};
}

/** With a keyboard: the arrows move the TV in this section; the rest, anywhere */
export function begin(shell) {
  const may = least => () => state.phase === 'in' && level() >= least && !covered(), here = () => may(2)() && shell.section() === 'remote';
  for (const [key, op] of [['arrowup', 'up'], ['arrowdown', 'down'], ['arrowleft', 'left'], ['arrowright', 'right']])
    shortcut({keys: [key], when: here, repeats: true, run: e => (!e.repeat || !isBusy()) && press(op), name: 'arrows', shows: '↑ ↓ ← →'});
  shortcut({keys: ['enter'], when: here, run: () => press('ok'), name: 'ok', shows: 'Enter'});
  shortcut({keys: ['backspace', 'escape'], when: here, run: () => act('back'), name: 'back', shows: 'Backspace'});
  shortcut({keys: ['h'], when: may(2), run: () => act('home'), name: 'home', shows: 'H'});
  shortcut({keys: ['c'], when: may(2), run: () => act('options'), name: 'options', shows: 'C'});
  shortcut({keys: ['i'], when: may(2), run: () => act('info'), name: 'info', shows: 'I'});
  shortcut({keys: [' ', 'k'], when: may(1), run: () => act('playpause'), name: 'keys.pause', shows: 'K'});
  shortcut({keys: ['j'], when: may(2), run: () => act('seekby', -10), repeats: true, name: 'skip.back', shows: 'J'});
  shortcut({keys: ['l'], when: may(2), run: () => act('seekby', 10), repeats: true, name: 'skip.on', shows: 'L'});
  shortcut({keys: ['+', '='], when: may(1), run: () => louder(1), repeats: true, name: 'volume.up', shows: '+'});
  shortcut({keys: ['-'], when: may(1), run: () => louder(-1), repeats: true, name: 'volume.down', shows: '-'});
  shortcut({keys: ['m'], when: may(1), run: () => act('mute'), name: 'mute', shows: 'M'});
  shortcut({keys: ['d'], when: may(2), run: shell.dark, name: 'dark', shows: 'D'});
}
