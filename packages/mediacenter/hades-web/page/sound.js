// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Sound: what happens to the sound of this film, lips and voices, the equalizer, and each speaker by itself.
// The equalizer is that of Kodi and its file: a band that is moved here writes the file again, and Kodi draws its curve.
import {el, set, fill, button, sheet, shut, say, hide} from './dom.js';
import {state, pull, order, send} from './link.js';
import {page, part, row, slider, pills, note, cap, num, signed, some, clamp, last, drawing, line, pickFile, sure, INK} from './kit.js';
import {plays, volume} from './now.js';
import {audio, audioNow, about, tongue, delay} from './tracks.js';
import {only} from './settings.js';
import {putSetting} from './setting.js';
import {act} from './act.js';
import {t} from './text.js';

const SPEAKERS = {FL: () => t('spk.fl'), FR: () => t('spk.fr'), FC: () => t('spk.fc'), LFE: () => t('spk.lfe'), SL: () => t('spk.sl'),
  SR: () => t('spk.sr'), BL: () => t('spk.bl'), BR: () => t('spk.br'), BC: () => t('spk.bc')};
const speaker = name => SPEAKERS[name]?.() || name;
const PLACES = {FL: [13, 27], FR: [87, 27], FC: [50, 19], LFE: [31, 20], SL: [11, 58], SR: [89, 58], BL: [24, 86], BR: [76, 86], BC: [50, 89]};
const LETTERS = {FL: 'L', FR: 'R', FC: 'C', LFE: 'SUB', SL: 'SL', SR: 'SR', BL: 'BL', BR: 'BR', BC: 'BC'};

// ------------------------------------------------------------------------------------------- the equalizer

const SHAPES = () => [['peak', t('band.peak')], ['low', t('band.low')], ['high', t('band.high')]];
const KINDS = {peak: 'PK', low: 'LSC', high: 'HSC'};
const hz = v => v >= 1000 ? t('khz', {n: some(v / 1000)}) : t('hz', {n: some(v)});
const db = v => t('db', {n: signed(v, 1)});
/** The filters as a file of Equalizer APO: what Kodi reads, from anywhere */
export function written(groups, lowered = 0) {
  const n = (v, digits) => String(+v.toFixed(digits)), lines = [];
  for (const g of groups) {
    lines.push(`Channel: ${groups.length === 1 ? 'ALL' : g.n}`, `Preamp: ${n(g.pre + lowered, 2)} dB`);
    g.bands.forEach(([kind, f, gain, q, on], i) =>
      lines.push(`Filter ${i + 1}: ${on ? 'ON' : 'OFF'} ${KINDS[kind]} Fc ${n(f, 2)} Hz Gain ${n(gain, 2)} dB Q ${n(q, 3)}`));
  }
  return new TextEncoder().encode(lines.join('\n') + '\n');
}
const WRONG = {large: () => t('eq.large'), long: () => t('eq.text'), text: () => t('eq.text'), empty: () => t('eq.empty'),
  directive: () => t('eq.directive'), channel: () => t('eq.channel'), preamp: () => t('eq.preamp'), filter: () => t('eq.filter'),
  kind: () => t('eq.kind'), hertz: () => t('eq.hertz'), gain: () => t('eq.gain'), quality: () => t('eq.quality'), many: () => t('eq.many')};

const SPAN = 15; // dB up and down that the drawing has
/** The curve of a group of speakers, its bands on it; picked(): the group; moved(i, hz, db, done): a band under a finger */
function response(groups, picked, band, moved) {
  const X = (w, f) => Math.log(f / 20) / Math.log(1000) * w, Y = (h, v) => h / 2 - clamp(v, -SPAN, SPAN) / SPAN * (h / 2 - 10);
  const place = drawing(t('eq.curve'), w => w < 520 ? .62 : .42, (x, w, h) => {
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
    for (const v of [-10, 0, 10]) {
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
    g.bands.forEach(([, f, gain, , on], i) => {
      x.beginPath();
      x.arc(X(w, f), Y(h, gain), i === band() ? 9 : 6, 0, 7);
      x.fillStyle = i === band() ? INK.light : on ? INK.paper : INK.ash;
      x.fill();
    });
  });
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

function equalizer() {
  let told = null, groups = [], group = 0, band = 0, v = null, touched = 0;
  const node = el('section', {}), on = el('button', {type: 'button', role: 'switch', 'aria-checked': 'false', 'aria-label': t('equalizer'),
    class: 'only', on: {click: () => order('equalizeron', told?.on ? 0 : 1).then(came => came !== 'done' && say(t('eq.none')))}},
      el('span', {class: 'sw'}));
  const own = () => groups[group]?.bands[band];
  const place = response(() => groups, () => group, () => band, (i, f, gain, done) => {
    band = i;
    own()[1] = Math.max(f, 20);
    own()[2] = gain;
    changed(done);
  });
  const who = pills(t('speakers'), i => {
    group = i;
    band = 0;
    paint();
  }), which = pills(t('eq.bands'), i => {
    band = i;
    paint();
  });
  // What Kodi draws of it comes as fast as it answers; it is kept, and heard, when the finger leaves it
  const draw = last(async () => {
    const came = await send('equalizerin', written(groups, told?.lowered), ['look', '']);
    if (came?.speakers)
      came.speakers.forEach((s, i) => groups[i] && (groups[i].curve = s.curve));
    place.paint();
  });
  const keep = last(async () => {
    const came = await send('equalizerin', written(groups, told?.lowered), ['put', told?.place || '']);
    if (!came?.speakers)
      say(came?.wrong ? t('eq.line', {line: num(came.line), why: WRONG[came.wrong]?.() || ''}) : t('save.no'));
  });
  let wait = 0;
  const changed = done => {
    touched = performance.now() + 1500;
    paint();
    draw();
    clearTimeout(wait);
    wait = setTimeout(keep, done ? 0 : 500);
  };
  const move = at => value => {
    if (own())
      own()[at] = at === 1 ? Math.round(20 * 1000 ** (value / 1000)) : value;
    changed(false);
  };
  const freq = slider({name: t('band.at'), min: 0, max: 1000, words: p => hz(Math.round(20 * 1000 ** (p / 1000))), run: move(1)});
  const gain = slider({name: t('band.gain'), min: -SPAN, max: SPAN, step: .1, zero: 0, words: db, run: move(2)});
  const wide = slider({name: t('band.wide'), help: t('band.wide.why'), min: .1, max: 10, step: .1, words: q => num(q, 1), run: move(3)});
  const shape = pills(t('band.shape'), kind => {
    own()[0] = kind;
    changed(true);
  });
  const hand = el('div', {class: 'group'}, el('div', {class: 'sl'}, shape.node), freq.node, gain.node, wide.node);
  const file = () => pickFile('.txt,text/plain', 65536, bringFilters);
  const add = button({name: t('band.add'), icon: 'plus', class: 'btn', run: () => {
    if (!groups.length)
      groups = [{n: 'ALL', pre: 0, bands: [], curve: []}];
    groups[group].bands.push(['peak', 1000, 0, 1, true]);
    band = groups[group].bands.length - 1;
    changed(true);
  }});
  const out = button({name: t('band.out'), icon: 'x', class: 'btn', run: () => {
    groups[group].bands.splice(band, 1);
    band = Math.max(0, band - 1);
    changed(true);
  }});
  const undo = button({name: t('eq.undo'), icon: 'undo', class: 'btn', run: () => order('equalizerundo')});
  const lowered = el('p', {class: 'cap'}), title = el('h2', {text: t('equalizer'), dir: 'auto'});
  // An output can have one of its own: the TV, the headphones. The others go on with the general one
  const whose = async what => await order('equalizerown', [what, told.place]) !== 'done' && say(t('save.no'));
  const apart = row({icon: 'plus', name: t('eq.own', {name: ''}), help: t('eq.own.why'), run: () => whose('own')});
  const back = row({icon: 'undo', name: t('eq.back'), run: () => sure(t('eq.back'), t('eq.back.sure', {name: told.place}), t('eq.back.yes'),
    () => whose('general'))}), either = el('div', {class: 'group'}, apart.node, back.node);
  node.append(el('div', {class: 'h2r'}, title, on), who.node, place.node, which.node, hand,
    el('div', {class: 'acts'}, button({name: t('eq.file'), icon: 'send', class: 'btn', run: file}), add, out, undo), lowered, either,
    cap(t('eq.from')));
  const paint = () => {
    const g = groups[group], b = own();
    who.set(groups.map((s, i) => [i, groups.length === 1 ? t('eq.all') : s.n.split(' ').map(speaker).join(', ')]), group);
    hide(who.node, groups.length < 2);
    which.set((g?.bands || []).map((s, i) => [i, hz(s[1])]), band);
    which.node.hidden = hand.hidden = out.hidden = !b;
    add.disabled = g?.bands.length >= 32;
    if (b) {
      shape.set(SHAPES(), b[0]);
      freq.set({value: Math.round(Math.log(clamp(b[1], 20, 20000) / 20) / Math.log(1000) * 1000)});
      gain.set({value: b[2]});
      wide.set({value: b[3]});
      }
    place.paint();
    place.tell(g ? t('eq.says', {n: g.bands.length}) : t('eq.none'));
    const name = told?.own ? t('eq.of', {name: told.place}) : told?.others ? t('eq.general') : t('equalizer');
    set(title, {text: name});
    set(on, {'aria-checked': String(!!told?.on), 'aria-label': name, disabled: state.sound?.eq === 'none'});
    apart.set({name: t('eq.own', {name: told?.place || ''})});
    hide(apart.node, !told?.place || told.own || !groups.length);
    hide(back.node, !told?.own);
    hide(either, apart.node.hidden && back.node.hidden);
    hide(undo, !told?.undo);
    set(lowered, {text: told?.lowered > .05 ? t('eq.lowered', {n: t('db', {n: num(told.lowered, 1)})}) : '', hidden: !(told?.lowered > .05)});
  };
  paint();
  return {node, async update() {
    if (v === state.sound?.v || performance.now() < touched || state.sound?.v === undefined)
      return;
    const mine = v = state.sound.v, came = await pull('equalizer');
    if (came?.can === undefined)
      return v = null;
    if (mine !== v || performance.now() < touched)
      return;
    told = came;
    groups = came.speakers || [];
    group = Math.min(group, Math.max(0, groups.length - 1));
    band = Math.min(band, Math.max(0, (groups[group]?.bands.length || 0) - 1));
    hide(node, !came.can);
    paint();
  }};
}
/** A file of filters, from here or dropped on the page: what it would do is seen before it is used */
export async function bringFilters(file, name) {
  const came = await send('equalizerin', file, ['look', '']), now = await pull('equalizer'), place = now?.place || '';
  if (came?.wrong)
    return sheet(t('eq.not'), [el('p', {text: t('eq.line', {line: num(came.line), why: WRONG[came.wrong]?.() || ''})}), cap(t('eq.from'))]);
  if (!came?.speakers)
    return say(t('file.no'));
  const drawn = response(() => came.speakers, () => 0, () => -1, () => {});
  const use = async what => {
    shut();
    const put = await send('equalizerin', file, [what, place]);
    say(put?.speakers ? t('eq.used') : t('save.no'));
  };
  sheet(name || t('equalizer'), [drawn.node, el('p', {class: 'soft', text: [t('eq.says', {n: came.speakers[0]?.bands.length || 0}),
    came.lowered > .05 && t('eq.lowered', {n: t('db', {n: num(came.lowered, 1)})}), !came.changes && t('eq.same')].filter(Boolean).join(' ')}),
  now?.own && el('p', {class: 'cap', text: t('eq.of', {name: place}), dir: 'auto'}),
  button({name: t('eq.use'), class: 'btn on wide', run: () => use('put')}),
  place && !now.own && button({name: t('eq.use.own', {name: place}), class: 'btn wide', run: () => use('own')})]);
}

// ------------------------------------------------------------------------------------------- the room

function room() {
  const box = el('div', {class: 'room', dir: 'ltr'}), says = el('p', {class: 'cap', role: 'status'});
  return {node: el('section', {}, el('h2', {text: t('speakers')}), box, says), update() {
    const {speakers = [], speaks = -1} = state.sound || {};
    fill(box, speakers, () => [el('span', {class: 'tv'}), el('span', {class: 'me', text: t('spk.you')}), ...speakers.map((name, i) => {
      const [x, y] = PLACES[name] || [50, 70];
      const one = el('button', {type: 'button', class: 'spk', text: LETTERS[name] || name, 'aria-label': speaker(name),
        on: {click: () => act('speaker', i)}});
      one.style.left = x + '%';
      one.style.top = y + '%';
      return one;
    })]);
    box.querySelectorAll('.spk').forEach((one, i) => set(one, {'aria-pressed': String(i === speaks), disabled: plays()}));
    set(says, {text: plays() ? t('spk.busy') : speaks >= 0 ? t('spk.now', {name: speaker(speakers[speaks])}) : t('spk.tap')});
  }};
}

export default function sound(shell) {
  const what = el('p', {class: 'lead'}), loud = volume(), track = row({icon: 'speaker', name: t('track.audio'), run: () => audio(shell)});
  const tracks = el('div', {class: 'group'}, track.node);
  const late = delay('audio'), lips = part(t('lips.match'), late.node, cap(t('lips.now'))), rest = el('div'), bands = equalizer(), spots = room();
  const more = only('system.audio', {'audiooutput.hadescentrelevel': [t('voices'), t('voices.why')],
    'audiooutput.hadesdrc': [t('night'), t('night.why')],
    'audiooutput.stereoupmix': [t('upmix'), t('upmix.why')]});
  const works = el('div', {class: 'wide2 t'}, bands.node, el('div', {}, spots.node, el('section', {}, more.node),
    el('section', {class: 'group'}, row({icon: 'tune', name: t('sound.all'), help: t('sound.all.why'),
      run: () => shell.open('settings', 'system.audio')}).node)));
  const node = page(t('sound'), el('div', {class: 'two t as'}, el('section', {}, what, loud.node, tracks), lips),
    rest,
    works);
  return {node, update() {
    const asis = !!state.sound?.asis, now = audioNow();
    set(what, {text: !plays() ? t('sound.none') : asis ? t('sound.asis') : t('sound.here')});
    loud.update();
    hide(tracks, !now);
    if (now)
      track.set({value: tongue(now), help: about(now)});
    hide(lips, !plays());
    late.update();
    fill(rest, asis, () => asis && note(t('sound.rests'), ' ', button({name: t('sound.decode'), class: 'link', run: () => sheet(t('sound.decode'), [
      el('p', {text: t('sound.decode.why')}), button({name: t('sound.decode.yes'), class: 'btn on wide', run: () => {
        shut();
        putSetting('audiooutput.passthrough', 'false');
      }})])})));
    set(bands.node, {class: asis ? 'rests' : null, inert: asis});
    set(more.node, {class: asis ? 'group sets rests' : 'group sets', inert: asis});
    bands.update();
    spots.update();
    more.update();
  }};
}
