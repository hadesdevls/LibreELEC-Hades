// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What Now has under its keys for who may use the whole TV: the buttons of one's own, the tracks of what plays, and when
// to turn off. It comes after the rest of Now, that a guest and a hurried finger do not wait for it.
import {el, set, hide, sheet, shut, isOver} from './dom.js';
import {state, level, watch, currentFilm, sameRemote} from './link.js';
import {row, radio, radios} from './kit.js';
import {plays, plain, hms, seek} from './now.js';
import {audio, subtitles, sleep, power, sleepText, audioNow, subtitleNow, calledNow} from './tracks.js';
import {own} from './moments.js';
import {tiles} from './buttons.js';
import {t} from './text.js';

/** The chapters by their names, to go to one */
export function chapters() {
  // Reopening the same title can give the same chapter names different
  // times. A choice belongs to the playback and list that offered it.
  const marks = state.marks, film = currentFilm(), connected = sameRemote();
  const current = () => film && connected() && level() >= 2 && currentFilm() === film && state.now.seek &&
    (marks === state.marks || JSON.stringify(marks) === JSON.stringify(state.marks));
  if (!(marks?.length > 1) || !current())
    return;
  const list = marks.map(([at, name], i) => radio({name: plain(name) || t('chapter.n', {n: i + 1}), help: hms(at * 1000), run: () => {
    if (!isOver(node))
      return;
    shut();
    if (current())
      return seek(at * 1000, marks[i]);
  }}));
  let shown = 0, stop;
  const node = sheet(t('chapters'), [radios(t('chapters'), list)], () => stop?.());
  const update = () => {
    if (!current())
      return shut();
    if (state.now.chapter === shown)
      return;
    list.forEach((one, i) => set(one, {'aria-checked': String(i === state.now.chapter - 1)}));
    if (!shown)
      list[state.now.chapter - 1]?.scrollIntoView({block: 'center'});
    shown = state.now.chapter;
  };
  stop = watch(update);
  update();
}

export function extra(shell) {
  const tv = tiles(() => own(shell)), sound = row({icon: 'speaker', name: t('track.audio'), run: () => audio(shell)});
  const subs = row({icon: 'subs', name: t('track.subs'), run: () => subtitles(shell)});
  const picture = level() >= 3 && row({icon: 'picture', name: t('picture'), run: () => shell.open('picture', 'look')});
  const later = row({icon: 'timer', name: t('sleep'), run: sleep}), off = row({icon: 'power', name: t('power.now'), run: power});
  const black = row({icon: 'screen', name: t('unseen'), run: () => shell.open('unseen')});
  return {chapters, rows: el('div', {class: 'group'}, sound.node, subs.node, picture && picture.node, later.node, off.node, black.node),
    tv: tv.node, update() {
    const on = plays(), now = audioNow(), under = subtitleNow(), can = state.can || {};
    tv.update();
    hide(sound.node, !on || !now);
    if (now)
      sound.set(calledNow(now, 'track.audio'));
    hide(subs.node, !on || state.tracks?.s === undefined);
    subs.set({value: under ? calledNow(under, 'track.subs').value : t('subs.off')});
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
