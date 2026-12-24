// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// A colour meter that somebody plugs in: the TV opens its guide by itself, and so does the page, once, where nothing is
// over it. Where a film plays the TV only says so, and the page too.
import {covered, say} from './dom.js';
import {state} from './link.js';
import {t} from './text.js';

let names = null, open = false;
export function update(shell) {
  const m = !state.lost && state.meter;
  if (!m)
    return;
  const now = !!m.sheet, came = names && m.plugged.find(name => !names.includes(name));
  if (now && !open && !covered())
    shell.meter();
  else if (!now && came)
    say(t('meter.plugged', {name: came, place: `${t('picture')} › ${t('tests')}`}));
  open = now;
  names = m.plugged;
}
/** For the rows that open the guide: what there is of it now */
export const words = () => state.meter?.sheet ? t('meter.on') : state.meter?.plugged[0] || t('meter.short');
