// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// See what it does: one control of the light, drawn in what is being seen. The lines are those of the player, made with the
// same function that makes the picture (WebHand.cpp, What()), over the light that this scene has: from the least that the
// control does to the most, and back to how it is. Then a finger may stop it anywhere.
import {el, draw, set, fill, hide, sheet, button} from './dom.js';
import {state, pull} from './link.js';
import {slider, drawing, line, note, cap, clamp, every, last, signed, some, reads, INK} from './kit.js';
import {analyser, plane, behind} from './meters.js';
import {pq, nits} from './shape.js';
import {words} from './setting.js';
import {t} from './text.js';

const MOST = 9; // lines that are asked for at once
const SWEEP_MS = 5200, STAY_MS = 6000; // the whole way; and how often what there is on the screen is asked for again
const LIGHTS = Array.from({length: 97}, (_, i) => nits(i / 96));
/** The parts of a picture as people say them, in nits of the film */
const PARTS = [['what.dark', .1, 3], ['what.middle', 5, 100], ['what.bright', 200, 4000]];

/** Every value that it can have, in order: a number each */
export function values(c) {
  if (c.k === 'bool')
    return [0, 1];
  if (c.o?.length)
    return c.o.map(one => +one[0]).filter(Number.isFinite);
  const all = [], step = +c.step || 1;
  for (let v = +c.min; v <= +c.max + step / 1e3; v += step)
    all.push(Math.round(v / step) * step);
  return all;
}
/** The places in that list that are asked for: the first, the last, the one of now and some between them */
export function places(n, at) {
  if (n <= MOST)
    return Array.from({length: n}, (_, i) => i);
  const some = new Set(Array.from({length: MOST - 1}, (_, i) => Math.round(i * (n - 1) / (MOST - 2))));
  return [...some.add(at)].sort((a, b) => a - b);
}
/** The line of a place between two that came; lines: Map place: [light] */
export function between(lines, at) {
  const there = [...lines.keys()].sort((a, b) => a - b), to = there.find(p => p >= at) ?? there.at(-1);
  const from = there.filter(p => p <= at).at(-1) ?? there[0];
  if (from === to)
    return lines.get(to);
  const part = (at - from) / (to - from), [a, b] = [lines.get(from), lines.get(to)];
  return a.map((v, i) => nits(pq(v) + (pq(b[i]) - pq(v)) * part));
}
/** What a part of the picture changes, in hundredths; null where this film has none of it */
export function changes(now, then, from, to, most) {
  const here = LIGHTS.map((light, i) => [light, i]).filter(([light]) => light >= from && light <= Math.min(to, most * 1.02) && light > 0);
  const own = here.filter(([, i]) => now[i] > 0);
  return own.length ? 100 * (own.reduce((sum, [, i]) => sum + then[i] / now[i], 0) / own.length - 1) : null;
}
// (a dark part that is raised may have many times its light, which nobody reads in hundredths)
const said = v => v === null ? t('what.none') : Math.abs(v) < 1 ? t('what.same') : v >= 200 ? `× ${some(1 + v / 100)}`
  : `${signed(v, Math.abs(v) < 10 ? 1 : 0)} %`;

/** c: the control as the player tells it, with the value in use in v; name: how it is called there; put(value as a text) */
export function whatItDoes(c, name, put) {
  const all = values(c), at0 = Math.max(0, all.indexOf(+(c.k === 'bool' ? c.v === 'true' : c.v)));
  const told = i => words(c, c.k === 'bool' ? String(all[i] === 1) : c.o ? c.o[i]?.[0] : all[i]);
  const still = matchMedia('(prefers-reduced-motion:reduce)').matches;
  let lines = new Map(), came = null, histogram = null, own = at0, at = at0, run = 0, asked = 0, waits = false, place = null;
  const node = el('div', {class: 'what'}), empty = el('div'), inside = el('div', {hidden: true});
  const eyes = analyser(node);
  const graph = drawing(t('what.graph', {name}), w => w < 520 ? .74 : .52, (x, w, h) => {
    if (!came)
      return;
    const now = came.now, then = between(lines, at), most = Math.max(...now, ...then);
    place = plane(x, w, h, {least: .05, inMost: Math.max(1000, came.most), outMost: Math.max(came.peak * 1.25, most), limit: came.peak, histogram});
    const {b, X, Y} = place, to = Math.max(1000, came.most) * 1.001;
    const points = of => LIGHTS.map((light, i) => [light, of[i]]).filter(([light]) => light >= .05 && light <= to)
      .map(([light, out]) => [X(light), clamp(Y(out), b.t, b.b)]);
    // (as far as it goes, down and up: thin)
    for (const end of [lines.get(0), lines.get(all.length - 1)])
      if (end)
        line(x, points(end), INK.grid.replace('14', '3a'), 1.2);
    const [a, z] = [points(now), points(then)];
    x.beginPath();
    [...a, ...z.toReversed()].forEach((p, i) => x[i ? 'lineTo' : 'moveTo'](p[0], p[1]));
    x.fillStyle = '#FFDEB32b';
    x.fill();
    line(x, a, INK.ash, 1.6, [5, 5]);
    line(x, z, INK.light, 2.8);
  });
  reads(graph, x => {
    if (!came || !place || x < place.b.l || x > place.b.r)
      return null;
    const light = place.nitsX(x), i = clamp(Math.round(pq(light) * 96), 0, 96), then = between(lines, at);
    return {x, bounds: place.b, text: `${t('light.film')}: ${some(LIGHTS[i])}, ${t('light.shown')}: ${some(then[i])} nits`};
  });
  const parts = PARTS.map(([key]) => el('dd', {class: 'num'})), facts = el('dl', {class: 'facts three'},
    ...PARTS.map(([key], i) => el('div', {}, el('dt', {text: t(key)}), parts[i])));
  const paint = () => {
    graph.paint();
    if (!came)
      return;
    const then = between(lines, at);
    PARTS.forEach(([, from, to], i) => set(parts[i], {text: said(changes(came.now, then, from, to, came.most))}));
    hide(use, Math.round(at) === own);
  };
  /** Exactly where the finger stopped, if that one was not asked for */
  const exact = last(async i => {
    if (lines.has(i) || !came)
      return;
    const one = await pull('what', [c.id, String(all[i])]);
    if (one?.lines?.length === 1 && came) {
      lines.set(i, one.lines[0]);
      paint();
    }
  });
  const slide = slider({name, min: 0, max: all.length - 1, words: told, run: i => {
    stop();
    at = i;
    paint();
    exact(i);
  }});
  // (a finger is on it: it is that one that says where it is)
  slide.input.addEventListener('input', () => {
    stop();
    at = +slide.input.value;
    paint();
  });
  const again = button({name: t('what.again'), icon: 'play', class: 'btn', run: () => run ? stop() : go()});
  const says = (drawn, key) => {
    draw(again, drawn);
    set(again.lastChild, {text: t(key)});
  };
  const use = button({name: t('what.use'), icon: 'screen', class: 'btn on', run: async () => {
    const i = Math.round(at), v = all[i];
    stop();
    const answer = await put(c.k === 'bool' ? String(v === 1) : c.o ? String(c.o[i][0]) : String(v));
    if (answer === 'done') {
      own = i;
      ask();
    }
  }});
  const show = i => {
    at = i;
    slide.set({value: Math.round(i)});
    paint();
  };
  function stop() {
    cancelAnimationFrame(run);
    run = 0;
    says('play', 'what.again');
  }
  /** From how it is to the least, to the most, and back: slower where it turns */
  function go() {
    const stops = [own, 0, all.length - 1, own], ways = stops.slice(1).map((to, i) => Math.abs(to - stops[i]));
    const long = ways.reduce((a, b) => a + b, 0);
    if (!long)
      return;
    let from = performance.now();
    says('stop', 'what.stop');
    const step = now => {
      if (!node.isConnected || !came)
        return stop();
      let left = clamp((now - from) / SWEEP_MS, 0, 1) * long, i = 0;
      while (i < 2 && left > ways[i])
        left -= ways[i++];
      const part = ways[i] ? clamp(left / ways[i], 0, 1) : 1, soft = part * part * (3 - 2 * part);
      show(stops[i] + (stops[i + 1] - stops[i]) * soft);
      if (now - from < SWEEP_MS)
        run = requestAnimationFrame(step);
      else {
        stop();
        show(own);
      }
    };
    run = requestAnimationFrame(step);
  }
  async function ask() {
    if (run || waits)
      return;
    waits = true;
    const which = places(all.length, own), one = await pull('what', [c.id, which.map(i => all[i]).join(';')]);
    waits = false;
    const first = !came;
    asked = performance.now();
    if (run)
      return;
    came = one?.lines?.length === which.length ? one : null;
    hide(inside, !came);
    fill(empty, came ? '' : [state.now?.s, state.pic?.route], () => came ? null
      : note(state.now?.s === 'none' ? t('what.nofilm') : t('what.notthis')));
    if (!came)
      return stop();
    lines = new Map(which.map((i, n) => [i, one.lines[n]]));
    // (none of its values moves the line: this film, or what else is in use, has nothing for it)
    const moves = one.lines.some(l => l.some((v, i) => Math.abs(v - one.now[i]) > .004 * Math.max(1, one.now[i])));
    hide(nothing, moves);
    [again, facts].forEach(part => hide(part, !moves));
    show(first ? own : at);
    if (first && moves && !still)
      go();
    else if (!first)
      exact(Math.round(at));
  }
  const nothing = el('p', {class: 'soft', hidden: true, text: t('what.nothing')});
  inside.append(graph.node, nothing, el('div', {class: 'group'}, slide.node), facts, el('div', {class: 'acts'}, again, use), cap(t('what.how')));
  node.append(empty, inside);
  eyes.add({node: el('i'), every: 1000, wants: () => 1, show: now => {
    histogram = behind(now);
    if (!run)
      graph.paint();
  }});
  sheet(name, [el('p', {class: 'soft', text: t('what.lead')}), node], stop);
  every(1000, node, () => (came ? performance.now() - asked > STAY_MS : performance.now() - asked > 1500) && ask());
  ask();
}
