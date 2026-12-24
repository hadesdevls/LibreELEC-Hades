// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// An order, and a word where it could not be: what this phone may not do says why, and who can.
import {order, state} from './link.js';
import {buzz, say} from './dom.js';
import {t} from './text.js';

function why(came, op) {
  switch (came) {
    case 'level':
      return t('no.level');
    case 'window':
      return t(state.focus?.needs === 3 ? 'no.picture' : 'no.settings');
    case 'question':
      return t('no.question');
    case 'busy':
      return t('no.busy');
    case 'nothing':
      if (op.startsWith('volume') || op === 'mute')
        return t('volume.theirs');
      return op.startsWith('text') ? t('write.none') : state.now?.s === 'none' ? t('now.none') : '';
  }
  return ''; // done; and with no connection the page says so by itself
}

export async function act(op, arg) {
  buzz(op === 'ok' ? 14 : 8);
  const came = await order(op, arg), word = why(came, op);
  if (word)
    say(word);
  return came;
}
