// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// In the dark: a black screen with one thin ring, for a room where a film is playing. Gestures anywhere on it: a swipe
// is an arrow for each stretch, a tap is OK, two fingers are the volume, a tap of two pauses, and holding opens the
// options. Who hears the page instead of seeing it has the same things as buttons.
import {el, button, over, shut, buzz} from './dom.js';
import {state, watch} from './link.js';
import {act} from './act.js';
import {press, ring, tell, louder, volumeWord, focusWords} from './remote.js';
import {isWhole} from './whole.js';
import {t} from './text.js';

const STRETCH = 64, FIRST = 38, HOLD_MS = 650, TAP_MS = 350, VOLUME = 28;
let word = () => {}, focused = '';

export function dark() {
  const circle = el('span', {class: 'ring'}), big = el('span', {class: 'big', role: 'status'});
  const help = el('p', {class: 'help'}, el('span', {text: t('dark.one')}), el('span', {text: t('dark.two')}));
  const hidden = [['up', 'up'], ['down', 'down'], ['left', 'left'], ['right', 'right'], ['ok', 'ok']]
    .map(([op, name]) => button({name: t(name), run: () => press(op)}));
  hidden.push(button({name: t('keys.pause'), run: () => act('playpause')}), button({name: t('options'), run: () => act('options')}));
  const node = el('div', {class: 'dark', role: 'dialog', 'aria-modal': 'true', 'aria-label': t('dark')},
    circle, big, help, el('div', {class: 'sr'}, ...hidden), button({name: t('dark.leave'), class: 'btn x', autofocus: true, run: shut}));
  let clear = 0;
  word = text => {
    big.textContent = text;
    clearTimeout(clear);
    clear = setTimeout(() => big.textContent = '', 1400);
  };
  ring(circle);
  gestures(node);
  const dim = setTimeout(() => help.classList.add('dim'), 6000);
  const color = document.querySelector('meta[name=theme-color]'), before = color.content;
  color.content = '#000000';
  // (without the bars of the browser, where it can: they are the brightest thing left)
  const already = isWhole();
  const full = already ? null : document.documentElement.requestFullscreen?.({navigationUI: 'hide'});
  full?.catch(() => {});
  over(node, () => {
    clearTimeout(dim);
    color.content = before;
    word = () => {};
    if (document.fullscreenElement && !already)
      document.exitFullscreen().catch(() => {});
  });
  focused = focusWords().big;
}
document.addEventListener('fullscreenchange', () => {
  if (!document.fullscreenElement && document.querySelector('.dark'))
    shut();
});
tell(() => word(volumeWord()));
watch(() => {
  // where one is on the TV, a moment: nobody has to look up
  const now = state.phase === 'in' ? focusWords().big : '';
  if (now && now !== focused)
    word(now);
  focused = now;
});

function gestures(node) {
  const fingers = new Map();
  let two = null, hold = 0;
  node.addEventListener('pointerdown', e => {
    if (e.button || e.target.closest('button'))
      return;
    const from = {x: e.clientX, y: e.clientY};
    let n = 0, held = false;
    fingers.set(e.pointerId, from);
    clearTimeout(hold);
    if (fingers.size === 1)
      hold = setTimeout(() => {
        held = true;
        buzz(30);
        word(t('options'));
        act('options');
      }, HOLD_MS);
    else
      two = {y: e.clientY, id: e.pointerId, steps: 0, at: performance.now()};
    const move = q => {
      if (q.pointerId !== e.pointerId || held)
        return;
      const dx = q.clientX - from.x, dy = q.clientY - from.y, far = Math.max(Math.abs(dx), Math.abs(dy));
      if (two) {
        if (two.id !== q.pointerId)
          return;
        const steps = Math.trunc((two.y - q.clientY) / VOLUME);
        if (steps !== two.steps) {
          louder(Math.sign(steps - two.steps));
          two.steps = steps;
          two.moved = true;
          word(volumeWord());
        }
        return;
      }
      const s = far > FIRST ? Math.floor((far + STRETCH - FIRST) / STRETCH) : 0;
      if (s <= n)
        return;
      n = s;
      clearTimeout(hold);
      press(Math.abs(dx) > Math.abs(dy) ? dx > 0 ? 'right' : 'left' : dy > 0 ? 'down' : 'up');
    };
    const end = q => {
      if (q.pointerId !== e.pointerId)
        return;
      for (const [what, fn] of [['pointermove', move], ['pointerup', end], ['pointercancel', end]])
        removeEventListener(what, fn);
      clearTimeout(hold);
      fingers.delete(e.pointerId);
      if (two) {
        if (fingers.size)
          return;
        if (!two.moved && performance.now() - two.at < TAP_MS && q.type === 'pointerup') {
          word(state.now?.s === 'play' ? t('pause') : t('play'));
          act('playpause');
        }
        two = null;
      } else if (!n && !held && q.type === 'pointerup')
        press('ok');
    };
    addEventListener('pointermove', move);
    addEventListener('pointerup', end);
    addEventListener('pointercancel', end);
  });
}
