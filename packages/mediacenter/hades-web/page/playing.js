// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What Now has under its keys for who may use the whole TV: the buttons of one's own, the tracks of what plays, and when
// to turn off. It comes after the rest of Now, that a guest and a hurried finger do not wait for it.
import {el, set, hide, sheet, shut} from './dom.js';
import {state, level, watch} from './link.js';
import {row, radio, radios} from './kit.js';
import {plays, plain, hms, seek} from './now.js';
import {audio, subtitles, sleep, power, sleepText, audioNow, subtitleNow, tongue, about} from './tracks.js';
import {own} from './moments.js';
import {t} from './text.js';

/** The chapters by their names, to go to one */
export function chapters() {
  const marks = state.marks || [], film = plain(state.now.title);
  const list = marks.map(([at, name], i) => radio({name: plain(name) || t('chapter.n', {n: i + 1}), help: hms(at * 1000), run: () => {
    shut();
    return seek(at * 1000);
  }}));
  const node = sheet(t('chapters'), [radios(t('chapters'), list)]);
  let shown = 0;
  const update = () => {
    if (!plays() || plain(state.now.title) !== film)
      return shut();
    if (state.now.chapter === shown)
      return;
    list.forEach((one, i) => set(one, {'aria-checked': String(i === state.now.chapter - 1)}));
    if (!shown)
      list[state.now.chapter - 1]?.scrollIntoView({block: 'center'});
    shown = state.now.chapter;
  };
  update();
  const stop = watch(() => node.isConnected ? update() : stop());
}

export function extra(shell) {
  const mine = own(shell), sound = row({icon: 'speaker', name: t('track.audio'), run: () => audio(shell)});
  const subs = row({icon: 'subs', name: t('track.subs'), run: () => subtitles(shell)});
  const picture = level() >= 3 && row({icon: 'picture', name: t('picture'), run: () => shell.open('picture', 'look')});
  const later = row({icon: 'timer', name: t('sleep'), run: sleep}), off = row({icon: 'power', name: t('power.now'), run: power});
  const black = row({icon: 'screen', name: t('unseen'), run: () => shell.open('unseen')});
  return {chapters, rows: el('div', {class: 'group'}, sound.node, subs.node, picture && picture.node, later.node, off.node, black.node),
    own: mine.node, update() {
    const on = plays(), now = audioNow(), under = subtitleNow(), can = state.can || {};
    mine.update();
    hide(sound.node, !on || !now);
    if (now)
      sound.set({value: tongue(now), help: about(now)});
    hide(subs.node, !on || state.tracks?.s === undefined);
    subs.set({value: under ? tongue(under) : t('subs.off')});
    if (picture) {
      hide(picture.node, !on);
      picture.set({value: state.pic?.name || t('look.is.plain')});
    }
    later.set({value: sleepText()});
    black.set({help: state.screen?.refused ? t('unseen.odd') : ''});
    black.node.classList.toggle('odd', !!state.screen?.refused);
    hide(off.node, !can.suspend && !can.off && !can.restart);
  }};
}
