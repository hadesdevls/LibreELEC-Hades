// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What Kodi would answer to the page, for page_test.mjs: a house with a film on, a library, some profiles, an equalizer
// and three phones. In the shapes of xbmc/network/hadesweb (WebLibrary, WebSettings, WebPicture, WebSound, WebPc,
// Moments, Actions), in English or in Spanish: the names of the settings and their help are those of Kodi.
import {readFileSync} from 'node:fs';
import {before, fixedOn, nits, pq as inPq} from '../../../../../packages/mediacenter/hades-web/page/shape.js';

export const FILM = {s: 'play', title: 'First light', more: '2025', kind: 'video', t: 4679760, at: '@NOW', speed: 1, d: 7548000, seek: true,
  chapters: 6, chapter: 4, cover: 'a1'};

/** Something to look at: a harbour as light goes, made here. kind: another hour and another place */
export function scene(kind = 0) {
  const sky = [[.02, .05, .16], [.05, .02, .09], [.01, .06, .08], [.08, .04, .03], [.03, .03, .05]][kind % 5], low = [[.9, .34, .1], [.75, .2, .3], [.25, .55, .5],
    [1, .62, .25], [.5, .5, .62]][kind % 5], at = [.68, .3, .52, .8, .16][kind % 5];
  return (x, y) => {
    const water = y > .66, h = water ? 1.32 - y : y, glow = Math.max(0, h / .66) ** 3, d = Math.hypot((x - at) * 2.2, (h - .6) * 1.5);
    const land = !water && y > .5 + .16 * Math.abs(x - .12) * 2 + .02 * Math.sin(x * 40 + kind) && x < .34 + .06 * (kind % 3);
    const tower = x > .09 && x < .115 && y > .34 && y < .66, lamp = Math.hypot((x - .102) * 2.4, y - .33) < .016;
    const shine = (.9 * Math.exp(-((d / .05) ** 2)) + .35 * Math.exp(-((d / .2) ** 2))) * (water ? .25 + .5 * (Math.sin(y * 340) > .2) * (Math.abs(x - at) < .1) : 1);
    if (lamp)
      return [1, .92, .7];
    return [0, 1, 2].map(i => land || tower ? .004 + .006 * sky[i] : (sky[i] * (1 - glow) + low[i] * glow * .32) * (water ? .4 : 1) + shine * [1, .8, .5][i]);
  };
}
/** Its pixels (RGBA in base 64), to make a picture of them in a browser */
export function pixels(kind, width, height, lift = 0) {
  const f = scene(kind), out = Buffer.alloc(width * height * 4, 255);
  for (let y = 0; y < height; ++y)
    for (let x = 0; x < width; ++x)
      f(x / width, y / height).forEach((v, i) => out[(y * width + x) * 4 + i] = Math.round(255 * Math.min(1, Math.max(0, v + lift)) ** (1 / 2.2)));
  return out.toString('base64');
}
const pq = n => {
  const y = (Math.max(n, 0) / 10000) ** .1593017578125;
  return ((.8359375 + 18.8515625 * y) / (1 + 18.6875 * y)) ** 78.84375;
};
const LIMIT = 800, KNEE = 250;
/** What a display of 800 nits is given for a light of a film of so many */
function fitted(n, most) {
  const x = (n - KNEE) / (LIMIT - KNEE), last = (most - KNEE) / (LIMIT - KNEE);
  return most <= LIMIT || n < KNEE ? Math.min(n, LIMIT) : KNEE + (LIMIT - KNEE) * Math.min(1, x * (1 + x / last ** 2) / (1 + x));
}
/**
 * What the analyser would say of it, order 216, of a film that reaches so many nits (its graphs in base 64: page_sections.mjs
 * sends them beside it, as WebPicture.cpp does); and where it is at its limit
 */
export function measured(most = 1000, kind = 0) {
  const f = scene(kind), hist = new Float64Array(256), wave = new Float64Array(128 * 64), rgb = new Float64Array(3 * 128 * 64), chart = new Float64Array(4096);
  const histin = new Float64Array(256), cells = Buffer.alloc(128 * 72 / 4), all = {out: [], in: []};
  let high = 0, low = 0;
  for (let y = 0; y < 201; ++y)
    for (let x = 0; x < 512; ++x) {
      const film = f(x / 512, y / 201).map(v => Math.min(1, v) * most), c = film.map(n => fitted(n, most)), [r, g, b] = c;
      const light = .2627 * r + .678 * g + .0593 * b, was = .2627 * film[0] + .678 * film[1] + .0593 * film[2];
      const cell = Math.floor(y / 201 * 72) * 128 + (x >> 2), at = Math.max(...c) > LIMIT * .985 ? 1 : Math.max(...c) < .05 ? 2 : 0;
      high += at === 1;
      low += at === 2;
      if (at && !(cells[cell >> 2] >> (6 - (cell & 3) * 2) & 3))
        cells[cell >> 2] |= at << (6 - (cell & 3) * 2);
      ++hist[Math.min(255, Math.round(pq(light) * 255))];
      ++histin[Math.min(255, Math.round(pq(was) * 255))];
      all.out.push(light);
      all.in.push(was);
      ++wave[(x >> 2) * 64 + Math.min(63, Math.round(pq(light) * 63))];
      c.forEach((v, i) => ++rgb[(i * 128 + (x >> 2)) * 64 + Math.min(63, Math.round(pq(v) * 63))]);
      const [X, Y, Z] = [.4124 * r + .3576 * g + .1805 * b, .2126 * r + .7152 * g + .0722 * b, .0193 * r + .1192 * g + .9505 * b], sum = X + Y + Z || 1;
      ++chart[Math.min(63, Math.floor(Y / sum / .9 * 64)) * 64 + Math.min(63, Math.floor(X / sum / .8 * 64))];
    }
  const halves = list => {
    const most = Math.max(...list), four = [...list].map(v => v ? Math.max(1, Math.round(15 * (v / most) ** .4)) : 0);
    return Buffer.from(Array.from({length: list.length / 2}, (_, i) => four[2 * i] << 4 | four[2 * i + 1])).toString('base64');
  };
  const bars = list => {
    const tall = Math.max(...list.slice(4));
    return Buffer.from([...list].map(v => Math.min(255, Math.round(255 * Math.sqrt(v / tall))))).toString('base64');
  };
  const one = (list, more) => {
    const inOrder = list.sort((a, b) => a - b), share = n => +(100 * n / list.length).toFixed(1);
    return {t: 'PQ', c: 'BT.2020', scale: [0, 1, 0, 0], peak: +inOrder.at(-1).toFixed(1), p99: +inOrder[Math.floor(list.length * .99)].toFixed(1),
      avg: +(list.reduce((sum, v) => sum + v, 0) / list.length).toFixed(1), high: share(high), low: share(low), ...more};
  };
  // (from black to the brightest that this film has: only what it has is known)
  const curve = Array.from({length: 33}, (_, i) => most * (i / 32) ** 3).map(n => [n, fitted(n, most)]);
  const out = {state: 'on', late: 0, out: one(all.out), in: one(all.in, {high: 0}), limit: LIMIT, small: [203, .75, 2.5],
    at: [0, 127.78, 1000, 872.22, 2.3881], tvmaps: false, gpu: .11, sec: 4679.7, top: +pq(LIMIT).toFixed(4),
    marks: [0, 1, 10, 100, 203, 400, 1000].map(n => [+pq(n).toFixed(4), String(n)]), hist: bars(hist), histin: bars(histin), wave: halves(wave), rgb: halves(rgb),
    chart: halves(chart), curve, last: lastPictures(4679.7, most), past: [12.4, .3, most > 1000 ? 4.2 : 0]};
  return {told: {...out, rows: [0, 1]}, cells};
}
/** The light of the pictures of the last 12 seconds, as HadesScopesFrames.h says it: two cuts, and a light that turns */
export function lastPictures(end, most, long = 12, known = 7) {
  const count = Math.round(long * 24), out = Buffer.alloc(count * 8), code = n => Math.round(inPq(n) * 65534);
  let counted = most;
  for (let i = 0; i < count; ++i) {
    const s = i / 24 - long, film = most * (s < -8 ? .24 + .02 * Math.sin(s * 5) : s < -3.5 ? .05 + .012 * Math.sin(s * 3) : .82 + .16 * Math.sin(s * 2.2));
    counted = film > counted ? film : Math.max(film, counted * .965);
    [Math.round(i / 24 * 1000), known & 1 ? code(film) : 65535, known & 2 ? code(fitted(film, counted)) : 65535, known & 4 ? code(counted) : 65535]
      .forEach((v, k) => out.writeUInt16LE(v, i * 8 + k * 2));
  }
  return {s: end - long, f: out.toString('base64')};
}

/** What a correction does to a speaker, in dB from 20 Hz to 20 kHz: the peaks of a room taken down, and all of it lower */
export const curve = (peaks, lowered) => Array.from({length: 97}, (_, k) => {
  const f = 20 * 1000 ** (k / 96);
  return Math.round(100 * (peaks.reduce((sum, [at, db, wide]) => sum + db * Math.exp(-((Math.log2(f / at) / wide) ** 2)), 0) - lowered)) / 100;
});
/** The one in use, as WebRoom.cpp tells it */
export const CORRECTION = {name: 'Living room, March.wav', lowered: 3.2, rate: 48000, fits: true, refused: false, delay: 170, rates: [44100, 48000], used: 48000, speakers: [
  {n: 'FL', points: 65536, from: ['FL'], curve: curve([[42, -8, .35], [68, 3, .4], [125, -5, .3], [310, -2, .4], [9000, 1.5, 1.2]], 3.2)},
  {n: 'FR', points: 65536, from: ['FR'], curve: curve([[44, -7, .35], [80, 2.6, .4], [140, -6, .25], [350, -1.5, .4], [9000, 1.2, 1.2]], 3.2)},
  {n: 'FC', points: 65536, from: ['FC'], curve: curve([[70, -4, .5], [190, -3.5, .3], [2500, 1, .8]], 3.2)}, {n: 'LFE SL SR BL BR'}]};

// ---- the picture by hand (xbmc/network/hadesweb/WebHand.cpp)

const FINE = [['black', 'Black', 'Negro', -5, 5, .1, 0, 1, 'Raises or lowers what is almost black, for a display that hides the shadows or shows black as grey.',
  'Sube o baja lo que es casi negro, para una pantalla que esconde las sombras o que muestra el negro como gris.'],
['white', 'White', 'Blanco', -50, 0, .5, 0, 1, 'Reduces the maximum brightness. It cannot go above what your display can give.',
  'Reduce el brillo máximo. No puede pasar de lo que da tu pantalla.'],
['gamma', 'Gamma', 'Gamma', -.5, .5, .01, 0, 2, 'Higher: darker midtones, as on a display with a higher gamma. Black and white do not move.',
  'Más alto: tonos medios más oscuros, como en una pantalla con más gamma. El negro y el blanco no se mueven.'],
...[['red', 'Red', 'Rojo'], ['green', 'Green', 'Verde'], ['blue', 'Blue', 'Azul']].flatMap(([k, en, es]) => [
  [k, `${en}, in the light`, `${es}, en las luces`, -20, 20, .1, 0, 1, 'How much of this colour there is in the bright part of the picture. More of one means less of the other two: nothing goes past the maximum.',
    'Cuánto hay de este color en la parte clara de la imagen. Más de uno significa menos de los otros dos: nada pasa del máximo.'],
  [`${k}low`, `${en}, in the dark`, `${es}, en lo oscuro`, -5, 5, .1, 0, 1, 'How much of this colour there is next to black. It fades towards white, where it does nothing.',
    'Cuánto hay de este color cerca del negro. Se va apagando hacia el blanco, donde no hace nada.']]),
['temperature', 'White temperature', 'Temperatura del blanco', 4000, 10000, 50, 6500, 0, 'Lower: a warmer white. Higher: a bluer white. The white of films is 6500 K.',
  'Más bajo: un blanco más cálido. Más alto: más azulado. El blanco de las películas es 6500 K.'],
['tint', 'White tint', 'Matiz del blanco', -20, 20, .5, 0, 1, 'Makes white greener or more magenta.', 'Hace el blanco más verde o más magenta.']];
/** The shape of the screen, as it says it there: with nothing set, and with the values that are given */
export function shape(l = 0, values = {}) {
  const w = (...both) => both[l] ?? both[0], edge = w('How much of the picture is not seen at this edge of your screen. Nothing is drawn there: the film becomes a little smaller and stays whole.',
    'Cuánta imagen no se ve en este borde de tu pantalla. Ahí no se dibuja nada: la película se hace un poco más pequeña y sigue entera.');
  return {values: [['shape', w('Screen shape', 'Forma de la pantalla'), w('For a projector screen wider than 16:9, or a screen whose edges are hidden. The film is fitted whole in it.',
    'Para una pantalla de proyector más ancha que 16:9, o una pantalla con los bordes tapados. La película entra entera en ella.'), 400], ['at', w('Screen position', 'Su sitio'),
    w('Where your screen is within the picture that the projector sends, when that picture is taller than the screen.', 'En qué parte de la imagen que envía el proyector está tu pantalla, cuando esa imagen es más alta que la pantalla.'), 2],
  ['top', w('Hidden at the top', 'Tapado arriba'), edge, 15], ['bottom', w('Hidden at the bottom', 'Tapado abajo'), edge, 15], ['left', w('Hidden at the left', 'Tapado a la izquierda'), edge, 15],
  ['right', w('Hidden at the right', 'Tapado a la derecha'), edge, 15],
  ['smaller', w('Shrink native Dolby Vision to fit', 'Reducir Dolby Vision nativo'), w('For a film in native Dolby Vision that does not fit your screen at its own size, such as a 16:9 film on a 2.35:1 screen.',
    'Para una película en Dolby Vision nativo que no cabe en tu pantalla a su tamaño, como una de 16:9 en una pantalla de 2.35:1.'), 1]].map(([k, n, h, hi]) => ({k, n, h, v: values[k] ?? 0, hi})), sold: [185, 200, 220, 235, 237, 239, 240, 255, 276],
  whole: w('Full picture', 'Imagen completa'), at: [w('Centre', 'Centro'), w('Top', 'Arriba'), w('Bottom', 'Abajo')], least: 100, frame: [3840, 2160, 0, 0, 1000, 1000]};
}
/** What the player says of it (order 210): with nothing of it set, and with what is given */
export function byHand(l = 0, {sdr = {}, hdr = {}, screen = {}, ...more} = {}) {
  const centre = Object.fromEntries(FINE.map(one => [one[0], one[6]]));
  const of = ({v, ...rest}) => ({v: {...centre, ...v}, bad: false, ...rest});
  return {kind: 'hdr', display: 'LG TV SSCR2', kept: true, words: FINE.map(([k, en, es, lo, hi, st, c, dec, h, hes]) => ({k, n: l ? es : en, h: l ? hes : h, lo, hi, st, c, dec})),
    screen: shape(l, screen), curves: [], bad: false, now: 0, most: 32, points: 16, ...more, sdr: of(sdr), hdr: of(hdr)};
}
const GREYS = Array.from({length: 97}, (_, i) => i / 96), light = v => +nits(v).toPrecision(4);
/** The automatic curve of a film that reaches so far, on a screen of 800 nits */
const automatic = (most, peak = 800) => GREYS.map(nits).map(n => n < peak * .3 || most <= peak ? Math.min(n, peak)
  : peak * .3 + peak * .7 * (1 - Math.exp(-Math.min(n - peak * .3, most - peak * .3) / peak * 1.9)) / (1 - Math.exp(-(most / peak - .3) * 1.9)));
/** The lines that it says (order 213) with a curve, or with none; of: another peak; beside: the curves of two profiles */
export function lines(curve = null, of = 0, ...beside) {
  const line = (one, most) => {
    const auto = automatic(most).map(inPq), at = v => auto[Math.min(95, Math.floor(v * 96))] * (1 - v * 96 % 1) + auto[Math.min(95, Math.floor(v * 96)) + 1] * (v * 96 % 1);
    return (!one ? GREYS.map(at) : one.fixed ? GREYS.map(fixedOn(one, inPq(800))) : GREYS.map(before(one, inPq(most))).map(at)).map(light);
  };
  return {peak: 800, black: 0, most: 1000, sdr: false, scene: false, own: false, trims: true, ...curve && {curve: {...curve, id: 0, n: '0'}}, now: line(curve, 1000), auto: line(null, 1000), ...of && {other: line(curve, of)},
    beside: beside.map(one => line(one, 1000))};
}

/** language: 0 English, 1 Spanish */
/** The screens of the guide of a colour meter, as Kodi says them (hades-meter/guide_test.cpp writes them): by their names */
const GUIDED = JSON.parse(readFileSync(new URL('./sheets.json', import.meta.url), 'utf8'));
export const guided = (l = 0) => GUIDED[l ? 'es_es' : 'en_gb'];

/**
 * What is heard now, order 218 (WebHeard.cpp): twelve speakers, the music over the voices. levels: of each one, as it is
 * measured now; more: anything else of it
 */
const HEARD = {FL: -17, FC: -23, FR: -18, LFE: -21, SL: -26, SR: -25, BL: -31, BR: -30, TFL: -34, TFR: -33, TBL: -120, TBR: -120};
export const levels = is => Object.entries(is).map(([n, l]) => ({n, l, p: Math.max(-120, l + 9), h: l > -100 ? l + 12 : null, q: l > -100 ? 0 : 4210}));
export function listened(is = {}, more = {}) {
  return {from: 'output', told: 'covered', at: levels({...HEARD, ...is}), layout: '7.1.4', headphones: false, time: 5000, now: -19.4, whole: -23.2, range: 14.3,
    measured: 4210, lowered: 0, voices: 0, next: 1, peak: -.4, deep: 24, cut: 0, ...more};
}
/** The same film decoded for a room of 5.1: the track beside what goes out, and the setting that is why */
export const mixed = (l = 0, more = {}) => ({...listened(), at: levels({FL: -15, FC: -22, FR: -16, LFE: -21, SL: -23, SR: -22}), layout: '5.1',
  track: levels(HEARD).map(({n, l: level, h}) => ({n, l: level, h})), tracklayout: '7.1.4', changed: l ? 'Mezclado para tus altavoces' : 'Mixed for your speakers', heights: true,
  fix: {id: 'audiooutput.passthrough', n: l ? 'Permitir el paso directo' : 'Allow passthrough', help: '', k: 'bool', v: 'false', d: 'false', off: false, o: []}, ...more});
/** ... and one of twenty-four, that few rooms have */
export const many = () => listened({}, {layout: '13.2.9', at: levels({FL: -17, FR: -18, FC: -23, LFE: -21, BL: -31, BR: -30, FLOC: -28, FROC: -27, BC: -35, SL: -26, SR: -25, TC: -36,
  TFL: -34, TFC: -39, TFR: -33, TBL: -38, TBC: -44, TBR: -37, LFE2: -24, TSL: -41, TSR: -40, BFC: -46, BFL: -43, BFR: -42})});
/** How loud each second was, order 223: heard from its first minute on, up to where the film is; and its peak and its bass */
export const loudOf = from => {
  const l = Array.from({length: Math.max(0, 2890 - from)}, (_, i) => {
    const s = i + from, peak = (at, wide, up) => up * Math.exp(-(((s - at) / wide) ** 2));
    return s < 40 || s > 1700 && s < 1760 ? null
      : +(-31 + 4 * Math.sin(s / 47) + 3 * Math.sin(s / 11.3) + 2 * Math.sin(s * 1.7) + peak(610, 45, 15) + peak(1540, 60, 19) + peak(2480, 80, 13)).toFixed(1);
  });
  return {from, d: 6900, l, p: l.map(v => v === null ? null : +Math.min(-.4, v + 14).toFixed(1)), b: l.map(v => v > -20 ? 24 : 0), c: l.map(() => 0), peak: -.4, deep: 24, cut: 0};
};

export function answers(l = 0) {
  const w = (...both) => both[l] ?? both[0];
  const brief = (id, en, es, more = {}) => ({id, t: w(en, es), dir: false, art: true, show: '', ep: '', y: 2024, at: 0, of: 6900, seen: false, ...more});
  const films = [brief(1, 'First light', 'Primera luz', {y: 2025, at: 4680, of: 7548}), brief(2, 'The salt road', 'El camino de la sal', {y: 2023, at: 1500, of: 6600}),
    brief(3, 'North of here', 'Al norte de aquí', {show: w('Long winter', 'Invierno largo'), ep: '2x04', of: 3100, at: 900}),
    brief(4, 'A house in the wind', 'Una casa al viento', {y: 2022}), brief(5, 'Eleven harbours', 'Once puertos', {y: 2021, seen: true}),
    brief(6, 'Paper lanterns', 'Farolillos de papel', {y: 2024}), brief(7, 'The keeper of bells', 'El guardián de las campanas', {y: 2019}),
    brief(8, 'Documentaries', 'Documentales', {dir: true, y: 0, of: 0, art: false})];
  const bool = (id, n, h, v, d, more) => ({id: `videoscreen.${id}`, n, h, l: 3, v: String(v), d: String(d), k: 'bool', ...more});
  const pick = (id, n, h, v, d, o, more) => ({id: `videoscreen.${id}`, n, h, l: 3, v: String(v), d: String(d), k: 'pick', o: o.map((one, i) =>
    Array.isArray(one) ? one : [String(i), one]), ...more});
  const slide = (id, n, h, v, d, min, max, step, say, more) => ({id: `videoscreen.${id}`, n, h, l: 3, v: String(v), d: String(d), k: 'slide', min, max,
    step, say, ...more});
  const curves = [w('Spline (the most faithful)', 'Spline (la más fiel)'), 'BT.2390', 'BT.2446a', w('Mobius', 'Mobius'), w('Reinhard', 'Reinhard'),
    w('Spline, shadows kept', 'Spline, sombras conservadas')];
  const S = {
    lift: slide('hadesdvblacklift', w('Raise near-black tones (Dolby Vision, not the most faithful)', 'Aclarar el negro (Dolby Vision, no es lo más fiel)'),
      w('For experts, and not the most faithful: it changes the picture.', 'Para expertos, y no es lo más fiel: cambia la imagen.'), 0, 0, 0, 64, 1, ['', '', 0]),
    brighter: pick('hadesdvbrighter', w('Brighter than mastered, standard Dolby Vision (not the most faithful)', 'Más luz que en el máster, Dolby Vision estándar'),
      w('For experts, and not the most faithful: it changes the picture.', 'Para expertos, y no es lo más fiel: cambia la imagen.'), 0, 0,
      [w('Off', 'Apagado'), w('Highlights', 'Luces altas'), w('Highlights and mid-tones', 'Luces altas y tonos medios')]),
    curve: pick('hadesdvllcurve', w('Tone mapping curve', 'Curva de ajuste de tonos'), w('How the light that your screen does not reach is fitted into it.',
      'Cómo se ajusta la luz a la que tu pantalla no llega.'), 0, 0, curves),
    sdr: pick('hadesdvsdrcurve', w('HDR to SDR: Dolby Vision tone mapping curve', 'HDR a SDR: curva de Dolby Vision'), w('The curve for Dolby Vision on a display that is not HDR.',
      'La curva para Dolby Vision en una pantalla sin HDR.'), 5, 0, curves),
    cm: bool('hadesdvcm40', w('Dolby Vision: new tone mapping (v4.0)', 'Dolby Vision: ajuste de tonos nuevo (v4.0)'), w('Uses the newer way of Dolby where the video has its data.',
      'Usa la forma más nueva de Dolby donde el vídeo trae sus datos.'), true, true),
    light: pick('hadeshdr10brightness', w('HDR10 mapped: brightness', 'HDR10 ajustado: brillo'), w('Where Hades maps an HDR10 video itself.',
      'Donde Hades ajusta él mismo un vídeo HDR10.'), 0, 0, [w('As mastered', 'Como se masterizó'), w('Highlights first', 'Primero lo brillante'), w('Brighter', 'Más claro')]),
    detail: bool('hadeshdr10highlights', w('HDR10 mapped: highlight detail', 'HDR10 ajustado: detalle en lo brillante'), w('Gives back some of the fine detail that the compression flattens.',
      'Devuelve parte del detalle fino que la compresión aplana.'), false, false),
    bands: pick('hadesdeband', w('Reduce banding in 8-bit SDR videos', 'Reducir las bandas de los vídeos SDR de 8 bits'), w('Skies, fog and dark walls of SDR videos often show steps of colour.',
      'Los cielos, la niebla y las paredes oscuras de los vídeos SDR suelen mostrar escalones de color.'), 0, 0, [w('Off', 'Apagado'), w('Automatic', 'Automático')], {l: 2}),
    edges: bool('hadeschromaedges', w('Cleaner colour edges', 'Bordes de color más limpios'), w('Most videos store their colour at half the size of the picture.',
      'Casi todos los vídeos guardan el color a la mitad del tamaño de la imagen.'), true, true),
    sharp: slide('hadessharpness', w('Sharpness', 'Nitidez'), w('Strengthens the fine detail once the picture has the size of the screen.',
      'Refuerza el detalle fino cuando la imagen ya tiene el tamaño de la pantalla.'), 0, 0, 0, 100, 10, ['', ' %', 0], {l: 4, only: true}),
    hdr1080: bool('hadesdv1080', w('Dolby Vision at 1080p', 'Dolby Vision a 1080p'), w('For a display or a connection that has Dolby Vision but no 4K mode at the rate of the video.',
      'Para una pantalla o una conexión con Dolby Vision pero sin modo 4K a la frecuencia del vídeo.'), false, false, {tv: true}),
    native: bool('hadesdvnative', w('Native Dolby Vision output', 'Salida nativa de Dolby Vision'), w('Sends Dolby Vision to a TV that takes it, as its maker asks. Off: HDR10 or SDR go out instead.',
      'Envía Dolby Vision a una tele que lo admite, como pide su fabricante. Apagado: sale HDR10 o SDR.'), true, true, {l: 2, black: true}),
    peak: slide('hadesdvhdr10peak', w('Display peak brightness', 'Brillo máximo de la pantalla'), w('What your display reaches, in nits.', 'Hasta dónde llega tu pantalla, en nits.'), 800, 1000,
      100, 4000, 50, ['', ' cd/m2', 0]),
    white: slide('hadesguiwhite', w('Menu and subtitle brightness in HDR', 'Brillo de los menús y subtítulos en HDR'), w('How bright the menus and the text subtitles are while the TV is in HDR.',
      'Cuánto brillan los menús y los subtítulos de texto con la tele en HDR.'), 60, 100, 10, 200, 5, ['', ' %', 0], {l: 2}),
    level: {id: 'audiooutput.hadesdrc', n: w('Dynamic range compression (Dolby Digital)', 'Compresión de rango dinámico (Dolby Digital)'), h: '', l: 2, v: '100', d: '100', k: 'slide', min: 0,
      max: 100, step: 10, say: ['', ' %', 0]},
    centre: {id: 'audiooutput.hadescentrelevel', n: w('Centre channel level when downmixing', 'Nivel del canal central al mezclar'), h: '', l: 2, v: '3', d: '0', k: 'slide', min: -6, max: 12, step: 0.5,
      say: ['', ' dB', 1]},
    upmix: {id: 'audiooutput.stereoupmix', n: w('Stereo upmix', 'Estéreo por todos los altavoces'), h: '', l: 2, v: 'false', d: 'false', k: 'bool'},
    colour: {id: 'subtitles.colorpick', n: w('Colour', 'Color'), h: w('The colour of the letters.', 'El color de las letras.'), l: 2, v: 'FFFFFFFF', d: 'FFFFFFFF', k: 'color'},
    langs: {id: 'subtitles.languages', n: w('Languages to download subtitles for', 'Idiomas para descargar subtítulos'), h: '', l: 1, v: ['English'], d: ['English'], k: 'many', sep: ',',
      o: [['English', w('English', 'Inglés')], ['Spanish', w('Spanish', 'Español')], ['French', w('French', 'Francés')]]},
  };
  // (what is only in the picture by hand: the film, to your taste)
  const percent = ['', ' %', 0, true], turns = ['', '°', 0, true], names6 = [['red', 'reds', 'los rojos'], ['yellow', 'yellows', 'los amarillos'], ['green', 'greens', 'los verdes'],
    ['cyan', 'cyans', 'los cianes'], ['blue', 'blues', 'los azules'], ['magenta', 'magentas', 'los magentas']];
  const BLACK = w('Black and the maximum do not change.', 'El negro y el máximo no cambian.');
  const only6 = w('Affects only that colour, with a smooth transition to the ones beside it. Greys and whites do not change.', 'Afecta solo a ese color, con una transición suave hacia los que tiene al lado. Los grises y los blancos no cambian.');
  const FILM24 = [slide('hadesmapmidtones', w('Midtones', 'Medios'), `${w('Makes faces and rooms darker or brighter.', 'Oscurece o aclara las caras y las habitaciones.')} ${BLACK}`, 0, 0, -100, 100, 5, percent),
    slide('hadesmapshadows', w('Shadows', 'Sombras'), w('Hides or reveals the detail in what is almost black.', 'Oculta o muestra el detalle de lo que es casi negro.'), 0, 0, -100, 100, 5, percent),
    slide('hadesmapshoulder', w('Highlights', 'Luces'), w('Adjusts the tones just below the maximum. The maximum does not change.', 'Ajusta los tonos justo por debajo del máximo. El máximo no cambia.'), 0, 0, -100, 100, 5, percent),
    slide('hadesmapstart', w('Highlight compression start', 'Inicio de la compresión de las altas luces'), w('Lower: earlier, with more detail in the highlights and a dimmer picture.', 'Más bajo: antes, con más detalle en las altas luces y una imagen algo más oscura.'), 0, 0, -100, 100, 5, percent),
    slide('hadesmapcolour', w('Highlight colour', 'Color de las altas luces'), w('Lower: the brightest highlights turn white, as on film stock. Higher: they keep more of their own colour.', 'Más bajo: las luces más brillantes se vuelven blancas, como en el celuloide. Más alto: conservan más de su color.'), 0, 0, -100, 100, 5, percent),
    pick('hadescurve', w('Your curve', 'Tu curva'), '', 0, 0, [w('Automatic', 'Automática')]),
    pick('hadesscenerise', w('Time to adapt to brighter light', 'Tiempo de adaptación a más luz'), w('How long the picture takes to settle when something brighter appears within a measured HDR10 scene.', 'Cuánto tarda la imagen en estabilizarse cuando aparece algo más brillante dentro de una escena HDR10 medida.'),
      0, 0, [['0', w('At once', 'Inmediato')], ['500', '0.5 s'], ['1000', '1.0 s'], ['2000', '2.0 s'], ['4000', '4.0 s']]),
    pick('hadesscenefall', w('Time to adapt to dimmer light', 'Tiempo de adaptación a menos luz'), w('How long the picture takes to become brighter again when that light disappears within the same scene.', 'Cuánto tarda la imagen en volver a aclararse cuando esa luz desaparece dentro de la misma escena.'),
      0, 0, [['0', w('At the next scene', 'En la escena siguiente')], ['1000', '1.0 s'], ['2000', '2.0 s'], ['4000', '4.0 s'], ['8000', '8.0 s']]),
    pick('hadesfilmpeak', w('Film peak brightness', 'Brillo máximo de la película'), w('Corrects an HDR10 film whose metadata give a peak that is too low or too high.', 'Corrige una película HDR10 cuyos metadatos indican un pico demasiado bajo o demasiado alto.'), 0, 0,
      [['0', w('From the film', 'El de la película')], ...[600, 1000, 2000, 4000, 10000].map(n => [String(n), `${n} cd/m2`])]),
    pick('hadesraisedblack', w('Films with grey blacks', 'Películas con negros grisáceos'), w('For films mastered with a black that is too light, in which no scene is ever truly dark. Hades learns the black over several minutes and many scenes, never from a single one, so a foggy scene stays as it is.',
      'Para películas masterizadas con un negro demasiado claro, en las que ninguna escena es oscura de verdad. Hades aprende el negro durante varios minutos y muchas escenas, nunca de una sola, así que una escena con niebla se queda como está.'), 0, 0, [w('Keep as is', 'Dejar como está'), w('Detect and correct', 'Detectar y corregir')]),
    slide('hadessaturation', w('Saturation', 'Saturación'), w('Sets how strong the colours of the film are. Greys and whites never change.', 'Ajusta la fuerza de los colores de la película. Los grises y los blancos no cambian nunca.'), 0, 0, -100, 100, 1, percent),
    slide('hadeshue', w('Hue', 'Tono'), w('Shifts all the colours at once: reds towards orange and greens towards blue, or the other way round.', 'Desplaza todos los colores a la vez: los rojos hacia el naranja y los verdes hacia el azul, o al revés.'), 0, 0, -30, 30, 1, turns),
    ...names6.flatMap(([k, en, es]) => [slide(`hadessat${k}`, w(`Saturation of the ${en}`, `Saturación de ${es}`), only6, 0, 0, -100, 100, 1, percent),
      slide(`hadeshue${k}`, w(`Hue of the ${en}`, `Tono de ${es}`), w('Shifts that colour towards the ones beside it and leaves the rest unchanged.', 'Desplaza ese color hacia los que tiene al lado y deja los demás como están.'), 0, 0, -30, 30, 1, turns)])];
  const category = (id, n, groups) => ({id, n, level: 3, groups: groups.map(([name, ...some]) => ({n: name, s: some}))});
  const dv = category('system.dolbyvision', 'Dolby Vision', [['Dolby Vision', S.native, S.lift, S.brighter, S.curve, S.cm, S.hdr1080],
    [w('HDR on displays without Dolby Vision, and projectors', 'HDR en pantallas sin Dolby Vision, y proyectores'), S.peak]]);
  const hdr = category('system.hdr', 'HDR', [[w('Menus and subtitles in HDR', 'Menús y subtítulos en HDR'), S.white], [w('SDR output', 'Salida SDR'), S.sdr]]);
  const audio = category('system.audio', w('Audio', 'Audio'), [[w('Audio Decoder', 'Decodificador de audio'), S.level, S.centre, S.upmix]]);
  const subs = category('player.subtitles', w('Subtitles', 'Subtítulos'), [[w('Styles for text based subtitles', 'Estilos de los subtítulos de texto'), S.colour, S.langs]]);
  const names = [['player.videoplayer', w('Videos', 'Vídeos')], ['system.dolbyvision', 'Dolby Vision'], ['system.hdr', 'HDR'], ['system.display', w('Display', 'Pantalla')],
    ['system.television', w('Television', 'Televisor')], ['system.projector', w('Projector', 'Proyector')], ['system.picturecalibration', w('Picture calibration', 'Calibración de imagen')], ['system.audio', 'Audio'],
    ['player.language', w('Language', 'Idioma')], ['player.subtitles', w('Subtitles', 'Subtítulos')]];
  const finds = [dv, hdr, audio, subs].flatMap(c => c.groups.flatMap(g => g.s.map(s => [s.id, names.findIndex(n => n[0] === c.id), s.n, s.h, s.l,
    JSON.stringify(s.v) !== JSON.stringify(s.d)])));
  const own = (s, from, here, use = s.v) => ({...s, own: s.v, use: s.k === 'bool' ? use === 'true' : +use, from, here});
  const facts = {'sum.head': 'dv', 'sum.code': 'ok', 'sum.vbadge': 'Dolby Vision, FEL', 'sum.abadge': 'Dolby TrueHD Atmos', 'video.size': '3840x2160', 'dv.transport': 'source',
    'dv.reason': '', 'out.signal': 'dv', 'out.mode': '3840x2160 @ 23.976', 'out.depth': '8', 'out.depthkind': 'dv', 'out.link': 'tmds', 'out.tmdsmhz': '297', 'out.pixelformat': 'rgb',
    'out.linkformat': 'RGB', 'out.connector': 'HDMI-A-1', 'out.driver': 'nvidia-drm 620.85.02', 'out.colorspace': 'Default', 'out.display': 'LG TV SSCR2', 'out.vrr': 'dv',
    'tv.hdr': 'HDR10, HLG', 'tv.dv': 'stdll', 'tv.dvversion': '2', 'tv.vrrmin': '48', 'tv.vrrmax': '120', 'tv.frl': 'frl', 'tv.frllanes': '4', 'tv.frlgbps': '12',
    'tv.audio': 'Dolby TrueHD, DTS-HD, PCM 7.1', 'tv.features': 'ALLM, QMS', 'tv.path': 'through', 'audio.path': 'bitstream'};
  // (a projector of JVC that is on, asked for by somebody who looks: xbmc/network/hadesweb/WebProjector.cpp)
  const LEVELS = [['0', w('Low', 'Bajo')], ['2', w('Mid', 'Medio')], ['1', w('High', 'Alto')]], SWITCH = [['0', w('Off', 'Apagado')], ['1', w('On', 'Encendido')]];
  const MODES = [['01', 'Cinema'], ['03', 'Natural'], ['04', 'HDR10', 1], ['0B', 'Frame Adapt HDR'], ['14', 'HLG'], ['15', 'HDR10+'], ['17', 'Filmmaker Mode'], ['0C', 'User 1']];
  const thing = (id, en, es, more) => ({id, n: w(en, es), at: {mode: 'picture', gamma: 'picture', hdrlevel: 'picture', eshift: 'picture', latency: 'more', stereo: 'more', mask: 'lens', lenslock: 'aid', pattern: 'aid'}[id] ?? 'light', ...more});
  const ofIt = [thing('light', 'Light output', 'Potencia de la luz', {values: LEVELS}), thing('laser', 'Laser power (number)', 'Potencia del láser (número)', {least: 109, most: 219}),
    thing('dynamic', 'Dynamic light control', 'Control dinámico de la luz', {values: [['0', w('Off', 'Apagado')], ['1', w('Low', 'Bajo')], ['3', w('Balanced', 'Equilibrado')], ['2', w('High', 'Alto')]]}),
    thing('black', 'Deep Black', 'Negro profundo', {values: SWITCH, sw: ['0', '1']}), thing('gamma', 'Gamma', 'Gamma', {values: [['00', '2.2'], ['08', '2.4'], ['15', 'HDR (auto)'], ['04', 'Custom 1']]}),
    thing('hdrlevel', 'HDR level', 'Nivel de HDR', {values: [['0', 'Auto'], ['1', '-2'], ['2', '-1'], ['3', '0'], ['4', '1'], ['5', '2']]}),
    thing('eshift', 'e-shift (more pixels)', 'e-shift (más píxeles)', {values: SWITCH, sw: ['0', '1']}), thing('latency', 'Low latency', 'Baja latencia', {values: SWITCH, sw: ['0', '1']})];
  const at = {light: '2', laser: 160, dynamic: '3', black: '1', gamma: '15', hdrlevel: '0', eshift: '1', latency: '0', stereo: '1', mask: '2', lenslock: '0', pattern: '0'};
  const beam = {rev: 7, brand: 'JVC', allowed: true, model: 'B8A2', state: w('On', 'Encendido'), power: 'on', problem: false, switch: true, mine: true, reading: false, lens: 0,
    items: [thing('mode', 'Picture mode', 'Modo de imagen', {values: MODES, v: '0B', t: 'Frame Adapt HDR'}), ...ofIt, thing('stereo', '3D', '3D', {values: [['0', '2D'], ['1', 'Auto'], ['3', 'Side By Side'], ['4', 'Top and Bottom']]}), thing('mask', 'Edge masking', 'Enmascarar los bordes', {values: [['2', w('Off', 'Apagado')], ['1', w('On', 'Encendido')]], sw: ['2', '1']}),
      thing('lenslock', 'Lens lock', 'Bloqueo de la lente', {values: SWITCH, sw: ['0', '1']}), thing('pattern', 'Lens test pattern', 'Patrón de prueba de la lente', {values: SWITCH, sw: ['0', '1']})]
      .map(i => i.id in at ? {...i, v: at[i.id], t: i.values?.find(v => v[0] === at[i.id])?.[1] ?? String(at[i.id])} : i),
    memories: ['16:9', '2.40:1', '2.76:1', '1.85:1', '4:3', '6', '7', '8', '9', '10'], hours: 1284, in: {w: 3840, h: 2160, r: 2398, depth: '12', space: '4:2:2', colorimetry: 'BT.2020', hdr: 'HDR10'},
    out: {w: 3840, h: 2160, r: 2398, signal: 'pq', depth: '12', space: 'ycbcr422'}, may: ofIt, kinds: [['sdr', w('SDR video', 'Vídeo SDR'), '01', {light: ['0', w('Low', 'Bajo')]}],
      ['hdr10', 'HDR10', '0B', {light: ['1', w('High', 'Alto')], laser: [180, '180']}], ['hlg', 'HLG', '14', {}], ['dv', 'Dolby Vision', '-1', {}]].map(([id, n, v, extras]) => ({id, n, mode: pick(`hadesprojectormode${id}`,
      n, '', v, '-1', [['-1', w('Keep as is', 'Dejar como está')], ...MODES.map(m => m.slice(0, 2))]), extras}))};
  const lamps = category('system.projector', w('Projector', 'Proyector'), [[w('Projector', 'Proyector'), bool('hadesprojectorlens', w('Lens memory by the shape of the film', 'Memoria de lente según la forma'), '', true, false),
    bool('hadesprojectorpoweron', w('Turn on with the PC', 'Encender con el PC'), '', false, false), bool('hadesprojectorpoweroff', w('Turn off with the PC', 'Apagar con el PC'), '', false, false),
    bool('hadesprojectorstereo', w('Switch the projector to 3D', 'Poner el proyector en 3D'), '', true, true),
    bool('hadesprojectorhours', w('Light source hours reminder', 'Avisos de las horas de su luz'), '', true, false)]]);
  // (a television of LG with its code, that shows Dolby Vision from this PC: xbmc/network/hadesweb/WebTv.cpp)
  const TVMODES = [['vivid', 'Vivid'], ['normal', 'Standard'], ['cinema', 'Cinema'], ['filmMaker', 'FILMMAKER MODE'], ['game', 'Game']];
  const amount = (id, en, es, v, least = 0, most = 100) => ({id, n: w(en, es), v, least, most});
  const tv = {name: 'LG OLED65C5', brand: 'LG', state: 'HDMI 2, Dolby Vision, Cinema', problem: false, asking: false, ours: true, code: false, off: true, on: false, here: false, notes: [], facts: [],
    items: [{id: 'mode', n: w('Picture mode', 'Modo de imagen'), v: 'cinema', t: 'Cinema', values: TVMODES}, amount('backlight', 'Panel brightness', 'Brillo del panel', 100),
      amount('contrast', 'Contrast', 'Contraste', 100), amount('black', 'Black level', 'Nivel de negro', 50), amount('colour', 'Colour', 'Color', 50), amount('sharpness', 'Sharpness', 'Nitidez', 0, 0, 50),
      amount('volume', 'Volume', 'Volumen', 14), {id: 'mute', n: w('Mute', 'Silencio'), v: 'off', t: w('Off', 'Apagado'), values: []}], last: {n: 0, text: ''}};
  const asIs = w('Keep as is', 'Dejar como está'), KINDS = [['sdr', 'SDR'], ['hdr', 'HDR'], ['dv', 'Dolby Vision']];
  const withTv = category('system.television', w('Television', 'Televisor'), [[w('By type of film', 'Por tipo de película'),
    ...KINDS.map(([id, n]) => pick(`hadestvmode${id}`, `${n}: ${w('picture mode', 'modo de imagen')}`, '', id === 'dv' ? 'filmMaker' : '', '', [['', asIs], ...TVMODES])),
    ...KINDS.map(([id, n]) => pick(`hadestvlight${id}`, `${n}: ${w('panel brightness', 'brillo del panel')}`, '', id === 'sdr' ? '25' : '-1', '-1',
      [['-1', asIs], ...Array.from({length: 101}, (_, i) => [String(i), String(i)])]))],
  ['', ...[['poweron', 'Turn on with the PC', 'Encender con el PC'], ['poweroff', 'Turn off with the PC', 'Apagar con el PC'], ['toinput', 'Switch to this PC', 'Cambiar a este PC'],
    ['volume', 'Volume keys control the TV', 'Teclas de volumen para la TV']].map(([id, en, es]) => bool(`hadestv${id}`, w(en, es), '', id === 'poweroff', false))]]);
  // (the calibration of a screen: xbmc/network/hadesweb/WebCalibration.cpp)
  const greys = (...by) => Array.from({length: 17}, (_, i) => by.map(f => Math.round(10000 * i / 16 + 100 * f(i / 16)))).flat();
  const warm = greys(v => -1.6 * v * v, v => .9 * Math.sin(v * 3), v => -2.8 * v ** 3), plain = greys(() => 0, () => 0, () => 0);
  const cube = (f, points, more) => ({f, size: points ** 3 * 27, kind: '.cube', points, curve: 0, signal: '', gamut: '', title: '', greys: warm, ...more});
  const lut = {sdr: {f: 'C5 Cinema 2.4.cube'}, hdr: {f: ''}, on: true, now: {}, display: 'LG TV SSCR2', kept: true, half: false, most: 24, more: [
    pick('hadeslut3drange', w('Signal range of the file', 'Rango de señal del archivo'), w('What the numbers of the file mean.', 'Qué significan los números del archivo.'), 0, 0,
      [w('As the file says', 'Como diga el archivo'), w('Full', 'Completo'), w('Limited', 'Limitado')]),
    pick('hadeslut3dsdrgamut', w('Colours of the file, SDR', 'Colores del archivo, SDR'), w('The colours that the file was made for.', 'Los colores para los que se hizo el archivo.'), 0, 0,
      [w('As the file says', 'Como diga el archivo'), 'BT.709', 'DCI-P3', 'BT.2020'])],
    files: [cube('C5 Cinema 2.4.cube', 33, {signal: 'sdr', gamut: 'BT.709', title: 'LG C5, Cinema, 2.4'}), cube('C5 HDR.cube', 65, {signal: 'pq', gamut: 'BT.2020', greys: plain}),
      {f: 'Night.cal', size: 11200, kind: '.cal', points: 0, curve: 256, signal: '', gamut: '', title: '', greys: warm},
      {f: 'old.3dl', size: 73000, bad: 'line 14: 4 numbers'}]};
  const now = Math.floor(Date.now() / 1000);
  const flat = f => Array.from({length: 97}, (_, i) => +f(20 * 2 ** (i * Math.log2(1000) / 96)).toFixed(2));
  const bell = (at, db, wide) => hz => db * Math.exp(-((Math.log2(hz / at) / wide) ** 2));
  return {
    112: [{n: w('Continue watching', 'Seguir viendo'), items: films.slice(0, 3)}, {n: w('Recently added films', 'Películas añadidas hace poco'), items: films.slice(3)}],
    114: {...films[0], wide: true, plot: w('The keeper of a lighthouse has a week to teach a stranger everything that the sea has told her in forty years. The stranger only wants to know how to switch it off.',
      'La farera tiene una semana para enseñarle a un desconocido todo lo que el mar le ha contado en cuarenta años. El desconocido solo quiere saber cómo se apaga.'), min: 126,
    genres: ['Drama', w('Mystery', 'Misterio')], rating: 7.8},
    121: films.slice(1, 5),
    80: lamps, 168: beam, 220: tv, '80.system.television': withTv, '80.system.dolbyvision': dv, '80.system.hdr': hdr, '80.system.audio': audio, '80.player.subtitles': subs,
    86: {level: 3, cats: names, all: finds},
    137: {on: true, most: 16, active: 0, list: [{n: w('Dark room', 'Sala a oscuras'), f: 'dv', fn: 'Dolby Vision', p: [0, 1000], pn: w('1000 nits or less', '1000 nits o menos'), s: [
      [S.brighter.id, 1, S.brighter.n, S.brighter.o[1][1]], [S.cm.id, 1, S.cm.n, w('Yes', 'Sí')]]},
    {n: w('Old films', 'Películas antiguas'), f: 'sdr', fn: 'SDR', vn: '1920×1080, 2D', v: {w: 1920, h: 1080, r: 0, s: 0, e: 1}, s: [[S.bands.id, 1, S.bands.n, S.bands.o[1][1]], [S.sharp.id, 20, S.sharp.n, '20 %']]}],
    formats: [['any', w('Any format', 'Cualquier formato')], ['dv', 'Dolby Vision'], ['hdr10', 'HDR10'], ['hlg', 'HLG'], ['sdr', 'SDR']], rates: [23.976, 24, 25, 50, 59.94, 60],
    controls: [own(S.lift, 'try', true, '12'), own(S.brighter, 'profile', true, '1'), own(S.cm, 'normal', true), own(S.curve, 'set', false), own(S.light, 'normal', false),
      own(S.detail, 'normal', false), own(S.edges, 'normal', false), own(S.bands, 'normal', false), own(S.sharp, 'normal', false),
      ...FILM24.map(s => own(s, 'normal', !/scene|filmpeak/.test(s.id)))], film: {peak: 1000, w: 3840, h: 2160, r: 23.976, s: false, f: 'dv', dn: 'LG TV SSCR2'}},
    216: measured().told, 218: listened(), 223: loudOf(0),
    200: {sheet: guided(l).offer, corrections: ['LG C5.ccss'], reports: ['Calibration report 2026-12-23.txt'],
      codes: {from: 'https://example.org/argyll.tar.xz', size: 6622868}},
    202: {ok: true}, 204: 'LibreELEC Hades: a report\n',
    210: byHand(l), 212: {id: 800}, 213: lines(),
    142: {facts, plays: true, edid: '00ffffffffffff001e6d0100010101010122010380a05a780aee91a3544c9926'},
    143: {p: Array.from({length: 234}, (_, i) => [i * 20, 220 + 500 * Math.abs(Math.sin(i / 21)) * (i % 27 ? .6 : 1), 14 + 30 * Math.abs(Math.sin(i / 33)), 1000, 20, 12.4, .3, 0]), d: 7548},
    // what has happened to the film, and the light that it declares from its beginning to its end
    239: {now: true, title: films[0].n, ago: 0, played: 4680, lost: 2, lines: [[4200, 'shape', 239, w('The picture changes to 2.39:1', 'La imagen pasa a 2.39:1'), ''],
      [3000, 'shape', 190, w('The picture changes to 1.90:1', 'La imagen pasa a 1.90:1'), ''], [2400, 'lost', 2, w('Pictures lost: 2', 'Imágenes perdidas: 2'), '']]},
    '239.1': {step: 7, whole: true, peak: Array.from({length: 1079}, (_, i) => 330 + 600 * Math.abs(Math.sin(i / 60))), avg: Array.from({length: 1079}, (_, i) => 20 + 40 * Math.abs(Math.sin(i / 90)))},
    144: {can: true, on: true, undo: true, place: 'LG TV SSCR2', own: false, others: false, lowered: 3.5, speakers: [{n: 'FL FR', pre: -3.5, bands: [['peak', 82, -4.5, 3.2, true], ['peak', 2100, 2, 1.1, true], ['high', 9000, 1.5, .7, true]],
      curve: flat(hz => bell(82, -4.5, .45)(hz) + bell(2100, 2, 1.1)(hz) + 1.5 / (1 + (9000 / hz) ** 2))}, {n: 'FC', pre: 0, bands: [], curve: flat(() => 0)}]},
    160: {there: true, checked: true, version: '3.0', time: now, zone: -new Date().getTimezoneOffset(), room: {all: 31e9, free: 21.6e9}, memory: {all: 66.5e9, free: 58.1e9}, up: 9000,
      cpu: {name: 'AMD Ryzen 9 7950X3D', use: 6, warm: 52}, gpu: {warm: 47}, net: {how: 'wifi', mbps: 866, signal: 38}, seal: {boot: 'on', seal: 'unsealed'}, crash: 0},
    161: ['7', `${w('LibreELEC Hades 3.0', 'LibreELEC Hades 3.0')}`, '2026-12-22 07:58:12.103 T:881    info <general>: Playback: 3840x2160 @ 23.976 Hz, Dolby Vision',
      '2026-12-22 07:58:12.410 T:902 warning <general>: CurlFile: [lan-ip-3] did not answer in time, asked again',
      '2026-12-22 08:02:40.007 T:902   error <general>: Repository: [redacted] could not be read'].join('\n'),
    164: [{id: 'aa11', name: w('My phone', 'Mi móvil'), level: 4, used: now, me: true}, {id: 'bb22', name: w('Ana’s phone', 'Móvil de Ana'), app: '1.0', level: 1, used: now - 7200, ends: now + 40000},
      {id: 'cc33', name: 'iPad, Safari', level: 3, used: now - 90000}],
    151: {now: {...CORRECTION, name: w('Living room, March.wav', 'Salón, marzo.wav')}}, 172: lut, 173: {ok: true, file: cube('C5 after 500 h.cube', 33, {gamut: 'BT.709'})},
    176: [{id: 1, name: w('Night', 'Noche'), at: '23:00', profile: w('Dark room', 'Sala a oscuras'), values: [[S.level.id, '100'], [S.white.id, '40']], told: [{...S.level}, {...S.white, v: '40'}]}],
    184: [{id: 'k1', name: w('Living room lights', 'Luces del salón'), may: ['pause', 'play']}],
    28: [{id: 3, n: w('First light', 'Primera luz'), more: '2025', from: '', at: 4680, when: now - 90, pic: true},
      {id: 2, n: w('The salt road', 'El camino de la sal'), more: '', from: w('Northern films', 'Cine del norte'), at: 754, when: now - 9e4, pic: true, ends: true},
      {id: 1, n: w('A house in the wind', 'Una casa al viento'), more: '2022', from: '', at: 61, when: now - 9e5, pic: false, gone: true}],
    30: {id: 4}, 31: drawn(),
    36: [`${w('LibreELEC Hades 3.0', 'LibreELEC Hades 3.0')}`, '2026-12-22 21:13:40.100 T:881    info <general>: Playback: 3840x2160 @ 23.976 Hz',
      '2026-12-22 21:14:02.412 T:902    error <general>: The last line of the session before'].join('\n'),
    37: {state: 'ready', all: [{v: '3.0.1', k: 'newer', notes: 'https://example.org/v3.0.1'}, {v: '3.0', k: 'same'}, {v: '2.0.1', k: 'older', copy: now - 6e5, notes: 'https://example.org/v2.0.1'},
      {v: '1.9', k: 'older', here: true}, {v: '1.3.2', k: 'older'}]},
    39: {state: 'ready', undo: now - 4000, all: [{id: 'LibreELEC-Hades-3.0-20261224T101500Z-by-hand.tar.zst', v: '3.0', when: now - 4e5, bytes: 84e6, hand: true},
      {id: 'LibreELEC-Hades-2.0.1-20261224T094500Z-before-update.tar.zst', v: '2.0.1', when: now - 6e5, bytes: 79e6, hand: false}]},
    41: COPY,
  };
}
/** What a control of the light does (WebHand.cpp, What): a line for each of n values, from the darkest middle to the brightest */
export function drawn(n = 9, at = Math.floor(n / 2), moves = true) {
  const line = i => Array.from({length: 97}, (_, j) => +(800 * Math.min(1, nits(j / 96) / 800) ** (moves && n > 1 ? 1.3 - .6 * i / (n - 1) : 1)).toFixed(5));
  return {peak: 800, most: 1000, scene: false, now: line(at), lines: Array.from({length: n}, (_, i) => line(i))};
}
/** The copy of the settings that a phone keeps (SettingsCopy.h) */
export const COPY = {kind: 'LibreELEC Hades settings', format: 1, version: '3.1', when: 1767052800, settings: [['videoscreen.hadesdvblacklift', '12']], profiles: '', curves: ''};
/** Of a part of what the phones are told: [section, the least permission, what] */
export const told = (l = 0) => [
  ['tracks', 2, {audio: [{l: 'English', g: 'en', n: 'Dolby TrueHD Atmos', c: 'TrueHD ATMOS', ch: 8, f: ['original']}, {l: 'Spanish', g: 'es', n: '', c: 'DD+', ch: 6, f: []}], a: 0,
    subs: [{l: 'Spanish', g: 'es', n: '', c: 'SRT', ext: false, f: ['forced']}, {l: 'English', g: 'en', n: '', c: 'SRT', ext: false, f: ['deaf']}], s: 0, ad: 0, sd: 0, speech: false}],
  ['can', 2, {suspend: true, off: true, restart: true, windows: true, into: [['Windows', true], ['Fedora Linux', false]]}],
  ['buttons', 2, {scopes: false, menu: false, info: false, ears: true, again: false, next: l ? 'T1 E5 La noche antes de la mañana' : 'S1 E5 The night before the morning'}],
  ['scenes', 3, {v: 1}],
  ['brought', 3, {undo: false}],
  ['back', 4, {versions: 1, copies: 1}],
  ['next', 1, {items: [{id: 4, t: l ? 'Una casa al viento' : 'A house in the wind', dir: false, art: true, show: '', ep: '', y: 2022, at: 0, of: 6900, seen: false}],
    asks: [{id: 6, n: 1, by: 'Ana', t: l ? 'Farolillos de papel' : 'Paper lanterns', dir: false, art: true, show: '', ep: '', y: 2024, at: 0, of: 5900, seen: false}]}],
  ['set', 3, {n: 1, back: true, again: false}],
  ['pic', 3, {v: 1, can: true, held: false, side: 0, try: {'videoscreen.hadesdvblacklift': 12}, on: true, profile: 0, name: l ? 'Sala a oscuras' : 'Dark room', by: 'rule', route: 'dvll', pattern: 0}],
  ['sound', 3, {v: 1, eq: 'on', asis: false}],
  ['speakers', 3, {can: true, place: 'LG TV SSCR2', on: true, any: true, undo: true, lowered: 1.5, louder: true, bass: true, sub: true, speaks: -1,
    at: [['FL', 'front', 0, 3.1], ['FR', 'front', 0, 3.1], ['FC', 'centre', 1.5, 2.9], ['LFE', undefined, -2, 3.4], ['SL', 'side', 0, 1.9], ['SR', 'side', 0, 2.2],
      ['BL', 'back', -1, 2.6], ['BR', 'back', -1, 2.6]].map(([n, g, db, m]) => ({n, g, db, m})), cuts: [0, 80, 80, 80]}],
  ['room', 3, {v: 1, can: true, place: 'LG TV SSCR2', on: true, undo: false, name: l ? 'Salón, marzo.wav' : 'Living room, March.wav'}],
  ['moments', 3, {v: 1, last: 0, all: [{id: 1, name: l ? 'Noche' : 'Night', at: '23:00'}]}],
  ['projector', 3, {brand: 'JVC'}],
  ['television', 3, {name: 'LG OLED65C5'}],
  ['lut', 3, {sdr: {f: 'C5 Cinema 2.4.cube'}, hdr: {f: ''}, on: true, now: {k: 'hdr', s: 'tvled', f: '', d: ''}, half: false, n: 1}],
  ['meter', 3, {n: 1, plugged: ['i1Display Pro']}],
  ['pc', 4, {report: {state: 'none'}, update: {state: 'current', version: '3.0'}, asking: false}],
];
