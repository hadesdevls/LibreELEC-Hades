// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Why a part of the picture by hand (hand.js, display.js) does nothing in what plays, in words.
import {el, button} from './dom.js';
import {state} from './link.js';
import {note} from './kit.js';
import {maps} from './bend.js';
import {t} from './text.js';

const V = 'videoscreen.hades';
/** Why a part does nothing in what plays: said, with what can be done, and never of the PC that it is not enough */
export function because(shell, told) {
  const link = (name, to) => button({name, class: 'link', run: () => shell.open('settings', to)});
  const words = {tv: () => [t('hand.why.tv'), link(t('look.fit'), 'system.hdr')], prime: () => [t('hand.why.prime')],
    kodi: () => [t('look.kodi')], asitis: () => [t('hand.why.asitis')], inhdr: () => [t('hand.why.inhdr')], metadata: () => [t('hand.why.metadata')],
    notmeasured: () => [t('hand.why.notmeasured'), link(t('hand.measure'), `system.hdr/${V}hdr10scenes`)], loading: () => [t('hand.why.loading')],
    gpu: () => [t('hand.why.gpu')], slow: () => [t('hand.why.slow')], bad: () => [t('hand.why.bad')], novideo: () => [t('hand.why.novideo')],
    learning: () => [t('hand.why.learning')], trueblack: () => [t('hand.why.trueblack')]};
  /** Of the player, where it is set; else, what is known of the film. '': it acts, or will as soon as it is moved */
  return (of, ids) => {
    const now = state.lut?.hand?.[of], s = now?.s;
    if (s)
      return s === 'applied' ? null : note(...words[s]?.() || [t('hand.why.bad')], now.d && el('small', {lang: 'en', dir: 'ltr', text: now.d}));
    const p = told();
    if (!p?.film || !state.pic?.route || state.now?.s === 'none' || p.controls.some(c => c.here && ids.some(id => c.id === V + id)))
      return null;
    const why = state.pic?.route === 'kodi' ? 'kodi' : p.film.f === 'sdr' ? 'asitis' : maps() ? 'metadata' : 'tv';
    return note(...words[why]());
  };
}
