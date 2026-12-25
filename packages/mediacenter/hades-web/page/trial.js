// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What could leave the screen black is changed for fifteen seconds: this asks whether it looks right, over everything
// else. Kodi counts, not this page: a phone that goes away meanwhile leaves the TV as it was.
import {el, set, button, say} from './dom.js';
import {state, clock, order} from './link.js';
import {t, locale} from './text.js';

let node = null, timer = 0;
export function update() {
  const trial = state.phase === 'in' && !state.lost && state.set?.trial;
  if (!trial) {
    clearInterval(timer);
    node?.remove();
    return node = null;
  }
  if (node?.dataset.id === trial.id)
    return;
  node?.remove();
  clearInterval(timer);
  // (with no name it is not one setting: it is several, or the picture that there was in the place of the safe one.
  // What a screen reader says once is the question; the figure is for who sees it)
  const left = el('span', {class: 'num', 'aria-hidden': 'true'}), mine = {until: trial.until};
  const count = () => {
    const s = Math.max(0, Math.ceil(((state.set?.trial || mine).until - clock()) / 1000));
    set(left, {text: s.toLocaleString(locale())});
  };
  node = el('div', {class: 'trial', role: 'alertdialog', 'aria-label': t('trial'), 'data-id': trial.id}, left,
    el('div', {role: 'alert'}, el('b', {text: t('trial')}), el('small', {text: trial.n ? t('trial.why', {name: trial.n})
      : t(trial.id === 'safe' ? 'trial.mine' : 'trial.many')})),
    button({name: t('trial.back'), class: 'btn', run: () => order('settingkeep', 0)}),
      button({name: t('trial.keep'), class: 'btn on', run: async () => {
        // (it goes back by itself where this did not arrive: who said yes is told)
        if (await order('settingkeep', 1) !== 'done')
          say(t('trial.no'));
      }}));
  document.body.append(node);
  count();
  timer = setInterval(count, 250);
}
