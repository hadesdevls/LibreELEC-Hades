// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What could leave the screen black is changed for fifteen seconds: this asks whether it looks right, over everything
// else. Kodi counts, not this page: a phone that goes away meanwhile leaves the TV as it was.
import {el, set, button, say, dismissNotice} from './dom.js';
import {state, clock, order} from './link.js';
import {t, locale} from './text.js';

let node = null, timer = 0;

// Leave a safe picture and a group of changes as single questions. Only
// the player knows both choices, including changes made on another phone.
function choices(trial) {
  const {previous, proposed} = trial;
  if (!trial.id || !trial.n || trial.id === 'safe' || !previous || !proposed || previous === proposed)
    return null;
  const item = (name, text) => el('div', {}, el('dt', {text: t(name)}), el('dd', {}, el('bdi', {text})));
  return el('dl', {class: 'choices'}, item('from.set', previous), item('from.try', proposed));
}

export function update() {
  const trial = state.phase === 'in' && !state.lost && state.set?.trial;
  if (!trial) {
    clearInterval(timer);
    node?.remove();
    return node = null;
  }
  // The phone can answer now. Only retire the earlier TV prompt, never a later error.
  dismissNotice('set.tv.now');
  // A second attempt at the same setting has its own deadline.
  if (node?.dataset.id === trial.id && node.dataset.until === String(trial.until))
    return;
  node?.remove();
  clearInterval(timer);
  // (with no name it is not one setting: it is several, or the picture that there was in the place of the safe one.
  // What a screen reader says once is the question; the figure is for who sees it)
  const left = el('span', {class: 'num', 'aria-hidden': 'true'}), mine = {until: trial.until};
  const current = () => state.phase === 'in' && !state.lost && state.set?.trial?.id === trial.id &&
    state.set.trial.until === trial.until && node === shown && trial.until > clock();
  const count = () => {
    const s = Math.max(0, Math.ceil(((state.set?.trial || mine).until - clock()) / 1000));
    set(left, {text: s.toLocaleString(locale())});
    for (const action of actions)
      set(action, {disabled: !s || waiting});
  };
  let waiting = false;
  const answer = async keep => {
    if (waiting || !current())
      return;
    waiting = true;
    count();
    const result = await order('settingkeep', keep).catch(() => 'lost');
    if (result !== 'done' && current()) {
      waiting = false;
      count();
      if (keep)
        say(t('trial.no'));
    }
  };
  const actions = [button({name: t('trial.back'), class: 'btn', run: () => answer(0)}),
    button({name: t('trial.keep'), class: 'btn on', run: () => answer(1)})];
  const question = el('div', {class: 'question'}, left,
    el('div', {role: 'alert'}, el('b', {text: t('trial')}), el('small', {text: trial.n ? t('trial.why', {name: trial.n})
      : t(trial.id === 'safe' ? 'trial.mine' : 'trial.many')})),
    choices(trial));
  const shown = node = el('div', {class: 'trial', role: 'alertdialog', 'aria-label': t('trial'),
    'data-id': trial.id, 'data-until': trial.until}, question, el('div', {class: 'acts'}, ...actions));
  document.body.append(node);
  count();
  timer = setInterval(count, 250);
}
