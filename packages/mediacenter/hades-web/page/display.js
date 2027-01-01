// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The screen, corrected by hand: its black and its white, its gamma, its white balance (by eye or with a meter, over the
// greys that Hades puts up for it), its greys and its colours as somebody measured them. It is of the screen, so it is
// kept for it and is there with every film; SDR and HDR each have their own.
import {el, set, fill, hide, button, say} from './dom.js';
import {state, order, pull} from './link.js';
import {seg, slider, part, row, note, cap, num, signed, radios, radio, sure} from './kit.js';
import {help} from './setting.js';
import {halves} from './halves.js';
import {because} from './why.js';
import {act, toChapter} from './act.js';
import {words as ofMeter} from './plugged.js';
import {t} from './text.js';

const LIGHT = ['black', 'white', 'gamma'], WHITE = ['temperature', 'tint'], HIGH = ['red', 'green', 'blue'], LOW = ['redlow', 'greenlow', 'bluelow'];
/** The greys that a white balance is made with: which test pictures, and the chapter of them */
const GREYS = {sdr: [1, /^Window 10 %: grey 80 %/, /^Window 10 %: grey 20 %/], hdr: [2, /^Window 10 %: 203 cd/, /^Window 10 %: 5 cd/]};
const INKS = ['colours.red', 'colours.green', 'colours.blue', 'colours.white'];
const FILMS = [.64, .33, .3, .6, .15, .06, .3127, .329];
/** What a value that was not taken is told with */
export const failed = came => {
  if (came !== 'done' && came !== 'lost')
    say(t(came === 'level' ? 'no.level' : 'set.not'));
  return came;
};

export function display(shell, node, have) {
  let kind = null, chosen = false, grey = 0, asked = 0, files = null, filesOf = null, request = 0;
  const put = async (name, value) => failed(await order('handput', [name, value]));
  const why = because(shell, () => null), says = {fine: el('div'), greys: el('div'), colours: el('div')};

  // ---- the values, each one with its way back
  const knob = name => {
    // A pending input can outlive a signal change. Each range keeps its own value and retry queue.
    const ranges = new Map();
    let active = null;
    const place = el('div', {class: 'set', 'data-id': name});
    const back = button({name: t('hand.back'), icon: 'undo', class: 'link', run: () => put(`${kind}.${name}`, '')});
    return {name, node: place, set(words, values) {
      const told = words.find(w => w.k === name);
      if (!told)
        return;
      if (!ranges.has(kind)) {
        const target = `${kind}.${name}`;
        const unit = v => name === 'temperature' ? `${num(v)} K` : signed(v, told.dec) + (['gamma', 'tint'].includes(name) ? '' : ' %');
        ranges.set(kind, slider({name: told.n, min: told.lo, max: told.hi, step: told.st, words: unit, zero: told.c,
          run: v => put(target, String(+v.toFixed(told.dec)))}));
      }
      const one = ranges.get(kind);
      one.set({value: values[name]});
      if (!active) {
        // (what it does, once: the green and the blue do the same as the red)
        const anew = !words.slice(0, words.indexOf(told)).some(before => before.h === told.h);
        place.append(one.node, ...anew ? [help(told.h)] : [], el('div', {class: 'from pairs'}, back));
      } else if (active !== one) {
        const focused = document.activeElement === active.input;
        active.node.replaceWith(one.node);
        if (focused)
          one.input.focus({preventScroll: true});
      }
      active = one;
      set(place, {'data-changed': values[name] !== told.c ? 'yes' : null});
      hide(back.parentNode, values[name] === told.c);
    }};
  };
  const all = Object.fromEntries([...LIGHT, ...WHITE, ...HIGH, ...LOW].map(name => [name, knob(name)]));
  const some = names => el('div', {class: 'group sets'}, ...names.map(name => all[name].node));

  // ---- the white, over a grey that is on the screen
  const guide = el('div'), high = some(HIGH), low = some(LOW);
  /** Puts up one of the greys: its test pictures first, if they are not on, and its chapter when they are */
  const show = async n => {
    grey = n;
    asked = 0;
    if (n && state.pic?.pattern !== GREYS[kind][0]) {
      asked = Date.now();
      if (await act('pattern', GREYS[kind][0]) === 'nothing') {
        grey = 0;
        say(t('test.missing'));
      }
    } else if (!n && state.pic?.pattern)
      act('pattern', 0);
    update();
  };
  const go = () => {
    const [which, ...names] = GREYS[kind], marks = state.marks || [], i = marks.findIndex(m => names[grey - 1]?.test(m[1]));
    // (they are on, and it is another of them: once for each time that somebody asks for it)
    if (!grey || asked < 0 || state.pic?.pattern !== which || i < 0)
      return;
    asked = -1;
    toChapter(marks[i], true);
  };
  const guided = () => {
    // (it was ended at the TV, or here from the test pictures; or it never came)
    if (grey && (asked < 0 || asked && Date.now() - asked > 15000) && state.pic?.pattern !== GREYS[kind][0])
      grey = 0;
    fill(guide, [grey, kind], () => !grey ? [cap(t('white.what')), el('div', {class: 'acts'},
      button({name: t('white.start'), icon: 'picture', class: 'btn', run: () => show(1)}))]
      : [note(t(grey === 1 ? 'white.high' : 'white.low'), ' ', t('white.meter')), el('div', {class: 'acts'},
      button({name: t(grey === 1 ? 'white.next' : 'white.back'), icon: grey === 1 ? 'next' : 'prev', class: 'btn', run: () => show(3 - grey)}),
      button({name: t('test.end'), icon: 'stop', class: 'btn on', run: () => show(0)}))]);
    // (one grey, its three colours)
    hide(high, grey === 2);
    hide(low, grey === 1);
    go();
  };

  // ---- the greys of a meter, from a file
  const greys = el('div');
  const tellGreys = now => {
    const range = kind, {greys: f = '', else: away} = now[range];
    const pending = filesOf !== state.lut?.n || !files;
    const fit = (pending ? [] : files).filter(one => one.curve && !one.points && !one.bad);
    const missing = f && !away && !fit.some(one => one.f === f);
    fill(greys, [range, f, away, pending, fit.map(one => [one.f, one.curve])], () => [radios(t('greys'), [
      radio({name: t('greys.none'), help: t('greys.none.why'), on: !f, run: () => put(`greys.${range}`, '')}),
      (away || missing) && radio({name: f, help: pending && missing ? '' : t(missing ? 'lut.now.unreadable' : 'lut.else', {name: f}),
        on: true, run: () => {}}),
      ...fit.map(one => radio({name: one.f, help: t('lut.curve', {n: num(one.curve)}), on: !away && one.f === f,
        run: () => put(`greys.${range}`, one.f)}))].filter(Boolean)), cap(t('greys.why')),
    el('div', {class: 'group'}, row({icon: 'plus', name: t('greys.add'), help: t('greys.add.why'), run: () => shell.calibration()}).node)]);
  };

  // ---- its colours
  const wrong = el('div', {role: 'status'}), inputs = INKS.flatMap(ink => ['x', 'y'].map(way => el('input', {type: 'text', inputmode: 'decimal',
    autocomplete: 'off', class: 'num', dir: 'ltr', 'aria-label': `${t(ink)}, ${way}`})));
  const mine = () => inputs.map(one => Number(one.value.trim().replace(',', '.')));
  const take = button({name: t('colours.use'), class: 'btn', run: async () => {
    const xy = mine();
    if (!xy.every(v => Number.isFinite(v) && v >= 0 && v <= 1))
      return fill(wrong, 'numbers', () => note(t('colours.numbers')));
    const came = await order('handput', ['colours', xy.map(v => v.toFixed(4)).join(' ')]);
    fill(wrong, [came?.why, came], () => came?.ok === false && note(t('colours.not'), el('small', {lang: 'en', dir: 'ltr', text: came.why})));
    if (came === 'done')
      say(t('save.done'));
    else if (!came?.why)
      failed(came);
  }}), none = button({name: t('colours.none'), icon: 'undo', class: 'btn', run: () => put('colours', '')});
  const table = el('div', {class: 'xy', dir: 'ltr'}, el('span'), el('b', {text: 'x'}), el('b', {text: 'y'}),
    ...INKS.flatMap((ink, i) => [el('span', {text: t(ink), dir: 'auto'}), inputs[2 * i], inputs[2 * i + 1]]));

  // ---- all of it
  const kinds = seg(t('hand.films'), [['sdr', t('hand.sdr')], ['hdr', t('hand.hdr')]], id => {
    kind = id;
    chosen = true;
    grey = 0;
    update();
  }), of = el('p', {class: 'cap', dir: 'auto'}), other = el('div'), sides = halves();
  const back = button({name: t('hand.all.back'), icon: 'undo', class: 'btn wide', run: () => {
    const target = kind; // Confirm exactly the adjustment named in the question, even if playback changes.
    sure(t('hand.all.back'), t(target === 'sdr' ? 'hand.all.sdr' : 'hand.all.hdr'), t('hand.back'), () => put(target, ''));
  }});
  // (what it does by itself is what the rest of this is for by hand)
  const meter = row({icon: 'meter', name: t('meter'), help: t('meter.short'), run: () => shell.meter()});
  const measured = el('div', {class: 'group'}, meter.node);
  node.append(measured, kinds.node, of, other, says.fine, el('div', {class: 'wide2'},
    el('div', {}, part(t('hand.light'), some(LIGHT)), part(t('white'), some(WHITE), guide, high, low)),
    el('div', {}, part(t('hand.check'), el('div', {class: 'group'}, sides.node, row({icon: 'picture', name: t('tests'), help: t('test.what'),
      run: () => shell.open('picture', 'tests')}).node)), part(t('greys'), says.greys, greys),
    part(t('colours'), says.colours, cap(t('colours.why')), table, wrong, el('div', {class: 'acts'}, take, none)),
    part(t('lut.title'), el('div', {class: 'group'},
      row({icon: 'picture', name: t('lut.title'), help: t('test.lut.why'), run: () => shell.calibration()}).node)),
    el('section', {}, back))));
  let last8 = '';
  const paint = now => {
    if (!chosen)
      kind = now.kind;
    kinds.set(kind);
    set(of, {text: now.display ? t('hand.kept', {name: now.display}) : t('hand.kept.any')});
    for (const one of Object.values(all))
      one.set(now.words, now[kind].v);
    fill(other, [kind !== now.kind && state.now?.s !== 'none', kind, now[kind].bad], () => [kind !== now.kind && state.now?.s !== 'none' &&
      note(t(kind === 'sdr' ? 'hand.now.hdr' : 'hand.now.sdr')), now[kind].bad && note(t('hand.fine.bad'))]);
    tellGreys(now);
    const eight = JSON.stringify(now.colours || FILMS);
    if (eight !== last8 && !inputs.includes(document.activeElement)) {
      last8 = eight;
      (now.colours || FILMS).forEach((v, i) => inputs[i].value = num(v, 4));
    }
    hide(none, !now.colours);
    hide(back, now.words.every(w => now[kind].v[w.k] === w.c));
  };
  const update = async () => {
    const now = have.now();
    if (!now)
      return;
    hide(measured, !state.meter);
    meter.set({help: ofMeter()});
    paint(now);
    guided();
    sides.update();
    for (const of of Object.keys(says))
      fill(says[of], [state.lut?.hand?.[of]], () => why(of, []));
    if (filesOf !== state.lut?.n) {
      const ticket = ++request;
      filesOf = state.lut?.n;
      files = null;
      const came = await pull('calibration');
      // A new file list and a different choice of greys may both have arrived while this was on its way.
      if (ticket !== request)
        return;
      if (!came?.files || filesOf !== state.lut?.n) {
        filesOf = null;
        return;
      }
      files = came.files;
      const current = have.now();
      if (current)
        tellGreys(current);
    }
  };
  return update;
}
