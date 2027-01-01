// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What the picture has in it, measured by Hades as it leaves for the screen (WebPicture.cpp): the picture itself, small,
// and its figures drawn here. Nothing is asked for while nobody looks, and the player stops measuring by itself then.
import {el, set, fill, hide, button} from './dom.js';
import {state, pull, position, picture, watch} from './link.js';
import {look, again, inSight, sizeFor, measuredFilm} from './live.js';
import {act} from './act.js';
import {clamp, num, some, cap, drawing, reads, rounded, line, every, kept, keep, INK} from './kit.js';
import {hms, plays} from './now.js';
import {pq, nits, lightOf} from './shape.js';
import {along, columns, lights, Reach} from './measured.js';
import {t, has} from './text.js';

// (a PC short of time with this film: what is measured gives way to it, until it is paused)
const why = (now, rests) => ({none: 'screen.none', nogl: 'screen.nogl', plane: 'screen.plane', stop: 'screen.stop'})[
  now?.late ? 'stop' : now?.state] || (rests ? 'screen.stop' : 'screen.wait');

const LOOK_MS = 250; // how often it is seen what is in sight
export const READ_MS = 250, SAY_MS = 500; // figures, and sentences, that change faster than this cannot be read
/**
 * What is seen of the analyser in a page: each of its views is {show(now): draws it}, and
 *   wants(): null, it is out of sight; the graphs that it needs, as in LiveAsk of the player (Orders.h); or, the picture,
 *            {size, before, limits}. With no wants() it is only told what there is for the others
 *   whole(): the same of the picture, wherever it is, for when it stops there
 *   every: for what is read: how often it changes at most, in ms
 *   picture(told): what there is of it, for the one that shows it
 * now.state: 'on', or why there is nothing; now.reach: how far up the drawings go (Reach).
 */
export function analyser(node) {
  const views = [];
  let reach = new Reach();
  let now = null, frozen = false, still = false, looked = -1e9, wants = null, later = 0;
  let other = null; // the reading that what there is now is compared with
  reach.fixed = kept('meters.fixed', false);
  const show = one => {
    one.of = now;
    one.at = performance.now();
    one.view.show(now);
  };
  /** What is read, once its time has come */
  const say = () => {
    clearTimeout(later);
    later = 0;
    let next = 1e9;
    for (const one of views) {
      if (!one.view.every || one.of === now || !one.seen)
        continue;
      const left = one.at + one.view.every - performance.now();
      if (left <= 0)
        show(one);
      else
        next = Math.min(next, left);
    }
    if (next < 1e9)
      later = setTimeout(say, next);
  };
  const see = () => {
    looked = performance.now();
    const all = {graphs: 0, size: 0, before: false, limits: false};
    let any = false;
    for (const one of views) {
      const want = one.view.wants ? one.view.wants() : 0, was = one.seen;
      one.seen = want !== null;
      if (!one.view.wants || !one.seen)
        continue;
      any = true;
      if (typeof want === 'number')
        all.graphs |= want;
      else
        Object.assign(all, {size: Math.max(all.size, want.size), before: all.before || want.before, limits: all.limits || want.limits});
      if (!was && now && one.of !== now)
        show(one);
    }
    return any ? all : null;
  };
  const alone = () => {
    if (!other)
      return;
    other = null;
    for (const one of views)
      one.view.compares?.(false);
    if (now)
      delete now.than;
  };
  const none = () => {
    if (other && other.film !== measuredFilm())
      alone();
    if (frozen && now?.state === 'on')
      still = false;
    if (frozen || now?.state === 'none')
      return;
    now = {state: 'none'};
    reach = Object.assign(new Reach(), {fixed: reach.fixed});
    views.forEach(show);
  };
  const changed = () => {
    if (now && now.film !== measuredFilm())
      none();
  };
  look({
    node,
    wants() {
      if (frozen && !still)
        return null;
      changed();
      if (performance.now() - looked >= LOOK_MS)
        wants = see();
      // (what it stops at is all there is of that picture: any of the drawings may be looked at then)
      const all = wants && still ? Object.assign({}, ...views.map(one => one.view.whole?.())) : {};
      return wants && {...wants, ...all, ...still ? {graphs: wants.graphs | 15, limits: true} : {}, still, anew: !now || now.state === 'none'};
    },
    take(told) {
      if (frozen && !still)
        return;
      const all = still; // (all of them are of the picture that it stops at, also those that somebody looks at later)
      if (told.state) {
        still = false;
        const film = measuredFilm();
        if (now && now.film !== film)
          none();
        now = {...told, film};
        if (now.state === 'on') {
          // Redrawing a held measurement must not pick up a later playback route.
          now.direct = !now.in && !now.tvmaps && state.pic?.route === 'asis';
          now.reach = reach.see(now, performance.now());
          if (other)
            now.than = other;
        }
        for (const {view, seen} of views)
          if ((seen || all) && told.image)
            view.picture?.(told);
      } else if (told.last && now?.film && now.film === measuredFilm())
        now = {...now, last: told.last}; // (the light of the last pictures, that goes on while the analyser rests)
      else
        return;
      for (const one of views)
        if (all || one.seen && !one.view.every)
          show(one);
      say();
    },
    none,
  });
  const anew = () => {
    looked = -1e9;
    again();
  };
  return {
    add(...some) {
      for (const view of some) {
        const one = {view, seen: true, of: null, at: -1e9};
        views.push(one);
        if (now)
          show(one);
      }
      anew();
    },
    /** Stops at the picture that there is, with all that was measured in it; or goes on */
    freeze(on) {
      frozen = still = on;
      if (!on)
        changed();
      anew();
    },
    /** What it stopped at stays, beside what comes from now on; or not any more */
    compare(on) {
      alone();
      if (on && this.whole()) {
        const {than, ...reading} = now;
        other = {...reading, time: position()};
        for (const one of views)
          one.view.compares?.(true);
        frozen = still = false;
      } else if (now)
        views.forEach(show);
      changed();
      anew();
    },
    other: () => other,
    /** All that was measured in the picture that it stopped at is here: then it can be compared */
    whole: () => frozen && !still && now?.state === 'on',
    /** Always up to 10000 nits, to compare one scene with another */
    fix(on) {
      keep('meters.fixed', reach.fixed = on);
      if (now?.state !== 'on')
        return;
      now = {...now, reach: reach.see(now, performance.now())};
      views.forEach(show);
    },
    fixed: () => reach.fixed,
    frozen: () => frozen, now: () => now,
    /** Something else is looked at, or in another way */
    again() {
      if (now)
        views.forEach(show);
      anew();
    },
  };
}

const REST_MS = 6000; // with nothing new of a film that goes on: the analyser rests
const COLUMNS = 128, ROWS = 72; // the cells of where it is at its limit (HadesScopes.h)
/**
 * The picture of the TV, small, as it goes. cut: with what it was before, up to a line that is moved; spot: somebody can
 * point at a place of it, and spot() is given the light that the screen has there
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
  let there = null, marked = null, cells = null, at = .5, now = null, was = null, held = null, since = 0, last = null, looked = 0;
  const x = canvas.getContext('2d'), plate = spot && new Plate(1, 1, {willReadFrequently: true});
  const tried = () => cut && !state.pic?.held && Object.keys(state.pic?.try || {}).length > 0;
  const paint = () => {
    if (!now)
      return;
    const {width, height} = now.image;
    if (canvas.width !== width || canvas.height !== height) {
      // (the same picture in another size is as high, but for what a row of it is)
      if (Math.abs(width / height - canvas.width / canvas.height) > .02 || !node.style.aspectRatio) {
        node.style.aspectRatio = `${width} / ${height}`;
        node.style.setProperty('--wide', width / height);
      }
      canvas.width = width;
      canvas.height = height;
    }
    const before = held || tried() && was, split = before ? Math.round(at * width) : 0;
    x.drawImage(now.image, 0, 0);
    if (split)
      x.drawImage(before.image, 0, 0, at * before.image.width, before.image.height, 0, 0, split, height);
    hide(handle, !split);
    hide(right, !split);
    set(left, {text: held ? hms(meters.other()?.time || 0) : split ? t('screen.before') : meters.frozen() ? t('screen.frozen') : t('screen.live')});
    if (split) {
      handle.style.left = at * 100 + '%';
      set(handle, {'aria-valuenow': Math.round(at * 100)});
    }
    hide(over, !marked || !cells);
    if (marked && cells)
      hatch(over, node, cells, marked, split ? at : 0);
    if (there && performance.now() - looked > READ_MS)
      look();
  };
  /** The light where somebody points: of what there is now, also under what there was before */
  const look = () => {
    looked = performance.now();
    // (as much of the picture as a finger points at, whatever the size it came in)
    const small = meters.now()?.small, half = Math.max(2, Math.round((now?.image.width || 480) / 240)), side = 2 * half + 1;
    hide(ring, !now || !there);
    if (!there || !now || !small)
      return spot?.(null);
    const {image} = now;
    if (plate.canvas.width !== side)
      plate.canvas.width = plate.canvas.height = side;
    plate.x.drawImage(image, clamp(Math.round(there[0] * image.width) - half, 0, image.width - side), clamp(Math.round(there[1] * image.height)
      - half, 0, image.height - side), side, side, 0, 0, side, side);
    const all = plate.x.getImageData(0, 0, side, side).data;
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
  /** The size to ask for: the least that is as large as it is shown; a phone in the hand has enough with the first */
  const size = () => {
    const win = node.ownerDocument.defaultView || window;
    return sizeFor(win.innerWidth < 600 ? 0 : node.clientWidth * (win.devicePixelRatio || 1));
  };
  const drop = () => {
    now?.drop();
    was?.drop();
    now = was = cells = null;
  };
  const shows = () => {}; // (the cover came: it is there the next time round)
  meters.add({
    wants: () => inSight(node) ? {size: size(), before: tried(), limits: !!marked} : null,
    whole: () => ({size: size(), before: tried()}),
    compares(on) {
      held?.drop();
      held = on && now ? now.keep() : null;
      if (now)
        paint();
    },
    picture(told) {
      const first = !now;
      drop();
      now = told.image.keep();
      was = told.was?.keep() || null;
      cells = told.cells || null;
      last = meters.now().film;
      since = performance.now();
      if (first)
        tell();
      paint();
    },
    show(next) {
      if (now && next.state === 'none')
        tell();
    },
  });
  /** What there is to say instead of the picture, or that there is one */
  const tell = () => {
    const none = state.now?.s === 'none', goes = state.now?.s === 'play', rests = goes && performance.now() - since > REST_MS;
    const reason = why(meters.now(), rests && since), on = plays();
    const same = last === measuredFilm();
    if (now && !meters.frozen() && (none || !same || rests))
      drop();
    const url = !now && on && !same ? picture(shows) : null;
    set(node, {'data-empty': now ? null : 'yes', 'data-still': now || !on ? null : same ? 'last' : url ? 'cover' : null});
    set(still, {src: url, hidden: !url});
    set(word, {text: now ? '' : t(reason)});
    hide(word.parentNode, now);
    hide(halt, !goes || reason !== 'screen.stop');
    hide(left, !now);
    if (!now) {
      [right, handle, ring, over].forEach(one => hide(one, true));
      spot?.(null);
    }
  };
  every(500, node, tell);
  return {node, paint, there: () => !!there, point(to = [.5, .5]) {
    point(to);
    if (to)
      ring.focus({preventScroll: true});
  }, marked: () => marked, mark(which) {
    marked = which;
    if (now)
      paint();
    if (which && !cells)
      meters.again(); // (the same picture again, with them)
  }};
}

/**
 * Where the picture is at its limit (which: 'high', 'low'), over it: lines across those places, that let the picture be
 * seen, with an edge. Dark under light, so that they show on any picture; and the two ways lean each to its side, for who
 * does not tell the colours apart. from: the part of its width before which nothing is drawn.
 */
function hatch(canvas, node, {rows, of}, which, from) {
  const r = Math.min(3, devicePixelRatio || 1), w = node.clientWidth, h = node.clientHeight, x = canvas.getContext('2d');
  const [wide, high] = [Math.round(w * r), Math.round(h * r)];
  if (canvas.width !== wide || canvas.height !== high) {
    canvas.width = wide;
    canvas.height = high;
  }
  x.setTransform(r, 0, 0, r, 0, 0);
  x.clearRect(0, 0, w, h);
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
  const ink = which === 'low' ? '#B9C6DC' : INK.mark;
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

const TICKS = [.01, .1, 1, 10, 100, 1000, 4000, 10000];
const label = n => n < .1 ? num(n, 2) : some(n);
/** The least light, and the most, of a drawing that somebody has a closer look at, by the black: that of the film and of the screen */
export const NEAR = {least: .005, inMost: 10, outMost: 10};
/** ... and what goes on the drawing for it: {on(): whether it is so} */
export function nearer(graph) {
  let on = false;
  const node = button({name: t('curve.near'), icon: 'search', bare: true, class: 'round near', 'aria-pressed': 'false', run: () => {
    on = !on;
    set(node, {'aria-pressed': String(on), class: on ? 'round near on' : 'round near'});
    graph.paint();
  }});
  graph.node.append(node);
  return {on: () => on};
}
/**
 * Light from the film along the bottom, output light up the left side, both as the eye tells them
 * apart, and behind, how much of the scene is at each light (histogram: 256 bytes). least, inMost, outMost: what is in
 * sight, in nits. The editor uses its own target, which can differ from the advertised HDR peak.
 * {b: its box, X, Y: where a light is, and nitsX, nitsY the other way}
 */
export function plane(x, w, h, {least = .05, inMost, outMost, limit = 0, declared = false, histogram = null, left = ''}) {
  const b = {l: 48, r: w - 22, t: 16, b: h - 44}, lo = pq(least), last = pq(inMost), top = pq(outMost);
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
  for (const n of TICKS.filter(n => n > least * 1.5 && n <= inMost)) {
    line(x, [[X(n), b.t], [X(n), b.b]], INK.grid, 1);
    const wide = x.measureText(label(n)).width / 2, at = clamp(X(n), b.l, Math.min(b.r, w - wide - 9));
    // (where two would be one over the other, the second is left out)
    if (at - wide >= free) {
      x.fillText(label(n), at, b.b + 19);
      free = at + wide + 5;
    }
  }
  x.fillText(t('curve.film'), (b.l + b.r) / 2, h - 7, w - 16);
  x.textAlign = 'right';
  const from = inMost > 10 ? Math.min(1, least * 20) : least * 1.5;
  for (const n of TICKS.filter(n => n >= from && n <= outMost && Math.abs(Y(n) - Y(limit || 1e9)) > 16)) {
    line(x, [[b.l, Y(n)], [b.r, Y(n)]], INK.grid, 1);
    x.fillText(label(n), b.l - 8, Y(n) + 5);
  }
  if (limit && Y(limit) > b.t) {
    line(x, [[b.l, Y(limit)], [b.r, Y(limit)]], '#FFDEB380', 1, [3, 5]);
    x.fillStyle = INK.mark;
    x.fillText(label(limit), b.l - 8, Y(limit) + 5);
    x.textAlign = 'left';
    x.fillText(t(declared ? 'curve.limit' : 'curve.target'), b.l + 8, Y(limit) - 7, b.r - b.l - 12);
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
  return from ? columns(from, one, 256, nits) : null;
};
/** Only compare a measured PQ output against the peak advertised in HDR static metadata. */
export const hdrReference = now => now?.state === 'on' && !now.tvmaps && now.out?.t === 'PQ' &&
  Number.isFinite(now.out.peak) && Number.isFinite(now.limit) && now.limit > 0 ? now.limit : 0;

/** Film and output light, where known. */
export const both = (film, shown) => [[film, 'light.film'], [shown, 'light.shown']].filter(([n]) => n >= 0)
  .map(([n, name], i, all) => `${t(name)}: ${n < .1 ? num(n, 3) : some(n)}${i === all.length - 1 ? ' nits' : ''}`).join(', ');
/** What the light of the film became: measured in this scene, and the light that the scene has behind it */
export function curve(ratio, grows) {
  let now = null, points = null, histogram = null, place = null, near = null;
  const graph = drawing(t('curve'), ratio, (x, w, h) => {
    const sdr = now?.out?.t === 'SDR', limit = hdrReference(now), black = near?.on();
    const inMost = black ? NEAR.inMost : Math.max(1000, now?.in?.peak || 0, points?.at(-1)?.[0] || 0);
    const outMost = black ? NEAR.outMost : Math.max(sdr ? 100 : limit ? limit * 1.3 : 1000, ...(points || []).map(p => p[1]));
    const least = black ? NEAR.least : .05, lo = pq(least);
    place = plane(x, w, h, {least, inMost, outMost, limit, declared: true, histogram});
    const {b, X, Y} = place;
    // (as it came, for whoever wants to know what changes; what it became is not drawn until it is measured)
    const as = Array.from({length: 41}, (_, i) => nits(lo + (pq(inMost) - lo) * i / 40)).filter(n => n <= outMost);
    const direct = !points && now?.direct;
    line(x, as.map(n => [X(n), Y(n)]), direct ? INK.paper : '#ffffff55', direct ? 2.5 : 1.5, direct ? [] : [2, 5]);
    if (!points)
      return;
    x.save();
    x.beginPath();
    x.rect(b.l, b.t - 2, b.r - b.l, b.b - b.t + 4);
    x.clip();
    line(x, points.map(p => [X(p[0]), clamp(Y(p[1]), b.t, b.b)]), INK.paper, 2.5);
    x.restore();
  }, grows);
  near = nearer(graph);
  /** Output light between measured points, or the confirmed direct path. */
  const shown = light => {
    if (!points)
      return now.direct ? light : -1;
    const i = points.findIndex(p => p[0] >= light), at = pq(light);
    if (i < 1)
      return i === 0 && light === points[0][0] ? points[0][1] : -1;
    const [a, c] = [points[i - 1], points[i]].map(p => p.map(pq));
    return nits(a[1] + (c[1] - a[1]) * (at - a[0]) / ((c[0] - a[0]) || 1));
  };
  reads(graph, x => {
    if (!place || !now || !(points || now.direct || now.tvmaps || Number.isFinite(now.in?.peak)) || x < place.b.l || x > place.b.r)
      return null;
    const light = place.nitsX(x);
    return {x, bounds: place.b, text: both(light, shown(light))};
  });
  return {node: graph.node, wants: () => inSight(graph.node) ? 1 : null, show(next) {
    const on = next.state === 'on' && Number.isFinite(next.out?.peak);
    now = on ? next : null;
    points = on && !next.tvmaps && next.curve?.length > 1 ? next.curve : null;
    histogram = behind(now);
    graph.paint();
  }};
}
/** The same in words, under it */
export const curveWords = now => now?.state !== 'on' || !Number.isFinite(now.out?.peak) ? ''
  : now.tvmaps ? t('curve.tv') : now.curve?.length > 1 ? t('curve.scene')
    : now.direct ? t('curve.same') : t('curve.missing');

/** The marks of the scale that are in sight, and how far up it goes: as all the drawings (Reach) */
function scale(now) {
  const top = now.reach && now.out?.t !== 'SDR' ? lights(now.out).at(now.reach) : 1;
  return {marks: (now.marks || []).filter(m => m[0] <= top + .01), top: Math.min(1, top + .02)};
}
/** The one that is chosen: wave, hist or chart */
export function graph(which, byColour, ratio) {
  let now = null, data = null, place = null, plate = null, cells = null;
  const wave = (x, w, h) => {
    const b = {l: 60, r: w - 12, t: 14, b: h - 14}, planes = byColour() ? 3 : 1, across = (b.r - b.l) / planes;
    const {marks, top} = scale(now), Y = p => b.b - p / top * (b.b - b.t);
    axis(x, b, marks, Y);
    place = {b, light: (_, y) => (b.b - y) / (b.b - b.t) * top};
    if (plate?.canvas.width !== planes * 128) {
      plate = new Plate(planes * 128, 64);
      plate.data = plate.x.createImageData(planes * 128, 64);
      plate.dots = new Uint32Array(plate.data.data.buffer);
    }
    const picture = plate, tint = planes === 1 ? [0xF2F6F7] : [0x6876FF, 0x8EE87A, 0xFFA878];
    for (let plane = 0, i = 0; plane < planes; ++plane)
      for (let c = 0; c < 128; ++c)
        for (let l = 0; l < 64; ++l, ++i) {
          const v = i % 2 ? data[i >> 1] & 15 : data[i >> 1] >> 4;
          picture.dots[(63 - l) * planes * 128 + plane * 128 + c] = (v * 17 << 24 | tint[plane]) >>> 0;
        }
    picture.x.putImageData(picture.data, 0, 0);
    x.save();
    x.beginPath();
    x.rect(b.l, b.t, b.r - b.l, b.b - b.t);
    x.clip();
    for (let plane = 0; plane < planes; ++plane)
      x.drawImage(picture.canvas, plane * 128, 0, 128, 64, b.l + plane * across + (plane ? 4 : 0), Y(1), across - (plane ? 4 : 0), Y(0) - Y(1));
    // (the other reading: the edge of each column, from its darkest to its brightest)
    const than = same() && now.than[planes === 3 ? 'rgb' : 'wave'];
    if (than)
      edges(x, than, planes, (plane, c) => b.l + plane * across + (plane ? 4 : 0) + c / 128 * (across - (plane ? 4 : 0)), l => Y(l / 64));
    x.restore();
    limit(x, b, Y);
  };
  /** Whether the other reading can be drawn over this one: of the same signal */
  const same = () => now.than?.state === 'on' && now.than.out?.t === now.out?.t;
  const edges = (x, cells, planes, X, Y) => {
    for (let plane = 0; plane < planes; ++plane) {
      const low = [], high = [];
      for (let c = 0; c < 128; ++c) {
        const lit = [];
        for (let l = 0; l < 64; ++l) {
          const i = (plane * 128 + c) * 64 + l;
          if ((i % 2 ? cells[i >> 1] & 15 : cells[i >> 1] >> 4) > 0)
            lit.push(l);
        }
        if (lit.length) {
          low.push([X(plane, c + .5), Y(lit[0])]);
          high.push([X(plane, c + .5), Y(lit.at(-1) + 1)]);
        }
      }
      line(x, high, INK.other, 1.6);
      line(x, low, INK.other, 1);
    }
  };
  const axis = (x, b, marks, Y) => {
    x.textAlign = 'right';
    x.fillStyle = INK.ash;
    for (const [p, text] of marks) {
      line(x, [[b.l, Y(p)], [b.r, Y(p)]], INK.grid, 1);
      x.fillText(num(+text), b.l - 8, Y(p) + 5);
    }
  };
  const limit = (x, b, Y) => hdrReference(now) && now.top > 0 && Y(now.top) > b.t &&
    line(x, [[b.l, Y(now.top)], [b.r, Y(now.top)]], '#FFDEB3a0', 1, [3, 5]);
  const hist = (x, w, h) => {
    const b = {l: 16, r: w - 16, t: 14, b: h - 32}, from = now.histin && now.in?.t === now.out?.t ? now.histin : null;
    const {marks, top} = scale(now), X = p => b.l + p / top * (b.r - b.l), bars = w < 500 ? 64 : 128;
    place = {b, light: at => (at - b.l) / (b.r - b.l) * top};
    x.textAlign = 'center';
    x.fillStyle = INK.ash;
    for (const [p, text] of marks) {
      line(x, [[X(p), b.t], [X(p), b.b]], INK.grid, 1);
      x.fillText(num(+text), clamp(X(p), b.l + 6, b.r - 14), b.b + 20);
    }
    const most = (list, i) => {
      const first = Math.floor(i / bars * top * 256), last = Math.max(Math.floor((i + 1) / bars * top * 256), first + 1);
      let tall = 0;
      for (let k = first; k < last && k < 256; ++k)
        tall = Math.max(tall, list[k]);
      return tall;
    };
    const wide = (b.r - b.l) / bars;
    x.fillStyle = INK.paper;
    x.beginPath();
    for (let i = 0; i < bars; ++i) {
      const tall = most(data, i) / 255 * (b.b - b.t);
      if (tall > .5)
        rounded(x, b.l + i * wide + .5, b.b - tall, Math.max(1, wide - 1), tall, TOP);
    }
    x.fill();
    if (from)
      line(x, Array.from({length: bars}, (_, i) => [b.l + (i + .5) * wide, b.b - most(from, i) / 255 * (b.b - b.t)]), INK.quiet, 1.2, [2, 3]);
    if (same() && now.than.hist)
      line(x, Array.from({length: bars}, (_, i) => [b.l + (i + .5) * wide, b.b - most(now.than.hist, i) / 255 * (b.b - b.t)]), INK.other, 1.8);
    if (hdrReference(now) && now.top > 0 && now.top < top) {
      line(x, [[X(now.top), b.t], [X(now.top), b.b]], '#FFDEB3a0', 1, [3, 5]);
      x.fillStyle = INK.mark;
      x.textAlign = X(now.top) > w / 2 ? 'right' : 'left';
      x.fillText(t('curve.limit'), X(now.top) + (X(now.top) > w / 2 ? -7 : 7), b.t + 12, w / 2);
    }
  };
  const chart = (x, w, h) => {
    const k = Math.min((w - 34) / .8, (h - 34) / .9), l = (w - .74 * k) / 2, X = v => l + v * k, Y = v => h - 16 - v * k;
    line(x, [...LOCUS, LOCUS[0]].map(p => [X(p[0]), Y(p[1])]), '#ffffff30', 1);
    // (each cell in its colour, that is always the same: worked out once)
    cells ||= Uint32Array.from({length: 4096}, (_, i) => {
      const [r, g, b] = colour((i % 64 + .5) / 64 * .8, ((i >> 6) + .5) / 64 * .9);
      return b << 16 | g << 8 | r;
    });
    if (plate?.canvas.width !== 64) {
      plate = new Plate(64, 64);
      plate.data = plate.x.createImageData(64, 64);
      plate.dots = new Uint32Array(plate.data.data.buffer);
    }
    for (let i = 0; i < 4096; ++i) {
      const v = i % 2 ? data[i >> 1] & 15 : data[i >> 1] >> 4;
      plate.dots[(63 - (i >> 6)) * 64 + i % 64] = v ? (Math.min(255, Math.round((.25 + v / 20) * 255)) << 24 | cells[i]) >>> 0 : 0;
    }
    plate.x.putImageData(plate.data, 0, 0);
    x.imageSmoothingEnabled = false;
    x.drawImage(plate.canvas, X(0), Y(.9), .8 * k, .9 * k);
    x.imageSmoothingEnabled = true;
    // (the colours that the other reading had, round them)
    if (now.than?.state === 'on' && now.than.chart) {
      const lit = i => i % 2 ? now.than.chart[i >> 1] & 15 : now.than.chart[i >> 1] >> 4;
      const has = (c, l) => c >= 0 && l >= 0 && c < 64 && l < 64 && lit(l * 64 + c) > 0;
      x.beginPath();
      for (let l = 0; l < 64; ++l)
        for (let c = 0; c < 64; ++c)
          if (has(c, l))
            for (const [dc, dl, a, d] of [[-1, 0, [0, 0], [0, 1]], [1, 0, [1, 0], [1, 1]], [0, -1, [0, 0], [1, 0]], [0, 1, [0, 1], [1, 1]]])
              if (!has(c + dc, l + dl)) {
                x.moveTo(X((c + a[0]) / 64 * .8), Y((l + a[1]) / 64 * .9));
                x.lineTo(X((c + d[0]) / 64 * .8), Y((l + d[1]) / 64 * .9));
              }
      x.strokeStyle = INK.other;
      x.lineWidth = 1.4;
      x.stroke();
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
  const graph = drawing(t('meters'), ratio, (x, w, h) => {
    if (data)
      ({wave, hist, chart})[which()](x, w, h);
  });
  if (which() !== 'chart')
    reads(graph, (x, y) => {
      const b = place?.b;
      if (!data || !b || x < b.l || x > b.r || y < b.t || y > b.b)
        return null;
      const at = clamp(place.light(x, y), 0, 1), {out: o} = now, [black = 0, white = 1] = o.scale || [];
      const text = o.t === 'SDR' ? `${num(Math.max(0, (at - black) / (white - black) * 100))} %`
        : now.tvmaps ? both(lights(o).of(at), -1) : both(-1, lights(o).of(at));
      return which() === 'wave' ? {y, bounds: b, text} : {x, bounds: b, text};
    });
  const says = () => now.out?.peak === undefined ? t('meters')
    : `${t('meters')}. ${figures(now).slice(0, 3).map(f => `${f.name}: ${told(f)}`).join(', ')}`;
  return {node: graph.node, wants: () => inSight(graph.node) ? {hist: 1, chart: 4, wave: byColour() ? 8 : 2}[which()] : null, show(next) {
    now = next;
    data = next.state === 'on' && next[which() === 'wave' && byColour() ? 'rgb' : which()] || null;
    graph.tell(says);
    graph.paint();
  }};
}
const TOP = [2, 2, 0, 0]; // the corners of a bar
/** A picture to make before it is drawn at another size */
class Plate {
  constructor(width, height, how) {
    this.canvas = document.createElement('canvas');
    this.canvas.width = width;
    this.canvas.height = height;
    this.x = this.canvas.getContext('2d', how);
  }
}

// The colours that an eye sees (CIE 1931, 2 degrees), and those of the three triangles
const LOCUS = [[.1741, .005], [.144, .0297], [.1241, .0578], [.0913, .1327], [.0454, .295], [.0082, .5384], [.0139, .7502], [.0743, .8338],
  [.1547, .8059], [.2296, .7543], [.3016, .6923], [.3731, .6245], [.4441, .5547], [.5125, .4866], [.5752, .4242], [.627, .3725],
  [.6658, .334], [.7006, .2993], [.7347, .2653]];
const GAMUTS = [['BT.2020', [[.708, .292], [.17, .797], [.131, .046]], '#C6C9D0', [4, 4], [.19, .81]],
  ['P3', [[.68, .32], [.265, .69], [.15, .06]], INK.mark, [], [.3, .7]], ['BT.709', [[.64, .33], [.3, .6], [.15, .06]], '#ffffff8c', [1, 4],
    [.31, .56]]];
function colour(x, y) {
  const X = x / y, Z = (1 - x - y) / y;
  const rgb = [3.2406 * X - 1.5372 - .4986 * Z, -.9689 * X + 1.8758 + .0415 * Z, .0557 * X - .204 + 1.057 * Z].map(v => Math.max(v, 0));
  const most = Math.max(...rgb, 1e-6);
  return rgb.map(v => Math.round(255 * (v / most) ** (1 / 2.2)));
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
  const timed = Number.isFinite(now.gpu) && now.gpu >= 0;
  const some3 = [pair('peak', 'stat.peak'), pair('avg', 'stat.avg'), share('high', 'stat.limit'), o.lost !== undefined && share('lost', 'stat.lost')];
  return [...some3, ...all ? [pair('p99', 'stat.p99'), share('low', 'stat.low'), {name: t('stat.late'), at: [num(now.lost || 0), '']},
    // Keep the same row while waiting for a GPU timer. A measured zero is valid.
    {name: t('stat.cost'), at: timed ? [num(now.gpu, 2), 'ms'] : [t('track.unknown'), ''], unavailable: !timed},
    {name: t('stat.signal'), at: [o.t, '']}, {name: t('stat.colours'), at: [o.c, '']}] : []]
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
    const goes = view && ['high', 'low'].includes(f.id), than = el('span', {class: 'than', hidden: true});
    return el('div', {class: f.was ? 'goes' : null}, el('dt', {text: f.name}), el('dd', {}, ...goes ? [el('button', {type: 'button', class: 'at',
      'data-id': f.id, 'aria-pressed': 'false', on: {click: () => press(f.id)}}, ...inside, el('span', {class: 'sr', text: t('limit.where')}))]
      : inside, than));
  };
  return {node: whole, every: READ_MS, wants: () => inSight(whole) ? 0 : null, show(next) {
    now = next;
    const list = now.state === 'on' && now.out?.peak !== undefined ? figures(now, all()) : [];
    // (a limit that is not known now is not left on over the picture)
    if (now.state === 'on' && now.tvmaps && view?.marked())
      view.mark(null);
    fill(node, list.map(f => [f.name, !!f.was, f.was?.[1] === f.at[1]]), () => list.map(figure));
    const old = list.length && now.than?.out?.peak !== undefined ? figures(now.than, all()) : [];
    list.forEach((f, i) => {
      const than = node.children[i].querySelector('.than'), then = old.find(o => o.name === f.name && o.at[1] === f.at[1]);
      set(than, {text: then ? `${hms(now.than.time)}  ${then.at.join(' ').trim()}` : '', hidden: !then});
      const [was, to, at, unit] = [...node.children[i].querySelectorAll('.was, .to, .at-now, small')];
      hide(was, !f.was);
      hide(to, !f.was);
      set(was, {text: f.was ? f.was[1] === f.at[1] ? f.was[0] : f.was.join(' ') : ''});
      set(at, {text: f.at[0], 'data-unavailable': f.unavailable});
      set(unit, {text: f.at[1]});
    });
    words();
  }};
}

const BEFORE = 60, AFTER = 12; // at its left, for the lights, and at its right
const SAID = ['#2D323D', '#434A5A']; // what the film declares, the brightest and the average: behind what is measured
/**
 * The light of the film from its start to its end, as far as somebody saw it, over the one that the film itself declares, as
 * far as it does; and what happened to it, in its place: the pictures lost, and where the film changes the shape of its picture
 */
export function past(ratio, seek) {
  const seen = new Map(), says = el('p', {class: 'small num past-says'}), more = cap('');
  let film = '', length = 0, hover = null, whole = false, said = null, marks = [], turn = 0;
  /** What there was in that second, or in the nearest one that the same dot of the drawing has */
  const at = s => {
    const near = hover === null ? 1 : Math.max(1, Math.ceil(length / (graph.node.clientWidth || 600)));
    for (let off = 0; off <= near; ++off)
      if (seen.has(s - off) || seen.has(s + off))
        return seen.get(s - off) || seen.get(s + off);
    return null;
  };
  const text = () => {
    const s = hover ?? Math.floor(position() / 1000), here = at(s);
    const mark = hover !== null && marks.find(one => Math.abs(one[0] - s) <= 6 * length / (graph.node.clientWidth || 600));
    set(says, {text: [!length ? '' : here && here[1] >= 0 ? t('past.at', {time: hms(s * 1000), peak: some(here[1]), avg: some(here[2])})
      : `${hms(s * 1000)}, ${t('past.unseen')}`, mark && mark[3]].filter(Boolean).join('. ')});
    set(more, {text: [said?.length && t('past.said'), marks.some(one => one[1] === 'shape') && t('past.shapes')].filter(Boolean).join(' ')});
    hide(more, !more.textContent);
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
    // (each light in its place, and the film peak behind the output values)
    const all = [...seen.values()].sort((a, c) => a[0] - c[0]);
    for (const [of, which, ink] of [[said || [], 1, SAID[0]], [said || [], 2, SAID[1]], [all, 3, '#8E99AD'], [all, 1, '#F7F6F2'],
      [all, 2, INK.mark]])
      for (const [from, tops] of along(of, which, length, Math.round(b.r - b.l))) {
        x.beginPath();
        x.moveTo(b.l + from, b.b);
        tops.forEach((light, i) => x.lineTo(b.l + from + i, Y(light)));
        x.lineTo(b.l + from + tops.length - 1, b.b);
        x.fillStyle = ink;
        x.fill();
      }
    for (const [s, kind] of marks) {
      if (kind === 'shape')
        line(x, [[X(s), b.t], [X(s), b.b]], `${INK.other}59`, 1);
      x.fillStyle = kind === 'shape' ? INK.other : INK.mark;
      x.fillRect(X(s) - 1.5, b.b + 4, 3, 6);
    }
    const here = X(position() / 1000);
    line(x, [[here, b.t - 4], [here, b.b]], INK.mark, 2);
    if (hover !== null)
      line(x, [[X(hover), b.t], [X(hover), b.b]], '#ffffffa0', 1);
  });
  const when = e => {
    const r = graph.node.getBoundingClientRect();
    return Math.round(clamp((e.clientX - r.left - BEFORE) / (r.width - BEFORE - AFTER), 0, 1) * length);
  };
  // (a finger reads it too, where a touch does not take the film there)
  let bye = 0;
  const point = e => {
    if ((e.pointerType !== 'mouse' && seek) || !length)
      return;
    clearTimeout(bye);
    hover = when(e);
    text();
    graph.paint();
  };
  graph.node.addEventListener('pointerdown', point);
  graph.node.addEventListener('pointermove', point);
  graph.node.addEventListener('pointerleave', e => {
    clearTimeout(bye);
    bye = setTimeout(() => {
      hover = null;
      text();
      graph.paint();
    }, e.pointerType === 'mouse' ? 0 : 2500);
  });
  if (seek)
    graph.node.addEventListener('click', e => length && seek(when(e)));
  const sync = () => {
    const next = measuredFilm();
    if (film !== next) {
      film = next;
      seen.clear();
      said = null;
      marks = [];
      turn = 0;
      whole = false;
      length = 0;
      hover = null;
      text();
      graph.paint();
    }
    return film;
  };
  let stop;
  every(2000, graph.node, async () => {
    stop ||= watch(() => graph.node.isConnected && graph.node.ownerDocument.defaultView ? sync() : stop());
    const mine = sync();
    if (!mine || !graph.node.clientWidth)
      return;
    const here = () => graph.node.isConnected && !state.lost && state.phase === 'in' && mine === measuredFilm();
    const came = await pull('past', whole ? Math.max(0, Math.floor(position() / 1000) - 20) : 0, here);
    if (!here())
      return;
    if (came?.p) {
      whole = true;
      length = came.d;
      for (const one of came.p)
        seen.set(one[0], one);
    }
    text();
    graph.paint();
    // (what happens to it now and then, and what it says of itself once, or as it goes where only that is known)
    const now = turn++;
    const events = now % 3 === 0 ? await pull('happened', 0, here) : null;
    if (events && here())
      marks = events.now ? events.lines.filter(one => ['lost', 'shape'].includes(one[1])) : [];
    const light = now % 15 === 0 && !said?.whole ? await pull('happened', 1, here) : null;
    if (light?.peak && here())
      said = Object.assign(light.peak.map((v, i) => [i * light.step, v, light.avg[i]]), {whole: light.whole});
  });
  return {node: graph.node, says, more};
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
