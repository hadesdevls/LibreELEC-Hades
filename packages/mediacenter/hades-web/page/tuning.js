// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Picture tuning, for a screen of a computer: the picture and its meters, the curve, the controls with where each value
// comes from, and the light of the whole film, at once. It is made of the same parts as the section Picture.
import {el, set, button, say} from './dom.js';
import {state, order} from './link.js';
import {seg, cap, some, row} from './kit.js';
import {analyser, screen, curve, curveWords, graph, stats, past} from './meters.js';
import {profiles, controls, chips, hold, saving, route} from './look.js';
import {choice, own} from './picture.js';
import {category, steps} from './settings.js';
import {act} from './act.js';
import {t} from './text.js';

const COLOUR = ['system.hdr', 'system.picturecalibration', 'system.display'];
export default function tuning(shell) {
  const node = el('div', {class: 'tuning'}), eyes = analyser(node), view = screen({cut: true, meters: eyes}), numbers = stats(() => false);
  const tools = choice(eyes, () => {}), place = graph(() => tools.own.which, () => tools.own.rgb, .62), bend = curve(0),
    words = el('p', {class: 'cap'});
  const light = past(0, s => act('seekto', Math.round(s))), undo = steps(), some = chips(shell), told = profiles(node, now => paint(now));
  eyes.add(place, numbers, bend, {show: now => set(words, {text: curveWords(now)})});
  const others = controls((main, here) => !here, true), here = controls((main, h) => h, true), bar = saving(() => told.now());
  // (two tries of the same film, that Kodi keeps apart: one is in use, and the other as it was left)
  const side = seg(t('tuning.tries'), [[0, t('tuning.a')], [1, t('tuning.b')]],
    n => order('tryside', n).then(came => came !== 'done' && say(t('look.wait'))), 0);
  const way = el('p', {class: 'lead'}), right = el('div', {class: 'st-in'});
  const files = el('div', {class: 'group'}, row({icon: 'picture', name: t('lut.title'), help: t('lut.anywhere'),
    run: () => shell.calibration()}).node);
  let shown = [];
  const open = which => {
    shown = which === 'light' ? [] : which === 'colour' ? COLOUR.map(name => category(name))
      : [category(which === 'detail' ? 'player.videoplayer' : 'player.subtitles')];
    right.replaceChildren(...which === 'light' ? [here.node, el('h3', {text: t('look.others')}), others.node, cap(t('look.others.why'))]
      : [which === 'colour' && files, ...shown.flatMap(one => one.nodes)].filter(Boolean));
    right.scrollTop = 0;
    shown.forEach(one => one.update());
  };
  const pick = seg(t('settings'), [['light', t('tuning.light')], ['colour', t('tuning.colour')], ['detail', t('tuning.detail')],
    ['subs', t('track.subs')]], open, 'light');
  const go = (name, drawn, run) => button({name, icon: drawn, class: 'btn', run});
  node.append(el('h1', {class: 'sr', text: t('tuning')}),
    el('div', {class: 'st-top'}, some.node, el('div', {class: 'st-tools'}, undo.node, hold(true),
      go(t('projector'), 'beam', shell.projector),
      go(t('signal'), 'link', shell.signal), el('button', {type: 'button', class: 'btn', 'aria-keyshortcuts': 'Control+K', on: {click: shell.find}},
        el('span', {text: t('find.setting')}), el('kbd', {text: /Mac/.test(navigator.platform) ? '⌘ K' : 'Ctrl K'})))),
    el('div', {class: 'st-body'},
      el('div', {class: 'st-left'}, view.node, tools.pick.node, place.node, el('div', {class: 'acts'}, tools.freeze, tools.colours,
        button({name: t('meter.window'), icon: 'window', bare: true, class: 'round', run: () => own()})), numbers.node),
      el('div', {class: 'st-mid'}, el('h2', {text: t('curve.title')}), way, bend.node, words, bar.node,
        el('section', {}, el('h3', {text: t('tuning.tries')}), side.node, cap(t('tuning.tries.why')))),
      el('div', {class: 'st-right'}, pick.node, right)),
    el('div', {class: 'st-film'}, light.node, light.says));
  const paint = now => {
    some.set(now);
    here.set(now);
    others.set(now);
  };
  open('light');
  return {node, update() {
    told.update();
    undo.update();
    bar.update();
    set(way, {text: route(), hidden: !route()});
    side.set(state.pic?.side || 0);
    shown.forEach(one => one.update());
  }};
}
