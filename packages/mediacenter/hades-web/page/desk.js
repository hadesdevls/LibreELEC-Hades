// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// On the screen of a computer, what plays is always at the foot of the page: its cover, where it is, and its keys. Now has
// all of that already, and Picture tuning has the film in its own foot; there it is not.
import {el, set, fill, draw, hide, button, icon} from './dom.js';
import {state, level, picture} from './link.js';
import {act} from './act.js';
import {next} from './buttons.js';
import {plays, plain, left, since, long, track} from './now.js';
import {t} from './text.js';

export function deck(shell) {
  const may = level() >= 2, bar = track(() => tick()), at = el('span'), rest = el('span', {dir: 'auto'});
  const pic = el('span', {class: 'ph'}), title = el('b', {dir: 'auto'}), more = el('small', {dir: 'auto'});
  const press = (name, drawn, op, arg, cls = 'round') => button({name: t(name), icon: drawn, bare: true, class: cls, title: t(name),
    run: () => act(op, arg)});
  const pp = press('play', 'play', 'playpause', undefined, 'round big');
  const chapters = may ? [press('chapter.back', 'prev', 'chapter', -1), press('chapter.on', 'next', 'chapter', 1)] : [];
  const skips = may ? [press('skip.back', 'back10', 'seekby', -10), press('skip.on', 'on10', 'seekby', 10)] : [];
  skips.forEach(one => one.append(el('em', {text: '10', 'aria-hidden': 'true'})));
  const stop = may && button({name: t('stop'), icon: 'stop', class: 'btn stops', title: t('stop.more'), run: () => act('stop')});
  const after = may && button({name: t('pc.tv.next'), icon: 'next', class: 'btn after1', run: next});
  const node = el('section', {class: 'deck', 'aria-label': t('desk.plays'), hidden: true},
    el('button', {type: 'button', class: 'film1', title: t('now'), on: {click: () => shell.open('now')}}, pic, el('span', {class: 't'}, title, more)),
    el('div', {class: 'line', dir: 'ltr'}, el('div', {class: 'trans1'}, chapters[0], skips[0], pp, skips[1], chapters[1]),
      el('div', {class: 'when num'}, at, bar.node, rest)), after, stop);
  const tick = () => {
    bar.update();
    set(at, {text: long() ? since(bar.at()) : ''});
    set(rest, {text: left()});
    hide(bar.node, !long());
  };
  return {node, update: function update() {
    const on = plays() && !['now', 'tuning', 'unseen'].includes(shell.section()), is = state.now || {};
    hide(node, !on);
    if (!on)
      return;
    const url = picture(update), goes = is.s === 'play';
    fill(pic, url || 'none', () => url ? el('img', {src: url, alt: ''}) : icon('play'));
    if (after)
      hide(after, !state.buttons?.next), set(after, {title: plain(state.buttons?.next)});
    set(title, {text: plain(is.title)});
    set(more, {text: [plain(is.more), is.chapters > 0 && plain(state.marks?.[is.chapter - 1]?.[1])].filter(Boolean).join(', ')});
    draw(pp, goes ? 'pause' : 'play');
    set(pp, {'aria-label': goes ? t('pause') : t('play'), title: goes ? t('pause') : t('play')});
    chapters.forEach(one => set(one, {disabled: !(is.chapters > 1)}));
    skips.forEach(one => set(one, {disabled: !is.seek}));
    tick();
  }};
}
