// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The numbers of the analyser, without anything of a page: the light that each step of a histogram is, how far up the
// drawings go, what the light of the film became in words that can be said of it, and the last pictures, one by one.
import {pq, nits} from './shape.js';

const HLG = v => 1000 * (v <= .5 ? v * v / 3 : (Math.exp((v - .55991073) / .17883277) + .28466892) / 12) ** 1.2;
const HLG_OF = n => {
  const e = (n / 1000) ** (1 / 1.2);
  return e <= 1 / 12 ? Math.sqrt(3 * e) : .17883277 * Math.log(12 * e - .28466892) + .55991073;
};
/**
 * What the player measured on one side (out, in): from a place of its scale (0 to 1) to the light there, in nits, and the
 * way back; and the most that the scale has. scale: [where its black is, where its white is, the light of the white of
 * SDR, its gamma]
 */
export function lights(one) {
  const [black, white, sdr, gamma] = one?.scale || [0, 1, 100, 2.4];
  const [to, from, most] = {PQ: [nits, pq, 1e4], HLG: [HLG, HLG_OF, 1000]}[one?.t] || [v => sdr * v ** gamma, n => (n / sdr) ** (1 / gamma), sdr];
  return {of: at => to(Math.min(Math.max((at - black) / (white - black), 0), 1)),
    at: n => black + from(Math.min(Math.max(n, 0), most)) * (white - black), most};
}
/** One of its figures in nits: those of SDR come as a share of its white */
export const inNits = (one, name) => one?.[name] === undefined ? undefined
  : one.t === 'SDR' ? lights(one).of((one.scale?.[0] || 0) + one[name] / 100 * ((one.scale?.[1] ?? 1) - (one.scale?.[0] || 0))) : one[name];

/** A light as a share of the white of a side in SDR, in percent of its signal */
export const share = (one, n) => 100 * (lights(one).at(n) - (one.scale?.[0] || 0)) / ((one.scale?.[1] ?? 1) - (one.scale?.[0] || 0));

/** A histogram (256 steps of its own scale) in so many columns of another: light(0 to 1): the light at each place of that one */
export function columns(list, one, count, light) {
  const {at, most} = lights(one);
  return Float32Array.from({length: count}, (_, i) => {
    const low = light(i / count);
    if (low >= most && i)
      return 0;
    const a = Math.min(list.length - 1, Math.floor(at(low) * list.length)), b = Math.ceil(at(light((i + 1) / count)) * list.length);
    let tall = 0;
    for (let k = a; k < Math.min(list.length, Math.max(b, a + 1)); ++k)
      tall = Math.max(tall, list[k]);
    return tall;
  });
}
/** As the eye follows it: without the steps of the numbers; nothing past its last one */
export function smooth(list) {
  const last = list.findLastIndex(v => v > 0);
  return list.map((_, i) => {
    let sum = 0, all = 0;
    for (let j = -4; i <= last && j <= 4; ++j)
      if (i + j >= 0 && i + j <= last) {
        const much = Math.exp(-j * j / 6);
        sum += list[i + j] * much;
        all += much;
      }
    return all ? sum / all : 0;
  });
}

/**
 * The light of a film along so many places: all, what was seen of it ([second, ...]) in order, and which of its lights.
 * What gives is [[first place, [light, light...]], ...], one for each part without a gap. Where many seconds share a place
 * it has the brightest of them, and where one second takes many, it goes from each to the next as a curve that passes
 * by all of them and never beyond any.
 */
export function along(all, which, length, places) {
  const steps = all.slice(1).map((one, i) => one[0] - all[i][0]).sort((a, b) => a - b), usual = steps[steps.length >> 1] || 1;
  const parts = [];
  for (const one of all) {
    if (!(one[which] > 0) || one[0] > length)
      continue;
    const part = parts.at(-1);
    part && one[0] - part.at(-1)[0] <= usual * 2.5 ? part.push(one) : parts.push([one]);
  }
  return parts.map(part => {
    const at = i => part[i][0] / length * places, first = Math.floor(at(0)), tops = [];
    // (the last one lasts too)
    const end = Math.min(places, Math.ceil((part.at(-1)[0] + usual) / length * places));
    for (let place = first, i = 0; place <= end; ++place) {
      let most = 0;
      while (i + 1 < part.length && at(i + 1) <= place) {
        ++i;
        most = Math.max(most, part[i][which]);
      }
      const next = part[i + 1], s = next ? clamped((place - at(i)) / (at(i + 1) - at(i))) : 0, soft = s * s * (3 - 2 * s);
      tops.push(Math.max(most, next ? part[i][which] + (next[which] - part[i][which]) * soft : part[i][which]));
    }
    return [first, tops];
  });
}
const clamped = v => Math.max(0, Math.min(1, v));

export const LEVELS = [10, 100, 200, 400, 1000, 2000, 4000, 10000];
const DIM = 5; // nits: the least of them is for a scene with nothing brighter, that would be a sliver at the foot of 100
const REST_MS = 4000;
/**
 * How far up the drawings go: up at once with the light there is, and down only after a while without it, to the most that
 * there was meanwhile: a scale that jumps with each spark cannot be read. 0: SDR on both sides, all of its scale. The
 * steps are those of the TV (AutoScale, in HadesScopesDraw.h), and so is what became of the light (VerdictOf()).
 */
export class Reach {
  #top = 0;
  #most = 0;
  #since = 0;
  fixed = false;

  see(now, clock) {
    if (now.out?.t === 'SDR' && (!now.in || now.in.t === 'SDR'))
      return this.#top = 0;
    const most = Math.max(inNits(now.out, 'peak') || 0, inNits(now.in, 'peak') || 0);
    const need = LEVELS.find((n, i) => i ? most <= n : most < DIM) || 1e4;
    if (need >= this.#top || clock - this.#since > REST_MS) {
      this.#top = Math.max(need, need >= this.#top ? 0 : this.#most);
      this.#since = clock;
      this.#most = 0;
    } else
      this.#most = Math.max(this.#most, need);
    return this.fixed ? 1e4 : this.#top;
  }
}

const SAME = .005; // of the scale of the eye: some 4 % of a light, which nobody tells apart
const UNSEEN = .1; // nits: under it the figures of a picture are too few to say anything
/**
 * What the light of the film became, from what was measured of both sides: {what: 'same', 'both' (some of it up and some
 * down), or 'down' or 'up' with where: 'all', 'above' or 'below' the light `from`, with the rest as it was, or 'some'};
 * null: it is not known
 */
export function became(curve) {
  const all = (curve || []).filter(([film]) => film >= UNSEEN).map(([film, shown]) => [film, pq(shown) - pq(film)]);
  if (!all.length)
    return null;
  const ways = all.map(([, by]) => Math.abs(by) > SAME ? Math.sign(by) : 0), count = way => ways.filter(w => w === way).length;
  const [up, down] = [count(1), count(-1)], way = up > down ? 1 : -1;
  if (!up && !down)
    return {what: 'same'};
  // (a figure in ten that goes another way is of a scene with few pixels there)
  const few = list => list.length && list.filter(w => w).length <= list.length / 10;
  if (Math.min(up, down) > all.length / 10)
    return {what: 'both'};
  const what = way < 0 ? 'down' : 'up', above = ways.findLastIndex(w => w !== way) + 1, below = ways.findIndex(w => w !== way);
  if (below < 0)
    return {what, where: 'all'};
  if (above < all.length && few(ways.slice(0, above)))
    return {what, where: 'above', from: all[above - 1][0]};
  if (below > 0 && few(ways.slice(below)))
    return {what, where: 'below', from: all[below][0]};
  return {what, where: 'some'};
}
/** A light as it is said: two figures of it */
export const about = n => n <= 0 ? 0 : +n.toPrecision(2);

const KEEP = 12, GAP = 1, light = v => v === 65535 ? -1 : nits(v / 65534);
const joined = (all, came, gap) => {
  if (!came.length)
    return all;
  const last = all.at(-1)?.[0] ?? -1e9, first = came[0][0], end = came.at(-1)[0];
  // (another place of the film: what was before it is not beside it)
  return [...end < last - .001 || first > last + gap ? [] : all.filter(p => p[0] < first - 1e-4), ...came].filter(p => p[0] >= end - KEEP);
};
/**
 * The light of the last seconds, joined from the pieces that come: pictures, one by one, and reads, those that the
 * analyser read: [seconds, film, shown, counted], in nits, or -1
 */
export class LastPictures {
  pictures = [];
  reads = [];

  /** piece: {s: the seconds of the first, f: 8 bytes of each}, as HadesScopesFrames.h codes them */
  add(piece, bytes) {
    const told = new DataView(bytes.buffer, bytes.byteOffset, bytes.length), came = [];
    for (let i = 0; i + 8 <= bytes.length; i += 8)
      came.push([piece.s + told.getUint16(i, true) / 1000, ...[2, 4, 6].map(k => light(told.getUint16(i + k, true)))]);
    this.pictures = joined(this.pictures, came, GAP);
  }
  read(seconds, film, shown, hasPictures = false) {
    // A seek can give us a reading before the first batch of pictures from that point.
    const before = this.reads.at(-1)?.[0];
    if (!hasPictures && (seconds < before - .001 || seconds > before + 3 * GAP))
      this.pictures = [];
    this.reads = joined(this.reads, [[seconds, film ?? -1, shown ?? -1, -1]], 3 * GAP);
  }
  /** Whether the player knows the light of the film picture by picture; else it is that of the reads */
  known = () => this.pictures.some(p => p[1] >= 0);
  clear() {
    this.pictures = [];
    this.reads = [];
  }
}
