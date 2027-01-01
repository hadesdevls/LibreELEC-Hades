// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The ways to look at the light of a scene, one at a time and large, or all of them: the same, with the same names, in the
// section Picture, in Picture tuning, in a window of their own and in the analyser of the TV. The last one is of its sound.
import {el, set, hide, button} from './dom.js';
import {seg, cap} from './kit.js';
import {analyser, screen, stage, graph, stats, past, apart, SAY_MS} from './meters.js';
import {flow, says, zones, recent, pastWords, brightWords} from './light.js';
import {heard} from './heard.js';
import {hms} from './now.js';
import {t} from './text.js';

/**
 * Stops the drawings and the picture at one picture of the film, or lets them go on; and compares the one that it stopped at
 * with what comes, that can stop too. Two buttons: the second is there once there is something to compare
 */
export function freezer(eyes) {
  const stop = button({name: t('meter.freeze'), icon: 'freeze', class: 'btn', 'aria-pressed': 'false', run: () => {
    eyes.freeze(!eyes.frozen());
    paint();
  }});
  const both = button({name: t('meter.compare'), icon: 'halves', class: 'btn', 'aria-pressed': 'false', hidden: true, run: () => {
    eyes.compare(!eyes.other());
    paint();
  }});
  const paint = () => {
    const on = eyes.frozen(), two = !!eyes.other();
    set(stop, {'aria-pressed': String(on), class: on ? 'btn on' : 'btn'});
    set(stop.lastChild, {text: on ? t('meter.go') : t('meter.freeze')});
    set(both, {'aria-pressed': String(two), class: two ? 'btn on' : 'btn',
      title: two ? t('meter.compare.with', {time: hms(eyes.other().time)}) : null});
    set(both.lastChild, {text: two ? t('meter.compare.end') : t('meter.compare')});
    hide(both, !two && !eyes.whole());
  };
  // (another film, and there is nothing to compare any more)
  eyes.add({every: 500, show: paint});
  return [stop, both];
}

/**
 * eyes: the analyser of the page; whole: with the whole film, its sound, and all of them at once; ratio as in drawing(); changed:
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
  // (what the film has, as far as it was seen: there is nothing to say of it at first, or of one in SDR)
  const inWords = () => el('p', {class: 'lead', hidden: true}), wide = inWords(), bright = inWords();
  const tell = (node1, text) => {
    set(node1, {text});
    hide(node1, !text);
  };
  const colours = switched(t('meter.colours'), () => rgb = !rgb), histogram = switched(t('meter.hist'), () => bars = !bars);
  const names = light.names, why = cap(t('meter.hist.why'));
  const view = (id, title, ...inside) => el('section', {class: `view ${id}`, 'data-view': id}, el('h3', {text: title}), ...inside.filter(Boolean));
  const all = [
    view('light', t('light.title'), line, names, light.node, lit.node, why, parts.node, el('div', {class: 'acts'}, histogram)),
    view('wave', t('meter.wave'), wave.node, cap(t('meter.wave.why')), el('div', {class: 'acts'}, colours)),
    view('chart', t('meter.chart'), wide, chart.node, cap(t('meter.chart.why'))),
    film && view('film', t('past'), bright, film.node, film.says, cap(t('past.why')), film.more),
    whole && view('sound', t('heard'), heard({still: eyes.frozen, other: eyes.other}).node)].filter(Boolean);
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
    ...whole ? [['film', t('meter.film')], ['sound', t('sound')], ['all', t('meter.all')]] : []], id => {
    which = id;
    paint();
  }, which);
  eyes.add(light, lit, wave, chart, parts, {every: SAY_MS, show: now => {
    set(line, {text: says(now)});
    tell(wide, pastWords(now));
    tell(bright, brightWords(now));
  }});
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
    node.append(el('div', {class: 'bar2'}, drawn.pick, ...freezer(eyes)),
      el('div', {class: 'apart-two'}, el('div', {class: 'apart-seen'}, stage(view), numbers.node, last.node), drawn.node));
    return node;
  });
}
