// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The colours of the look of Hades from a theme and an accent, as the TV works them out (guilib/HadesPalette.h and
// HadesStyle.h, with the same cases for both: tools/regress/kodi-host/look/cases.tsv), and what the page has of its own:
// the same look on light. Colours are [red, green, blue] of 0 to 255.
export const THEMES = [
  {id: 'SKINDEFAULT', name: 'Hades', hue: 262, depth: 0, accent: [75, 0]},
  {id: 'Lunar', name: 'Lunar', hue: 250, depth: .95, accent: [230, .5], lit: ['#D9F1FF', '#A7E4FF']},
  {id: 'Solar', name: 'Solar', hue: 55, depth: .7, accent: [75, .72], lit: ['#FFEAC7', '#FFC16C']},
  {id: 'Eclipse', name: 'Eclipse OLED', hue: 262, depth: 0, accent: [75, 0], black: true},
  {id: 'Aurora', name: 'Aurora', hue: 200, depth: .85, accent: [168, .62]}];
export const TONES = [[250, 0], [25, 62], [48, 70], [75, 72], [110, 60], [145, 58], [172, 62], [205, 62], [245, 62], [278, 62], [312, 60],
  [350, 62]];
export const GROUNDS = ['default', 'landscape', 'glow', 'slope', 'crown', 'horizon', 'curtains', 'dusk', 'plain',
  'drawing1', 'drawing2', 'drawing3', 'drawing4', 'drawing5', 'drawing6', 'drawing7'];
export const SHAPES = ['default', 'round', 'straight'], MOTIONS = ['default', 'soft', 'none'];

const gamma = v => v <= .0031308 ? 12.92 * v : 1.055 * v ** (1 / 2.4) - .055;
const linear = v => v <= .04045 ? v / 12.92 : ((v + .055) / 1.055) ** 2.4;
const between = (v, a, b) => Math.max(a, Math.min(b, v));

function light([l, c, h]) {
  const a = c * Math.cos(h * Math.PI / 180), b = c * Math.sin(h * Math.PI / 180);
  const x = (l + .3963377774 * a + .2158037573 * b) ** 3, y = (l - .1055613458 * a - .0638541728 * b) ** 3;
  const z = (l - .0894841775 * a - 1.2914855480 * b) ** 3;
  return [4.0767416621 * x - 3.3077115913 * y + .2309699292 * z, -1.2684380046 * x + 2.6097574011 * y - .3413193965 * z,
    -.0041960863 * x - .7034186147 * y + 1.7076147010 * z];
}
const shown = color => light(color).every(v => v >= -.0001 && v <= 1.0001);
/** The highest for which good() holds, between one with which it does and one with which it does not */
function highest(yes, no, good) {
  for (let i = 0; i < 16; ++i) {
    const middle = (yes + no) / 2;
    if (good(middle))
      yes = middle;
    else
      no = middle;
  }
  return yes;
}
/** In OKLCH, with the most chroma that a screen has for it */
export function rgb([l, c, h]) {
  if (!shown([l, c, h]))
    c = highest(0, c, v => shown([l, v, h]));
  return light([l, c, h]).map(v => Math.round(255 * gamma(between(v, 0, 1))));
}
export function lch(color) {
  const [r, g, b] = color.map(v => linear(v / 255));
  const x = Math.cbrt(.4122214708 * r + .5363325363 * g + .0514459929 * b), y = Math.cbrt(.2119034982 * r + .6806995451 * g + .1073969566 * b);
  const z = Math.cbrt(.0883024619 * r + .2817188376 * g + .6299787005 * b);
  const a = 1.9779984951 * x - 2.4285922050 * y + .4505937099 * z, d = .0259040371 * x + .7827717662 * y - .8086757660 * z;
  return [.2104542553 * x + .7936177850 * y - .0040720468 * z, Math.hypot(a, d), (Math.atan2(d, a) * 180 / Math.PI + 360) % 360];
}
/** The contrast of WCAG 2, 1 to 21 */
export function contrast(one, other) {
  const [a, b] = [one, other].map(color => color.map(v => linear(v / 255))).map(([r, g, b]) => .2126 * r + .7152 * g + .0722 * b);
  return (Math.max(a, b) + .05) / (Math.min(a, b) + .05);
}
export const bytes = hex => [1, 3, 5].map(at => Number('0x' + hex.slice(at, at + 2)));
export const hex = color => '#' + color.map(v => v.toString(16).padStart(2, '0')).join('').toUpperCase();
const vivid = (l, c, h, darkest) => shown([l, c, h]) ? l : highest(darkest, l, at => shown([at, c, h]));

/** What the colours are made from. accent: [hue, 0 to 1], or null for that of the theme */
export function lookOf(theme, accent) {
  const of = accent || theme.accent;
  return theme.depth > 0 || !accent ? {accent: of, hue: theme.hue, depth: theme.depth, black: !!theme.black, own: !!accent,
    lit: !accent && theme.lit}
    : {accent, hue: accent[0], depth: accent[1], black: !!theme.black, own: true};
}
/** A colour of the look as it comes, in this one. kind: what it is for (Kind of HadesPalette.h) */
export function color(from, kind, look) {
  const v = between(look.accent[1], 0, 1), s = between(look.depth, 0, 1), h = look.accent[0], [l] = lch(from);
  if (kind === 'ground')
    return look.black ? [0, 0, 0] : s > 0 ? rgb([l + .012 * s, .02 * s, look.hue]) : from;
  if (kind === 'surface')
    return s > 0 ? rgb([l + .016 * s, .032 * s, look.hue]) : from;
  if (!(v > 0))
    return kind === 'warm' && look.own ? [0xF7, 0xF6, 0xF2] : from;
  if (kind === 'text')
    return rgb([Math.min(1, l + .025 * v), .028 * v, h]);
  if (kind === 'light')
    return rgb([l - .075 * v, .055 * v, h]);
  if (kind === 'ink')
    return rgb([l + .02 * v, .035 * v, h]);
  if (kind === 'inksoft')
    return rgb([l - .13 * v ** 1.5, .045 * v, h]);
  const c = kind === 'focus' ? .01 * v + .13 * v ** 2.4 : .155 * v ** .9;
  return rgb([kind === 'focus' ? vivid(l - .115 * v * v, c, h, .72) : vivid(l - .055 * v, c, h, .775), c, h]);
}

// ------------------------------------------------------------------------------------------- the page

// what page.css takes, as it comes, and what each one is for ('': the same in every look)
const DARK = {bg: ['#08080A', 'ground'], paper: ['#F7F6F2', 'focus'], bright: ['#FFFFFF', 'focus'], silver: ['#C6C9D0', 'text'],
  ash: ['#9CA1AB', 'text'], light: ['#FFDEB3', 'warm'], ink: ['#0B0B0D', 'ink'], panel: ['#131417', 'surface'], up: ['#FFFFFF', 'light'],
  shade: ['#000000', ''], cold: ['#A9B4C8', ''], low: ['#B9C6DC', ''], mark: ['#FFDEB3', ''],
  other: ['#7FA6EE', '']}; // (the last four are of what is measured)
// ... and the greys that it names by what they are as it comes: one for each --g of its first lines
const GREYS = '0b0c0e 0c0d0f 0c0d10 0e0f12 15161a 15171c 17181c 17181d 1b1713 1b1c21 1c1d22 1d1e23 26282e 2a2b31 2a2c32 2a2c33 33363f 3a3c43 ' +
  '3a3f4b 44474e 4a4d55 4a4f5c 73777f 7c8290 80848d c5c8cf';
export const LEAST = 4.5;

/** The colours of the page: {bg: [r, g, b], ...}. white: for a light page */
export function pageColors(look, white = false) {
  const greys = GREYS.split(' ').filter(Boolean).map(grey => [grey, bytes('#' + grey)]);
  if (!white)
    return Object.fromEntries([...Object.entries(DARK).map(([name, [from, kind]]) => [name, kind ? color(bytes(from), kind, look) : bytes(from)]),
      // (Lunar and Solar were chosen by hand before all this: what is lit in them is as the TV has it)
      ...(look.lit ? [['paper', bytes(look.lit[0])], ['light', bytes(look.lit[1])]] : []),
      ...greys.map(([grey, from]) => ['g' + grey, color(from, lch(from)[0] < .5 ? 'surface' : 'text', look)])]);
  // The same hues on light: what is behind keeps a breath of that of the theme, and what is lit is as dark as it takes
  // to be read on it
  const s = Math.max(.25, look.depth), h = look.depth > 0 ? look.hue : 262, v = look.accent[1], own = v > 0 || look.own;
  const at = (l, c, hue = h) => rgb([l, c, hue]);
  const bg = at(.955, .012 * s), low = at(.915, .016 * s);
  const accent = own ? look.accent : [62, .62], c = accent[1] > 0 ? .15 * accent[1] ** .9 : 0;
  const lit = rgb([highest(.2, .72, l => contrast(rgb([l, c, accent[0]]), low) >= LEAST + .1), c, accent[0]]);
  const tint = own ? .03 * v : 0;
  // a card is lighter than what is behind it, and what is over a card is darker again
  const over = l => l < .19 ? .97 + .4 * (l - .13) : .995 - .85 * (l - .19);
  const said = .02 * s + tint / 2; // (how much colour the words have)
  return {bg, paper: at(.22, said), bright: at(.12, .01), silver: at(.38, said), ash: at(.47, said), light: lit, ink: at(.99, .004),
    panel: at(.995, .003 * s), up: at(.25, .03 * s), shade: at(.35, .03 * s), cold: at(.47, .06, 255), low: at(.45, .08, 255), mark: at(.5, .11, 62),
    other: at(.5, .13, 262),
    ...Object.fromEntries(greys.map(([grey, [r, g, b]]) => {
      const [l] = lch([r, g, b]);
      return ['g' + grey, l < .5 ? at(over(l), .014 * s) : at(l > .8 ? .38 : .56, .02 * s)];
    }))};
}

// ------------------------------------------------------------------------------------------- the code that people share

const LETTERS = '0123456789ABCDEFGHJKMNPQRSTVWXYZ', KIND = [0, 0, 1];
// what is in it, in its order: how many bits, and the most that Hades has of it
const PARTS = [['theme', 3, 4], ['own', 1, 1], ['hue', 9, 359], ['vivid', 7, 100], ['film', 1, 1], ['ground', 5, 15], ['shape', 2, 2],
  ['cards', 1, 1], ['text', 1, 1], ['motion', 2, 2]];
const bits = (value, size) => Array.from({length: size}, (_, i) => value >> (size - 1 - i) & 1);
const number = all => all.reduce((n, bit) => 2 * n + bit, 0);
/** The ten bits that say that it was copied well (CRC-10) */
const check = all => bits(all.reduce((crc, bit) => (crc << 1 & 0x3FF) ^ ((crc >> 9 ^ bit) & 1 ? 0x233 : 0), 0x3FF), 10);

/** of: the ten numbers of a look, in the order of PARTS */
export function code(of) {
  const all = [...KIND, ...PARTS.flatMap(([, size], i) => bits(of[i], size))];
  all.push(...check(all));
  return [0, 1, 2].map(three => [0, 1, 2].map(i => LETTERS[number(all.slice(5 * (3 * three + i)).slice(0, 5))]).join('')).join('-');
}
/** The ten numbers, or null: it is not a code, or of a Hades that has something that this one does not */
export function fromCode(text) {
  const letters = text.toUpperCase().replace(/[-\s]/g, '').replace(/O/g, '0').replace(/[IL]/g, '1');
  if (text.length > 24 || letters.length !== 9 || [...letters].some(l => !LETTERS.includes(l)))
    return null;
  const all = [...letters].flatMap(l => bits(LETTERS.indexOf(l), 5)), said = all.splice(35);
  if (check(all).join() !== said.join() || all.splice(0, 3).join() !== KIND.join())
    return null;
  const of = PARTS.map(([, size]) => number(all.splice(0, size)));
  return PARTS.every(([,, most], i) => of[i] <= most) && (of[1] || !of[2] && !of[3]) ? of : null;
}
