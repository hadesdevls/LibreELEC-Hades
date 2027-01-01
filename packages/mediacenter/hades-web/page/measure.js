// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The room measured with a microphone: one that is plugged in the computer of the TV, or that of this phone, which its own
// recorder writes in a file (a page that comes from the home network cannot listen by itself). The player plays, listens and
// works it out (WebMeasure.cpp), and nothing that is heard changes until somebody accepts it here or on the TV.
import {el, set, fill, hide, button, sheet, say} from './dom.js';
import {state, order, pull, send} from './link.js';
import {row, radios, radio, pills, slider, opener, note, cap, num, signed, pickFiles, choose, drawing, line, INK} from './kit.js';
import {hz, db} from './curve.js';
import {speaker, done} from './speakers.js';
import {roomView, inOrder} from './roomview.js';
import {follow} from './tracks.js';
import {t, computer, apple} from './text.js';

const RATE = 48000, LONGEST = 180, HERE_MS = 1500; // (WebMeasure.cpp: LONGEST; HadesMeasure.cpp: NOBODY)
const TOP = 15, BOTTOM = -21, GREY = '#98A0B4';
const SOUNDS = `audio/${'*'},video/mp4,.m4a,.wav,.ogg,.aac,.mp3,.amr,.3gp`; // (what a recorder writes)
const now = () => state.measure || {};
const ask = async (what, text = '') => done(await order('measuredo', [what, text]));

const WHY = {nosound: () => t('measure.why.nosound'), notheard: () => t('measure.why.notheard'), clipped: () => t('measure.why.clipped'),
  noise: () => t('measure.why.noise'), knock: () => t('measure.why.noise'), skipped: () => t('measure.why.skipped'),
  nomicrophone: () => t('measure.why.nomicrophone'), changed: () => t('measure.why.changed'), headphones: () => t('measure.why.headphones'),
  nopcm: () => t('measure.why.nopcm'), plays: () => t('spk.busy'), notthere: () => t('measure.why.notthere'),
  memory: () => t('measure.why.memory'), broken: () => t('measure.why.broken')};
const why = word => WHY[word]?.() || '';
const AIMS = {cinema: () => t('measure.aim.cinema'), flat: () => t('measure.aim.flat'), own: () => t('measure.aim.own')};

// ---- the room, from above, with who plays and where the microphone goes (SpotOf: metres to the right, and to the front)
const SPOTS = [[0, 0], [-.5, 0], [.5, 0], [-.25, .4], [.25, .4], [0, -.4]];
function map() {
  const room = roomView({above: true, corner: false});
  set(room.node, {class: 'hall around', 'aria-hidden': 'true', inert: true});
  return {node: room.node, update() {
    const {speakers = [], want = 1, places = 0, phase, job, n} = now(), plays = phase === 'playing';
    const next = plays && job !== 'place' ? 0 : places;
    room.set({list: inOrder(speakers).map(one => ({n: one, name: speaker(one)})), marks: SPOTS.slice(0, job === 'phone' && plays ? 1 : want)
      .map(([x, y], i) => ({x, y, is: i === next ? 'on' : i < next ? 'done' : ''}))});
    room.speaks(plays && n || null);
  }};
}

// ---- what came of it
function curves(told, picked) {
  const X = (w, f) => Math.log(f / 20) / Math.log(1000) * w, Y = (h, v) => (TOP - v) / (TOP - BOTTOM) * h;
  return drawing(t('measure.curve'), w => w < 520 ? .66 : .46, (x, w, h) => {
    x.fillStyle = INK.quiet;
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      line(x, [[X(w, f), 0], [X(w, f), h]], INK.grid, 1);
      if ([100, 1000, 10000].includes(f))
        x.fillText(hz(f), X(w, f) + 5, h - 8);
    }
    for (const v of [10, 0, -10, -20]) {
      line(x, [[0, Y(h, v)], [w, Y(h, v)]], v ? INK.grid : INK.quiet, 1);
      x.fillText(t('db', {n: signed(v)}), 6, Y(h, v) - 5);
    }
    // (in pieces: with a null, that speaker was not heard there)
    const one = told.speakers[picked()], way = (curve, ink, wide, dash = []) => {
      let piece = [];
      for (const [i, v] of [...curve ?? [], null].entries())
        if (v !== null)
          piece.push([i / (curve.length - 1) * w, Y(h, Math.min(Math.max(v, BOTTOM - 3), TOP + 3))]);
        else if (piece.length) {
          line(x, piece, ink, wide, dash);
          piece = [];
        }
    };
    way(one.wanted, INK.paper, 1.5, [5, 6]);
    way(one.before, GREY, 2);
    way(one.after, INK.light, 2.8);
  });
}

/** How long each note of the bass lasts: from 20 to 200 Hz to the right, and half a second down */
function lasts(bass, name, ink) {
  const node = drawing(name, .8, (x, w, h) => {
    // (whole points of the screen: two that lie one over another would draw a line between them)
    const fine = devicePixelRatio || 1, at = (i, of, size) => Math.round(i / of * size * fine) / fine;
    x.fillStyle = ink;
    bass.db.forEach((notes, i, {length}) => notes.forEach((v, k) => {
      x.globalAlpha = Math.max(0, 1 + v / 30) ** 1.4;
      const left = at(i, length, w), top = at(k, notes.length, h);
      x.fillRect(left, top, at(i + 1, length, w) - left, at(k + 1, notes.length, h) - top);
    }));
    x.globalAlpha = 1;
    x.fillStyle = INK.paper;
    for (const f of [50, 100])
      x.fillText(hz(f), Math.log(f / 20) / Math.log(10) * w, h - 8);
  }).node;
  return el('figure', {}, node, el('figcaption', {text: name}));
}

function result(told, shell) {
  let i = 0;
  const who = pills(t('speakers'), k => {
    i = k;
    show();
  }), says = cap(''), place = told.speakers[0]?.after && curves(told, () => i);
  const show = () => {
    const one = told.speakers[i];
    who.set(told.speakers.map((s, k) => [k, speaker(s.n)]), i);
    set(says, {text: [t('spk.m', {n: num(one.m, 2)}), told.levels && db(one.db), one.turned && t('measure.turned'),
      one.cut && t('spk.small', {n: num(one.cut)})].filter(Boolean).join(', ')});
    place?.paint();
  };
  if (told.speakers.length)
    show();
  const longest = told.bass?.last.indexOf(Math.max(...told.bass.last));
  const legend = place && el('p', {class: 'legend'}, el('span', {class: 'was', text: t('measure.before')}),
    el('span', {class: 'is', text: told.checked ? t('measure.heard') : t('measure.after')}), el('span', {class: 'aim', text: t('measure.wanted')}));
  return el('div', {class: 'does'}, who.node, place?.node, legend, says,
  told.wrong && note(t('measure.wrong', {name: speaker(told.wrong.n), db: t('db', {n: num(told.wrong.db)}), hz: hz(told.wrong.hz)})),
  told.checked && !told.wrong && note(t('measure.right')),
  told.good && note(t('measure.good')),
  ...told.missed.map(m => note(`${speaker(m.n)}: ${why(m.why)}`)),
  !!told.knob && note(t('measure.knob', {n: t('db', {n: signed(told.knob)})})),
  told.phone && note(told.levels ? t('measure.phone.got') : t('measure.phone.far')),
  told.lowered > .05 && cap(t('eq.lowered', {n: t('db', {n: num(told.lowered, 1)})})),
  told.bass && opener(t('measure.bass'), t('measure.bass.is', {hz: hz(told.bass.hz[longest]), s: num(told.bass.last[longest], 2),
    now: num((told.less || told.bass).last[longest], 2)}), el('div', {class: 'lasts'}, lasts(told.bass, t('measure.before'), GREY),
      told.less && lasts(told.less, t('measure.after'), INK.light)), cap(t('measure.bass.why'))));
}

// ---- a curve of one's own: three hands, and the points that the player reads (AERoomStudy.cpp: WantedDb)
const pointsOf = (deep, bass, treble) => [[20, deep], [40, deep], [90, bass], [250, 0], [1500, 0], [10000, +(treble * .6).toFixed(1)],
  [20000, treble]];
const wordsOf = hands => pointsOf(...hands).flat().join(' ');
const handsOf = own => own?.length === 14 ? [own[1], own[5], own[13]] : [6, 4, -3];
function drawn() {
  let mine = null, wait = 0;
  const go = () => {
    clearTimeout(wait);
    wait = setTimeout(async () => {
      await ask('own', wordsOf(mine));
      mine = null;
    }, 500);
  };
  const hand = (i, name, min, max) => slider({name, min, max, step: .5, zero: 0, words: db, run: v => {
    mine ||= handsOf(now().own);
    mine[i] = v;
    go();
  }});
  const all = [hand(0, t('measure.own.deep'), -6, 12), hand(1, t('measure.own.bass'), -6, 10), hand(2, t('measure.own.treble'), -10, 6)];
  return {node: el('div', {class: 'group'}, ...all.map(one => one.node)), update() {
    const values = mine || handsOf(now().own);
    all.forEach((one, i) => one.set({value: values[i]}));
  }};
}

// ---- the microphone of this phone
/** What a recording has, as numbers of 16 bits: {rate, bytes}, or null */
export async function heard(file) {
  try {
    // (it only decodes, which also a page without a certificate can do)
    const sound = await new OfflineAudioContext(1, 1, RATE).decodeAudioData(await file.arrayBuffer());
    // (of a long one, its end: whoever begins to record long before stops when the last speaker does)
    const from = sound.getChannelData(0).subarray(-LONGEST * RATE), out = new Int16Array(from.length);
    for (let i = 0; i < from.length; ++i)
      out[i] = Math.max(-32768, Math.min(32767, Math.round(from[i] * 32768)));
    return {rate: sound.sampleRate, bytes: new Uint8Array(out.buffer)};
  } catch {
    return null;
  }
}

/** The panel */
export function measure(shell) {
  let told = null, asked = null, sending = null;
  const about = el('p', {class: 'soft', text: t('measure.what')});
  const room = map(), word = el('p', {class: 'lead', role: 'status'}), bar = el('progress', {max: 1}), trouble = el('div', {role: 'status'});
  const act = (name, what, text, more = {}) => button({name, class: 'btn', ...more, run: () => ask(what, text)});

  // before
  const which = row({icon: 'sound', name: t('measure.microphone'), run: () => choose(t('measure.microphone'),
    now().microphones.map(name => [name, name, '']), now().microphone, name => ask('microphone', name), cap(t('measure.best')))});
  const curve = row({icon: 'send', name: t('measure.file'), run: () => pickFiles('.txt,.cal,.frd,.csv,text/plain', async ([file]) => {
    const came = file.size > 65536 ? 'not'
      : await send('measurein', new Uint8Array(await file.arrayBuffer()), ['curve', file.name.normalize('NFC')]);
    say(came === 'done' ? t('measure.file.in') : came === 'not' ? t('measure.file.no') : t('no.busy'));
  }, false)});
  // (the order alone: a file of nothing is not one, and the player would refuse it)
  const nocurve = button({name: t('measure.file.out'), icon: 'x', class: 'btn', run: async () => done(await order('measurein', ['curve', '']))});
  const many = pills(t('measure.places'), n => ask('places', String(n)));
  const start = act(t('measure.start'), 'measure', '', {icon: 'speaker', class: 'btn on wide'});
  const spots = el('div', {class: 'sl'}, el('div', {class: 'l'}, el('span', {text: t('measure.places')})), many.node,
    el('small', {text: t('measure.places.why')}));
  const own = el('div', {class: 'measures'}, el('div', {class: 'group'}, which.node, curve.node, spots), el('div', {class: 'acts'}, nocurve),
    cap(t('measure.how')), start);
  const none = el('div', {}, note(t('measure.none')));
  const sounds = act(t('measure.phone.play'), 'phone', '', {icon: 'speaker', class: 'btn on wide'});
  // (what an iPhone records stays in its own app until somebody takes it out)
  const last = apple ? t('measure.phone.ios') : t('measure.phone.four');
  const steps = el('ol', {class: 'steps'}, ...[t('measure.phone.one'), t('measure.phone.two'), t('measure.phone.three'), last]
    .map(what => el('li', {text: what})));
  // In the hand, the first thing is what the hand holds: the way is in sight, and the microphone of the PC comes after it
  const hand = !computer(), its = el('h3', {dir: 'auto'});
  const wired = hand ? el('section', {class: 'phoned'}, its, cap(t('measure.best')), own) : own;
  if (hand)
    set(start, {class: 'btn wide'});
  const phone = hand ? el('section', {class: 'phoned'}, el('h3', {text: t('measure.phone')}), cap(t('measure.phone.what')), steps, sounds)
    : opener(t('measure.phone'), t('measure.phone.what'), steps, sounds);
  const before = el('div', {class: 'firsts'}, ...hand ? [phone, none, wired] : [none, wired, phone]);

  // while it plays
  const stop = act(t('measure.stop'), 'stop', '', {icon: 'stop', class: 'btn on wide'});
  const recorder = () => pickFiles(SOUNDS, async ([file]) => {
    sending = 0;
    paint();
    const sound = await heard(file);
    if (!sound) {
      sending = null;
      paint();
      return say(t('measure.phone.not'));
    }
    const came = await send('measurein', sound.bytes, ['recorded', String(sound.rate)], part => {
      sending = part;
      paint();
    });
    sending = null;
    paint();
    if (came !== 'done')
      done(came);
  }, false);
  const give = button({name: t('measure.phone.give'), icon: 'send', class: 'btn on wide', run: recorder});
  const mine = el('div', {class: 'measures'}, el('p', {class: 'lead', text: t('measure.phone.after')}), apple && cap(last), give,
    el('div', {class: 'acts'}, act(t('measure.anew'), 'forget', '', {icon: 'restart'})));

  // between places, and at the end
  const next = act(t('measure.start'), 'measure', '', {icon: 'speaker', class: 'btn on wide'});
  const between = el('div', {class: 'measures'}, next, el('div', {class: 'acts'}, act(t('measure.finish'), 'finish'),
    act(t('measure.last'), 'again', '', {icon: 'restart'})));
  const what = el('div'), use = act(t('measure.use'), 'use', '', {icon: 'tick', class: 'btn on wide'});
  const undo = act(t('undo'), 'undo', '', {icon: 'undo'});
  const used = note(t('measure.used'), el('div', {class: 'acts'}, undo));
  const check = act(t('measure.check'), 'check', '', {icon: 'sound'});
  const compare = button({name: '', icon: 'ears', class: 'btn', run: () => {
    const m = now(), on = m.phase === 'playing' && m.job === 'compare';
    return ask(on && m.with ? 'without' : 'with');
  }}), hush = act(t('measure.hush'), 'stop', '', {icon: 'stop'});
  const mineOwn = drawn(), aims = el('div'), wanted = opener(t('measure.aim'), '', aims, mineOwn.node);
  const after = el('div', {class: 'measures'}, what, use, used, el('div', {class: 'acts'}, compare, hush, check),
    cap(t('measure.compare.why')), wanted,
    el('div', {class: 'acts'}, act(t('measure.anew'), 'forget', '', {icon: 'restart'})));

  const ways = opener(t('measure.when'), '', cap(t('measure.when.why')));
  function paint() {
    const m = now(), compares = m.phase === 'playing' && m.job === 'compare', plays = m.phase === 'playing' && !compares;
    const ends = m.phase === 'result' || compares, waits = m.phase === 'ready' && (m.waits || sending !== null);
    fill(trouble, m.why, () => m.why && note(why(m.why)));
    hide(before, m.phase !== 'ready' || waits);
    hide(about, before.hidden);
    hide(none, !!m.microphones?.length);
    hide(wired, !m.microphones?.length);
    which.set({value: m.microphone || t('measure.choose')});
    set(its, {text: m.microphone || t('measure.microphone')});
    set(start, {disabled: !m.microphone});
    curve.set({value: m.file || '', help: t('measure.file.why')});
    hide(nocurve.parentNode, !m.file);
    many.set([1, 3, 6].map(n => [n, num(n)]), m.want);
    hide(mine, !waits);
    hide(give, sending !== null);
    hide(mine.lastChild, sending !== null);
    hide(stop, !plays);
    hide(room.node, !plays && m.phase !== 'placed');
    room.update();
    const who = m.n && [speaker(m.n), m.of && t('measure.of', {i: num(m.i + 1), of: num(m.of)})].filter(Boolean).join(', ');
    set(word, {text: sending !== null ? t('measure.phone.sending') : m.phase === 'working' ? t('measure.working')
      : m.phase === 'placed' ? t('measure.next', {i: num(m.places + 1), of: num(m.want)}) : !plays ? '' : m.again ? why(m.again)
        : m.job === 'phone' && !m.n ? t('measure.phone.now') : m.step === 'speaker' && who || t('measure.quiet')});
    hide(word, !word.textContent);
    hide(bar, !plays && m.phase !== 'working' && sending === null);
    if (plays)
      bar.value = m.part;
    else if (sending)
      bar.value = sending;
    else
      bar.removeAttribute('value');
    hide(between, m.phase !== 'placed');
    hide(next, m.places >= m.want);
    hide(after, !ends || !told);
    if (ends && asked !== m.v) {
      const mineNow = asked = m.v;
      // (a noise that starts or stops is another version of the same)
      pull('measure').then(came => {
        if (mineNow !== asked)
          return;
        if (!came?.speakers)
          asked = null;
        else if (JSON.stringify(came) !== JSON.stringify(told)) {
          told = came;
          paint();
        }
      });
    }
    if (ends && told) {
      fill(what, told, () => result(told, shell));
      hide(use, m.used || told.good);
      set(use, {disabled: compares});
      hide(used, !m.used);
      set(compare.lastChild, {text: !compares ? t('measure.compare') : m.with ? t('measure.with') : t('measure.without')});
      hide(compare.parentNode, told.phone);
      hide(compare.parentNode.nextSibling, told.phone);
      hide(hush, !compares);
      hide(check, compares);
      hide(wanted, told.phone);
      fill(aims, [m.aim, !!m.own?.length], () => radios(t('measure.aim'), Object.entries(AIMS).map(([id, name]) => radio({name: name(),
        on: m.aim === id, run: () => id === 'own' && !m.own?.length ? ask('own', wordsOf(handsOf())) : ask('aim', id)}))));
      hide(mineOwn.node, m.aim !== 'own');
      mineOwn.update();
    }
    if (m.phase !== 'result' && !compares)
      told = asked = null;
  }
  const here = setInterval(() => order('measuredo', ['here', '']), HERE_MS);
  const all = [about, trouble, room.node, word, bar, stop, mine, before, between, after, ways];
  const node = sheet(t('measure'), all, () => {
    clearInterval(here);
    order('measuredo', ['leave', '']);
  });
  order('measuredo', ['here', '']);
  follow(node, paint);
}
