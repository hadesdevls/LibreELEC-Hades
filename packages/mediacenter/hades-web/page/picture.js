// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Picture: how this film looks, what its light is, when each profile is used, and the test pictures.
import {el, set, fill, button, hide} from './dom.js';
import {state} from './link.js';
import {page, part, seg, toggle, row, note, cap} from './kit.js';
import {analyser, screen, stage, curve, curveWords, graph, stats, past, apart} from './meters.js';
import {profiles, controls, isFirst, chips, hold, saving, route, advanced, inUse} from './look.js';
import {rules} from './rules.js';
import {halves} from './halves.js';
import {plays} from './now.js';
import {act} from './act.js';
import {t} from './text.js';

/** Look: the picture before and after, the profile, the curve and the controls */
function look(shell, node, told) {
  const eyes = analyser(node), view = screen({cut: true, meters: eyes}), bend = curve(w => w < 520 ? .74 : .56), words = el('p', {class: 'cap'});
  eyes.add(bend, {show: now => set(words, {text: curveWords(now)})});
  const some = chips(shell), first = controls((main, here) => main && here), more = controls((main, here) => !main && here);
  const others = controls((main, here) => !here), bar = saving(() => told.now()), way = el('p', {class: 'lead'}), none = el('div');
  const beam = row({icon: 'beam', name: t('projector'), help: t('projector.short'), run: shell.projector});
  // (for who looks for it; and for everybody, once something of it is in use)
  const byHand = row({icon: 'tune', name: t('hand'), help: t('hand.short'), run: () => shell.open('hand')});
  const fine = el('div', {class: 'group'}, byHand.node);
  const open = button({name: '', class: 'btn wide', 'aria-expanded': String(advanced.on()), run: () => {
    advanced.use(!advanced.on());
    show();
  }});
  const deep = el('div', {}, more.node, el('h3', {class: 'apart', text: t('look.others')}), others.node, cap(t('look.others.why')));
  const show = () => {
    set(open, {'aria-expanded': String(advanced.on())});
    set(open.lastChild, {text: advanced.on() ? t('advanced.less') : t('advanced')});
    hide(deep, !advanced.on());
    hide(fine, !advanced.on() && !inUse());
  };
  show();
  node.append(el('div', {class: 'wide2'},
    el('div', {}, stage(view), el('div', {class: 'acts'}, hold()), cap(t('look.hold.why')), part(t('profile'), some.node)),
    el('div', {}, part(t('curve.title'), way, bend.node, words), el('section', {}, none, first.node, open, fine, deep),
      el('section', {class: 'group'}, row({icon: 'link', name: t('signal'), help: t('signal.short'), run: shell.signal}).node,
        beam.node, row({icon: 'timer', name: t('moments'), help: t('moments.short'), run: shell.moments}).node,
        row({icon: 'tune', name: t('look.all'), help: t('look.all.why'), run: () => shell.open('settings')}).node))), bar.node);
  return {told: now => {
    some.set(now);
    first.set(now);
    more.set(now);
    others.set(now);
    const here = now.controls.filter(c => c.here), key = [here.length, here.some(isFirst), plays(), state.pic?.can, state.pic?.route, now.film?.f];
    fill(none, key, () => [
      !state.pic?.can && note(plays() ? t('look.wait') : t('look.nofilm')),
      state.pic?.can && !here.some(isFirst) && now.film?.f !== 'sdr' && (state.pic.route === 'kodi' ? note(t('look.kodi')) :
        state.pic.route === 'asis' && note(t('look.asis'), ' ', button({name: t('look.fit'), class: 'link', run: () =>
          shell.open('settings', 'system.hdr')}))),
    ]);
    [others.node.previousSibling, others.node.nextSibling].forEach(one => hide(one, others.node.hidden));
  }, update() {
    set(way, {text: route(), hidden: !route()});
    hide(beam.node, !state.projector?.brand);
    byHand.set({help: inUse() || t('hand.short')});
    hide(fine, !advanced.on() && !inUse());
    bar.update();
  }};
}

const METERS = () => [['wave', t('meter.wave')], ['hist', t('meter.hist')], ['chart', t('meter.chart')]];
export const meterWords = which => ({wave: t('meter.wave.why'), hist: t('meter.hist.why'), chart: t('meter.chart.why')})[which];
/** Which meter, and by colour or not: the same in the page, in Picture tuning and in the window of their own */
export function choice(eyes, redraw) {
  const own = {which: 'wave', rgb: false};
  const change = () => {
    set(colours, {'aria-pressed': String(own.rgb), class: own.rgb ? 'btn on' : 'btn', hidden: own.which !== 'wave'});
    redraw(own);
    eyes.again();
  };
  const pick = seg(t('meters'), METERS(), id => {
    own.which = id;
    change();
  }, 'wave');
  const colours = button({name: t('meter.colours'), class: 'btn', 'aria-pressed': 'false', run: () => {
    own.rgb = !own.rgb;
    change();
  }});
  const freeze = button({name: t('meter.freeze'), icon: 'freeze', class: 'btn', 'aria-pressed': 'false', run: () => {
    const on = !eyes.frozen();
    eyes.freeze(on);
    set(freeze, {'aria-pressed': String(on), class: on ? 'btn on' : 'btn'});
    set(freeze.lastChild, {text: on ? t('meter.go') : t('meter.freeze')});
  }});
  return {own, pick, colours, freeze};
}

function meters(shell, node) {
  const eyes = analyser(node), view = screen({meters: eyes}), numbers = stats(advanced.on, view),
    why = el('p', {class: 'cap', text: meterWords('wave')});
  const tools = choice(eyes, own => set(why, {text: meterWords(own.which)}));
  const place = graph(() => tools.own.which, () => tools.own.rgb, w => tools.own.which === 'chart' ? .8 : w < 520 ? .74 : .56);
  eyes.add(place, numbers);
  const light = past(w => w < 520 ? .4 : .2, null), wide = matchMedia('(min-width: 1180px)').matches;
  const more = toggle({name: t('meter.more'), run: on => {
    advanced.use(on);
    more.set({on});
    eyes.again();
  }});
  more.set({on: advanced.on()});
  node.append(el('div', {class: 'wide2'},
    el('div', {}, stage(view), el('div', {class: 'acts'}, tools.freeze, tools.colours,
      wide && button({name: t('meter.window'), icon: 'window', bare: true, class: 'round', run: own})), numbers.node,
      el('div', {class: 'group'}, more.node)),
    el('div', {}, el('section', {}, tools.pick.node, place.node, why), part(t('past'), light.node, light.says, cap(t('past.why'))))));
  return {update() {}};
}
/** The meters in a window of their own */
export function own() {
  apart(`${t('meters')} - LibreELEC Hades`, () => {
    const node = el('div', {class: 'apart-in'}), eyes = analyser(node), numbers = stats(() => true), tools = choice(eyes, () => {});
    const place = graph(() => tools.own.which, () => tools.own.rgb, 0);
    eyes.add(place, numbers);
    node.append(el('div', {class: 'bar2'}, tools.pick.node, tools.freeze, tools.colours), place.node, numbers.node);
    return node;
  });
}

// ------------------------------------------------------------------------------------------- the test pictures

const PATTERNS = () => [[1, 'SDR', t('test.sdr')], [2, 'HDR10', t('test.hdr')], [3, 'Dolby Vision', t('test.dv')],
  [4, t('test.black'), t('test.black.why')]];
/** What the chapter of the test pictures that is on is for, by the word that its name has in every language: its code */
function tests(shell, node) {
  const now = el('div', {class: 'tests-now'}), list = el('div', {class: 'group'});
  const rows = PATTERNS().map(([n, name, help]) => {
    const one = row({icon: 'picture', name, help, go: false, run: async () => {
      if (await act('pattern', state.pic?.pattern === n ? 0 : n) === 'nothing')
        fill(now, 'none', () => note(t('test.missing')));
    }});
    return {n, one};
  });
  const step = n => button({name: n < 0 ? t('test.back') : t('test.on'), icon: n < 0 ? 'prev' : 'next', class: 'btn',
    run: () => act('chapter', n)});
  list.append(...rows.map(r => r.one.node));
  // (one by one, in any order: each one is a chapter, that stays until the next)
  const sides = halves(), names = el('div', {class: 'opens tall', hidden: true});
  const all = row({name: t('test.all'), 'aria-expanded': 'false', run: () => {
    set(all.node, {'aria-expanded': String(names.hidden)});
    hide(names, !names.hidden);
    names.querySelector('.sel')?.scrollIntoView({block: 'nearest'});
  }});
  const more = el('div', {class: 'group', hidden: true}, el('div', {class: 'opener'}, all.node, names), sides.node);
  node.append(el('div', {class: 'two t'}, part(t('test.title'), cap(t('test.what')), now, more, list),
    part(t('test.screen'), cap(t('test.screen.why')), el('div', {class: 'group'},
      row({icon: 'picture', name: t('test.peak'), help: t('test.peak.why'),
        run: () => shell.open('settings', 'system.dolbyvision/videoscreen.hadesdvhdr10peak')}).node,
      row({icon: 'picture', name: t('test.lut'), help: t('test.lut.why'), run: () => shell.calibration()}).node,
      row({icon: 'screen', name: t('test.display'), help: t('test.display.why'), run: () => shell.open('settings', 'system.display')}).node,
      row({icon: 'beam', name: t('projector'), help: t('projector.why'), run: shell.projector}).node))));
  return {update() {
    const on = state.pic?.pattern || 0, is = state.now || {};
    for (const r of rows)
      r.one.set({'aria-pressed': String(r.n === on), class: r.n === on ? 'row sel' : 'row'});
    fill(now, [on, is.chapter, is.chapters, state.marks?.length], () => on > 0 && el('div', {class: 'group on'},
      el('div', {class: 'row'}, el('span', {class: 'm'}, el('small', {text: t('test.now')}),
        el('b', {text: state.marks?.[is.chapter - 1]?.[1] || '', dir: 'auto'}),
        el('small', {text: t('test.of', {n: is.chapter || 1, all: is.chapters || 1})}))),
      el('div', {class: 'acts in'}, step(-1), step(1), button({name: t('test.end'), icon: 'stop', class: 'btn on', run: () => act('pattern', 0)}))));
    const marks = on ? state.marks || [] : [];
    hide(more, !marks.length);
    fill(names, marks, () => marks.map(([from, name]) => row({name, go: false, run: () => act('seekto', Math.ceil(from) + 1)}).node));
    [...names.children].forEach((one, i) => {
      const at = i + 1 === is.chapter;
      set(one, {class: at ? 'row sel' : 'row', 'aria-pressed': String(at)});
    });
    sides.update();
  }};
}

const TABS = {look, meters, rules, tests};
export default function picture(shell, arg) {
  const which = TABS[arg] ? arg : 'look', inside = el('div', {class: 'inside'});
  const tabs = seg(t('picture'), [['look', t('look')], ['meters', t('meters')], ['rules', t('rules')], ['tests', t('tests')]],
    id => shell.open('picture', id), which);
  const node = page(t('picture'), tabs.node, inside);
  let mine = null;
  const told = profiles(node, now => mine?.told?.(now));
  mine = TABS[which](shell, inside, told);
  return {node, update() {
    if (which === 'look' || which === 'rules')
      told.update();
    mine.update();
  }};
}
