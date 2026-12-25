// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The remote control: what has the focus on the TV, the disc (arrows, OK, and the volume round it) and the keys. It is a
// section of its own, and stays beside the others on a wide screen.
import {el, set, svg, button, icon, shortcut, covered, draw, hide, snug, snugly} from './dom.js';
import {state, level, picture, isBusy, expect} from './link.js';
import {act, volumeTo, volumeGoal, volumeLeft} from './act.js';
import {plain, plays} from './now.js';
import {t} from './text.js';

const rings = new Set(); // what lights up on the side that one pressed: the disc, and the ring of the dark
const words = new Set(); // who says the volume in words (the dark)

/** An arrow or OK: what was pressed lights up a moment. The light of the eclipse is of the mark, and stays where it is */
export function press(op) {
  for (const node of rings) {
    if (!node.isConnected) {
      rings.delete(node); // (of a page that was drawn again)
      continue;
    }
    clearTimeout(node.back);
    node.dataset.went = op;
    node.back = setTimeout(() => delete node.dataset.went, 240);
  }
  return act(op);
}
export const ring = node => rings.add(node);
export const tell = fn => words.add(fn);

/** The volume by a finger or a key: +1, -1 */
export function louder(by) {
  const {form, muted, level: at = 0} = state.vol || {};
  volumeLeft();
  const asked = act('volumeby', form === 'level' ? by * 2 : by);
  if (form !== 'level')
    return asked;
  // (shown at once; the player says after what it really is)
  const came = expect('vol', {...state.vol, muted: by > 0 ? false : muted, level: Math.max(0, Math.min(100, at + by * 2))}, asked);
  for (const fn of words)
    fn();
  return came;
}
export function volumeWord() {
  const {form, muted: silent, level: real} = state.vol || {}, goal = volumeGoal(), at = goal ?? real, muted = silent && goal === null;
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

// The disc is drawn in 320 x 320: the eclipse with the arrows in the middle (.hub, 97 from its centre to its edge), and
// everything of the volume on one circle round it, at 150. Over the top, the arc; below, where the arc ends, less, the
// sound itself and more (.volk). From the one to the other there is room for a finger, and nothing is over anything
const FROM = 160, TURN = 220; // where the arc begins, and how far it goes, in degrees
const at = v => {
  const a = (FROM + TURN * v) * Math.PI / 180;
  return [160 + 150 * Math.cos(a), 160 + 150 * Math.sin(a)];
};
const arc = v => `M${at(0)}A150 150 0 ${TURN * v > 180 ? 1 : 0} 1 ${at(v)}`;

export function disc() {
  const drawn = svg('svg', {viewBox: '0 0 320 320', 'aria-hidden': 'true'}), says = el('span', {class: 'vols'}), sun = el('span', {class: 'sun'});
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
  const count = el('span', {class: 'num', 'aria-hidden': 'true'});
  const mute = button({name: t('mute'), icon: 'speaker', bare: true, class: 'volk c', run: () => act('mute')});
  mute.append(count);
  const node = el('div', {class: 'disc', dir: 'ltr'}, drawn, hub, sun, less, mute, more, says);
  ring(node);
  let shown = '';
  const paint = () => {
    // (the arc is as far as the volume is, and the knob where a finger wants it: Kodi goes up to it a little at a time)
    const {form = 'theirs', muted: silent, level: now = 0} = state.vol || {}, goal = volumeGoal(), v = now / 100, to = (goal ?? now) / 100;
    const muted = silent && goal === null, key = [form, muted, v, to, volumeWord()].join();
    if (key === shown)
      return;
    shown = key;
    // (an arc only where there is a level to turn: nobody knows it of an amplifier, nor of what is set on the TV)
    const base = {fill: 'none', 'stroke-width': 5, 'stroke-linecap': 'round'}, [x, y] = at(to);
    drawn.replaceChildren(...form !== 'level' ? [] : [
      svg('path', {d: arc(0.9999), class: 'arc', ...base}),
      svg('path', {d: arc(Math.max(0.001, v)), class: muted ? 'mutes' : 'sounds', ...base}),
      svg('circle', {cx: x, cy: y, r: 17, class: 'halo'}), svg('circle', {cx: x, cy: y, r: 10.5, class: 'knob'})]);
    for (const one of [less, mute, more])
      hide(one, form === 'theirs');
    set(node, {'data-form': form});
    set(mute, {'aria-pressed': String(!!muted)});
    draw(mute, muted ? 'silent' : 'speaker');
    count.textContent = form === 'level' ? Math.round(to * 100) : '';
    set(says, {class: form === 'level' ? 'vols sr' : 'vols', text: form === 'steps' && muted ? t('muted') : volumeWord()});
  };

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
    const far = Math.hypot(e.clientX - cx, e.clientY - cy) / r.width;
    let move, up = () => {};
    if (far > 0.385) {
      const angle = q => (Math.atan2(q.clientY - cy, q.clientX - cx) * 180 / Math.PI - FROM + 720) % 360;
      let before = angle(e), v = volumeGoal() ?? state.vol?.level, moved = 0;
      // (on the arc, or a little past its ends: below it there is none)
      if (state.vol?.form !== 'level' || far > 0.56 || before > TURN + 12 && before < 348)
        return;
      const there = before > 348 ? 0 : before / TURN * 100;
      move = q => {
        const a = angle(q), step = (a - before + 540) % 360 - 180;
        before = a;
        moved += Math.abs(step);
        v = Math.max(0, Math.min(100, v + step / TURN * 100));
        if (moved < 2)
          return;
        volumeTo(Math.round(v));
        paint();
      };
      up = () => moved < 2 && louder(there > state.vol.level ? 1 : -1);
    } else {
      let n = 0;
      move = q => {
        const dx = q.clientX - e.clientX, dy = q.clientY - e.clientY, gone = Math.max(Math.abs(dx), Math.abs(dy)), s = Math.floor((gone + 12) / 46);
        if (gone <= 30 || s <= n)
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
  // (some windows have no more to say of what is chosen than their own name: once is enough)
  const window = plain(f.window), text = plain(f.text);
  return text && text !== window ? {icon: 'screen', small: t('focus.on', {window}), big: text} : {icon: 'screen', small: t('focus.tv'), big: window};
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
  // (those of what plays are there while something does, each at one end: who looks for the pause does not find the stop)
  const pp = key('play', 'play', () => act('playpause')), stop = key('stop', 'stop', () => act('stop'), {title: t('stop.more')});
  const node = snugly(el('div', {class: 'keys'},
    key('back', 'back', () => act('back')), key('home', 'home', () => act('home')),
    key('options', 'options', () => act('options')), key('info', 'info', () => act('info')),
    pp, key('keyboard', 'key', () => write(true)), key('dark', 'moon', dark), stop));
  let shown = '';
  return {node, update() {
    const on = plays(), goes = state.now?.s === 'play', now = `${on} ${goes}`;
    if (shown === now)
      return;
    shown = now;
    draw(pp, goes ? 'pause' : 'play');
    set(pp.lastChild, {text: goes ? t('pause') : t('play')});
    hide(pp, !on);
    hide(stop, !on);
    set(node, {class: on ? 'keys' : 'keys six'});
    snug(node);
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
