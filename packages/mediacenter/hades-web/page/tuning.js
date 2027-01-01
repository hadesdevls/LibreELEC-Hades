// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Picture tuning, for a screen of a computer: the picture and its meters, the curve, as it is measured or drawn by hand, the
// controls with where each value comes from, and the light of the whole film, at once. It is made of the same parts as
// the section Picture and the picture by hand.
import {el, set, fill, hide, button} from './dom.js';
import {state} from './link.js';
import {seg, cap, some, row, opener, kept, keep} from './kit.js';
import {analyser, screen, stage, curve, curveWords, stats, past, SAY_MS} from './meters.js';
import {recent} from './light.js';
import {views, freezer, own} from './views.js';
import {profiles, controls, chips, hold, tries, saving, route} from './look.js';
import {hands, bend as byPoints} from './bend.js';
import {because} from './why.js';
import {category, steps} from './settings.js';
import {knobs, SHAPE, SCENE, pointed} from './hand.js';
import {wheel} from './wheel.js';
import {act} from './act.js';
import {repeating} from './scenes.js';
import {t} from './text.js';

const COLOUR = ['system.hdr', 'system.picturecalibration', 'system.display'];
export default function tuning(shell) {
  const node = el('div', {class: 'tuning'}), eyes = analyser(node);
  let byHand = kept('tuning.curve', 'seen') === 'hand';
  const drawn = views(eyes, {ratio: () => .62}), bend = curve(0), words = el('p', {class: 'cap'});
  const light = past(0, s => act('seekto', Math.round(s))), undo = steps(), some = chips(shell), told = profiles(node, now => paint(now));
  eyes.add(bend, {every: SAY_MS, show: now => set(words, {text: curveWords(now)})});
  // (the curve by hand takes the place of the measured one, for who asks for it)
  const have = hands(), mine = byPoints(have, eyes, told.now, 0), reason = because(shell, told.now), why = el('div');
  const said = el('p', {class: 'cap', role: 'status', text: t('hand.spot.how')});
  const view = screen({cut: true, meters: eyes, spot: one => set(said, {text: pointed(mine, one)})}), numbers = stats(() => false, view);
  const hand = el('div', {class: 'st-hand'}, mine.parts.key, mine.parts.pick, mine.parts.point, mine.parts.more);
  const curves = seg(t('curve.title'), [['seen', t('tuning.measured')], ['hand', t('tuning.hand')]], id => {
    keep('tuning.curve', id);
    turn(id === 'hand');
  }, byHand ? 'hand' : 'seen');
  const turn = to => {
    byHand = to;
    [mine.graph, hand, why, said].forEach(one => hide(one, !to));
    [bend.node, words].forEach(one => hide(one, to));
    eyes.again();
  };
  const shape = knobs(SHAPE), scene = knobs(SCENE), last = recent(.5), colours = knobs(['saturation', 'hue']), around = wheel();
  eyes.add(around, numbers, last);
  const [film, display] = [['film', 'hand.title.film'], ['screen', 'hand.title.screen']].map(([which, name]) =>
    el('div', {class: 'group'}, row({icon: 'tune', name: t(name), help: t('hand'), run: () => shell.open('hand', which)}).node));
  // (its page is called Light already)
  const tones = ['light.shades', 'light.mids', 'light.highs'].map(one => t(one)).join(', ');
  const taste = [opener(tones, t('hand.shape.why'), shape.node), opener(t('hand.scene'), t('last'), scene.node, last.node)];
  const others = controls((main, here) => !here, true), here = controls((main, h) => h, true), bar = saving(() => told.now());
  const side = tries(), way = el('p', {class: 'lead'}), right = el('div', {class: 'st-in'});
  const files = el('div', {class: 'group'}, row({icon: 'picture', name: t('lut.title'), help: t('lut.anywhere'),
    run: () => shell.calibration()}).node);
  let shown = [];
  const open = which => {
    shown = which === 'light' ? [] : which === 'colour' ? COLOUR.map(name => category(name))
      : [category(which === 'detail' ? 'player.videoplayer' : 'player.subtitles')];
    right.replaceChildren(...which === 'light' ? [here.node, el('div', {class: 'group'}, ...taste), film,
      el('h3', {text: t('look.others')}), others.node, cap(t('look.others.why'))]
      : [which === 'colour' && el('div', {}, colours.node, around.node, cap(t('wheel.why')), display, files),
        ...shown.flatMap(one => one.nodes)].filter(Boolean));
    right.scrollTop = 0;
    shown.forEach(one => one.update());
  };
  const pick = seg(t('settings'), [['light', t('tuning.light')], ['colour', t('tuning.colour')], ['detail', t('tuning.detail')],
    ['subs', t('track.subs')]], open, 'light');
  const go = (name, drawn, run) => button({name, icon: drawn, class: 'btn', run}), again = repeating();
  node.append(el('h1', {class: 'sr', text: t('tuning')}), again.node,
    el('div', {class: 'st-top'}, some.node, el('div', {class: 'st-tools'}, undo.node, hold(true),
      go(t('projector'), 'beam', shell.projector),
      go(t('signal'), 'link', shell.signal), el('button', {type: 'button', class: 'btn', 'aria-keyshortcuts': 'Control+K', on: {click: shell.find}},
        el('span', {text: t('find.setting')}), el('kbd', {text: /Mac/.test(navigator.platform) ? '⌘ K' : 'Ctrl K'})))),
    el('div', {class: 'st-body'},
      el('div', {class: 'st-left'}, stage(view), said, drawn.pick, drawn.node, el('div', {class: 'acts'}, ...freezer(eyes),
        button({name: t('meter.window'), icon: 'window', bare: true, class: 'round', run: own})), numbers.node),
      el('div', {class: 'st-mid'}, el('div', {class: 'st-curve'}, el('h2', {text: t('curve.title')}), curves.node), way, why, bend.node,
        mine.graph, words, hand, bar.node,
        el('section', {}, el('h3', {text: t('tuning.tries')}), side.node, cap(t('tuning.tries.why')))),
      el('div', {class: 'st-right'}, pick.node, right)),
    el('div', {class: 'st-film'}, light.node, light.says));
  const paint = now => {
    some.set(now);
    here.set(now);
    others.set(now);
    shape.set(now);
    scene.set(now);
    colours.set(now);
    around.set(now.controls);
  };
  turn(byHand);
  open('light');
  return {node, update() {
    told.update();
    again.update();
    undo.update();
    bar.update();
    have.update();
    mine.update();
    fill(why, [state.lut?.hand?.curve, state.pic?.route, told.now()?.film, state.now?.s === 'none'], () => reason('curve', ['curve', ...SHAPE]));
    set(way, {text: route(), hidden: !route()});
    side.update();
    shown.forEach(one => one.update());
  }};
}
