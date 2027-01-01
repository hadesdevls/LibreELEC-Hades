// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What was measured of the film, in a file that this phone keeps: what there is to say of all of it, and each second, for a
// spreadsheet. It is made here, with what the analyser tells the page anyway; nothing of it goes anywhere, and all that goes
// in is seen before: the title of the film too, that whoever keeps it can change or take out.
import {el, sheet, shut, say} from './dom.js';
import {state, pull} from './link.js';
import {num, keepFile} from './kit.js';
import {measuredFilm} from './live.js';
import {pastWords, brightWords} from './light.js';
import {plain} from './now.js';
import {t, locale} from './text.js';

const isNumber = v => typeof v === 'number' && Number.isFinite(v);
/** Of a list as long as a film, that would not fit as so many arguments of Math.max() */
const highest = list => list.reduce((most, v) => isNumber(v) && !(v <= most) ? v : most, null);
const mean = list => list.length ? list.reduce((sum, v) => sum + v, 0) / list.length : null;

/**
 * What is said of all of it: [{name, unit, v, digits}, or {words}]. light: [[second, what PAST tells of it...]...]; sound: the
 * answer of HEARD_FILM; heard: that of HEARD, or null; now: the last one of the analyser, or null
 */
export function facts(light, sound, heard, now) {
  // (of the film, or as it went out where its light was not known)
  const from = light.some(one => one[3] >= 0) ? 3 : 1, of = i => light.map(one => one[i]).filter(v => v >= 0);
  const all = [{name: t('stat.peak'), unit: 'nits', v: highest(of(from))}, {name: t('stat.avg'), unit: 'nits', v: mean(of(from + 1))},
    heard?.measured > 0 && {name: t('heard.whole', {time: clock(heard.measured)}), unit: 'LUFS', v: heard.whole, digits: 1},
    heard?.measured >= 60 && {name: t('heard.range'), unit: 'LU', v: heard.range}, {name: t('heard.deep'), unit: 'Hz', v: sound?.deep},
    {name: t('heard.peak'), unit: 'dB', v: sound?.peak, digits: 1}, sound?.cut > 0 && {name: t('heard.cut'), unit: '', v: sound.cut}];
  return [...all.filter(one => isNumber(one?.v)), ...[pastWords(now), brightWords(now)].filter(Boolean).map(words => ({words}))];
}

/** As a spreadsheet reads it in every language: 0:04:31 */
const clock = s => [s / 3600, s / 60 % 60, s % 60].map((v, i) => String(Math.floor(v)).padStart(i && 2, '0')).join(':');

/** Each second of it, under the names of what is known of it: [[name...], [figure or null...]...] */
export function seconds(light, sound) {
  const lit = new Map(light.map(one => [one[0], one])), heard = (which, s) => sound?.[which]?.[s - sound.from];
  const some = v => v >= 0 ? v : null, name = (side, what) => `${t(side)}: ${t(what)} (nits)`;
  const known = [[name('light.film', 'stat.peak'), s => some(lit.get(s)?.[3])], [name('light.film', 'stat.avg'), s => some(lit.get(s)?.[4])],
    [name('light.shown', 'stat.peak'), s => some(lit.get(s)?.[1])], [name('light.shown', 'stat.avg'), s => some(lit.get(s)?.[2])],
    ['> BT.709 (%)', s => some(lit.get(s)?.[5])], ['> P3 (%)', s => some(lit.get(s)?.[6])], ['> 1000 nits (%)', s => some(lit.get(s)?.[7])],
    [`${t('heard.film')} (LUFS)`, s => heard('l', s)], [`${t('heard.peak')} (dB)`, s => heard('p', s)],
    [`${t('heard.deep')} (Hz)`, s => heard('b', s) || null], [t('heard.cut'), s => heard('c', s) || null]];
  const last = Math.max(light.at(-1)?.[0] ?? -1, (sound?.from ?? 0) + (sound?.l?.length ?? 0) - 1), rows = [];
  for (let s = 0; s <= last; ++s)
    if (lit.has(s) || isNumber(heard('l', s)) || isNumber(heard('p', s)))
      rows.push([s, ...known.map(([, of]) => of(s) ?? null)]);
  const kept = known.map((_, i) => rows.some(row => isNumber(row[i + 1])));
  return [['h:mm:ss', ...known.map(([name1]) => name1).filter((_, i) => kept[i])],
    ...rows.map(row => [clock(row[0]), ...row.slice(1).filter((_, i) => kept[i])])];
}

/**
 * The file. The figures are those of the language, and so is what parts them: where a decimal has a comma, a spreadsheet wants
 * a semicolon. A text that begins like a formula is not left to be one: the title is written by others
 */
export function written(title, about, rows) {
  const figure = new Intl.NumberFormat(locale(), {useGrouping: false, maximumFractionDigits: 1});
  const part = figure.format(1.5).includes(',') ? ';' : ',';
  const cell = v => {
    if (!v && v !== 0)
      return '';
    const text = isNumber(v) ? figure.format(v).replace('\u2212', '-') : /^[=+\-@\t\r]/.test(v) ? `'${v}` : v;
    return /["\n\r]/.test(text) || text.includes(part) ? `"${text.replaceAll('"', '""')}"` : text;
  };
  const of = one => one.words ? [one.words] : [one.unit ? `${one.name} (${one.unit})` : one.name, one.v];
  const lines = [title && [title], ...about.map(of), [], ...rows];
  // (its first three bytes say that it is UTF-8, which some of them only believe then)
  return `\ufeff${lines.filter(Boolean).map(line => line.map(cell).join(part)).join('\r\n')}\r\n`;
}
/** A name that every phone and computer takes for a file */
export const fileName = title => (title.replace(/[\\/:*?"<>|\u0000-\u001f\u007f]+/g, ' ').replace(/\s+/g, ' ')
  .replace(/^[. ]+|[. ]+$/g, '').slice(0, 100) || 'LibreELEC Hades') + '.csv';

/** eyes: the analyser of the page */
export async function report(eyes) {
  const film = measuredFilm(), here = () => film !== null && film === measuredFilm();
  const [light, sound, heard] = [await pull('past', 0, here), await pull('heardfilm', 0, here), await pull('heard', undefined, here)];
  if (!here())
    return;
  const now = eyes.now(), points = light?.p || [], rows = seconds(points, sound?.l && sound);
  if (rows.length < 2)
    return say(t('screen.wait'));
  const about = facts(points, sound, heard?.from ? heard : null, now?.film === film ? now : null);
  const input = el('input', {type: 'text', value: plain(state.now?.title), maxlength: 100, autocomplete: 'off', enterkeyhint: 'done',
    dir: 'auto', placeholder: t('save.name'), 'aria-label': t('save.name')});
  sheet(t('meter.keep'), [el('form', {class: 'keeps', on: {submit: e => {
    e.preventDefault();
    const name = input.value.trim();
    shut();
    keepFile(fileName(name), [written(name, about, rows)], 'text/csv');
  }}}, el('p', {class: 'soft', text: t('meter.keep.why')}), el('div', {class: 'find'}, input),
  el('dl', {class: 'facts num'}, ...about.filter(one => one.name).map(one => el('div', {}, el('dt', {text: one.name}),
    el('dd', {text: `${num(one.v, one.digits)} ${one.unit}`.trim()})))),
  ...about.filter(one => one.words).map(one => el('p', {class: 'cap', text: one.words})), el('button', {class: 'btn on wide', text: t('keep')}))]);
}
