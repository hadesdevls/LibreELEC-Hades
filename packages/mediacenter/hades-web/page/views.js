// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The ways to look at the light of a scene, one at a time and large, or all of them: the same, with the same names, in the
// section Picture, in Picture tuning, in a window of their own and in the analyser of the TV.
import {el, set, hide, button} from './dom.js';
import {seg, cap} from './kit.js';
import {analyser, screen, stage, graph, stats, past, apart, SAY_MS} from './meters.js';
import {flow, key, says, zones, recent} from './light.js';
import {t} from './text.js';

/** Stops the drawings and the picture at one picture of the film, or lets them go on */
export function freezer(eyes) {
  const node = button({name: t('meter.freeze'), icon: 'freeze', class: 'btn', 'aria-pressed': 'false', run: () => {
    const on = !eyes.frozen();
    eyes.freeze(on);
    set(node, {'aria-pressed': String(on), class: on ? 'btn on' : 'btn'});
    set(node.lastChild, {text: on ? t('meter.go') : t('meter.freeze')});
  }});
  return node;
}

/**
 * eyes: the analyser of the page; whole: with the whole film and all of them at once; ratio as in drawing(); changed:
 * told which one it is, each time
 */
export function views(eyes, {whole = false, ratio = w => w < 520 ? .78 : .6, changed = () => {}} = {}) {
  let which = 'light', bars = false, rgb = false;
  // (one above the others, all of them are in sight at once)
  const low = ratio && (w => ratio(w) * (which === 'all' && w > 480 ? .68 : 1)), light = flow(low);
  const lit = graph(() => 'hist', () => false, low), wave = graph(() => 'wave', () => rgb, ratio);
  const chart = graph(() => 'chart', () => false, ratio && (w => Math.min(ratio(w) * 1.3, .8)));
  const film = whole && past(ratio && (w => w < 520 ? .5 : .34), null), parts = zones(), line = el('p', {class: 'lead', role: 'status'});
  const switched = (name, change) => {
    const node = button({name, class: 'btn', 'aria-pressed': 'false', run: () => {
      const on = change();
      set(node, {'aria-pressed': String(on), class: on ? 'btn on' : 'btn'});
      paint();
    }});
    return node;
  };
  const colours = switched(t('meter.colours'), () => rgb = !rgb), histogram = switched(t('meter.hist'), () => bars = !bars);
  const names = key(), why = cap(t('meter.hist.why'));
  const view = (id, title, ...inside) => el('section', {class: `view ${id}`, 'data-view': id}, el('h3', {text: title}), ...inside.filter(Boolean));
  const all = [
    view('light', t('light.title'), line, names, light.node, lit.node, why, parts.node, el('div', {class: 'acts'}, histogram)),
    view('wave', t('meter.wave'), wave.node, cap(t('meter.wave.why')), el('div', {class: 'acts'}, colours)),
    view('chart', t('meter.chart'), chart.node, cap(t('meter.chart.why'))),
    film && view('film', t('past'), film.node, film.says, cap(t('past.why')))].filter(Boolean);
  const node = el('div', {class: 'views'}, ...all);
  const paint = () => {
    set(node, {'data-of': which});
    for (const one of all)
      hide(one, which !== 'all' && which !== one.dataset.view);
    [names, light.node].forEach(one => hide(one, bars));
    [lit.node, why].forEach(one => hide(one, !bars));
    changed(which);
    eyes.again();
  };
  const pick = seg(t('meters'), [['light', t('meter.light')], ['wave', t('meter.wave')], ['chart', t('meter.chart')],
    ...whole ? [['film', t('meter.film')], ['all', t('meter.all')]] : []], id => {
    which = id;
    paint();
  }, which);
  eyes.add(light, lit, wave, chart, parts, {every: SAY_MS, show: now => set(line, {text: says(now)})});
  paint();
  return {node, pick: pick.node};
}

/** All of it in a window of its own, for another screen: the picture, its figures and the drawings */
export function own() {
  return apart(`${t('meters')} - LibreELEC Hades`, () => {
    const node = el('div', {class: 'apart-in'}), eyes = analyser(node), view = screen({meters: eyes}), numbers = stats(() => true, view);
    const drawn = views(eyes, {whole: true, ratio: 0}), last = recent(0);
    last.node.prepend(el('h3', {text: t('last')}));
    eyes.add(numbers, last);
    node.append(el('div', {class: 'bar2'}, drawn.pick, freezer(eyes)),
      el('div', {class: 'apart-two'}, el('div', {class: 'apart-seen'}, stage(view), numbers.node, last.node), drawn.node));
    return node;
  });
}
