// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Sound: what happens to the sound of this film and what is heard of it (heard.js), lips and voices, the equalizer,
// the speakers (speakers.js), the correction of the room (room.js) and the headphones (ears.js).
// The equalizer is that of Kodi and its file: a band that is moved here writes the file again, and Kodi draws its curve.
import {el, set, fill, button, sheet, shut, say, hide} from './dom.js';
import {state, pull, order, send} from './link.js';
import {page, part, row, slider, pills, note, cap, num, clamp, last, pickFile, sure} from './kit.js';
import {response, hz, db, SPAN} from './curve.js';
import {speakers, speaker} from './speakers.js';
import {room} from './room.js';
import {heard} from './heard.js';
import {headphones} from './ears.js';
import {plays, volume} from './now.js';
import {audio, audioNow, calledNow, delay, again} from './tracks.js';
import {only} from './settings.js';
import {putSetting} from './setting.js';
import {t} from './text.js';

// ------------------------------------------------------------------------------------------- the equalizer

const SHAPES = () => [['peak', t('band.peak')], ['low', t('band.low')], ['high', t('band.high')]];
const KINDS = {peak: 'PK', low: 'LSC', high: 'HSC'};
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
    // (off, what it would do rests)
    set(place.canvas, {class: told?.on ? null : 'rests'});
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

export default function sound(shell) {
  const what = el('p', {class: 'lead'}), loud = volume(), track = row({icon: 'speaker', name: t('track.audio'), run: () => audio(shell)});
  const tracks = el('div', {class: 'group'}, track.node, again());
  const late = delay('audio'), lips = part(t('lips.match'), late.node, cap(t('lips.now'))), rest = el('div'), bands = equalizer();
  const spots = speakers(shell), walls = room(shell), ears = heard({adjust: n => spots.choose(n)}), hears = part(t('heard'), ears.node);
  const heads = headphones(shell);
  const more = only('system.audio', {'audiooutput.hadescentrelevel': [t('voices'), t('voices.why')],
    'audiooutput.hadesdrc': [t('night'), t('night.why')],
    'audiooutput.stereoupmix': [t('upmix'), t('upmix.why')]});
  const works = el('div', {class: 'wide2 t'}, el('div', {}, bands.node, walls.node), el('div', {}, spots.node, heads.node,
    el('section', {}, more.node),
    el('section', {class: 'group'}, row({icon: 'tune', name: t('sound.all'), help: t('sound.all.why'),
      run: () => shell.open('settings', 'system.audio')}).node)));
  const node = page(t('sound'), el('div', {class: 'two t as'}, el('section', {}, what, loud.node, tracks), lips),
    hears,
    rest,
    works);
  return {node, update() {
    const asis = !!state.sound?.asis, now = audioNow();
    set(what, {text: !plays() ? t('sound.none') : asis ? t('sound.asis') : t('sound.here')});
    loud.update();
    hide(tracks, !plays());
    hide(track.node, !now);
    if (now)
      track.set(calledNow(now, 'track.audio'));
    hide(lips, !plays());
    hide(hears, !plays());
    ears.update();
    late.update();
    fill(rest, asis, () => asis && note(t('sound.rests'), ' ', button({name: t('sound.decode'), class: 'link', run: () => sheet(t('sound.decode'), [
      el('p', {text: t('sound.decode.why')}), button({name: t('sound.decode.yes'), class: 'btn on wide', run: () => {
        shut();
        putSetting('audiooutput.passthrough', 'false');
      }})])})));
    for (const one of [bands, walls])
      set(one.node, {class: asis ? 'rests' : null, inert: asis});
    set(more.node, {class: asis ? 'group sets rests' : 'group sets', inert: asis});
    bands.update();
    walls.update();
    spots.update(asis);
    heads.update();
    more.update();
  }};
}
