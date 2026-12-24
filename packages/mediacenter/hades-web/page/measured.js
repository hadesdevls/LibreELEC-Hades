// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The numbers of the analyser, without anything of a page: the light that each step of a histogram is, and how far up the
// drawings go.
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

export const LEVELS = [100, 200, 400, 1000, 2000, 4000, 10000];
const REST_MS = 4000;
/**
 * How far up the drawings go: up at once with the light there is, and down only after a while without it, to the most that
 * there was meanwhile: a scale that jumps with each spark cannot be read. 0: SDR on both sides, all of its scale.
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
    const need = LEVELS.find(n => most <= n) || 1e4;
    if (need >= this.#top || clock - this.#since > REST_MS) {
      this.#top = Math.max(need, need >= this.#top ? 0 : this.#most);
      this.#since = clock;
      this.#most = 0;
    } else
      this.#most = Math.max(this.#most, need);
    return this.fixed ? 1e4 : this.#top;
  }
}
