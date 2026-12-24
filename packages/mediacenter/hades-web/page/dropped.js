// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// A file over the page, wherever: it says so, and drop.js looks at it when it is let go.
import {el, icon, say} from './dom.js';
import {level, state} from './link.js';
import {t} from './text.js';

let shade = null, inside = 0;
const has = e => state.phase === 'in' && level() >= 3 && [...e.dataTransfer?.types || []].includes('Files');
function clear() {
  inside = 0;
  shade?.remove();
  shade = null;
}
export function begin(shell) {
  addEventListener('dragenter', e => {
    if (!has(e))
      return;
    e.preventDefault();
    if (++inside === 1)
      document.body.append(shade = el('div', {class: 'dropping'}, icon('send'), el('b', {text: t('drop')}), el('small', {text: t('drop.what')})));
  });
  addEventListener('dragover', e => has(e) && e.preventDefault());
  addEventListener('dragleave', e => has(e) && --inside <= 0 && clear());
  addEventListener('drop', e => {
    if (!has(e))
      return;
    e.preventDefault();
    clear();
    const file = e.dataTransfer.files[0];
    if (file)
      import('./drop.js').then(m => m.take(file, shell), () => say(t('part.no')));
  });
}
