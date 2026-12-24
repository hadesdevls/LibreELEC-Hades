// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The numbers of the picture by hand, without anything of a page: the curve through some points as the player draws it
// (tools/dvbridge/dvbridge_shape.c of Kodi, which says the last word), the light of a spot of the small picture, and the
// colours of BT.2100 (ICtCp), in which it moves the six of a film.

/** Light (cd/m2) and its place in the scale of HDR (SMPTE ST 2084), which is how the eye tells it apart */
export const pq = n => {
  const y = (Math.max(n, 0) / 1e4) ** .1593017578125;
  return ((.8359375 + 18.8515625 * y) / (1 + 18.6875 * y)) ** 78.84375;
};
export const nits = e => {
  const p = Math.max(e, 0) ** (1 / 78.84375);
  return 1e4 * (Math.max(p - .8359375, 0) / (18.8515625 - 18.6875 * p)) ** (1 / .1593017578125);
};
export const mix = (a, b, t) => a + (b - a) * t;

// ------------------------------------------------------------------------------------------- the curve
// One is {fixed, peak, p: [[light of the film, light that it has instead], ...]}. Over the automatic one, the second is
// a light of the film too: what is there is fitted to the screen as if it had that. In a fixed one it is of the screen.

export const POINTS = 16, LEAST = .001, MOST = 1e4;
const KNEE = .75;

/** What the points make of a light, both in PQ: a cubic between each two, that never turns back nor passes one */
export function through({p, fixed, peak}) {
  const px = [0], py = [0];
  for (const [film, shown] of p) {
    px.push(pq(film));
    py.push(shown > 0 ? pq(shown) : 0);
  }
  if (px.at(-1) < 1) {
    py.push(Math.max(fixed ? pq(peak) : 1, py.at(-1)));
    px.push(1);
  }
  const n = px.length, wide = [], rise = [];
  for (let i = 0; i + 1 < n; ++i) {
    wide.push(px[i + 1] - px[i]);
    rise.push((py[i + 1] - py[i]) / wide[i]);
  }
  const slope = px.map((_, i) => {
    if (!i || i === n - 1)
      return rise[i ? n - 2 : 0];
    const w1 = 2 * wide[i] + wide[i - 1], w2 = wide[i] + 2 * wide[i - 1];
    return rise[i - 1] > 0 && rise[i] > 0 ? (w1 + w2) / (w1 / rise[i - 1] + w2 / rise[i]) : 0;
  });
  return x => {
    if (x <= 0 || x >= 1)
      return py[x <= 0 ? 0 : n - 1];
    let at = 0;
    while (at + 2 < n && x >= px[at + 1])
      ++at;
    const w = wide[at], s = (x - px[at]) / w, u = 1 - s;
    return py[at] * (1 + 2 * s) * u * u + slope[at] * w * s * u * u + py[at + 1] * s * s * (3 - 2 * s) - slope[at + 1] * w * s * s * u;
  };
}
/** As it is up to the knee, and from there to most a curve that ends at peak */
export function rolled(x, knee, most, peak) {
  if (x <= knee || most <= peak)
    return Math.min(x, peak);
  const s = Math.min((x - knee) / (most - knee), 1), c = (most - knee) / (peak - knee) - 1;
  return knee + (peak - knee) * (1 + c) * s / (1 + c * s);
}
/** What the automatic curve is given for a light, in PQ; most: the brightest of the scene */
export function before(curve, most) {
  const f = through(curve), end = f(most);
  return x => rolled(f(x), KNEE * most, end, most);
}
/** What a fixed one shows on a screen that reaches peak, in PQ */
export function fixedOn(curve, peak) {
  const f = through(curve), drawn = pq(curve.peak), most = Math.max(drawn, peak);
  return x => rolled(Math.min(f(x), most), KNEE * peak, drawn, peak);
}

/** Between the values that a line has at the greys of the player: evenly spaced in PQ, the last one 10000 cd/m2 */
export const along = (line, x) => {
  const at = Math.max(0, Math.min(1, x)) * (line.length - 1), i = Math.min(Math.floor(at), line.length - 2);
  return mix(line[i], line[i + 1], at - i);
};
/** The other way: where a line that rises has a value; where it stays the same, the first place */
export function where(line, y) {
  const i = line.findIndex(v => v >= y);
  if (i < 0)
    return 1;
  return i ? (i - 1 + (y - line[i - 1]) / (line[i] - line[i - 1])) / (line.length - 1) : 0;
}
/**
 * The line of the player with another curve in the place of the one that it has: what is drawn while a finger moves, until
 * the player says its own. line: in PQ, with the curve `was` (or none); plain: the one of the mapping alone; at: {peak, most}
 */
export function guess(line, plain, was, curve, at) {
  const peak = pq(at.peak), most = Math.max(pq(at.most), peak), greys = line.map((_, i) => i / (line.length - 1));
  if (curve?.fixed)
    return greys.map(fixedOn(curve, peak));
  // (without the curve that it has, which is what the new one goes over)
  let under = x => along(line, x);
  if (was?.fixed)
    under = x => along(plain, x);
  else if (was) {
    const from = greys.map(before(was, most));
    under = x => {
      const i = from.findIndex(v => v >= x);
      return i < 0 ? line.at(-1) : i && from[i] > from[i - 1] ? mix(line[i - 1], line[i], (x - from[i - 1]) / (from[i] - from[i - 1])) : line[i];
    };
  }
  return curve ? greys.map(before(curve, most)).map(under) : greys.map(under);
}

/** Whether one would leave the film in the dark, which the player does not take: as CurveLeavesDark() of PictureByHand.h */
export function dark({p, peak}) {
  let [film, shown, out] = [0, 0, p.at(-1)?.[1] ?? 0];
  for (const [f, s] of p) {
    if (f >= 100) {
      out = f > film ? mix(shown, s, (100 - film) / (f - film)) : s;
      break;
    }
    [film, shown] = [f, s];
  }
  return out < Math.min(5, peak / 20);
}
/** Whether its points can be a curve: each one further than the last, and none lower */
export const rises = p => p.length > 0 && p.length <= POINTS && p.every(([f, s], i) => f > 0 && f <= MOST && s >= 0 && s <= MOST &&
  (!i || (f > p[i - 1][0] && s >= p[i - 1][1])));

const figure = v => String(+v.toFixed(v < 1 ? 4 : v < 100 ? 3 : v < 1000 ? 2 : 1));
/** As the player reads one (CurveOf()) */
export const written = ({fixed, peak, p}, name) => [fixed ? 'fixed' : 'over', figure(peak), p.map(one => one.map(figure).join(':')).join(','),
  name].join('|');
/** The points as text, to take somewhere else: a line for each one */
export const listed = p => p.map(one => one.map(figure).join(' ')).join('\n');
/** ... and from a text: two numbers in each line, however they are kept apart. null: it is no curve */
export function typed(text) {
  const lines = text.split(/[\n;|]+/).map(l => l.trim()).filter(l => /\d/.test(l) && !/^(#|\/\/)/.test(l));
  // (with a comma between them, or with one in each for its decimals)
  const all = lines.map(l => {
    const parts = l.split(/[\s:]+/).filter(Boolean);
    const two = parts.length === 1 ? parts[0].split(',') : parts.map(one => one.replace(/,$/, '').replace(',', '.'));
    return two.length === 2 ? two.map(Number) : [NaN, NaN];
  });
  all.sort((a, b) => a[0] - b[0]);
  // (from nothing to nothing is what every curve has)
  const p = all.filter(([f, s]) => f !== 0 || s !== 0);
  return p.every(one => one.every(Number.isFinite)) && rises(p) ? p : null;
}

// ------------------------------------------------------------------------------------------- the small picture

const LAST = 253; // of 255: past it the small picture has all the same white
/**
 * The light of the screen, in cd/m2, that a pixel (0 to 255) of the small picture stands for: {light, over: it is that or
 * more}. small: [the light of its white, from where HDR is taken down into it, what is taken down to that white]
 * (HadesScopesNumbers.h, SmallLight())
 */
export function lightOf(pixel, [white, knee, top]) {
  const over = top > 1 && Math.max(...pixel) > LAST;
  const rgb = pixel.map(v => Math.min(v, over ? LAST : 255) / 255).map(v => v <= .04045 ? v / 12.92 : ((v + .055) / 1.055) ** 2.4);
  const most = Math.max(...rgb), n = (top - knee) / (1 - knee);
  if (!most)
    return {light: 0, over};
  const was = top <= 1 || most <= knee ? most : knee + (top - knee) * (1 - (1 - (most - knee) / (1 - knee)) ** (1 / n));
  return {light: white * was / most * (.2126 * rgb[0] + .7152 * rgb[1] + .0722 * rgb[2]), over};
}

// ------------------------------------------------------------------------------------------- the colours

const by = (m, v) => m.map(r => r[0] * v[0] + r[1] * v[1] + r[2] * v[2]);
function inverse([[a, b, c], [d, e, f], [g, h, i]]) {
  const all = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
  return [[e * i - f * h, c * h - b * i, b * f - c * e], [f * g - d * i, a * i - c * g, c * d - a * f], [d * h - e * g, b * g - a * h, a * e - b * d]]
    .map(r => r.map(v => v / all));
}
const XYZ_2020 = [[1.716651, -.355671, -.253366], [-.666684, 1.616481, .015769], [.01764, -.042771, .942103]];
const TO_709 = [[1.660491, -.587641, -.07285], [-.12455, 1.1329, -.008349], [-.018151, -.100579, 1.11873]];
const LMS = [[1688, 2146, 262], [683, 2951, 462], [99, 309, 3688]].map(r => r.map(v => v / 4096));
const ICTCP = [[.5, .5, 0], [.80688476562, -1.6617431640625, .8548583984375], [4.378173828125, -4.24560546875, -.132568359375]];
const [LMS_BACK, ICTCP_BACK] = [inverse(LMS), inverse(ICTCP)];
/** x and y of CIE 1931 at a light: [T, P], how far it is from grey, and to which side */
export function side(x, y, light = 50) {
  const rgb = by(XYZ_2020, [x / y * light, light, (1 - x - y) / y * light]);
  return by(ICTCP, by(LMS, rgb).map(pq)).slice(1);
}
/** A colour of a page for one of those, so far to that side (degrees) */
export function paint(degrees, far, light = 60) {
  const a = degrees * Math.PI / 180, lms = by(ICTCP_BACK, [pq(light), far * Math.cos(a), far * Math.sin(a)]).map(nits);
  const rgb = by(TO_709, by(LMS_BACK, lms)).map(v => Math.max(v, 0)), most = Math.max(...rgb, 1e-6);
  return `rgb(${rgb.map(v => Math.round(255 * (v / most) ** (1 / 2.2))).join()})`;
}
