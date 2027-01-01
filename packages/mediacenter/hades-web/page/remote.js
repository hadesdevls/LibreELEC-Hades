// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The remote control: what has the focus on the TV, the disc (arrows, OK, and the volume round it) and the keys. It is a
// section of its own, and stays beside the others on a wide screen.
import {el, set, svg, button, icon, shortcut, covered, draw, hide, snug, snugly, buzz, say} from './dom.js';
import {state, level, picture, isBusy, expect, sameRemote, directNavigation} from './link.js';
import {act, volumeTo, volumeGoal, volumeLeft} from './act.js';
import {plain, plays, followPointer} from './now.js';
import {buttons, again, next} from './buttons.js';
import {t} from './text.js';

const rings = new Set(); // what lights up on the side that one pressed: the disc, and the ring of the dark
const words = new Set(); // who says the volume in words (the dark)

/** An arrow or OK: what was pressed lights up a moment */
export function press(op, heldArrow) {
  for (const node of rings) {
    if (!node.isConnected) {
      rings.delete(node); // (of a page that was drawn again)
      continue;
    }
    clearTimeout(node.back);
    node.dataset.went = op;
    node.back = setTimeout(() => delete node.dataset.went, 240);
  }
  return heldArrow === undefined ? act(op) : act('heldarrow', heldArrow);
}

// Keep the original activation even after an order opens a dialog. Older
// players do not announce it and still expect ordinary arrows.
function repeatArrow() {
  const current = sameRemote(), activation = state.focus?.activation;
  const mapped = !directNavigation && Number.isInteger(activation) && activation >= 0 && activation <= 0x1fffffff;
  return op => {
    const direction = ['up', 'down', 'left', 'right'].indexOf(op);
    if (direction >= 0 && current() && !document.hidden)
      return press(op, mapped ? activation * 4 + direction : undefined);
  };
}

// Holding a button and then sliding off it is still one gesture. Both
// listeners see the same pointerdown, even for two fingers on the disc.
const strokes = new WeakMap();
export function arrowStroke(down) {
  if (strokes.has(down))
    return strokes.get(down);
  const repeat = repeatArrow();
  let first = true;
  const step = op => {
    if (!first)
      return repeat(op);
    first = false;
    return press(op);
  };
  strokes.set(down, step);
  return step;
}

// A focused button gets a native click for Enter. Let the first click and
// accessibility clicks through. Only arrows should repeat while Enter is down.
export function navigationButton(node, op) {
  let repeat;
  node.addEventListener('keydown', e => {
    if (e.key !== 'Enter')
      return;
    if (!e.repeat) {
      repeat = op && repeatArrow();
      return;
    }
    e.preventDefault();
    if (!isBusy())
      repeat?.(op);
  });
  node.addEventListener('keyup', e => {
    if (e.key === 'Enter')
      repeat = null;
  });
  node.addEventListener('blur', () => repeat = null);
  return node;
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
  if (!form || muted || form === 'level')
    return !form ? '' : muted ? t('muted') : t('volume.at', {level: at});
  return t(form === 'steps' && !state.vol.tv ? 'volume.receiver' : 'volume.theirs');
}

// A release can also produce a click. Ignore just that click, never the next press or a key.
function skipTap(node, id, wait) {
  const swiped = performance.now();
  const done = e => {
    if (e && e.pointerId !== undefined && e.pointerId !== id)
      return;
    if (e?.type === 'click') {
      if (!e.detail)
        return;
      if (performance.now() - swiped < 350)
        e.stopImmediatePropagation();
    }
    clearTimeout(timer);
    node.removeEventListener('click', done, {capture: true});
    node.removeEventListener('pointerdown', done, {capture: true});
  };
  const timer = setTimeout(done, wait);
  node.addEventListener('click', done, {capture: true});
  node.addEventListener('pointerdown', done, {capture: true});
}

/** Repeats while it is held, no faster than the TV answers */
function held(node, run, op) {
  node.addEventListener('pointerdown', e => {
    if (e.button || document.hidden)
      return;
    const after = 420, every = 130, step = op ? arrowStroke(e) : run;
    let times = 0;
    const timer = setInterval(() => {
      if (check() && performance.now() - since > after && !isBusy()) {
        ++times;
        step(op);
      }
    }, every), since = performance.now();
    const check = followPointer(node, e, null, () => {
      clearInterval(timer);
      if (times)
        skipTap(node, e.pointerId, 350);
    }, true);
  });
  return node;
}

const HOLD_MS = 480, STILL = 12; // OK is held for so long, by a finger that stays within so many points
/** OK held: the menu of what is chosen, as on the remote control of any TV. With a mouse, its other button too */
function menu(node) {
  const open = () => {
    press('options');
    buzz(30); // (what tells the finger that it can let go)
  };
  node.addEventListener('pointerdown', e => {
    if (e.button || document.hidden)
      return;
    let did = false;
    const timer = setTimeout(() => {
      if (check()) {
        did = true;
        open();
      }
    }, HOLD_MS);
    const check = followPointer(node, e, q => Math.hypot(q.clientX - e.clientX, q.clientY - e.clientY) > STILL && clearTimeout(timer), () => {
      clearTimeout(timer);
      if (did)
        skipTap(node, e.pointerId, 350);
    }, true);
  });
  // (a finger that is held may say the same in some browsers: it is done already)
  node.addEventListener('contextmenu', e => {
    e.preventDefault();
    if (e.pointerType === 'mouse')
      open();
  });
  return node;
}

// The disc is drawn in 320 x 320: the ring with the arrows in the middle (.hub, 97 from its centre to its edge), and
// everything of the volume on one circle round it, at 150. Over the top, the arc; below, where the arc ends, less, the
// sound itself and more (.volk). From the one to the other there is room for a finger, and nothing is over anything
const FROM = 160, TURN = 220; // where the arc begins, and how far it goes, in degrees
const at = v => {
  const a = (FROM + TURN * v) * Math.PI / 180;
  return [160 + 150 * Math.cos(a), 160 + 150 * Math.sin(a)];
};
const arc = v => `M${at(0)}A150 150 0 ${TURN * v > 180 ? 1 : 0} 1 ${at(v)}`;

export function disc() {
  const drawn = svg('svg', {viewBox: '0 0 320 320', 'aria-hidden': 'true'}), says = el('span', {class: 'vols'});
  const key = (cls, op, name) => {
    const run = () => press(op);
    return held(navigationButton(button({name: t(name), icon: op, bare: true, class: cls, run}), op), run, op);
  };
  const ok = menu(el('button', {type: 'button', class: 'o', text: t('ok'), title: t('pc.ok.hold'), on: {click: e => {
    if (e.detail > 0)
      e.currentTarget.blur();
    press('ok');
  }}}));
  const hub = snugly(el('div', {class: 'hub', role: 'group', 'aria-label': t('arrows')},
    key('u', 'up', 'up'), key('r', 'right', 'right'), key('d', 'down', 'down'), key('l', 'left', 'left'), navigationButton(ok)));
  const vol = (cls, by, name, drawing) =>
    held(button({name: t(name), icon: drawing, bare: true, class: `volk ${cls}`, run: () => louder(by)}), () => louder(by));
  const less = vol('a', -1, 'volume.down', 'minus'), more = vol('b', 1, 'volume.up', 'plus');
  const count = el('span', {class: 'num', 'aria-hidden': 'true'});
  const mute = button({name: t('mute'), icon: 'speaker', bare: true, class: 'volk c', run: () => act('mute')});
  mute.append(count);
  const node = el('div', {class: 'disc', dir: 'ltr'}, drawn, hub, less, mute, more, says);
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
    const base = {fill: 'none', 'stroke-width': 4.5, 'stroke-linecap': 'round'}, [x, y] = at(to);
    drawn.replaceChildren(...form !== 'level' ? [] : [
      svg('path', {d: arc(0.9999), class: 'arc', ...base}),
      svg('path', {d: arc(Math.max(0.001, v)), class: muted ? 'mutes' : 'sounds', ...base}),
      svg('circle', {cx: x, cy: y, r: 16, class: 'halo'}), svg('circle', {cx: x, cy: y, r: 9.5, class: 'knob'})]);
    for (const one of [less, mute, more])
      hide(one, form === 'theirs');
    set(node, {'data-form': form});
    set(mute, {'aria-pressed': muted === undefined ? null : String(muted)});
    draw(mute, muted ? 'silent' : 'speaker');
    count.textContent = form === 'level' ? Math.round(to * 100) : '';
    set(says, {class: form === 'level' ? 'vols sr' : 'vols', text: form === 'steps' && muted ? t('muted') : volumeWord()});
  };

  // A finger over the disc is an arrow for each stretch that it goes; on the ring, it turns the volume
  node.addEventListener('pointerdown', e => {
    if (e.button || document.hidden || e.target.closest('.volk'))
      return;
    const r = node.getBoundingClientRect(), cx = r.left + r.width / 2, cy = r.top + r.height / 2;
    const far = Math.hypot(e.clientX - cx, e.clientY - cy) / r.width;
    let move, up = () => {}, cancel = () => {};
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
      up = () => moved < 2 && state.vol?.form === 'level' && louder(there > state.vol.level ? 1 : -1);
      cancel = () => {
        if (moved >= 2 && volumeGoal() === Math.round(v))
          volumeLeft();
      };
    } else {
      const step = arrowStroke(e);
      let n = 0;
      move = q => {
        const dx = q.clientX - e.clientX, dy = q.clientY - e.clientY, gone = Math.max(Math.abs(dx), Math.abs(dy)), s = Math.floor((gone + 12) / 46);
        if (gone <= 30 || s <= n)
          return;
        n = s;
        e.target.closest('button')?.dispatchEvent(Object.assign(new Event('hades-swipe'), {pointerId: q.pointerId}));
        step(Math.abs(dx) > Math.abs(dy) ? dx > 0 ? 'right' : 'left' : dy > 0 ? 'down' : 'up');
      };
      up = cancel = () => n && skipTap(node, e.pointerId, 350);
    }
    followPointer(node, e, move, lifted => lifted ? up() : cancel());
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

/** Once: there is a shorter way to the options */
function tip() {
  const KEY = 'hades-web-held';
  try {
    if (!localStorage.getItem(KEY))
      say(t('pc.ok.held'));
    localStorage.setItem(KEY, 'true');
  } catch { /* (nothing is kept: it is not said each time) */ }
}
export function keys({write, dark}) {
  const key = (name, drawn, run, more = {}) => button({name: t(name), icon: drawn, run, ...more});
  // (those of what plays are there while something does, each at one end: who looks for the pause does not find the stop)
  const pp = key('play', 'play', () => act('playpause')), stop = key('stop', 'stop', () => act('stop'), {title: t('stop.more')});
  const node = snugly(el('div', {class: 'keys'},
    key('back', 'back', () => act('back')), key('home', 'home', () => act('home')),
    key('options', 'options', () => {
      act('options');
      tip();
    }), key('info', 'info', () => act('info')),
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
  const parts = [focusBox(), disc(), keys(shell), buttons()];
  return {node: el('div', {class: 'remote'}, ...parts.map(p => p.node)), update: () => parts.forEach(p => p.update())};
}

/** With a keyboard: the arrows move the TV in this section; the rest, anywhere */
export function begin(shell) {
  const may = least => () => state.phase === 'in' && level() >= least && !covered(), here = () => may(2)() && shell.section() === 'remote';
  for (const [key, op] of [['arrowup', 'up'], ['arrowdown', 'down'], ['arrowleft', 'left'], ['arrowright', 'right']]) {
    let repeat;
    shortcut({keys: [key], when: here, repeats: true, run: e => {
      if (e.repeat)
        return !isBusy() && repeat?.(op);
      repeat = repeatArrow();
      return press(op);
    }, name: 'arrows', shows: '↑ ↓ ← →'});
    addEventListener('keyup', e => {
      if (e.key.toLowerCase() === key)
        repeat = null;
    });
    addEventListener('blur', () => repeat = null);
  }
  shortcut({keys: ['enter'], when: here, run: () => press('ok'), name: 'ok', shows: 'Enter'});
  shortcut({keys: ['backspace', 'escape'], when: here, run: () => act('back'), name: 'back', shows: 'Backspace'});
  shortcut({keys: ['h'], when: may(2), run: () => act('home'), name: 'home', shows: 'H'});
  shortcut({keys: ['c', 'contextmenu'], when: may(2), run: () => act('options'), name: 'options', shows: 'C'});
  shortcut({keys: ['i'], when: may(2), run: () => act('info'), name: 'info', shows: 'I'});
  shortcut({keys: [' ', 'k'], when: may(1), run: () => act('playpause'), name: 'keys.pause', shows: 'K'});
  shortcut({keys: ['j'], when: may(2), run: () => act('seekby', -10), repeats: true, name: 'skip.back', shows: 'J'});
  shortcut({keys: ['l'], when: may(2), run: () => act('seekby', 10), repeats: true, name: 'skip.on', shows: 'L'});
  shortcut({keys: ['+', '='], when: may(1), run: () => louder(1), repeats: true, name: 'volume.up', shows: '+'});
  shortcut({keys: ['-'], when: may(1), run: () => louder(-1), repeats: true, name: 'volume.down', shows: '-'});
  shortcut({keys: ['m'], when: may(1), run: () => act('mute'), name: 'mute', shows: 'M'});
  shortcut({keys: ['d'], when: may(2), run: shell.dark, name: 'dark', shows: 'D'});
  shortcut({keys: ['r'], when: may(2), run: () => plays() && again(), name: 'pc.tv.again', shows: 'R'});
  shortcut({keys: ['n'], when: () => may(2)() && state.buttons?.next, run: next, name: 'pc.tv.next', shows: 'N'});
}
