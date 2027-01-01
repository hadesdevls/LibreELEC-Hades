// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What is heard, speaker by speaker, as the analyser of the TV has it (WebHeard.cpp): the room with its speakers
// (roomview.js), what the track has and what goes out, whether the voices are understood, the loudness of the film from its
// start, and the voices a step louder. It is in the section Sound and in the analyser of Picture. The player measures it
// while a page asks for it, and stops by itself a moment after.
import {el, set, fill, hide, button, sheet, shut} from './dom.js';
import {state, order, pull, position} from './link.js';
import {num, signed, clamp, cap, every, drawing, reads, line, INK} from './kit.js';
import {plays, hms} from './now.js';
import {inSight, measuredFilm} from './live.js';
import {speaker, zoneName, done} from './speakers.js';
import {roomView, spots, inOrder} from './roomview.js';
import {control, putSetting} from './setting.js';
import {t} from './text.js';

const OFTEN = 100, LOST = 1000; // ms: between one and the next; and after an answer that is not one
const FALL = 45; // dB in a second: it goes up at once, and comes down as an eye can follow
const BARE = -60, QUIET = -70, NONE = -200; // dB under full scale: where a room covers it, where nobody hears it, and no sound
const TOLD = {silence: () => t('heard.silence'), clear: () => t('heard.clear'), level: () => t('heard.level'), covered: () => t('heard.covered'),
  two: () => t('heard.two'), front: () => t('heard.front'), around: () => t('heard.around'),
  above: () => t('heard.above'), bass: () => t('heard.bass')};
/** Why there is nothing to see, and what to do about it */
const WHY = {none: () => [t('heard.none'), ''], paused: () => [t('heard.paused'), t('heard.paused.do')],
  waiting: () => [t('heard.waiting'), ''], unplayed: () => [t('heard.unplayed'), t('heard.unplayed.do')],
  unread: is => [t('heard.unread', {name: is.format}), t('heard.unread.do')]};

const THEIRS = {asking: () => t('rx.asking'), unreachable: () => t('rx.unreachable'), notit: () => t('rx.notit'), standby: () => t('rx.standby'),
  nosignal: () => t('rx.nosignal'), notsaid: () => t('rx.notsaid'), says: is => is.gets, same: is => t('rx.same', {name: is.gets}),
  noobjects: is => t('rx.noobjects', {name: is.gets, other: is.object}), another: is => t('rx.another', {name: is.gets, other: is.sent})};
const THEY_PLAY = ['notsaid', 'says', 'same', 'noobjects', 'another'];

/** How far up a level is, from nothing (0) to full scale (1) */
export const across = db => db === null || db === undefined ? 0 : clamp((db - BARE) / -BARE, 0, 1);
/** What is drawn of a speaker after so many seconds, from what was drawn and what it plays */
export const falls = (was, level, passed) => passed > 0 && passed < 1 ? Math.max(level ?? NONE, was - FALL * passed) : level ?? NONE;

const MOST_BARS = 12;
/** The rows beside the room: a speaker in each one; and with more than twelve, a whole part of the room, but for the open one:
 *  {zone, of: [the speakers], whole} */
export function rows(names, open = null) {
  const each = names.length <= MOST_BARS, made = [];
  for (const {n, zone} of spots(inOrder(names))) {
    const last = made.at(-1);
    if (!each && zone !== open && last?.whole && last.zone === zone)
      last.of.push(n);
    else
      made.push({zone, of: [n], whole: !each && zone !== open});
  }
  // (one alone needs no name of a part)
  return made.map(one => ({...one, whole: one.whole && one.of.length > 1}));
}

/** The moments where the film is loudest, the loudest first, each one apart from the others: loud: LUFS by the second */
export function loudest(loud, most = 3) {
  const found = [], apart = Math.max(Math.floor(loud.length / 20), 30);
  while (found.length < most) {
    let best = -1;
    loud.forEach((v, i) => {
      if (typeof v === 'number' && (best < 0 || v > loud[best]) && found.every(other => Math.abs(i - other) >= apart))
        best = i;
    });
    // (the quiet ones are no moment to mark)
    if (best < 0 || found.length && loud[best] < loud[found[0]] - 12)
      break;
    found.push(best);
  }
  return found;
}
/** For the height of a graph: from -50 LUFS, which is a room at rest in a film, to -5 */
export const loudness = lufs => typeof lufs === 'number' ? clamp((lufs + 50) / 45, 0, 1) : 0;
const LEFT = 44, MARKS = [-50, -35, -20, -5];

/** The loudness of the film, from its start as far as somebody heard it, with its loudest moments */
function history() {
  let loud = [], length = 0, film = '', tops = [], hover = null;
  const says = el('p', {class: 'small num past-says'});
  const graph = drawing(t('heard.film'), w => w < 520 ? .36 : .2, (x, w, h) => {
    if (!length)
      return;
    const b = {l: LEFT, r: w - 10, t: 26, b: h - 12}, X = s => b.l + s / length * (b.r - b.l), Y = v => b.b - v * (b.b - b.t);
    x.textAlign = 'right';
    x.fillStyle = INK.ash;
    for (const n of MARKS.slice(1)) {
      line(x, [[b.l, Y(loudness(n))], [b.r, Y(loudness(n))]], INK.grid, 1);
      x.fillText(num(n), b.l - 8, Y(loudness(n)) + 5);
    }
    line(x, [[b.l, b.b], [b.r, b.b]], '#ffffff24', 2);
    // (the loudest of the seconds that go in each dot)
    const dots = Math.max(1, Math.round(b.r - b.l)), by = length / dots;
    const near = s => tops.some(top => Math.abs(top - s) <= Math.max(by * 2, 8));
    for (const warm of [false, true]) {
      x.beginPath();
      for (let i = 0; i < dots; ++i) {
        let high = 0;
        for (let s = Math.floor(i * by); s < Math.max(Math.floor(i * by) + 1, Math.floor((i + 1) * by)); ++s)
          high = Math.max(high, loudness(loud[s]));
        if (high > 0 && near(i * by) === warm)
          x.rect(b.l + i, Y(high), 1, b.b - Y(high));
      }
      x.fillStyle = warm ? INK.light : '#B9C0CEC0';
      x.fill();
    }
    x.fillStyle = INK.light;
    // (the loudest first: the time of one that would touch another is left out)
    const told = [];
    for (const top of [...tops].sort((a, b) => loud[b] - loud[a])) {
      const text = hms(top * 1000), wide = x.measureText(text).width / 2, at = clamp(X(top), b.l + wide, b.r - wide);
      if (told.some(one => Math.abs(at - one.at) < wide + one.wide + 3))
        continue;
      told.push({at, wide});
      x.textAlign = 'center';
      x.fillText(text, at, Y(loudness(loud[top])) - 7);
    }
    const here = X(position() / 1000);
    line(x, [[here, b.t - 8], [here, b.b]], INK.light, 2);
    if (hover !== null)
      line(x, [[X(hover), b.t], [X(hover), b.b]], '#ffffffa0', 1);
  });
  const text = () => {
    const at = hover ?? Math.floor(position() / 1000), v = loud[at];
    set(says, {text: !length ? '' : `${hms(at * 1000)}, ${typeof v === 'number' ? t('heard.lufs', {n: num(v)}) : t('past.unseen')}`});
    graph.tell([t('heard.film'), tops.length && t('heard.loudest', {at: tops.map(s => hms(s * 1000)).join(', ')})].filter(Boolean).join('. '));
  };
  let bye = 0;
  const point = e => {
    if (!length)
      return;
    clearTimeout(bye);
    const r = graph.node.getBoundingClientRect();
    hover = Math.round(clamp((e.clientX - r.left - LEFT) / (r.width - LEFT - 10), 0, 1) * length);
    text();
    graph.paint();
  };
  graph.node.addEventListener('pointerdown', point);
  graph.node.addEventListener('pointermove', point);
  graph.node.addEventListener('pointerleave', e => bye = setTimeout(() => {
    hover = null;
    text();
    graph.paint();
  }, e.pointerType === 'mouse' ? 0 : 2500));
  const node = el('div', {class: 'loud', hidden: true}, el('h3', {text: t('heard.film')}), graph.node, says);
  /** \param now whether there is something that is measured */
  return {node, async look(now) {
    if (film !== measuredFilm())
      [film, loud, length, tops] = [measuredFilm(), [], 0, []];
    if (now) {
      const mine = film, from = Math.max(0, loud.length ? Math.floor(position() / 1000) - 20 : 0);
      const came = await pull('heardfilm', from, () => node.isConnected);
      if (mine !== measuredFilm() || !came?.l)
        return;
      // (where it is played again from before, what comes takes the place of what there was)
      loud.length = Math.max(loud.length, came.from);
      came.l.forEach((v, i) => loud[came.from + i] = v);
      length = came.d;
      tops = loud.filter(v => typeof v === 'number').length >= 120 ? loudest(loud) : [];
    }
    hide(node, !length || !loud.some(v => typeof v === 'number'));
    text();
    graph.paint();
  }};
}

/**
 * still(): whether what there is stays as it is; other(): the reading that this one is compared with, or null: something
 * that is another one each time; adjust(name): where how a speaker sounds is changed, where there is such a place
 */
export function heard({still = () => false, other = () => null, adjust = null} = {}) {
  const says = el('p', {class: 'lead', role: 'status'}), todo = cap(''), way = el('p', {class: 'way num'});
  const bars = el('ul', {class: 'bars num'}), facts = el('dl', {class: 'facts num'}), theirs = el('dl', {class: 'facts theirs'});
  const note = el('p', {class: 'cap', dir: 'auto'});
  const louder = button({name: '', icon: 'speaker', class: 'btn', run: async () => {
    done(await order('voices'));
    look();
  }});
  const remedy = button({name: '', icon: 'tune', class: 'btn', run: () => last?.fix && fixes(last.fix)});
  const choose = n => {
    mine = n === mine ? null : n;
    if (last)
      show(last, true);
  };
  const room = roomView({film: true, still, pick: choose}), one = el('div', {class: 'group one', hidden: true, role: 'status'}), past = history();
  const node = el('div', {class: 'heard'}, says, todo, way, el('div', {class: 'heard2'}, room.node, one, bars), past.node, facts, theirs,
    el('div', {class: 'acts'}, louder, remedy), note);
  let last = null, fallen = new Map(), brought = new Map(), mine = null, held = null, than = null;

  /** The setting that is why something of the track does not go out */
  const fixes = told => sheet(told.n, [el('p', {class: 'soft', text: last.heights ? t('heard.fix.heights', {goes: last.layout})
    : t('heard.fix.more', {has: last.tracklayout, goes: last.layout})}), told.help && cap(told.help), control(told, v => {
    putSetting(told.id, v);
    shut();
  }).node]);

  function facing({from, ...is}, at) {
    const was = than?.from ? than : null;
    const before = (v, words) => was && typeof v === 'number' ? t('heard.was', {time: hms(held.time), value: words(v)}) : '';
    const lufs = digits => n => t('heard.lufs', {n: num(n, digits)});
    const highest = is.peak ?? Math.max(NONE, ...at.map(s => s.h)), about = [
      typeof is.now === 'number' && [t('heard.now'), lufs(0)(is.now), before(was?.now, lufs(0))],
      typeof is.whole === 'number' && [t('heard.whole', {time: hms(is.measured * 1000)}), lufs(1)(is.whole), before(was?.whole, lufs(1))],
      // (of a minute at least: before that it says more of the scene than of the film)
      typeof is.range === 'number' && is.measured >= 60 && [t('heard.range'), t('heard.lu', {n: num(is.range)}), ''],
      // (and of all that was heard; a player of before 3.1 says only what there was a moment ago)
      is.deep > 0 && [t('heard.deep'), t('hz', {n: num(is.deep)}), ''], highest > QUIET && [t('heard.peak'), t('db', {n: num(highest, 1)}), ''],
      is.cut > 0 && [t('heard.cut'), num(is.cut), '']].filter(Boolean);
    fill(facts, about.map(f => f[0]), () => about.map(([name]) =>
      el('div', {}, el('dt', {text: name}), el('dd', {}, el('span'), el('small', {class: 'than'})))));
    about.forEach(([, value, old], i) => {
      const [now, then] = facts.children[i].lastChild.children;
      set(now, {text: value});
      set(then, {text: old, hidden: !old});
    });
    const quiet = is.headphones ? [] : at.filter(s => s.q >= 60).map(s => speaker(s.n));
    set(note, {text: [from && t(is.headphones ? 'heard.ears' : from === 'track' ? 'heard.track' : 'heard.output'),
      from === 'track' && is.told === 'covered' && t('heard.raise'), is.lowered >= .5 && t('heard.lowered', {n: num(is.lowered)}),
      quiet.length && t('heard.quiet', {names: quiet.join(', ')})].filter(Boolean).join(' ')});
    // what goes in, what goes out, and what changes on the way
    const goes = is.headphones ? t('heard.to.ears') : from === 'output' && t('heard.to', {name: is.layout});
    const comes = is.tracklayout || from === 'track' && is.layout;
    set(way, {text: [comes && t('heard.in', {name: comes}), goes].filter(Boolean).join(' → ') +
      (is.tracklayout && is.changed ? `. ${is.changed}` : '')});
    hide(way, !way.textContent);
    // what the receiver of the user says of it, where one is asked
    const its = is.receiver, told = its && (THEIRS[its.told] || THEIRS.asking)(its);
    const plays = its && THEY_PLAY.includes(its.told) &&
      [its.mode, its.layout || its.speakers && t('rx.speakers', {n: num(its.speakers)})].filter(Boolean).join(', ');
    const lines = [told && [t('rx.gets'), told], plays && [t('rx.plays'), plays]].filter(Boolean);
    fill(theirs, lines.map(r => r[0]), () => lines.map(([name]) => el('div', {}, el('dt', {text: name}), el('dd', {dir: 'auto'}))));
    lines.forEach(([, value], i) => set(theirs.children[i].lastChild, {text: value}));
    hide(theirs, !lines.length);
    const can = typeof is.voices === 'number';
    hide(louder, !can);
    if (can)
      set(louder.lastChild, {text: is.next > is.voices ? t('heard.louder', {n: signed(is.next)}) : t('heard.asbefore')});
    set(louder, {class: is.told === 'covered' ? 'btn on' : 'btn'});
    hide(remedy, !is.fix);
    if (is.fix)
      set(remedy.lastChild, {text: is.heights ? t('heard.fix.heights', {goes: is.layout})
        : t('heard.fix.more', {has: is.tracklayout, goes: is.layout})});
    hide(louder.parentNode, louder.hidden && remedy.hidden);
  }

  /** The one that somebody chose, in words */
  function about(is, out, track) {
    const s = mine && (out.get(mine) || track.get(mine)), known = mine && (is.known.get(mine) || 0);
    const set1 = state.speakers?.at?.find(m => m.n === mine);
    hide(one, !mine);
    if (!mine)
      return;
    const uneven = set1 && state.speakers.on && state.speakers.at.some(m => m.m !== state.speakers.at[0].m);
    // (what goes to a receiver as it is, nothing here changes)
    const sets = adjust && set1 && !known;
    const facts1 = known ? [] : [[t('heard.level.now'), s?.l > QUIET ? t('db', {n: num(s.l)}) : t('heard.still')],
      [t('heard.peak'), s?.h > QUIET ? t('db', {n: num(s.h)}) : '–'], uneven && [t('spk.far'), t('spk.m', {n: num(set1.m, 1)})]].filter(Boolean);
    const word = known === 1 ? t('heard.only.they') : known === 2 ? t('heard.declared') : !(s?.q >= 60) ? ''
      : s.h > QUIET || s.q < is.measured - 5 ? t('heard.silent', {time: hms(s.q * 1000)}) : t('heard.silent.all');
    fill(one, [mine, facts1.map(f => f[0]), !!word, !!(sets)], () => [el('h3', {text: speaker(mine), dir: 'auto'}),
      facts1.length && el('dl', {class: 'facts num'}, ...facts1.map(([name]) => el('div', {}, el('dt', {text: name}), el('dd')))), word && cap(''),
      sets && el('div', {class: 'acts'}, button({name: t('heard.adjust'), icon: 'tune', class: 'btn', run: () => adjust(mine)}))]);
    facts1.forEach(([, value], i) => set(one.querySelectorAll('dd')[i], {text: value}));
    if (word)
      set(one.querySelector('.cap'), {text: word});
  }

  function show(is, again = false) {
    const level = s => ({...s, l: s.l ?? NONE, h: s.h ?? NONE}), at = (is.at || []).map(level), track = (is.track || []).map(level);
    const seconds = last && !again ? (is.time - last.time) / 1000 : 0, list = a => JSON.stringify([a?.at?.map(s => s.n), a?.track?.map(s => s.n)]);
    const same = last && list(last) === list(is), fall = (was, now) => new Map(now.map(({n, l}) =>
      [n, again ? was.get(n) ?? l : same ? falls(was.get(n) ?? NONE, l, seconds) : l]));
    fallen = fall(fallen, at);
    brought = fall(brought, track);
    const [say, what] = is.from ? [(TOLD[is.told] || TOLD.silence)(), ''] : (WHY[is.why] || (() => [t('heard.nothing'), '']))(is);
    set(says, {text: say});
    set(todo, {text: what});
    hide(todo, !what);
    // ---- the room: with headphones, those that are heard around are the ones of the track
    const out = new Map(at.map(s => [s.n, s])), into = new Map(track.map(s => [s.n, s])), stands = is.headphones ? track : at;
    const known = new Map(stands.map(s => [s.n, 0]));
    [is.plays, is.objects].forEach(more => more?.forEach(n => known.has(n) || known.set(n, 1)));
    is.declared?.forEach(n => known.has(n) || known.set(n, 2));
    if (!known.has(mine) && !into.has(mine))
      mine = null;
    const names = inOrder([...known.keys()]);
    const whose = n => known.get(n) ? `. ${t(known.get(n) === 1 ? 'heard.only.they' : 'heard.declared')}` : '';
    room.set({list: names.map(n => ({n, name: speaker(n) + whose(n), known: known.get(n),
      metres: state.speakers?.on ? state.speakers.at?.find(s => s.n === n)?.m : 0})), chosen: mine});
    if (is.from && !again)
      room.hear({at: is.time / 1000, level: Object.fromEntries(stands.map(s => [s.n, s.l]))});
    set(node, {'data-told': is.told, class: names.length ? 'heard' : 'heard bare'});
    // ---- and how loud each one is, in the track and as it goes out
    const all = is.headphones ? track.map(s => s.n) : [...new Set([...at, ...track].map(s => s.n))], two = track.length > 0;
    const open = mine && spots([mine])[0].zone;
    const drawn = rows(all, open), short = new Map(spots(all).map(s => [s.n, s.short]));
    fill(bars, drawn, () => drawn.map(({zone, of, whole}) => {
      // (the short name is for the eye; whoever listens has the whole one)
      const name = whole ? [el('span', {class: 'who', text: zoneName(zone)})]
        : [el('span', {class: 'who', 'aria-hidden': 'true', text: short.get(of[0]), title: speaker(of[0])}),
          el('span', {class: 'sr', text: speaker(of[0])})];
      return el('li', {'data-n': of[0], 'data-whole': whole}, el('button', {type: 'button', 'aria-expanded': whole ? 'false' : null,
        on: {click: () => choose(of[0])}}, ...name, el('span', {class: 'bar1', 'aria-hidden': 'true'}, el('u'), el('i'), el('b'), el('s')),
      el('span', {class: 'db'})));
    }));
    const top = (map, of) => Math.max(NONE, ...of.map(n => map.get(n) ?? NONE));
    const highest = (map, of) => Math.max(NONE, ...of.map(n => map.get(n)?.h ?? NONE));
    const old = new Map((than?.at || []).map(s => [s.n, s.l ?? NONE]));
    drawn.forEach(({of}, i) => {
      const peak = Math.max(highest(out, of), is.headphones ? highest(into, of) : NONE), row = bars.children[i], held1 = across(peak);
      row.style.setProperty('--l', across(top(is.headphones ? brought : fallen, of)).toFixed(3));
      row.style.setProperty('--h', held1.toFixed(3));
      row.style.setProperty('--in', across(two && !is.headphones ? top(brought, of) : NONE).toFixed(3));
      row.style.setProperty('--o', across(than ? top(old, of) : NONE).toFixed(3));
      set(row.firstChild, {'aria-pressed': drawn[i].whole ? null : String(of[0] === mine)});
      set(row, {'data-held': held1 > 0, 'data-both': two && !is.headphones, 'data-than': than && top(old, of) > BARE,
        'data-mine': of.includes(mine)});
      set(row.firstChild.lastChild, {text: peak > QUIET ? num(peak) : '–'});
    });
    const whole = drawn.some(r => r.whole);
    set(bars, {'data-whole': whole, 'data-many': !whole && drawn.length > 8});
    bars.style.setProperty('--rows', Math.ceil(drawn.length / 2));
    about({...is, known}, out, into);
    facing(is, at);
    last = is;
  }

  /** The reading that stays, while there are two */
  function compares() {
    const now = other();
    if (now === held)
      return;
    held = now;
    than = held && last ? last : null;
    if (last)
      show(last, true);
  }

  async function look() {
    compares();
    if (still() || !plays() || !inSight(node))
      return;
    const came = await pull('heard', undefined, () => node.isConnected);
    if (came && typeof came === 'object')
      still() || show(came);
    else
      await new Promise(next => setTimeout(next, LOST));
  }
  const bare = () => show({from: '', told: 'nothing', why: plays() ? 'waiting' : ''});
  bare();
  every(OFTEN, node, look);
  every(2000, node, () => inSight(node) && past.look(plays() && !still() && !!last?.from));
  return {node, update() {
    if (!plays() && (last?.from || last?.why))
      bare();
  }};
}
