// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

// The room of the sound in three dimensions, as the TV draws it: the same light (room.glsl) and the same things in it
// (cores/VideoPlayer/HadesSoundRoom.h of Kodi), which room.txt holds both to. To the right, to the front and up, in halves
// of the room; the plan of the speakers has its second axis to the back.
const [FLOOR, WALL, CLOTH, SPEAKER, SUB, ABOVE, SCREEN, STEM, WOOD, METAL] = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10];
export const KINDS = {CLOTH, SPEAKER, SUB, ABOVE, SCREEN, STEM, WOOD, METAL};
export const SPEAKERS = 24, PAST = 64, KEPT = 1.6, THINGS = 32, MAP = [160, 96], FINE = [320, 192];
export const ROOM = [1.12, 1.0], TALL = 0.98, LISTENER = [0, -0.16], FOV = 0.40;
export const RIM = 0.49; // of the round carpet under who listens, with all of the sofa inside (room.glsl has it too)
const SCREEN_AT = [0, 0.985, 0.49], SCREEN_HALF = [0.50, 0.2813];
const WARM = [1, 0.74, 0.44], DEEP = [1, 0.62, 0.34];
/** The light of a look ('#RRGGBB') against that of Hades, which WARM is: its colour, and no more light than ours */
export function worn(color) {
  const linear = of => [1, 3, 5].map(i => Number(`0x${of.slice(i, i + 2)}`) / 255).map(v => v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4);
  const is = linear(color), ours = linear('#FFDEB3'), most = Math.max(...is, 1e-3);
  return is.map((v, i) => v / most / ours[i]);
}

const times = (a, b) => {
  const c = new Float32Array(16);
  for (let i = 0; i < 4; ++i)
    for (let j = 0; j < 4; ++j)
      for (let k = 0; k < 4; ++k)
        c[j * 4 + i] += a[k * 4 + i] * b[j * 4 + k];
  return c;
};
const less = (a, b) => a.map((v, i) => v - b[i]), dot = (a, b) => a.reduce((s, v, i) => s + v * b[i], 0);
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const unit = a => a.map(v => v / Math.hypot(...a));
const within = (v, low, high) => Math.min(high, Math.max(low, v));

/** A box whose edges are those of a sphere: SOLID puts each corner where the box has it */
export function box(n = 2) {
  const out = [], index = [], steps = [];
  for (let i = 0; i <= n; ++i)
    steps.push([-1, -1 + i / n]);
  for (let i = 0; i <= n; ++i)
    steps.push([1, i / n]);
  for (const [f, u, v] of [[0, 1, 2], [1, 2, 0], [2, 0, 1]])
    for (const way of [-1, 1]) {
      const first = out.length / 6, w = steps.length;
      for (const [sv, b] of steps)
        for (const [su, a] of steps) {
          const ta = Math.tan(a * Math.PI / 4), tb = Math.tan(b * Math.PI / 4), far = Math.hypot(1, ta, tb), one = Array(6);
          [one[f], one[u], one[v], one[3 + f], one[3 + u], one[3 + v]] = [way, su, sv, way / far, ta / far, tb / far];
          out.push(...one);
        }
      for (let j = 0; j + 1 < w; ++j)
        for (let i = 0; i + 1 < w; ++i) {
          const p = first + j * w + i;
          index.push(...(way > 0 ? [p, p + 1, p + w, p + 1, p + w + 1, p + w] : [p, p + w, p + 1, p + 1, p + w, p + w + 1]));
        }
    }
  return {vertices: new Float32Array(out), index: new Uint16Array(index)};
}

/** Where a speaker of the plan ({x, y}, from -1 to 1, to the right and to the back) is: one that hangs from the ceiling,
 * over the sides of the carpet and not over the sofa; and a subwoofer, where none of the rest hides it */
export const where = ({x, y, kind}) => [x * (kind === 'above' ? 1.3 : kind === 'bass' ? 1.125 : 0.97),
  -y * (kind === 'bass' ? 1.074 : 0.93) + (kind === 'centre' ? 0.01 : kind === 'beside' ? 0.02 : 0)];
/** ... and what one of its kind looks like; at: where it is, if not there */
export function speaker(place, i, at = where(place)) {
  const {kind} = place, yaw = Math.atan2(at[0], -0.12 - at[1]);
  switch (kind) {
    case 'above': return {at: [...at, 0.86], half: [0.078, 0.016, 0.078], round: 0.015, made: ABOVE, yaw: 0, down: -Math.PI / 2, i};
    case 'bass': return {at: [...at, 0.125], half: [0.115, 0.115, 0.12], round: 0.022, made: SUB, yaw, down: 0, i};
    // (over what is under the screen, and on a stand anywhere else)
    case 'centre': return {at: [...at, 0.150], half: [0.17, 0.055, 0.056], round: 0.014, made: SPEAKER, yaw, down: 0.06, i,
      stands: at[1] < 0.80};
    case 'beside': return {at: [...at, 0.172], half: [0.052, 0.050, 0.078], round: 0.014, made: SPEAKER, yaw, down: 0, i};
    case 'low': return {at: [...at, 0.052], half: [0.105, 0.045, 0.046], round: 0.012, made: SPEAKER, yaw, down: 0.10, i};
    case 'front': return {at: [...at, 0.30], half: [0.066, 0.078, 0.295], round: 0.016, made: SPEAKER, yaw, down: 0, i};
    default: return {at: [...at, 0.46], half: [0.066, 0.060, 0.105], round: 0.016, made: SPEAKER, yaw, down: 0, i, stands: true};
  }
}
/** Where one is drawn that is nearer to who listens than the rest: its way there, from 0 to 1, where it is a finger's work
 * to move it. One that stands on the floor stays out of the carpet; one that hangs from the ceiling comes in over it, and
 * not over the sofa, as it is seen from above */
export const NEAREST = 0.3;
const least = (place, far) => {
  if (place.kind === 'above') {
    const at = where(place), y = at[1] - LISTENER[1], by = [0.45 / Math.abs(at[0]), y > 0 ? 0.17 / y : 0.29 / -y];
    return far * Math.min(Math.max(Math.min(...by), 0.3), 1);
  }
  return Math.min(RIM + 0.05 + (place.kind === 'bass' ? 0.115 : 0.078), far);
};
export function nearer(place, share) {
  const at = where(place), way = [at[0] - LISTENER[0], at[1] - LISTENER[1]], far = Math.hypot(...way) || 1, first = least(place, far);
  const by = (first + (far - first) * within((share - NEAREST) / (1 - NEAREST), 0, 1)) / far;
  return [LISTENER[0] + way[0] * by, LISTENER[1] + way[1] * by];
}
/** How much of that share there is in each part of the way */
export function shareOf(place) {
  const at = where(place), far = Math.hypot(at[0] - LISTENER[0], at[1] - LISTENER[1]);
  return (1 - NEAREST) / Math.max(far - least(place, far), 0.05);
}
/** Those that would be seen one over another from above, moved aside: each stays as far from who listens as it is */
export function aside(speakers) {
  // (what is higher is nearer to whoever looks, and is seen farther out)
  const GAP = 0.075, HIGHER = 0.2, seen = s => 1 + HIGHER * s.at[2], all = speakers.map(s => {
    const x = s.at[0] * seen(s) - LISTENER[0], y = s.at[1] * seen(s) - LISTENER[1], tall = HIGHER * s.half[2] * Math.hypot(s.at[0], s.at[1]);
    // (one of the ceiling does not look at whoever listens: it takes as much on every side)
    return {r: Math.hypot(x, y), turn: Math.atan2(x, y), ...s.made === ABOVE ? {wide: 0.115, deep: 0.115}
      : {wide: Math.max(s.half[0], 0.066), deep: Math.max(s.half[1], 0.062) + tall}};
  });
  let some = false;
  for (let again = 0, moved = true; moved && again < 60; ++again) {
    moved = false;
    for (let i = 0; i < all.length; ++i)
      for (let j = i + 1; j < all.length; ++j) {
        const [a, b] = [all[i], all[j]];
        if (Math.abs(a.r - b.r) >= a.deep + b.deep + GAP)
          continue;
        const by = Math.atan2(Math.sin(b.turn - a.turn), Math.cos(b.turn - a.turn));
        const over = 2 * Math.asin(Math.min((a.wide + b.wide + GAP) / (a.r + b.r), 1)) - Math.abs(by);
        if (over <= 1e-3)
          continue;
        a.turn -= (by < 0 ? -1 : 1) * over / 2;
        b.turn += (by < 0 ? -1 : 1) * over / 2;
        some = moved = true;
      }
  }
  return speakers.map((s, i) => some ? [Math.sin(all[i].turn), Math.cos(all[i].turn)].map((way, k) => (LISTENER[k] + all[i].r * way) / seen(s)) :
    s.at.slice(0, 2));
}
/** To where it looks, and where its light comes from */
export const looks = ({yaw, down}) => [-Math.sin(yaw) * Math.cos(down), Math.cos(yaw) * Math.cos(down), Math.sin(down)];
export function lightAt(s) {
  const look = looks(s), out = s.half[1] + 0.03, at = s.at.map((v, k) => v + look[k] * out);
  return s.made === SPEAKER && s.half[2] > 0.2 ? [at[0], at[1], 0.40] : at;
}

/** Everything of the room but its floor and its walls: boxes of twelve numbers, as SOLID takes them */
export function solids(speakers) {
  const all = [],
    add = (at, half, round, made, yaw = 0, down = 0, who = 0, free = 0) => all.push([...at, round, ...half, made, yaw, down, who, free]);
  add([...SCREEN_AT], [SCREEN_HALF[0], 0.012, SCREEN_HALF[1]], 0.008, SCREEN, Math.PI);
  add([0, 0.89, 0.058], [0.47, 0.075, 0.034], 0.005, WOOD);
  add([0, 0.895, 0.012], [0.40, 0.050, 0.012], 0.003, METAL);
  // a sofa for three
  const Y = -0.20, W = 0.33;
  // (low, on feet of metal: a base, three seats, three backs, two arms, and one cushion of another colour)
  for (const x of [-1, 1])
    for (const y of [-1, 1])
      add([x * (W - 0.01), Y + y * 0.10, 0.016], [0.007, 0.007, 0.016], 0.003, METAL);
  add([0, Y, 0.062], [W + 0.055, 0.145, 0.030], 0.014, CLOTH);
  for (const s of [-1, 0, 1])
    add([s * W * 0.655, Y + 0.022, 0.118], [W * 0.322, 0.122, 0.034], 0.022, CLOTH);
  add([0, Y - 0.122, 0.160], [W + 0.055, 0.030, 0.088], 0.020, CLOTH);
  for (const s of [-1, 0, 1])
    add([s * W * 0.655, Y - 0.070, 0.205], [W * 0.316, 0.036, 0.070], 0.028, CLOTH, 0, 0.18);
  for (const s of [-1, 1])
    add([s * (W + 0.030), Y + 0.004, 0.128], [0.034, 0.146, 0.054], 0.018, CLOTH);
  add([-W * 0.74, Y - 0.018, 0.195], [0.062, 0.022, 0.060], 0.020, CLOTH, 0.22, 0.42, 0, 1);
  for (const s of speakers) {
    add(s.at, s.half, s.round, s.made, s.yaw, s.down, s.i);
    if (s.stands) {
      const half = (s.at[2] - s.half[2]) / 2;
      add([s.at[0], s.at[1], half], [0.0065, 0.0065, half], 0.005, METAL, s.yaw);
      add([s.at[0], s.at[1], 0.005], [0.056, 0.056, 0.005], 0.004, METAL, s.yaw);
    }
    if (s.made === ABOVE)
      add([s.at[0], s.at[1], s.at[2] / 2], [0.0022, 0.0022, s.at[2] / 2], 0.001, STEM, 0, 0, s.i);
  }
  return all;
}

/** What stands in the way of the light: its middle and half its size, its turn, where it begins and ends upwards, and whose it is */
export function things(speakers) {
  return [[0, -0.20, 0.394, 0.146, 0, 0.03, 0.18, SPEAKERS], [0, -0.322, 0.385, 0.030, 0, 0.03, 0.262, SPEAKERS],
    [0, 0.89, 0.47, 0.075, 0, 0.012, 0.092, SPEAKERS],
    ...speakers.filter(s => s.made !== ABOVE).map(s => [s.at[0], s.at[1], s.half[0], s.half[1], s.yaw, s.at[2] - s.half[2],
      s.at[2] + s.half[2], s.i])]
    .slice(0, THINGS);
}

/** What of the picture one of solids() covers: the corners around it, in pixels, and the rectangle around those */
export function outline(view, size, [x, y, z, , hx, hy, hz, , yaw, down]) {
  const [c, s, cd, sd] = [Math.cos(yaw), Math.sin(yaw), Math.cos(down), Math.sin(down)], all = [];
  for (let k = 0; k < 8; ++k) {
    const p = k & 1 ? hx : -hx, q = k & 2 ? hy : -hy, r = k & 4 ? hz : -hz, q1 = cd * q - sd * r;
    const [u, v] = view.seen([x + c * p - s * q1, y + s * p + c * q1, z + sd * q + cd * r]);
    all.push([u * size[0], v * size[1]]);
  }
  return shape(all);
}
/** The corners around some points, and the rectangle around them */
export function shape(points) {
  const all = [...points].sort((a, b) => a[0] - b[0] || a[1] - b[1]), corners = [];
  for (const way of [1, -1]) {
    const first = corners.length;
    for (let i = 0; i < all.length; ++i) {
      const p = way > 0 ? all[i] : all[all.length - 1 - i];
      for (let n = corners.length; n > first + 1; n = corners.length) {
        const [a, b] = [corners[n - 2], corners[n - 1]];
        if ((b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]) > 0)
          break;
        corners.pop();
      }
      corners.push(p);
    }
    corners.pop();
  }
  const of = k => corners.map(p => p[k]);
  return {corners, from: [Math.min(...of(0)), Math.min(...of(1))], to: [Math.max(...of(0)), Math.max(...of(1))]};
}
/** How many pixels there are between a shape and a rectangle (its middle and its size), or enough; less than nothing: one is over the other */
export function between(one, [x, y], [w, h], enough = 1e9) {
  let best = Math.max(one.from[0] - x - w / 2, x - w / 2 - one.to[0], one.from[1] - y - h / 2, y - h / 2 - one.to[1]);
  for (let i = 0; i < one.corners.length && best < enough; ++i) {
    const a = one.corners[i], b = one.corners[(i + 1) % one.corners.length], long = Math.hypot(b[0] - a[0], b[1] - a[1]);
    if (long < 0.5)
      continue;
    // (all of the shape is on one side of each of its own edges)
    const on = [(b[1] - a[1]) / long, (a[0] - b[0]) / long];
    best = Math.max(best, (x - a[0]) * on[0] + (y - a[1]) * on[1] - Math.abs(on[0]) * w / 2 - Math.abs(on[1]) * h / 2);
  }
  return best;
}

// (places around a speaker, how much farther there are more, and how many of those are for all: the rest are for a name that
// has hardly any place nearer. Then, in pixels, what is left at the edges and between two; and the pieces of the ring)
const WAYS = 24, STEPS = [0, 9, 20, 34, 50], USUAL = 3;
const EDGE = 4, AIR = 3, RING = 24;
/**
 * Where the name of each speaker is written: beside it, and never over a speaker, over something else of the room or over
 * another name. One with no such place is not written: null. speakers: those that stand there; size: of the picture;
 * sizes: of each name, all of it in pixels; first: which of them comes before the rest; before: what this gave the last
 * time and then: what it gives where a turn ends, for a name to stay where it is while it can and to go but once; also:
 * more shapes that nothing may be over; and lines: those that a name had better not be on. What it gives:
 * {id, at, far: it is not right beside it, and wants a line}
 */
export function written({speakers, view, pitch, size, sizes, first = -1, before = [], then = [], also = [], lines = []}) {
  const bodies = [], things = [...also], edges = [...lines];
  for (const one of solids(speakers)) {
    const at = [SPEAKER, SUB, ABOVE].includes(one[7]) ? speakers.findIndex(s => s.i === one[10]) : -1;
    if (at >= 0)
      bodies[at] = outline(view, size, one);
    else if (one[7] !== STEM)
      things.push(outline(view, size, one));
  }
  // (where the floor ends: a name reads better on one side of it)
  for (const [x, y, w, d] of [[0, ROOM[1], ROOM[0], 0], [0, -ROOM[1], ROOM[0], 0], [-ROOM[0], 0, 0, ROOM[1]], [ROOM[0], 0, 0, ROOM[1]]])
    edges.push(outline(view, size, [x, y, 0, 0, w, d, 0, FLOOR, 0, 0, 0, 0]));
  // (and the ring around who listens)
  const ring = Array.from({length: RING}, (_, k) => k * 2 * Math.PI / RING)
    .map(turn => view.seen([LISTENER[0] + Math.sin(turn) * RIM, LISTENER[1] + Math.cos(turn) * RIM, 0]).map((v, k) => v * size[k]));
  const rings = ring.map((a, k) => shape([a, ring[(k + 1) % RING]]));
  // (away from the middle of the room; and the lower one looks, the more over its speaker)
  const middle = view.seen([0, -0.1, 0.2]).map((v, k) => v * size[k]), high = Math.sin(pitch), up = Math.cos(pitch);
  const places = speakers.map((_, i) => {
    const body = bodies[i], [w, h] = sizes[i], x = (body.from[0] + body.to[0]) / 2, y = (body.from[1] + body.to[1]) / 2;
    const off = Math.hypot(x - middle[0], y - middle[1]) || 1, wish = [(x - middle[0]) / off * high * 0.8, (y - middle[1]) / off * high * 0.8 - up];
    const wished = Math.hypot(...wish) || 1, all = [];
    for (let id = 0; id < WAYS * STEPS.length; ++id) {
      const step = Math.floor(id / WAYS);
      if (step >= USUAL && id % WAYS === 0 && all.length >= 6)
        break;
      const more = STEPS[step], turn = id % WAYS * 2 * Math.PI / WAYS, d = [Math.cos(turn), Math.sin(turn)];
      const by = 1 / Math.max(Math.abs(d[0]), Math.abs(d[1]));
      const go = [d[0] * by * ((body.to[0] - body.from[0] + w) / 2 + AIR + more), d[1] * by * ((body.to[1] - body.from[1] + h) / 2 + AIR + more)];
      const at = [x + go[0], y + go[1]];
      if (at[0] - w / 2 < EDGE || at[0] + w / 2 > size[0] - EDGE || at[1] - h / 2 < EDGE || at[1] + h / 2 > size[1] - EDGE)
        continue;
      if (things.some(one => between(one, at, sizes[i], AIR) < AIR))
        continue;
      // (as near to another one as to its own, it could be the name of that one)
      const own = between(body, at, sizes[i]);
      let near = 1e9;
      for (let j = 0; j < bodies.length && near >= AIR; ++j)
        if (j !== i)
          near = Math.min(near, between(bodies[j], at, sizes[i], own + AIR));
      if (near < AIR)
        continue;
      // (one that is farther has a line to its speaker, and that goes over no other one either)
      const meets = part => bodies.some((one, j) => j !== i && between(one, [x + go[0] * part, y + go[1] * part], [2, 2], 1) < 1);
      if (step && [0.3, 0.45, 0.6, 0.75].some(meets))
        continue;
      let cost = 1 - (go[0] * wish[0] + go[1] * wish[1]) / Math.hypot(...go) / wished + (step ? 0.6 + step * 0.55 : 0) + (near < own + AIR ? 0.7 : 0);
      if (before[i]?.id === id)
        cost -= 1.6;
      if (then[i]?.id === id)
        cost -= 2.4;
      for (const one of edges)
        cost += between(one, at, sizes[i], AIR) < AIR ? 0.8 : 0;
      cost += rings.some(one => between(one, at, sizes[i], 1) < 1) ? 2 : 0;
      all.push({id, at, cost: Math.round(cost * 1000)});
    }
    return all.sort((a, b) => a.cost - b.cost || a.id - b.id);
  });
  // The one with fewest places first, each in the best that is left; then, whoever has none asks the others to move
  const close = ([x, y], b, w, h) => Math.abs(x - b.at[0]) < w && Math.abs(y - b.at[1]) < h;
  // (nor is the line of one over the name of another)
  const crosses = (i, a, j, b) => a.id >= WAYS && [1, 2, 3, 4, 5, 6, 7, 8, 9].some(part =>
    close([0, 1].map(k => a.at[k] + ((bodies[i].from[k] + bodies[i].to[k]) / 2 - a.at[k]) * part / 10), b, sizes[j][0] / 2 + 2, sizes[j][1] / 2 + 2));
  const over = (i, a, j, b) => close(a.at, b, (sizes[i][0] + sizes[j][0]) / 2 + AIR * 2, (sizes[i][1] + sizes[j][1]) / 2 + AIR) ||
    crosses(i, a, j, b) || crosses(j, b, i, a);
  const got = speakers.map(() => null), order = speakers.map((_, i) => i);
  order.sort((a, b) => (b === first) - (a === first) || places[a].length - places[b].length || a - b);
  const under = (i, one) => order.filter(j => j !== i && got[j] && over(i, one, j, got[j]));
  const best = i => places[i].find(one => !under(i, one).length) || null;
  for (const i of order)
    got[i] = best(i);
  for (let turn = 0; turn < 2; ++turn) {
    for (const i of order)
      for (let k = 0; !got[i] && k < places[i].length; ++k) {
        const others = under(i, places[i][k]), were = others.map(j => got[j]);
        if (others.includes(first))
          continue;
        got[i] = places[i][k];
        others.forEach(j => got[j] = null);
        others.forEach(j => got[j] = best(j));
        if (others.some(j => !got[j])) {
          got[i] = null;
          others.forEach((j, n) => got[j] = were[n]);
        }
      }
    for (const i of order)
      got[i] = best(i);
  }
  return got.map(one => one && {id: one.id, at: one.at, far: one.id >= WAYS});
}

/** Whoever looks at the whole room from this side and this high, in a picture so many times wider than tall */
export function camera(yaw, pitch, wide, margin = 1) {
  const z = [Math.sin(yaw) * Math.cos(pitch), -Math.cos(yaw) * Math.cos(pitch), Math.sin(pitch)];
  const x = [Math.cos(yaw), Math.sin(yaw), 0], y = cross(z, x), f = 1 / Math.tan(FOV / 2);
  let near = 3, far = 16, to = [0, -0.03, 0.26];
  for (let turn = 0; turn < 18; ++turn) {
    const at = (near + far) / 2;
    let left = 9, right = -9, top = -9, foot = 9;
    for (let k = 0; k < 8; ++k) {
      const corner = [(k & 1 ? 1 : -1) * (ROOM[0] + 0.02), (k & 2 ? 1 : -1) * (ROOM[1] + 0.02), k & 4 ? TALL * 0.7 : 0];
      const q = less(corner, to), depth = at - dot(q, z);
      left = Math.min(left, dot(q, x) * f / wide / depth);
      right = Math.max(right, dot(q, x) * f / wide / depth);
      top = Math.max(top, dot(q, y) * f / depth);
      foot = Math.min(foot, dot(q, y) * f / depth);
    }
    if (Math.max(right - left, top - foot) / 2 > margin)
      near = at;
    else
      far = at;
    // (the middle of what is seen goes to the middle of the picture)
    to = to.map((v, k) => v + (y[k] * (top + foot) + x[k] * (left + right) * wide) / 2 * at / f);
  }
  const eye = to.map((v, k) => v + z[k] * far), first = Math.max(0.5, far - 3), last = far + 3;
  const see = times([f / wide, 0, 0, 0, 0, f, 0, 0, 0, 0, (last + first) / (first - last), -1, 0, 0, 2 * last * first / (first - last), 0],
    [x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, -dot(x, eye), -dot(y, eye), -dot(z, eye), 1]);
  return {eye, see,
    /** where something of the room is in the picture, from 0 to 1 */
    seen(p) {
      const q = [0, 1, 3].map(i => see[i] * p[0] + see[4 + i] * p[1] + see[8 + i] * p[2] + see[12 + i]);
      return [(q[0] / q[2] + 1) / 2, (1 - q[1] / q[2]) / 2];
    },
    /** and what of the room, so high, is there */
    under([u, v], high = 0) {
      const way = [0, 1, 2].map(k => x[k] * (u * 2 - 1) * wide / f + y[k] * (1 - v * 2) / f - z[k]);
      const far2 = (high - eye[2]) / way[2];
      return [eye[0] + way[0] * far2, eye[1] + way[1] * far2];
    }};
}

/** The walls that are behind what is seen: that of the screen, one of the sides or the one behind, each as much as it is */
export function walls(eye) {
  const all = [], wall = (at, half, facing) => {
    const open = within((dot([eye[0] - at[0], eye[1] - at[1]], facing) - 0.2) * 3, 0, 1) *
      within(dot([eye[0], eye[1]], facing) / Math.max(Math.hypot(eye[0], eye[1]), 0.6) * 5, 0, 1);
    if (open > 0)
      all.push([...at, 0.0001, ...half, WALL, 0, 0, 0, open]);
  };
  wall([0, ROOM[1] + 0.004, TALL / 2], [ROOM[0], 0.004, TALL / 2], [0, -1]);
  wall([-ROOM[0] - 0.004, 0, TALL / 2], [0.004, ROOM[1], TALL / 2], [1, 0]);
  wall([ROOM[0] + 0.004, 0, TALL / 2], [0.004, ROOM[1], TALL / 2], [-1, 0]);
  wall([0, -ROOM[1] - 0.004, TALL / 2], [ROOM[0], 0.004, TALL / 2], [0, 1]);
  return all;
}

/** From nothing (60 dB under full scale, and less) to all of it, as the bars beside the room */
export const across = db => within((db + 60) / 60, 0, 1);

const FALLS = 0.75; // how fast a light goes out, in parts of the way from silence to full scale each second

/** The levels of each speaker (rows of PAST) from now back, as room.glsl reads them, between the readings that there are:
 * past: [{at, level: [dB]}], the oldest first; rows: which speaker of the readings each one of the room is, or -1 */
export function columns(past, now, rows, out = new Uint8Array(PAST * SPEAKERS)) {
  out.fill(0);
  rows.slice(0, SPEAKERS).forEach((s, r) => {
    if (s < 0 || !past.length)
      return;
    const lit = [];
    past.forEach(({at, level}, i) => lit.push(Math.max(across(level[s] ?? -120), i ? lit[i - 1] - FALLS * Math.max(0, at - past[i - 1].at) : 0)));
    let i = past.length;
    for (let k = 0; k < PAST; ++k) {
      const at = now - (k + 0.5) / PAST * KEPT;
      while (i > 0 && past[i - 1].at > at)
        --i;
      // (i: the first one after it)
      let level = 0;
      if (i === past.length)
        level = lit.at(-1) - FALLS * (at - past.at(-1).at);
      else if (i > 0) {
        const wide = past[i].at - past[i - 1].at, part = wide > 0 ? (at - past[i - 1].at) / wide : 1;
        // (over a gap nothing is known: it goes out as it would)
        level = wide > 0.3 ? lit[i - 1] - FALLS * (at - past[i - 1].at) : lit[i - 1] + (lit[i] - lit[i - 1]) * part;
      }
      out[r * PAST + k] = Math.round(within(level, 0, 1) * 255);
    }
  });
  return out;
}

/** Where the sound comes from: to the right and to the front, and as far as it is of one side alone */
export function fromWhere(speakers, levels) {
  let x = 0, y = 0, all = 0;
  speakers.forEach((s, i) => {
    if (s.made === SUB || !(levels[i] > -70))
      return;
    const power = 10 ** (levels[i] / 10), by = [s.at[0] - LISTENER[0], s.at[1] - LISTENER[1]], far = Math.max(Math.hypot(...by), 1e-3);
    x += power * by[0] / far;
    y += power * by[1] / far;
    all += power;
  });
  return all > 0 ? [x / all, y / all] : [0, 0];
}

/** The light of what plays, of its left, of its middle and of its right: pixels of four bytes, as SDR has them */
export function glowOf(pixels, width, height) {
  return [0, 1, 2].map(part => {
    const sum = [0, 0, 0];
    let count = 0;
    for (let y = 0; y < height; y += 2)
      for (let x = Math.floor(width * part / 3); x < Math.floor(width * (part + 1) / 3); x += 2, ++count)
        for (let c = 0; c < 3; ++c)
          sum[c] += (pixels[(y * width + x) * 4 + c] / 255) ** 2.2;
    return sum.map(v => v / Math.max(count, 1));
  });
}

/** Draws it. Null where this browser cannot. The programs are made while the page goes on, where the browser can do that */
export async function room3d(canvas, source, {samples = true, power = 'low-power'} = {}) {
  const gl = canvas.getContext('webgl2', {alpha: true, premultipliedAlpha: true, antialias: samples, depth: true, powerPreference: power});
  if (!gl)
    return null;
  const aside = gl.getExtension('KHR_parallel_shader_compile');
  const program = (vertex, fragment) => {
    const one = gl.createProgram(), head = '#version 300 es\nprecision highp float;\nprecision highp int;\n#define ';
    for (const [kind, part] of [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]]) {
      const shader = gl.createShader(kind);
      gl.shaderSource(shader, `${head}${part}\n${source}`);
      gl.compileShader(shader);
      gl.attachShader(one, shader);
      gl.deleteShader(shader);
    }
    gl.linkProgram(one);
    return one;
  };
  const done = async one => {
    while (aside && !gl.isContextLost() && !gl.getProgramParameter(one, aside.COMPLETION_STATUS_KHR))
      await new Promise(next => setTimeout(next, 16));
    if (!gl.getProgramParameter(one, gl.LINK_STATUS))
      throw new Error(gl.getAttachedShaders(one).map(s => gl.getShaderInfoLog(s)).join('\n') || gl.getProgramInfoLog(one));
    const at = {}, count = gl.getProgramParameter(one, gl.ACTIVE_UNIFORMS);
    for (let i = 0; i < count; ++i) {
      const name = gl.getActiveUniform(one, i).name.replace('[0]', '');
      at[name] = gl.getUniformLocation(one, name);
    }
    return {one, at};
  };
  const [still, falling, scene] = await Promise.all([program('COVER', 'STILL'), program('COVER', 'FALLING'), program('SOLID', 'SCENE')].map(done));
  const mesh = box(), vao = gl.createVertexArray(), none = gl.createVertexArray();
  gl.bindVertexArray(vao);
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ARRAY_BUFFER, mesh.vertices, gl.STATIC_DRAW);
  for (const i of [0, 1]) {
    gl.enableVertexAttribArray(i);
    gl.vertexAttribPointer(i, 3, gl.FLOAT, false, 24, i * 12);
  }
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, mesh.index, gl.STATIC_DRAW);
  const given = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, given);
  for (const i of [2, 3, 4]) {
    gl.enableVertexAttribArray(i);
    gl.vertexAttribPointer(i, 4, gl.FLOAT, false, 48, (i - 2) * 16);
    gl.vertexAttribDivisor(i, 1);
  }
  gl.bindVertexArray(null);
  const texture = (kind, filter) => {
    const one = gl.createTexture();
    gl.bindTexture(kind, one);
    for (const [name, value] of [[gl.TEXTURE_MIN_FILTER, filter], [gl.TEXTURE_MAG_FILTER, filter], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE],
      [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE]])
      gl.texParameteri(kind, name, value);
    return one;
  };
  gl.activeTexture(gl.TEXTURE0);
  const heardBy = texture(gl.TEXTURE_2D, gl.LINEAR);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.R8, PAST, SPEAKERS);
  const picture = texture(gl.TEXTURE_2D, gl.LINEAR);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([9, 9, 10, 255]));
  const light = texture(gl.TEXTURE_2D, gl.LINEAR);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGB10_A2, ...MAP);
  const open = texture(gl.TEXTURE_2D, gl.LINEAR);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.R8, ...FINE);
  const past = texture(gl.TEXTURE_2D_ARRAY, gl.NEAREST);
  gl.texStorage3D(gl.TEXTURE_2D_ARRAY, 1, gl.RGBA8, ...MAP, SPEAKERS / 4);
  const lightInto = gl.createFramebuffer(), stillInto = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, lightInto);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, light, 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE)
    return null;

  let speakers = [], boxes = [], stems = [], kinds = [];
  const lit = {source: new Float32Array(SPEAKERS * 4), facing: new Float32Array(SPEAKERS * 4), tint: new Float32Array(SPEAKERS * 3)};
  const say = ({one, at}, glow, light1 = [1, 1, 1]) => {
    gl.useProgram(one);
    gl.uniform2fv(at.uRoom, ROOM);
    gl.uniform1f(at.uTall, TALL);
    gl.uniform4fv(at.uSource, lit.source);
    gl.uniform4fv(at.uFacing, lit.facing);
    gl.uniform3fv(at.uTint, lit.tint);
    gl.uniform3fv(at.uWorn, light1);
    gl.uniform1i(at.uCount, speakers.length);
    gl.uniform4f(at.uScreen, ...SCREEN_AT, SCREEN_HALF[0]);
    gl.uniform1f(at.uScreenTall, SCREEN_HALF[1]);
    gl.uniform3fv(at.uGlow, glow.flat());
    for (const [i, name] of ['uHeard', 'uPicture', 'uFalling', 'uStill', 'uOpen'].entries())
      gl.uniform1i(at[name] ?? null, i);
  };
  const bind = () => {
    for (const [i, kind, one] of [[0, gl.TEXTURE_2D, heardBy], [1, gl.TEXTURE_2D, picture], [3, gl.TEXTURE_2D_ARRAY, past],
      [4, gl.TEXTURE_2D, open]]) {
      gl.activeTexture(gl.TEXTURE0 + i);
      gl.bindTexture(kind, one);
    }
  };

  return {
    /** The speakers of the room (speaker()), and how each is heard: 0 its sound, 1 only the receiver knows, 2 only declared */
    furnish(list, how) {
      speakers = list.slice(0, SPEAKERS);
      kinds = how;
      const all = solids(speakers);
      boxes = all.filter(t => t[7] !== STEM);
      stems = all.filter(t => t[7] === STEM);
      for (const one of Object.values(lit))
        one.fill(0);
      speakers.forEach((s, i) => {
        lit.source.set([...lightAt(s), kinds[i] ? 0 : s.made === SUB ? 0.75 : 1], i * 4);
        lit.facing.set([...looks(s), kinds[i]], i * 4);
        lit.tint.set(s.made === SUB ? DEEP : WARM, i * 3);
      });
      const inWay = things(speakers);
      gl.disable(gl.BLEND);
      gl.disable(gl.DEPTH_TEST);
      gl.disable(gl.CULL_FACE);
      gl.bindVertexArray(none);
      bind();
      gl.bindTexture(gl.TEXTURE_2D, null);
      gl.activeTexture(gl.TEXTURE3);
      gl.bindTexture(gl.TEXTURE_2D_ARRAY, null);
      gl.bindFramebuffer(gl.FRAMEBUFFER, stillInto);
      say(still, [[0, 0, 0], [0, 0, 0], [0, 0, 0]]);
      gl.uniform4fv(still.at.uThing, inWay.flatMap(t => t.slice(0, 4)));
      gl.uniform4fv(still.at.uThingMore, inWay.flatMap(t => t.slice(4)));
      gl.uniform1i(still.at.uThings, inWay.length);
      for (let layer = -1; layer * 4 < speakers.length; ++layer) {
        if (layer < 0)
          gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, open, 0);
        else
          gl.framebufferTextureLayer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, past, 0, layer);
        gl.viewport(0, 0, ...(layer < 0 ? FINE : MAP));
        gl.uniform1i(still.at.uLayer, layer);
        gl.drawArrays(gl.TRIANGLES, 0, 3);
      }
    },

    /** What plays: anything that a texture can be made of */
    film(from) {
      gl.activeTexture(gl.TEXTURE1);
      gl.bindTexture(gl.TEXTURE_2D, picture);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, from);
    },

    /** heard: the level of each speaker (a row of PAST) now and before; view: camera(); from: where the sound comes from;
     * lamp: how much of the light of the room itself is on, for one in which nothing sounds */
    draw({heard, glow, view, chosen = -1, near = 1, from = [0, 0], time = 0, fade = 1, worn: own = [1, 1, 1], lamp = 0}) {
      bind();
      gl.activeTexture(gl.TEXTURE0);
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, PAST, SPEAKERS, gl.RED, gl.UNSIGNED_BYTE, heard);
      gl.activeTexture(gl.TEXTURE2);
      gl.bindTexture(gl.TEXTURE_2D, null);
      gl.disable(gl.BLEND);
      gl.disable(gl.DEPTH_TEST);
      gl.disable(gl.CULL_FACE);
      gl.bindVertexArray(none);
      gl.bindFramebuffer(gl.FRAMEBUFFER, lightInto);
      gl.viewport(0, 0, ...MAP);
      say(falling, glow, own);
      gl.drawArrays(gl.TRIANGLES, 0, 3);

      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.bindTexture(gl.TEXTURE_2D, light);
      gl.viewport(0, 0, canvas.width, canvas.height);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      say(scene, glow, own);
      const {at} = scene;
      gl.uniformMatrix4fv(at.uSee, false, view.see);
      gl.uniform3fv(at.uEye, view.eye);
      gl.uniform4f(at.uListener, ...LISTENER, ...from);
      gl.uniform4f(at.uChosen, chosen, speakers[chosen]?.at[0] ?? 0, speakers[chosen]?.at[1] ?? 0, near);
      gl.uniform1f(at.uTime, time);
      gl.uniform1f(at.uLamp, lamp);
      gl.uniform1f(at.uFade, fade);
      gl.bindVertexArray(vao);
      gl.enable(gl.DEPTH_TEST);
      gl.enable(gl.CULL_FACE);
      gl.enable(gl.BLEND);
      gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
      const behind = walls(view.eye), floor = [[0, 0, -0.004, 0.0001, ROOM[0] + 0.01, ROOM[1] + 0.01, 0.004, FLOOR, 0, 0, 0, 0]];
      const batch = (list, mirror) => {
        if (!list.length)
          return;
        gl.uniform1f(at.uMirror, mirror ? 1 : 0);
        gl.bindBuffer(gl.ARRAY_BUFFER, given);
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(list.flat()), gl.DYNAMIC_DRAW);
        gl.frontFace(mirror ? gl.CW : gl.CCW);
        gl.drawElementsInstanced(gl.TRIANGLES, mesh.index.length, gl.UNSIGNED_SHORT, 0, list.length);
      };
      batch(boxes.filter(t => t[7] !== ABOVE), true);
      gl.clear(gl.DEPTH_BUFFER_BIT);
      batch(floor, false);
      batch(behind, false);
      batch(boxes, false);
      gl.depthMask(false);
      batch(stems, false);
      gl.depthMask(true);
      gl.bindVertexArray(null);
    },
    end() {
      gl.getExtension('WEBGL_lose_context')?.loseContext();
    },
    gl
  };
}
