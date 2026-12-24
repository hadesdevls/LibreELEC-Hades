// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What the picture has in it, measured by Hades as it leaves for the screen (WebPicture.cpp): the picture itself, small,
// and its figures drawn here. Nothing is asked for while nobody looks, and the player stops measuring by itself then.
import {el, set, fill, hide, button} from './dom.js';
import {state, pull, position, picture} from './link.js';
import {act} from './act.js';
import {clamp, num, some, drawing, line, bytes, every, kept, keep, INK} from './kit.js';
import {hms, plays} from './now.js';
import {pq, nits, lightOf} from './shape.js';
import {along, columns, lights, Reach} from './measured.js';
import {t, has} from './text.js';

// (a PC short of time with this film: what is measured gives way to it, until it is paused)
const why = (now, rests) => ({none: 'screen.none', nogl: 'screen.nogl', plane: 'screen.plane', stop: 'screen.stop'})[
  now?.late ? 'stop' : now?.state] || (rests ? 'screen.stop' : 'screen.wait');

const NUMBERS = 0x7FFFFF; // the number of what was measured, as it is told (WebPicture.cpp)
/**
 * The figures, asked for once for all the drawings of a page. Each one is {wants(): which graphs it needs, as in
 * Meters() of WebPicture.cpp; show(now): draws them}. now.state: 'on', or why there is nothing; now.reach: how far up the
 * drawings go (Reach).
 */
export function analyser(node) {
  const views = [], reach = new Reach();
  let g = 0, asked = 0, now = null, frozen = false, photo = null;
  reach.fixed = kept('meters.fixed', false);
  const ask = async () => {
    const wants = views.reduce((all, v) => all | (v.wants?.() || 0), 0);
    // (other graphs of the same picture: it is asked for as if there was none)
    const came = await pull('meters', (wants === asked ? g : 0) * 256 | wants);
    asked = wants;
    return came;
  };
  const show = next => {
    now = next;
    if (now.state === 'on')
      now.reach = reach.see(now, performance.now());
    for (const view of views)
      view.show(now);
  };
  every(480, node, async () => {
    if (frozen || !views.length)
      return;
    const none = {state: 'none'};
    if (state.now?.s === 'none') { // (nothing is asked for while there is no picture)
      if (now?.state !== 'none')
        for (const view of views)
          view.show(none);
      now = none;
      g = 0;
      return;
    }
    const came = await ask();
    if (frozen)
      return;
    if (came?.state)
      g = came.g;
    else if (came !== 'nothing' && !came?.g)
      return;
    show(came === 'nothing' ? none : came.state ? came : {...now, last: came.last});
  });
  return {
    add(...some) {
      views.push(...some);
      if (now)
        some.forEach(v => v.show(now));
    },
    /** Stops, or goes on. It stops at one picture: what is seen of it and what was measured in it are of the same */
    async freeze(on) {
      frozen = on;
      g = 0;
      for (let i = 0; on && photo && i < 6; ++i) {
        const n = await photo(), came = n && frozen ? await ask() : null;
        if (!came?.state || !frozen)
          return;
        if (came.g === n)
          return show(came);
        await new Promise(done => setTimeout(done, 60));
      }
    },
    /** The small picture: take() asks for the newest one, shows it, and gives its number */
    seen: take => photo = take,
    /** Always up to 10000 nits, to compare one scene with another */
    fix(on) {
      keep('meters.fixed', reach.fixed = on);
      if (now?.state === 'on')
        show(now);
    },
    fixed: () => reach.fixed,
    frozen: () => frozen, now: () => now,
    again: () => now && views.forEach(v => v.show(now)),
  };
}

const SIZES = [480, 960, 1440]; // the widths that the player makes it in (HadesScopesNumbers.h)
const COLUMNS = 128, ROWS = 72; // the cells of where it is at its limit (HadesScopes.h)
/**
 * The picture of the TV, small: twice a second at most. cut: with what it was before, up to a line that is moved; spot:
 * somebody can point at a place of it, and spot() is given the light that the screen has there with each picture
 */
export function screen({cut = false, meters, spot = null}) {
  const canvas = el('canvas', {width: 480, height: 201, role: 'img', 'aria-label': t('screen')});
  // (with no picture of a film that goes on: the last one that there was of it, or its cover, dim, with why and how to see it)
  const still = el('img', {class: 'still', alt: '', hidden: true}), word = el('p', {role: 'status'});
  const halt = button({name: t('pause'), icon: 'pause', class: 'btn', run: () => act('playpause')});
  const left = el('span', {class: 'tag a'}),
    right = el('span', {class: 'tag b', text: t('screen.now')});
  const handle = el('div', {class: 'cut', role: 'slider', tabindex: 0, 'aria-label': t('screen.cut'), 'aria-valuemin': 0,
    'aria-valuemax': 100, hidden: true});
  const ring = el('div', {class: 'spot', role: 'button', tabindex: 0, 'aria-label': t('spot'), hidden: true});
  const over = el('canvas', {class: 'limits', 'aria-hidden': 'true', hidden: true});
  const node = el('div', {class: 'screen', dir: 'ltr'}, canvas, still, over, el('div', {class: 'why'}, word, halt),
    left, right, spot && ring, handle);
  let there = null, marked = null, cells = null;
  let at = .5, number = 0, now = null, was = null, wasNumber = 0, quiet = 0, last = null;
  const film = () => JSON.stringify([state.now?.title, state.now?.d]);
  const tried = () => cut && !state.pic?.held && Object.keys(state.pic?.try || {}).length > 0;
  const paint = () => {
    if (!now)
      return;
    if (canvas.width !== now.width || canvas.height !== now.height) {
      canvas.width = now.width;
      canvas.height = now.height;
      node.style.aspectRatio = `${now.width} / ${now.height}`;
      node.style.setProperty('--wide', now.width / now.height);
    }
    const x = canvas.getContext('2d'), split = tried() && was ? Math.round(at * now.width) : 0;
    x.drawImage(now, 0, 0);
    if (split)
      x.drawImage(was, 0, 0, at * was.width, was.height, 0, 0, split, now.height);
    hide(handle, !split);
    hide(right, !split);
    set(left, {text: split ? t('screen.before') : meters.frozen() ? t('screen.frozen') : t('screen.live')});
    handle.style.left = at * 100 + '%';
    set(handle, {'aria-valuenow': Math.round(at * 100)});
    hide(over, !marked || !cells);
    if (marked && cells)
      hatch(over, node, cells, marked, split ? at : 0);
    if (there)
      look();
  };
  /** The light where somebody points: of what there is now, also under what there was before */
  const look = () => {
    // (as much of the picture as a finger points at, whatever the size it came in)
    const small = meters.now()?.small, half = Math.max(2, Math.round((now?.width || 480) / 240)), side = 2 * half + 1;
    hide(ring, !now || !there);
    if (!there || !now || !small)
      return spot?.(null);
    const x = new Plate(side, side).x;
    x.drawImage(now, clamp(Math.round(there[0] * now.width) - half, 0, now.width - side), clamp(Math.round(there[1] * now.height) - half, 0,
      now.height - side), side, side, 0, 0, side, side);
    const all = x.getImageData(0, 0, side, side).data;
    spot(lightOf([0, 1, 2].map(c => all.reduce((sum, v, i) => i % 4 === c ? sum + v : sum, 0) / (side * side)), small));
  };
  const point = to => {
    there = to && to.map(v => clamp(v, .01, .99));
    if (there)
      [ring.style.left, ring.style.top] = there.map(v => v * 100 + '%');
    look();
  };
  if (spot) {
    canvas.addEventListener('click', e => {
      const r = canvas.getBoundingClientRect();
      if (now)
        point([(e.clientX - r.left) / r.width, (e.clientY - r.top) / r.height]);
    });
    ring.addEventListener('keydown', e => {
      const step = {ArrowLeft: [-.02, 0], ArrowRight: [.02, 0], ArrowUp: [0, -.03], ArrowDown: [0, .03]}[e.key];
      if (step)
        point(there.map((v, i) => v + step[i]));
      else if (e.key !== 'Escape' && e.key !== 'Delete')
        return;
      else
        point(null);
      e.preventDefault();
      e.stopPropagation();
    });
  }
  const move = to => {
    at = clamp(to, .02, .98);
    paint();
  };
  handle.addEventListener('keydown', e => {
    const step = {ArrowLeft: -.05, ArrowRight: .05, ArrowDown: -.05, ArrowUp: .05}[e.key];
    if (step) {
      e.preventDefault();
      move(at + step);
    }
  });
  handle.addEventListener('pointerdown', e => {
    handle.setPointerCapture(e.pointerId);
    const drag = q => {
      const r = node.getBoundingClientRect();
      move((q.clientX - r.left) / r.width);
    };
    handle.addEventListener('pointermove', drag);
    for (const end of ['pointerup', 'pointercancel'])
      handle.addEventListener(end, () => handle.removeEventListener('pointermove', drag), {once: true});
  });
  // (the number of a picture goes before it: the page says which one it has, and gets nothing until there is another)
  const get = async (has, before, limits = false) => {
    const came = await pull('look', has * 16 + (limits ? 8 : 0) + size() * 2 + (before ? 1 : 0));
    if (!(came instanceof Uint8Array))
      return came === 'nothing' ? null : undefined;
    const told = new DataView(came.buffer, came.byteOffset, came.length), one = {n: told.getUint32(0, true), cells: null};
    let from = 4;
    if (limits && told.getUint8(from++)) {
      const rows = [told.getUint16(from, true) / 65535, told.getUint16(from + 2, true) / 65535];
      from += 4 + COLUMNS * ROWS / 4;
      one.cells = {rows, of: came.slice(9, from)};
    }
    return {...one, image: came.length > from ? await createImageBitmap(new Blob([came.subarray(from)], {type: 'image/jpeg'})) : null};
  };
  /** The size to ask for: the least that is as large as it is shown; a phone in the hand has enough with the first */
  const size = () => {
    const win = node.ownerDocument.defaultView || window, wide = node.clientWidth * (win.devicePixelRatio || 1);
    const enough = win.innerWidth < 600 ? 0 : SIZES.findIndex(w => wide <= w * 1.15);
    return enough < 0 ? SIZES.length - 1 : enough;
  };
  const use = one => {
    now?.close();
    now = one.image;
    last = film();
    number = one.n;
    cells = one.cells;
    quiet = 0;
  };
  const shows = () => {}; // (the cover came: it is there the next time round)
  meters.seen(async () => {
    const one = await get(0, false, true).catch(() => null);
    if (!one?.image)
      return 0;
    use(one);
    paint();
    return one.n & NUMBERS;
  });
  every(500, node, async () => {
    if (meters.frozen() || !node.clientWidth)
      return;
    const none = state.now?.s === 'none';
    try {
      const one = none ? null : await get(number, false, !!marked);
      if (one?.image && !meters.frozen())
        use(one);
      else
        ++quiet;
      if (!none && tried() && wasNumber !== number) {
        const other = await get(0, true);
        if (other?.image) {
          was?.close();
          was = other.image;
          wasNumber = other.n;
        }
      }
    } catch { /* (a picture cut short: the next one) */ }
    const goes = state.now?.s === 'play', rests = quiet > 12 && goes, reason = why(meters.now(), rests), on = plays();
    if (none || rests) {
      now?.close();
      now = null;
    }
    const url = !now && on && last !== film() ? picture(shows) : null;
    set(node, {'data-empty': now ? null : 'yes', 'data-still': now || !on ? null : last === film() ? 'last' : url ? 'cover' : null});
    set(still, {src: url, hidden: !url});
    set(word, {text: now ? '' : t(reason)});
    hide(word.parentNode, now);
    hide(halt, !goes || reason !== 'screen.stop');
    hide(left, !now);
    if (!now) {
      [right, handle, ring].forEach(one => hide(one, true));
      spot?.(null);
    }
    paint();
  });
  return {node, paint, there: () => !!there, point(to = [.5, .5]) {
    point(to);
    if (to)
      ring.focus({preventScroll: true});
  }, marked: () => marked, mark(which) {
    marked = which;
    if (!cells && !meters.frozen())
      number = 0; // (the same picture again, with them)
    paint();
  }};
}

/**
 * Where the picture is at its limit (which: 'high', 'low'), over it: lines across those places, that let the picture be
 * seen, with an edge. Dark under light, so that they show on any picture; and the two ways lean each to its side, for who
 * does not tell the colours apart. from: the part of its width before which nothing is drawn.
 */
function hatch(canvas, node, {rows, of}, which, from) {
  const r = Math.min(3, devicePixelRatio || 1), w = node.clientWidth, h = node.clientHeight, x = canvas.getContext('2d');
  canvas.width = Math.round(w * r);
  canvas.height = Math.round(h * r);
  x.setTransform(r, 0, 0, r, 0, 0);
  const X = c => c / COLUMNS * w, Y = l => (rows[0] + (rows[1] - rows[0]) * l / ROWS) * h, first = Math.ceil(from * COLUMNS);
  // (1: the brightest, 2: black, 3: the brightest, and what was past it is lost)
  const cell = (c, l) => c < first || c >= COLUMNS || l < 0 || l >= ROWS ? 0 : of[(l * COLUMNS + c) >> 2] >> (6 - (c & 3) * 2) & 3;
  const is = which === 'low' ? (c, l) => cell(c, l) === 2 : (c, l) => (cell(c, l) & 1) === 1;
  const inside = new Path2D(), lost = new Path2D(), edge = new Path2D();
  for (let l = 0; l < ROWS; ++l)
    for (let c = first; c < COLUMNS; ++c) {
      if (!is(c, l))
        continue;
      const place = [X(c), Y(l), X(c + 1), Y(l + 1)];
      inside.rect(place[0], place[1], place[2] - place[0], place[3] - place[1]);
      if (cell(c, l) === 3)
        lost.rect(place[0], place[1], place[2] - place[0], place[3] - place[1]);
      const beside = [[is(c - 1, l), 0, 1, 0, 3], [is(c + 1, l), 2, 1, 2, 3], [is(c, l - 1), 0, 1, 2, 1], [is(c, l + 1), 0, 3, 2, 3]];
      for (const [there, a, b, d, e] of beside)
        if (!there) {
          edge.moveTo(place[a], place[b]);
          edge.lineTo(place[d], place[e]);
        }
    }
  const ink = which === 'low' ? '#B9C6DC' : INK.light;
  const draw = path => [['#000000b0', 3], [ink, 1.3]].forEach(([color, width]) => {
    x.strokeStyle = color;
    x.lineWidth = width;
    x.stroke(path);
  });
  const across = (place, way) => {
    const all = new Path2D();
    for (let at = -h; at < w + h; at += 8) {
      all.moveTo(way > 0 ? at : at + h, h);
      all.lineTo(way > 0 ? at + h : at, 0);
    }
    x.save();
    x.clip(place);
    draw(all);
    x.restore();
  };
  across(inside, which === 'low' ? -1 : 1);
  across(lost, -1);
  draw(edge);
}
/** Its place, that can be made as large as the screen of this device, where the browser lets a page do that */
export function stage(view) {
  // (the window of the meters has a document of its own)
  const node = el('div', {class: 'stage'}, view.node), is = () => node.ownerDocument.fullscreenElement === node;
  const name = () => t(is() ? 'screen.small' : 'screen.large');
  const large = document.fullscreenEnabled && button({name: name(), icon: 'full', bare: true, class: 'round large', run: () =>
    (is() ? node.ownerDocument.exitFullscreen() : node.requestFullscreen()).catch(() => {})});
  if (large) {
    node.append(large);
    node.addEventListener('fullscreenchange', () => {
      set(large, {'aria-label': name()});
      view.paint();
    });
  }
  return node;
}

const TICKS = [.1, 1, 10, 100, 1000, 4000, 10000];
const label = n => some(n);
/**
 * Where the light goes: that of the film along the foot, that of the screen up the left side, both as the eye tells them
 * apart, and behind, how much of the scene is at each light (histogram: 256 bytes). least, inMost, outMost: what is in
 * sight, in nits; limit: how far the screen reaches; left: what the left side is, if it is not the screen.
 * {b: its box, X, Y: where a light is, and nitsX, nitsY the other way}
 */
export function plane(x, w, h, {least = .05, inMost, outMost, limit = 0, histogram = null, left = ''}) {
  const b = {l: 48, r: w - 16, t: 16, b: h - 44}, lo = pq(least), last = pq(inMost), top = pq(outMost);
  const X = v => b.l + (pq(Math.max(v, least)) - lo) / (last - lo) * (b.r - b.l);
  const Y = v => b.b - (pq(Math.max(v, least)) - lo) / (top - lo) * (b.b - b.t);
  if (histogram) {
    x.beginPath();
    x.moveTo(b.l, b.b);
    for (let i = Math.floor(lo * 256); i < 256 && i / 256 <= last; ++i)
      x.lineTo(clamp(b.l + (i / 256 - lo) / (last - lo) * (b.r - b.l), b.l, b.r), b.b - histogram[i] / 255 * (b.b - b.t) * .4);
    x.lineTo(b.r, b.b);
    x.fillStyle = '#ffffff14';
    x.fill();
  }
  x.fillStyle = INK.ash;
  x.textAlign = 'center';
  let free = 0;
  for (const n of TICKS.filter(n => n <= inMost)) {
    line(x, [[X(n), b.t], [X(n), b.b]], INK.grid, 1);
    const wide = x.measureText(label(n)).width / 2, at = clamp(X(n), b.l, Math.min(b.r, w - wide - 2));
    // (where two would be one over the other, the second is left out)
    if (at - wide >= free) {
      x.fillText(label(n), at, b.b + 19);
      free = at + wide + 5;
    }
  }
  x.fillText(t('curve.film'), (b.l + b.r) / 2, h - 7, w - 16);
  x.textAlign = 'right';
  for (const n of TICKS.filter(n => n >= Math.min(1, least * 20) && n <= outMost && Math.abs(Y(n) - Y(limit || 1e9)) > 16)) {
    line(x, [[b.l, Y(n)], [b.r, Y(n)]], INK.grid, 1);
    x.fillText(label(n), b.l - 8, Y(n) + 5);
  }
  if (limit && Y(limit) > b.t) {
    line(x, [[b.l, Y(limit)], [b.r, Y(limit)]], '#FFDEB380', 1, [3, 5]);
    x.fillStyle = INK.light;
    x.fillText(label(limit), b.l - 8, Y(limit) + 5);
    x.textAlign = 'left';
    x.fillText(t('curve.limit'), b.l + 8, Y(limit) - 7, b.r - b.l - 12);
  }
  if (left) {
    x.fillStyle = INK.ash;
    x.textAlign = 'left';
    x.fillText(left, b.l + 8, b.t + 14, b.r - b.l - 12);
  }
  return {b, X, Y, nitsX: at => nits(lo + clamp((at - b.l) / (b.r - b.l), 0, 1) * (last - lo)),
    nitsY: at => nits(lo + clamp((b.b - at) / (b.b - b.t), 0, 1) * (top - lo))};
}
/** What the scene has at each light, 256 steps of the scale of the eye, from what was measured of the film as it comes; or null */
export const behind = now => {
  const [from, one] = now?.state !== 'on' ? [] : now.histin ? [now.histin, now.in] : now.out?.t === 'PQ' ? [now.hist, now.out] : [];
  return from ? columns(bytes(from), one, 256, nits) : null;
};
/** What the light of the film became: measured in this scene, and the light that the scene has behind it */
export function curve(ratio, grows) {
  let now = null, points = null, histogram = null;
  const graph = drawing(t('curve'), ratio, (x, w, h) => {
    const sdr = now?.out?.t === 'SDR', limit = now?.limit > 0 ? now.limit : 0;
    const inMost = Math.max(1000, now?.in?.peak || 0, points?.at(-1)?.[0] || 0);
    const outMost = Math.max(sdr ? 100 : limit ? limit * 1.3 : 1000, ...(points || []).map(p => p[1]));
    const {b, X, Y} = plane(x, w, h, {inMost, outMost, limit, histogram}), lo = pq(.05);
    // (as it came, for whoever wants to know what changes; what it became is not drawn until it is measured)
    const as = Array.from({length: 41}, (_, i) => nits(lo + (pq(inMost) - lo) * i / 40)).filter(n => n <= outMost);
    line(x, as.map(n => [X(n), Y(n)]), points || !now ? '#ffffff55' : INK.paper, points || !now ? 1.5 : 2.5, points || !now ? [2, 5] : []);
    if (points)
      line(x, points.map(p => [X(p[0]), clamp(Y(p[1]), b.t, b.b)]), INK.paper, 2.5);
  }, grows);
  return {node: graph.node, wants: () => 1, show(next) {
    const on = next.state === 'on';
    now = on ? next : null;
    points = on && next.curve?.length > 1 ? next.curve : null;
    histogram = behind(next);
    graph.paint();
  }};
}
/** The same in words, under it */
export const curveWords = now => now?.state !== 'on' ? '' : now.tvmaps ? t('curve.tv') : now.curve?.length > 1 ? t('curve.scene') : t('curve.same');

/** The marks of the scale that are in sight, and how far up it goes: as all the drawings (Reach) */
function scale(now) {
  const top = now.reach && now.out?.t !== 'SDR' ? lights(now.out).at(now.reach) : 1;
  return {marks: (now.marks || []).filter(m => m[0] <= top + .01), top: Math.min(1, top + .02)};
}
/** The one that is chosen: wave, hist or chart */
export function graph(which, byColour, ratio) {
  let now = null, data = null;
  const wave = (x, w, h) => {
    const b = {l: 60, r: w - 12, t: 14, b: h - 14}, planes = byColour() ? 3 : 1, across = (b.r - b.l) / planes;
    const {marks, top} = scale(now), Y = p => b.b - p / top * (b.b - b.t);
    axis(x, b, marks, Y);
    const picture = new Plate(planes * 128, 64), p = picture.x.createImageData(planes * 128, 64);
    const tint = planes === 1 ? [[247, 246, 242]] : [[255, 118, 104], [122, 232, 142], [120, 168, 255]];
    for (let plane = 0, i = 0; plane < planes; ++plane)
      for (let c = 0; c < 128; ++c)
        for (let l = 0; l < 64; ++l, ++i) {
          const v = i % 2 ? data[i >> 1] & 15 : data[i >> 1] >> 4, at = ((63 - l) * planes * 128 + plane * 128 + c) * 4;
          p.data.set(tint[plane], at);
          p.data[at + 3] = v * 17;
        }
    picture.x.putImageData(p, 0, 0);
    x.save();
    x.beginPath();
    x.rect(b.l, b.t, b.r - b.l, b.b - b.t);
    x.clip();
    for (let plane = 0; plane < planes; ++plane)
      x.drawImage(picture.canvas, plane * 128, 0, 128, 64, b.l + plane * across + (plane ? 4 : 0), Y(1), across - (plane ? 4 : 0), Y(0) - Y(1));
    x.restore();
    limit(x, b, Y);
  };
  const axis = (x, b, marks, Y) => {
    x.textAlign = 'right';
    x.fillStyle = INK.ash;
    for (const [p, text] of marks) {
      line(x, [[b.l, Y(p)], [b.r, Y(p)]], INK.grid, 1);
      x.fillText(num(+text), b.l - 8, Y(p) + 5);
    }
  };
  const limit = (x, b, Y) => now.top && Y(now.top) > b.t && line(x, [[b.l, Y(now.top)], [b.r, Y(now.top)]], '#FFDEB3a0', 1, [3, 5]);
  const hist = (x, w, h) => {
    const b = {l: 16, r: w - 16, t: 14, b: h - 32}, from = now.histin && now.in?.t === now.out?.t ? bytes(now.histin) : null;
    const {marks, top} = scale(now), X = p => b.l + p / top * (b.r - b.l), bars = w < 500 ? 64 : 128;
    x.textAlign = 'center';
    x.fillStyle = INK.ash;
    for (const [p, text] of marks) {
      line(x, [[X(p), b.t], [X(p), b.b]], INK.grid, 1);
      x.fillText(num(+text), clamp(X(p), b.l + 6, b.r - 14), b.b + 20);
    }
    const most = (list, i) => Math.max(...list.slice(Math.floor(i / bars * top * 256), Math.max(Math.floor((i + 1) / bars * top * 256),
      Math.floor(i / bars * top * 256) + 1)));
    const wide = (b.r - b.l) / bars;
    x.fillStyle = INK.paper;
    for (let i = 0; i < bars; ++i) {
      const tall = most(data, i) / 255 * (b.b - b.t);
      if (tall > .5) {
        x.beginPath();
        x.roundRect(b.l + i * wide + .5, b.b - tall, Math.max(1, wide - 1), tall, [2, 2, 0, 0]);
        x.fill();
      }
    }
    if (from)
      line(x, Array.from({length: bars}, (_, i) => [b.l + (i + .5) * wide, b.b - most(from, i) / 255 * (b.b - b.t)]), INK.quiet, 1.2, [2, 3]);
    if (now.top && now.top < top) {
      line(x, [[X(now.top), b.t], [X(now.top), b.b]], '#FFDEB3a0', 1, [3, 5]);
      x.fillStyle = INK.light;
      x.textAlign = X(now.top) > w / 2 ? 'right' : 'left';
      x.fillText(t('curve.limit'), X(now.top) + (X(now.top) > w / 2 ? -7 : 7), b.t + 12, w / 2);
    }
  };
  const chart = (x, w, h) => {
    const k = Math.min((w - 34) / .8, (h - 34) / .9), l = (w - .74 * k) / 2, X = v => l + v * k, Y = v => h - 16 - v * k;
    line(x, [...LOCUS, LOCUS[0]].map(p => [X(p[0]), Y(p[1])]), '#ffffff30', 1);
    for (let i = 0; i < 4096; ++i) {
      const v = i % 2 ? data[i >> 1] & 15 : data[i >> 1] >> 4, cx = (i % 64 + .5) / 64 * .8, cy = ((i >> 6) + .5) / 64 * .9;
      if (v) {
        x.fillStyle = `rgba(${colour(cx, cy)},${.25 + v / 20})`;
        x.fillRect(X(cx) - k * .00625, Y(cy) - k * .00703, k * .0125 + .5, k * .01406 + .5);
      }
    }
    x.textAlign = 'left';
    for (const [name, points, ink, dash, at] of GAMUTS) {
      line(x, [...points, points[0]].map(p => [X(p[0]), Y(p[1])]), ink, 1.6, dash);
      // (its name over the lines that go by it)
      x.strokeStyle = '#0e0f12';
      x.lineWidth = 4;
      x.strokeText(name, X(at[0]), Y(at[1]));
      x.fillStyle = ink;
      x.fillText(name, X(at[0]), Y(at[1]));
    }
    x.beginPath();
    x.arc(X(.3127), Y(.329), 5, 0, 7);
    x.strokeStyle = '#fff';
    x.lineWidth = 1.5;
    x.stroke();
  };
  const place = drawing(t('meters'), ratio, (x, w, h) => {
    if (data)
      ({wave, hist, chart})[which()](x, w, h);
  });
  return {node: place.node, wants: () => place.node.clientWidth ? {hist: 1, chart: 4, wave: byColour() ? 8 : 2}[which()] : 0, show(next) {
    const text = next.state === 'on' && next[which() === 'wave' && byColour() ? 'rgb' : which()];
    now = next;
    data = text ? bytes(text) : null;
    place.tell(next.out?.peak === undefined ? t('meters')
      : `${t('meters')}. ${figures(next).slice(0, 3).map(f => `${f.name}: ${told(f)}`).join(', ')}`);
    place.paint();
  }};
}
/** A picture to make before it is drawn at another size */
class Plate {
  constructor(width, height) {
    this.canvas = document.createElement('canvas');
    this.canvas.width = width;
    this.canvas.height = height;
    this.x = this.canvas.getContext('2d');
  }
}

// The colours that an eye sees (CIE 1931, 2 degrees), and those of the three triangles
const LOCUS = [[.1741, .005], [.144, .0297], [.1241, .0578], [.0913, .1327], [.0454, .295], [.0082, .5384], [.0139, .7502], [.0743, .8338],
  [.1547, .8059], [.2296, .7543], [.3016, .6923], [.3731, .6245], [.4441, .5547], [.5125, .4866], [.5752, .4242], [.627, .3725],
  [.6658, .334], [.7006, .2993], [.7347, .2653]];
const GAMUTS = [['BT.2020', [[.708, .292], [.17, .797], [.131, .046]], '#C6C9D0', [4, 4], [.19, .81]],
  ['P3', [[.68, .32], [.265, .69], [.15, .06]], INK.light, [], [.3, .7]], ['BT.709', [[.64, .33], [.3, .6], [.15, .06]], '#ffffff8c', [1, 4],
    [.31, .56]]];
function colour(x, y) {
  const X = x / y, Z = (1 - x - y) / y;
  const rgb = [3.2406 * X - 1.5372 - .4986 * Z, -.9689 * X + 1.8758 + .0415 * Z, .0557 * X - .204 + 1.057 * Z].map(v => Math.max(v, 0));
  const most = Math.max(...rgb, 1e-6);
  return rgb.map(v => Math.round(255 * (v / most) ** (1 / 2.2))).join();
}

/**
 * {id, name, at: [figure, unit] on the screen, was: the same in the film, where it was measured}, the first three for
 * everybody. A TV that fits the film by itself has not said what it shows: what goes to it is the film.
 */
function figures(now, all = false) {
  const {out: o, in: film} = now, unit = one => one.t === 'SDR' ? '%' : 'nits';
  const before = id => film?.[id] >= 0 && !now.tvmaps ? [some(film[id]), unit(film)] : null;
  const pair = (id, name) => ({id, name: t(name), at: [some(o[id]), unit(o)], was: before(id)});
  const share = (id, name) => !now.tvmaps && {id, name: t(name), at: now.pending ? ['…', ''] : [num(o[id] ?? 0, 1), '%']};
  const some3 = [pair('peak', 'stat.peak'), pair('avg', 'stat.avg'), share('high', 'stat.limit'), o.lost !== undefined && share('lost', 'stat.lost')];
  return [...some3, ...all ? [pair('p99', 'stat.p99'), share('low', 'stat.low'), {name: t('stat.late'), at: [num(now.lost || 0), '']},
    {name: t('stat.cost'), at: [num(now.gpu || 0, 2), 'ms']}, {name: t('stat.signal'), at: [o.t, '']}, {name: t('stat.colours'), at: [o.c, '']}] : []]
    .filter(Boolean);
}
const told = f => [f.was && `${f.was.join(' ')} → `, f.at.join(' ')].filter(Boolean).join('').trim();
/** all(): whether every figure is shown; view: the small picture, over which the ones of a limit show where they are */
export function stats(all, view) {
  const node = el('dl', {class: 'stats num'}), says = el('p', {class: 'cap', role: 'status', hidden: true});
  const whole = el('div', {class: 'figures'}, node, says);
  let now = null;
  const words = () => {
    const which = view?.marked(), on = now?.state === 'on', where = on && which && !now.tvmaps && !now.pending;
    const text = !on || !view || !(which || now.tvmaps) ? '' : now.tvmaps ? t('limit.tv') : now.pending ? t('limit.bars')
      : which === 'low' ? t('limit.low') : t('limit.high') + (now.out?.lost > 0 ? ` ${t('limit.lost')}` : '');
    hide(says, !text);
    set(says, {text});
    set(says, {class: where ? `cap ${which}` : 'cap'});
    for (const one of node.querySelectorAll('button'))
      set(one, {'aria-pressed': String(one.dataset.id === which)});
  };
  const press = id => {
    view.mark(view.marked() === id ? null : id);
    words();
  };
  const figure = f => {
    // (which is which goes before each one, for who listens)
    const inside = [f.was && el('span', {class: 'sr', text: `${t('light.film')}:`}), el('span', {class: 'was'}), ' ',
      el('span', {class: 'to', 'aria-hidden': 'true', text: '→'}), ' ', f.was && el('span', {class: 'sr', text: `${t('light.shown')}:`}),
      el('span', {class: 'at-now'}), ' ', el('small')].filter(Boolean);
    const goes = view && ['high', 'low'].includes(f.id);
    return el('div', {class: f.was ? 'goes' : null}, el('dt', {text: f.name}), el('dd', {}, ...goes ? [el('button', {type: 'button', class: 'at',
      'data-id': f.id, 'aria-pressed': 'false', on: {click: () => press(f.id)}}, ...inside, el('span', {class: 'sr', text: t('limit.where')}))]
      : inside));
  };
  return {node: whole, show(next) {
    now = next;
    const list = now.state === 'on' && now.out?.peak !== undefined ? figures(now, all()) : [];
    // (a limit that is not known now is not left on over the picture)
    if (now.state === 'on' && now.tvmaps && view?.marked())
      view.mark(null);
    fill(node, list.map(f => [f.name, !!f.was, f.was?.[1] === f.at[1]]), () => list.map(figure));
    list.forEach((f, i) => {
      const [was, to, at, unit] = [...node.children[i].querySelectorAll('.was, .to, .at-now, small')];
      hide(was, !f.was);
      hide(to, !f.was);
      set(was, {text: f.was ? f.was[1] === f.at[1] ? f.was[0] : f.was.join(' ') : ''});
      set(at, {text: f.at[0]});
      set(unit, {text: f.at[1]});
    });
    words();
  }};
}

const BEFORE = 60, AFTER = 12; // at its left, for the lights, and at its right
/** The light of the film from its start to its end, as far as somebody saw it; and the pictures that came late */
export function past(ratio, seek) {
  const seen = new Map(), says = el('p', {class: 'small num past-says'});
  let film = '', length = 0, hover = null, whole = false;
  const at = s => seen.get(s) || seen.get(s - 1) || seen.get(s + 1);
  const text = () => {
    const s = hover ?? Math.floor(position() / 1000), here = at(s);
    set(says, {text: !length ? '' : here && here[1] >= 0 ? t('past.at', {time: hms(s * 1000), peak: some(here[1]), avg: some(here[2])})
      : `${hms(s * 1000)} · ${t('past.unseen')}`});
  };
  const graph = drawing(t('past'), ratio, (x, w, h) => {
    if (!length)
      return;
    const b = {l: BEFORE, r: w - AFTER, t: 14, b: h - 14}, X = s => b.l + s / length * (b.r - b.l);
    const Y = v => b.b - (pq(v) / pq(4000)) ** 1.7 * (b.b - b.t);
    x.textAlign = 'right';
    x.fillStyle = INK.ash;
    for (const n of h < 110 ? [100, 1000] : [10, 100, 1000]) {
      line(x, [[b.l, Y(n)], [b.r, Y(n)]], INK.grid, 1);
      x.fillText(some(n), b.l - 8, Y(n) + 5);
    }
    for (const [start] of state.marks || [])
      line(x, [[X(start), b.t], [X(start), b.b]], '#ffffff22', 1);
    line(x, [[b.l, b.b], [b.r, b.b]], '#ffffff24', 2);
    // (each light in its place, and what the film has over what the screen shows of it, behind)
    const all = [...seen.values()].sort((a, c) => a[0] - c[0]);
    for (const [which, ink] of [[3, '#8E99AD'], [1, '#F7F6F2'], [2, INK.light]])
      for (const [from, tops] of along(all, which, length, Math.round(b.r - b.l))) {
        x.beginPath();
        x.moveTo(b.l + from, b.b);
        tops.forEach((light, i) => x.lineTo(b.l + from + i, Y(light)));
        x.lineTo(b.l + from + tops.length - 1, b.b);
        x.fillStyle = ink;
        x.fill();
      }
    x.fillStyle = INK.light;
    for (const one of all)
      if (one[5] > 0)
        x.fillRect(X(one[0]) - 1.5, b.b + 4, 3, 6);
    const here = X(position() / 1000);
    line(x, [[here, b.t - 4], [here, b.b]], INK.light, 2);
    if (hover !== null)
      line(x, [[X(hover), b.t], [X(hover), b.b]], '#ffffffa0', 1);
  });
  const when = e => {
    const r = graph.node.getBoundingClientRect();
    return Math.round(clamp((e.clientX - r.left - BEFORE) / (r.width - BEFORE - AFTER), 0, 1) * length);
  };
  graph.node.addEventListener('pointermove', e => {
    if (e.pointerType !== 'mouse' || !length)
      return;
    hover = when(e);
    text();
    graph.paint();
  });
  graph.node.addEventListener('pointerleave', () => {
    hover = null;
    text();
  });
  if (seek)
    graph.node.addEventListener('click', e => length && seek(when(e)));
  every(2000, graph.node, async () => {
    if (!graph.node.clientWidth)
      return;
    // (another film: nothing of the one before is of it)
    const mine = `${state.now?.title} ${state.now?.d}`;
    if (mine !== film) {
      film = mine;
      seen.clear();
      whole = false;
    }
    if (state.now?.s === 'none') {
      length = 0;
      text();
      graph.paint();
      return;
    }
    const came = await pull('past', whole ? Math.max(0, Math.floor(position() / 1000) - 20) : 0);
    if (came?.p && mine === film) {
      whole = true;
      length = came.d;
      for (const one of came.p)
        seen.set(one[0], one);
    }
    text();
    graph.paint();
  });
  return {node: graph.node, says, late: () => [...seen.values()].reduce((n, s) => n + s[5], 0)};
}

/** The drawings in a window of their own, for another screen: the same connection and the same figures */
export function apart(title, draw) {
  const other = open('', 'hades-meters', 'popup,width=1180,height=720');
  if (!other)
    return null;
  const doc = other.document;
  doc.title = title;
  doc.documentElement.lang = document.documentElement.lang;
  doc.head.replaceChildren(set(doc.createElement('link'), {rel: 'stylesheet', href: new URL('/page.css', location.href).href}));
  const node = draw();
  doc.body.className = 'apart';
  doc.body.replaceChildren(node);
  addEventListener('pagehide', () => other.close(), {once: true});
  return other;
}
