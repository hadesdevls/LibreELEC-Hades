// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The light of a scene as the analyser of the TV draws it too: that of the film above and that of the screen below, on one
// scale, with where each light goes between them; and the light of the last seconds, picture by picture. What the player
// does not know is not drawn.
import {el, set, fill, hide} from './dom.js';
import {state} from './link.js';
import {clamp, num, some, drawing, reads, rounded, line, INK} from './kit.js';
import {inSight} from './live.js';
import {both as inWords, READ_MS} from './meters.js';
import {pq, nits} from './shape.js';
import {LEVELS, lights, inNits, share, columns, smooth, became, about, LastPictures} from './measured.js';
import {t} from './text.js';

const COLUMNS = 220, LINES = 46, LEAST = .03, TICKS = [.1, 1, 10, 100, 500, 1000, 2000, 4000, 10000];
export const FILM = '#A9B4C8';

/** Two dots with their names: the light of the film, and that of the screen; more: [[colour, name], ...] */
export const key = (...more) => el('p', {class: 'key'}, ...[['film', t('light.film')], ['shown', t('light.shown')], ...more].map(([which, name]) =>
  el('span', {}, el('i', {class: which}), name)));

const WENT = {
  down: {all: 'light.down.all', above: 'light.down.above', below: 'light.down.below', some: 'light.down.some'},
  up: {all: 'light.up.all', above: 'light.up.above', below: 'light.up.below', some: 'light.up.some'}
};
/** What came of the light of the film, in a sentence; only what was measured, and nothing where it is not known */
export function says(now) {
  if (now?.state !== 'on' || now.out?.peak === undefined)
    return '';
  if (now.tvmaps)
    return t('light.tv');
  if (!now.in && !isAsItIs(now))
    return t('light.only');
  const is = isAsItIs(now) ? {what: 'same'} : became(now.curve);
  // (HDR10 as it comes: what the TV does with the light that it does not reach is its own)
  if (is?.what === 'same' && now.limit > 0 && now.out.t !== 'SDR' && now.out.peak > 1.05 * now.limit)
    return t('light.beyond', {from: `${num(about(now.limit))} nits`});
  if (!is || !is.where)
    return !is ? '' : t(is.what === 'same' ? 'light.same' : 'light.both');
  // (SDR on both sides: its figures are not lights in nits)
  const from = is.from && (now.reach ? `${num(about(is.from))} nits` : `${num(Math.round(share(now.in, is.from)))} %`);
  return t(WENT[is.what][is.where], {from});
}
/** The player hands the film over as it is, and measures it once: it is on both sides */
const isAsItIs = now => !now.in && !now.tvmaps && state.pic?.route === 'asis';

/** Where a place of the scale goes, between those that were measured; null: past them */
function goes(places, from) {
  const i = places.findIndex(p => p[0] >= from);
  if (i < 1)
    return i === 0 && places[0][0] === from ? places[0][1] : null;
  const [a, b] = [places[i - 1], places[i]];
  return a[1] + (b[1] - a[1]) * (from - a[0]) / (b[0] - a[0]);
}
/** Words in two rows, as alike as they can be, where they have a space to part at */
function inTwo(text) {
  const at = [...text.matchAll(/ /g)].map(one => one.index), far = i => Math.abs(i - text.length / 2);
  const cut = at.sort((a, b) => far(a) - far(b))[0];
  return cut ? [text.slice(0, cut), text.slice(cut + 1)] : [text];
}

/** The drawing: ratio as in drawing() */
export function flow(ratio) {
  let now = null, film = null, shown = null, scale = null;
  const place = drawing(t('light.title'), ratio, (x, w, h) => {
    if (!film && !shown)
      return;
    const percent = !now.reach, white = lights(now.out).most, bend = now.out.scale?.[3] || 2.4, lo = pq(LEAST), top = percent ? 1 : pq(now.reach);
    const light = percent ? at => white * at ** bend : at => nits(lo + (top - lo) * at);
    const at = percent ? n => (Math.min(n, white) / white) ** (1 / bend) : n => (pq(Math.max(n, LEAST)) - lo) / (top - lo);
    const l = 12, r = w - 12, X = n => l + clamp(at(n), 0, 1) * (r - l), foot = h - 30, both = film && shown;
    // (one side alone has all of the height)
    const tall = both ? (foot - 10) * .38 : foot - 14, up = 8 + tall, down = both ? up + (foot - 10) * .24 : 0;
    scale = {l, r, foot, percent, at: n => clamp(at(n), 0, 1), light};
    const shape = (list, y, way, ink) => {
      const c = smooth(columns(list[0], list[1], COLUMNS, light)), most = c.reduce((a, v) => Math.max(a, v), 1), wide = (r - l) / COLUMNS;
      const last = c.findLastIndex(v => v > 0);
      x.beginPath();
      x.moveTo(l, y);
      c.slice(0, last + 1).forEach((v, i) => x.lineTo(l + (i + .5) * wide, y + way * Math.max(1, v / most * tall)));
      x.lineTo(l + (last + .9) * wide, y);
      x.closePath();
      x.fillStyle = ink;
      x.fill();
    };
    if (film) {
      const ink = x.createLinearGradient(0, 8, 0, up);
      ink.addColorStop(0, FILM);
      ink.addColorStop(1, '#8E99AD');
      shape(film, up, -1, ink);
    }
    if (shown)
      shape(shown, both ? down : up, both ? 1 : -1, INK.paper);
    // where each light goes: only those that this scene has, as they were measured
    const whole = inNits(now.out, 'peak'), curve = both && (isAsItIs(now) ? [[LEAST, LEAST], [whole, whole]] : now.curve?.length && now.curve);
    if (curve) {
      const places = curve.map(([from, to]) => [at(from), at(to)]), gap = down - up;
      const there = columns(film[0], film[1], LINES + 1, p => light(clamp((p * (LINES + 1) - .5) / LINES, 0, 1)));
      // (a scene with one light alone: that one)
      const drawn = places.length > 1 ? Array.from(there, (v, i) => [i / LINES, v ? goes(places, i / LINES) : null]) : places;
      for (const [from, to] of drawn) {
        if (to === null)
          continue;
        const a = l + from * (r - l), b = l + clamp(to, 0, 1) * (r - l), moves = Math.abs(to - from) > .008;
        x.beginPath();
        x.moveTo(a, up + 2);
        x.bezierCurveTo(a, up + gap * .55, b, down - gap * .55, b, down - 2);
        x.strokeStyle = moves ? '#FFDEB3c0' : '#ffffff2e';
        x.lineWidth = moves ? 1.7 : 1.2;
        x.stroke();
      }
    }
    x.fillStyle = INK.ash;
    x.textAlign = 'center';
    let free = 0;
    const marks = percent ? [0, 25, 50, 75, 100].map(v => [light(v / 100), `${num(v)} %`])
      : TICKS.filter(n => n <= now.reach).map(n => [n, n < 1 ? num(n, 1) : some(n)]);
    for (const [n, text] of marks) {
      const half = x.measureText(text).width / 2, c = clamp(X(n), half + 10, w - half - 10);
      if (c - half < free)
        continue;
      x.fillText(text, c, h - 9);
      line(x, [[X(n), foot - 1], [X(n), foot + 6]], '#ffffff30', 1);
      free = c + half + 8;
    }
    const limit = now.limit > 0 && !percent && now.limit < now.reach && shown && !now.tvmaps ? X(now.limit) : 0;
    if (limit) {
      line(x, [[limit, both ? down - 2 : 8], [limit, foot - 2]], INK.light, 1.4, [4, 5]);
      // (on a ground of its own where there is no room beside it: under it there may be the light of the screen)
      const text = t('curve.limit'), of = row => x.measureText(row).width, left = r - limit < of(text) + 12;
      const rows = left && w < 520 ? inTwo(text) : [text], wide = Math.max(...rows.map(of)), high = 20 * (rows.length - 1);
      if (left) {
        x.fillStyle = '#0e0f12e0';
        x.beginPath();
        rounded(x, limit - wide - 18, foot - 28 - high, wide + 14, 24 + high, 12);
        x.fill();
      }
      x.fillStyle = INK.light;
      x.textAlign = left ? 'right' : 'left';
      rows.forEach((row, i) => x.fillText(row, limit + (left ? -11 : 9), foot - 11 - high + 20 * i));
    }
  });
  reads(place, x => {
    if (!scale || !(film || shown) || x < scale.l || x > scale.r)
      return null;
    const part = (x - scale.l) / (scale.r - scale.l), light = scale.light(part);
    if (scale.percent)
      return {x, text: `${num(part * 100)} %`};
    // (of a light of the film, what the screen has of it, where it was measured)
    const to = film && shown && (isAsItIs(now) ? part : now.curve?.length > 1 ? goes(now.curve.map(p => p.map(scale.at)), part) : null);
    return {x, text: inWords(film ? light : -1, typeof to === 'number' ? scale.light(to) : film ? -1 : light)};
  });
  return {node: place.node, wants: () => inSight(place.node) ? 1 : null, show(next) {
    const on = next.state === 'on' && next.hist && next.out?.peak !== undefined;
    now = next;
    const out = on ? [next.hist, next.out] : null;
    // (what goes to a TV that fits it is the film; and what goes out as it is, is both)
    film = !on ? null : next.tvmaps ? out : next.histin && next.in ? [next.histin, next.in] : isAsItIs(next) ? out : null;
    shown = on && !next.tvmaps ? out : null;
    place.tell(() => now.state === 'on' ? `${t('light.title')}. ${says(now)}` : t('light.title'));
    place.paint();
  }};
}

const NAMES = ['light.shades', 'light.mids', 'light.highs'];
/** How much of the picture is in the shadows, in the midtones and in the highlights, where the player says it */
export function zones() {
  const node = el('dl', {class: 'zones num'});
  return {node, every: READ_MS, show(now) {
    const all = now.state === 'on' && now.zones?.film?.length === 3 ? now.zones.film : [];
    hide(node, !all.length);
    fill(node, all.length, () => all.map((_, i) => el('div', {}, el('dt', {text: t(NAMES[i])}), el('dd'))));
    all.forEach((v, i) => set(node.children[i].lastChild, {text: `${num(v)} %`}));
  }};
}

const SECONDS = 12;
/**
 * The last seconds: the light of the film, what the screen has of it, and the light that the curve counts with, that
 * goes after the film as fast as the scenes are told to. Picture by picture where the player knows it, and else each
 * time that the analyser reads one.
 */
export function recent(ratio) {
  const last = new LastPictures(), counts = el('span', {}, el('i', {class: 'counted'}), t('last.counted'));
  const legend = key(), why = el('p', {class: 'cap', text: t('last.why')});
  let reach = 100, film = '', scale = null;
  legend.append(counts);
  const place = drawing(t('last'), ratio, (x, w, h) => {
    const all = last.pictures, read = last.known() ? all : last.reads;
    const end = Math.max(all.at(-1)?.[0] ?? -1, read.at(-1)?.[0] ?? -1);
    if (end < 0)
      return;
    const most = Math.max(LEVELS[0], ...all.map(p => p[3]), ...read.map(p => Math.max(p[1], p[2])));
    const top = pq(Math.max(reach, most)), lo = pq(.05), b = {l: 60, r: w - 14, t: 12, b: h - 28};
    scale = {b, second: at => end - (b.r - at) / (b.r - b.l) * SECONDS, of: read, all, end};
    const X = s => b.r - (end - s) / SECONDS * (b.r - b.l), Y = n => b.b - (pq(Math.max(n, .05)) - lo) / (top - lo) * (b.b - b.t);
    x.fillStyle = INK.ash;
    x.textAlign = 'right';
    for (const n of [1, 10, 100, 1000, 10000].filter(n => pq(n) <= top)) {
      line(x, [[b.l, Y(n)], [b.r, Y(n)]], INK.grid, 1);
      x.fillText(some(n), b.l - 8, Y(n) + 5);
    }
    x.textAlign = 'center';
    x.fillText(t('last.ago', {n: 10}), X(end - 10), h - 8);
    x.fillText(t('last.ago', {n: 5}), X(end - 5), h - 8);
    x.textAlign = 'right';
    x.fillText(t('last.now'), b.r, h - 8);
    // (a light that is not known, or a while with nothing, is a gap)
    const runs = (of, k) => {
      const out = [];
      let before = -1e9;
      for (const p of of.filter(p => p[0] >= end - SECONDS)) {
        if (p[k] >= 0) {
          if (p[0] - before > 1.6)
            out.push([]);
          out.at(-1).push([X(p[0]), Y(p[k])]);
          before = p[0];
        } else
          before = -1e9;
      }
      return out;
    };
    // (one that was read alone, as while it is paused: a dot)
    const draws = (run, ink, wide, dash) => {
      if (run.length > 1)
        return line(x, run, ink, wide, dash);
      x.beginPath();
      x.arc(...run[0], wide + 1, 0, 7);
      x.fillStyle = ink;
      x.fill();
    };
    for (const run of runs(read, 1)) {
      x.beginPath();
      x.moveTo(run[0][0], b.b);
      run.forEach(p => x.lineTo(...p));
      x.lineTo(run.at(-1)[0], b.b);
      x.fillStyle = '#A9B4C830';
      x.fill();
      draws(run, FILM, 2);
    }
    runs(read, 2).forEach(run => draws(run, INK.paper, 2.4));
    runs(all, 3).forEach(run => draws(run, INK.light, 1.8, [6, 4]));
  });
  const node = el('div', {class: 'recent'}, legend, place.node, why);
  const nearest = (list, second) => list.reduce((best, p) => Math.abs(p[0] - second) < Math.abs((best?.[0] ?? 1e9) - second) ? p : best, null);
  reads(place, x => {
    if (!scale || x < scale.b.l || x > scale.b.r)
      return null;
    const second = scale.second(x), one = nearest(scale.of, second), counted = nearest(scale.all, second);
    if (!one || Math.abs(one[0] - second) > 1)
      return null;
    const text = [inWords(one[1], one[2]), counted?.[3] >= 0 && `${t('last.counted')}: ${some(counted[3])} nits`].filter(Boolean).join(' · ');
    return text ? {x, text} : null;
  });
  let words = 0;
  return {node, wants: () => inSight(place.node) ? 16 : null, show(next) {
    const mine = `${state.now?.title} ${state.now?.d}`;
    // (the player knows the light of its pictures also while the analyser rests, so that no frame is late)
    const rests = (next.state === 'stop' || next.late) && next.last;
    if (next.state !== 'on' && !rests || mine !== film)
      last.clear();
    film = mine;
    reach = next.reach || reach;
    if (next.state === 'on') {
      const film = next.tvmaps ? next.out : next.in, shown = next.tvmaps ? null : next.out;
      if (next.sec >= 0)
        last.read(next.sec, inNits(film, 'peak'), inNits(shown, 'peak'));
    }
    if (next.last)
      last.add(next.last, next.last.f);
    const read = (last.known() ? last.pictures : last.reads).at(-1), counted = last.pictures.at(-1)?.[3] ?? -1;
    if (performance.now() - words > READ_MS) {
      words = performance.now();
      hide(counts, counted < 0);
      set(why, {text: counted < 0 ? t('last.read') : t('last.why')});
    }
    place.tell(() => [t('last'), ...[[read?.[1], 'light.film'], [read?.[2], 'light.shown'], [counted, 'last.counted']].filter(([n]) => n >= 0)
      .map(([n, name]) => `${t(name)}: ${some(n)} nits`)].join('. '));
    place.paint();
  }};
}
