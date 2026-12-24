// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What the picture has in it, measured by Hades as it leaves for the screen (WebPicture.cpp): the picture itself, small,
// and its figures drawn here. Nothing is asked for while nobody looks, and the player stops measuring by itself then.
import {el, set, fill, draw, hide} from './dom.js';
import {state, pull, position} from './link.js';
import {clamp, num, some, drawing, line, bytes, every, INK} from './kit.js';
import {hms} from './now.js';
import {pq, nits, lightOf} from './shape.js';
import {t, has} from './text.js';

// (a PC short of time with this film: what is measured gives way to it)
const why = now => t({none: 'screen.none', nogl: 'screen.nogl', plane: 'screen.plane', stop: 'screen.stop'}[now?.late ? 'stop' : now?.state] ||
  'screen.wait');

/**
 * The figures, asked for once for all the drawings of a page. Each one is {wants(): which graphs it needs, as in
 * Orders.h; show(now): draws them}. now.state: 'on', or why there is nothing.
 */
export function analyser(node) {
  const views = [];
  let g = 0, asked = 0, now = null, frozen = false;
  every(480, node, async () => {
    const wants = views.reduce((all, v) => all | (v.wants?.() || 0), 0);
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
    // (other graphs of the same picture: it is asked for as if there was none)
    const came = await pull('meters', (wants === asked ? g : 0) * 16 | wants);
    if (frozen)
      return;
    asked = wants;
    if (came === 'nothing')
      now = none;
    else if (came?.state) {
      g = came.g;
      now = came;
    } else if (!came?.g)
      return;
    for (const view of views)
      view.show(now);
  });
  return {
    add(...some) {
      views.push(...some);
      if (now)
        some.forEach(v => v.show(now));
    },
    freeze(on) {
      frozen = on;
    },
    frozen: () => frozen, now: () => now,
    again: () => now && views.forEach(v => v.show(now)),
  };
}

/**
 * The picture of the TV, small: twice a second at most. cut: with what it was before, up to a line that is moved; spot:
 * somebody can point at a place of it, and spot() is given the light that the screen has there with each picture
 */
export function screen({cut = false, meters, spot = null}) {
  const canvas = el('canvas', {width: 480, height: 201, role: 'img', 'aria-label': t('screen')});
  const word = el('p', {class: 'why', role: 'status'}), left = el('span', {class: 'tag a'}),
    right = el('span', {class: 'tag b', text: t('screen.now')});
  const handle = el('div', {class: 'cut', role: 'slider', tabindex: 0, 'aria-label': t('screen.cut'), 'aria-valuemin': 0,
    'aria-valuemax': 100, hidden: true});
  const ring = el('div', {class: 'spot', role: 'button', tabindex: 0, 'aria-label': t('spot'), hidden: true});
  const node = el('div', {class: 'screen', dir: 'ltr'}, canvas, word, left, right, spot && ring, handle);
  let there = null;
  let at = .5, number = 0, now = null, was = null, wasNumber = 0, quiet = 0;
  const tried = () => cut && !state.pic?.held && Object.keys(state.pic?.try || {}).length > 0;
  const paint = () => {
    if (!now)
      return;
    if (canvas.width !== now.width || canvas.height !== now.height) {
      canvas.width = now.width;
      canvas.height = now.height;
      node.style.aspectRatio = `${now.width} / ${now.height}`;
    }
    const x = canvas.getContext('2d'), split = tried() && was ? Math.round(at * now.width) : 0;
    x.drawImage(now, 0, 0);
    if (split)
      x.drawImage(was, 0, 0, split, was.height, 0, 0, split, now.height);
    hide(handle, !split);
    hide(right, !split);
    set(left, {text: split ? t('screen.before') : meters.frozen() ? t('screen.frozen') : t('screen.live')});
    handle.style.left = at * 100 + '%';
    set(handle, {'aria-valuenow': Math.round(at * 100)});
    if (there)
      look();
  };
  /** The light where somebody points: of what there is now, also under what there was before */
  const look = () => {
    const small = meters.now()?.small, side = 5;
    hide(ring, !now || !there);
    if (!there || !now || !small)
      return spot?.(null);
    const x = new Plate(side, side).x;
    x.drawImage(now, clamp(Math.round(there[0] * now.width) - 2, 0, now.width - side), clamp(Math.round(there[1] * now.height) - 2, 0,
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
  const get = async (has, before) => {
    const came = await pull('look', has * 2 + (before ? 1 : 0));
    if (!(came instanceof Uint8Array))
      return came === 'nothing' ? null : undefined;
    const n = new DataView(came.buffer, came.byteOffset).getUint32(0, true);
    return {n, image: came.length > 4 ? await createImageBitmap(new Blob([came.subarray(4)], {type: 'image/jpeg'})) : null};
  };
  every(500, node, async () => {
    if (meters.frozen())
      return;
    const none = state.now?.s === 'none';
    try {
      const one = none ? null : await get(number, false);
      if (one?.image && !meters.frozen()) {
        now?.close();
        now = one.image;
        number = one.n;
        quiet = 0;
      } else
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
    if (none || (quiet > 12 && state.now?.s === 'play'))
      now = null;
    set(node, {'data-empty': now ? null : 'yes'});
    set(word, {text: now ? '' : why(meters.now()), hidden: !!now});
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
  }};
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
/** What the scene has at each light, 256 bytes, from what the player measured of the film as it comes; or null */
export const behind = now => {
  const from = now?.state === 'on' && (now.histin || (now.out?.t === 'PQ' ? now.hist : null));
  return from ? bytes(from) : null;
};
/** What the light of the film became: measured in this scene, and the light that the scene has behind it */
export function curve(ratio) {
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
  });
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

function scale(now, lists) {
  // (up to where there is something, and to the last figure of the scale)
  const last = Math.max(...lists.map(l => l.reduce((most, v, i) => v ? i : most, 0) / l.length), 0);
  const marks = (now.marks || []).filter(m => m[0] <= Math.max(last, .78) + .01);
  return {marks, top: Math.min(1, Math.max(last, marks.at(-1)?.[0] || 1) + .025)};
}
const unit = now => now?.out?.t === 'SDR' ? '%' : 'nits';

/** The one that is chosen: wave, hist or chart */
export function graph(which, byColour, ratio) {
  let now = null, data = null;
  const wave = (x, w, h) => {
    const b = {l: 46, r: w - 12, t: 14, b: h - 14}, planes = byColour() ? 3 : 1, across = (b.r - b.l) / planes;
    const levels = new Uint8Array(64);
    for (let i = 0; i < planes * 8192; ++i)
      if (i % 2 ? data[i >> 1] & 15 : data[i >> 1] >> 4)
        levels[i % 64] = 1;
    const {marks, top} = scale(now, [levels]), Y = p => b.b - p / top * (b.b - b.t);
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
    const {marks, top} = scale(now, from ? [data, from] : [data]), X = p => b.l + p / top * (b.r - b.l), bars = w < 500 ? 64 : 128;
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
  return {node: place.node, wants: () => ({hist: 1, chart: 4, wave: byColour() ? 8 : 2})[which()], show(next) {
    const text = next.state === 'on' && next[which() === 'wave' && byColour() ? 'rgb' : which()];
    now = next;
    data = text ? bytes(text) : null;
    place.tell(next.out?.peak === undefined ? t('meters')
      : `${t('meters')}. ${figures(next).slice(0, 3).map(f => `${f[2]}: ${f[0]} ${f[1]}`).join(', ')}`);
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

/** [figure, unit, what it is], the first three for everybody */
function figures(now, all = false) {
  const o = now.out, u = unit(now);
  const some3 = [[some(o.peak), u, t('stat.peak')], [some(o.avg), u, t('stat.avg')], [some(o.high ?? 0), '%', t('stat.limit')]];
  return !all ? some3 : [...some3, [some(o.p99), u, t('stat.p99')], [some(o.low ?? 0), '%', t('stat.low')], [num(now.lost || 0), '', t('stat.late')],
    [num(now.gpu || 0, 2), 'ms', t('stat.cost')], [o.t, '', t('stat.signal')], [o.c, '', t('stat.colours')]];
}
export function stats(all) {
  const node = el('dl', {class: 'stats num'});
  return {node, show(now) {
    const list = now.state === 'on' && now.out?.peak !== undefined ? figures(now, all()) : [];
    fill(node, list.map(f => f[2]), () => list.map(f => el('div', {}, el('dt', {text: f[2]}), el('dd', {}, el('span'), ' ', el('small')))));
    list.forEach(([figure, u], i) => {
      const [, dd] = node.children[i].children;
      set(dd.firstChild, {text: figure});
      set(dd.lastChild, {text: u});
    });
  }};
}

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
    const b = {l: 10, r: w - 10, t: 10, b: h - 12}, X = s => b.l + s / length * (b.r - b.l);
    const Y = v => b.b - (pq(v) / pq(4000)) ** 1.7 * (b.b - b.t);
    for (const [start] of state.marks || [])
      line(x, [[X(start), b.t], [X(start), b.b]], '#ffffff22', 1);
    line(x, [[b.l, b.b], [b.r, b.b]], '#ffffff24', 2);
    const columns = new Map();
    for (const [s, peak, avg, , , late] of seen.values()) {
      const c = Math.floor(X(s)), one = columns.get(c) || [0, 0, 0];
      columns.set(c, [Math.max(one[0], peak), Math.max(one[1], avg), one[2] + late]);
    }
    const thick = Math.max(1, (b.r - b.l) / length);
    for (const [c, [peak, avg, late]] of columns) {
      x.fillStyle = '#F7F6F2b8';
      x.fillRect(c, Y(peak), thick, b.b - Y(peak));
      x.fillStyle = INK.light;
      x.fillRect(c, Y(avg), thick, b.b - Y(avg));
      if (late > 0)
        x.fillRect(c - 1, b.b + 4, 3, 6);
    }
    const here = X(position() / 1000);
    line(x, [[here, b.t - 4], [here, b.b]], INK.light, 2);
    if (hover !== null)
      line(x, [[X(hover), b.t], [X(hover), b.b]], '#ffffffa0', 1);
  });
  const when = e => {
    const r = graph.node.getBoundingClientRect();
    return Math.round(clamp((e.clientX - r.left - 10) / (r.width - 20), 0, 1) * length);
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
  const other = open('', 'hades-meters', 'popup,width=760,height=520');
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
