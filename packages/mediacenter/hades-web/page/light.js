// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The light of a scene as the analyser of the TV draws it too: that of the film above and that of the screen below, on one
// scale, with where each light goes between them. What the player does not know is not drawn.
import {el, set, fill, hide} from './dom.js';
import {state} from './link.js';
import {clamp, num, some, drawing, line, bytes, INK} from './kit.js';
import {pq, nits} from './shape.js';
import {lights, inNits, share, columns, smooth, became, about} from './measured.js';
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
/** The drawing: ratio as in drawing() */
export function flow(ratio) {
  let now = null, film = null, shown = null;
  const place = drawing(t('light.title'), ratio, (x, w, h) => {
    if (!film && !shown)
      return;
    const percent = !now.reach, white = lights(now.out).most, bend = now.out.scale?.[3] || 2.4, lo = pq(LEAST), top = percent ? 1 : pq(now.reach);
    const light = percent ? at => white * at ** bend : at => nits(lo + (top - lo) * at);
    const at = percent ? n => (Math.min(n, white) / white) ** (1 / bend) : n => (pq(Math.max(n, LEAST)) - lo) / (top - lo);
    const l = 12, r = w - 12, X = n => l + clamp(at(n), 0, 1) * (r - l), foot = h - 30, both = film && shown;
    // (one side alone has all of the height)
    const tall = both ? (foot - 10) * .38 : foot - 14, up = 8 + tall, down = both ? up + (foot - 10) * .24 : 0;
    const shape = (list, y, way, ink) => {
      const c = smooth(columns(bytes(list[0]), list[1], COLUMNS, light)), most = Math.max(...c, 1), wide = (r - l) / COLUMNS;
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
      const there = columns(bytes(film[0]), film[1], LINES + 1, p => light(clamp((p * (LINES + 1) - .5) / LINES, 0, 1)));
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
      const text = t('curve.limit'), wide = x.measureText(text).width, left = r - limit < wide + 12;
      if (left) {
        x.fillStyle = '#0e0f12e0';
        x.beginPath();
        x.roundRect(limit - wide - 18, foot - 28, wide + 14, 24, 12);
        x.fill();
      }
      x.fillStyle = INK.light;
      x.textAlign = left ? 'right' : 'left';
      x.fillText(text, limit + (left ? -11 : 9), foot - 11);
    }
  });
  return {node: place.node, wants: () => place.node.clientWidth ? 1 : 0, show(next) {
    const on = next.state === 'on' && next.hist && next.out?.peak !== undefined;
    now = next;
    const out = on ? [next.hist, next.out] : null;
    // (what goes to a TV that fits it is the film; and what goes out as it is, is both)
    film = !on ? null : next.tvmaps ? out : next.histin && next.in ? [next.histin, next.in] : isAsItIs(next) ? out : null;
    shown = on && !next.tvmaps ? out : null;
    place.tell(on ? `${t('light.title')}. ${says(next)}` : t('light.title'));
    place.paint();
  }};
}

const NAMES = ['light.shades', 'light.mids', 'light.highs'];
/** How much of the picture is in the shadows, in the midtones and in the highlights, where the player says it */
export function zones() {
  const node = el('dl', {class: 'zones num'});
  return {node, show(now) {
    const all = now.state === 'on' && now.zones?.film?.length === 3 ? now.zones.film : [];
    hide(node, !all.length);
    fill(node, all.length, () => all.map((_, i) => el('div', {}, el('dt', {text: t(NAMES[i])}), el('dd'))));
    all.forEach((v, i) => set(node.children[i].lastChild, {text: `${num(v)} %`}));
  }};
}
