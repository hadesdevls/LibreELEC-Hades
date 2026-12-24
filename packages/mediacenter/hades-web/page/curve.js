// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What something does to the sound of a speaker, drawn: how far each note goes up or down, from 20 Hz to 20 kHz. The
// player works out the curve (SoundCurve.h): it is the one of what is heard.
import {num, signed, some, clamp, drawing, line, INK} from './kit.js';
import {t} from './text.js';

export const hz = v => v >= 1000 ? t('khz', {n: some(v / 1000)}) : t('hz', {n: some(v)});
export const db = v => t('db', {n: signed(v, 1)});
/** Of a sound: 44.1 kHz, 48 kHz */
export const rate = v => t('khz', {n: num(v / 1000, v % 1000 ? 1 : 0)});

export const SPAN = 15; // dB up and down that the drawing of the equalizer has
/**
 * The curve of a group of speakers, its bands on it; picked(): the group; moved(i, hz, db, done): a band under a finger, if
 * it has any; most, least: the dB in sight. Without bands, what goes under them goes out of the drawing.
 */
export function response(groups, picked, band = () => -1, moved = null, {most = SPAN, least = -SPAN, name = t('eq.curve')} = {}) {
  const low = moved ? least : least - (most - least);
  const X = (w, f) => Math.log(f / 20) / Math.log(1000) * w, Y = (h, v) => 10 + (most - clamp(v, low, most)) / (most - least) * (h - 20);
  const place = drawing(name, w => w < 520 ? .62 : .42, (x, w, h) => {
    x.fillStyle = INK.quiet;
    let free = 0;
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      line(x, [[X(w, f), 0], [X(w, f), h]], INK.grid, 1);
      const name = hz(f), wide = [100, 1000, 10000].includes(f) && x.measureText(name).width;
      const at = X(w, f) + (X(w, f) + wide + 9 > w ? -wide - 5 : 5);
      // (in a language of long words, one that would be over the one before is left out)
      if (wide && at >= free) {
        x.fillText(name, at, h - 8);
        free = at + wide + 6;
      }
    }
    for (let v = Math.ceil(least / 10) * 10; v <= most; v += 10) {
      line(x, [[0, Y(h, v)], [w, Y(h, v)]], v ? INK.grid : INK.quiet, 1);
      x.fillText(t('db', {n: signed(v)}), 6, Y(h, v) - 5);
    }
    groups().forEach((g, i) => i !== picked() && g.curve.length && line(x, g.curve.map((v, k) => [k / (g.curve.length - 1) * w, Y(h, v)]), INK.quiet,
      1.5));
    const g = groups()[picked()];
    if (!g)
      return;
    if (g.curve.length)
      line(x, g.curve.map((v, k) => [k / (g.curve.length - 1) * w, Y(h, v)]), INK.light, 2.5);
    g.bands?.forEach(([, f, gain, , on], i) => {
      x.beginPath();
      x.arc(X(w, f), Y(h, gain), i === band() ? 9 : 6, 0, 7);
      x.fillStyle = i === band() ? INK.light : on ? INK.paper : INK.ash;
      x.fill();
    });
  });
  if (!moved)
    return place;
  const canvas = place.canvas;
  canvas.addEventListener('pointerdown', e => {
    const g = groups()[picked()], r = canvas.getBoundingClientRect(), at = q => [q.clientX - r.left, q.clientY - r.top];
    const [px, py] = at(e), far = (g?.bands || []).map(([, f, gain]) => Math.hypot(X(r.width, f) - px, Y(r.height, gain) - py));
    const i = far.indexOf(Math.min(...far));
    if (e.button || !(far[i] < 30))
      return;
    e.preventDefault();
    canvas.setPointerCapture(e.pointerId);
    const move = (q, done) => {
      const [mx, my] = at(q);
      moved(i, Math.round(20 * 1000 ** clamp(mx / r.width, 0, 1)), Math.round(clamp((r.height / 2 - my) / (r.height / 2 - 10), -1,
        1) * SPAN * 10) / 10, done);
    };
    const go = q => move(q, false), end = q => {
      canvas.removeEventListener('pointermove', go);
      canvas.removeEventListener('pointerup', end);
      canvas.removeEventListener('pointercancel', end);
      move(q, true);
    };
    canvas.addEventListener('pointermove', go);
    canvas.addEventListener('pointerup', end);
    canvas.addEventListener('pointercancel', end);
  });
  return place;
}
