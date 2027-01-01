// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The picture by hand, for who wants to touch all of it. It is in two places, and each thing is in one of them: what
// changes the film (its curve, its shadows, its colours), that is tried in what plays and kept in a profile; and what
// corrects the screen (display.js), that is kept for it and is of every film. In the middle, everything is as it came.
import {el, set, fill, hide, button} from './dom.js';
import {state} from './link.js';
import {seg, part, row, note, cap, some} from './kit.js';
import {analyser, screen, stage} from './meters.js';
import {recent} from './light.js';
import {profiles, hold, tries, saving, put, route, used, SOURCE} from './look.js';
import {control, help, seeIt} from './setting.js';
import {steps} from './settings.js';
import {hands, bend} from './bend.js';
import {wheel, SATURATION, HUE} from './wheel.js';
import {display} from './display.js';
import {fit} from './fit.js';
import {because} from './why.js';
import {t} from './text.js';

const V = 'videoscreen.hades';
export const SHAPE = ['mapmidtones', 'mapshadows', 'mapshoulder', 'mapstart', 'mapcolour'], SCENE = ['scenerise', 'scenefall', 'filmpeak'];
/** The light of the spot of the picture that somebody points at, in words, and the curve that shows where it is */
export function pointed(curve, one) {
  const from = curve.mark(one);
  return !one ? t('hand.spot.how') : t(one.over ? 'hand.spot.over' : from === null ? 'hand.spot.only' : 'hand.spot.is',
    {shown: some(one.light), film: some(from ?? 0)});
}

/** One by one: a control, what it does (once, where the next ones do the same), where its value comes from, and the way back to the middle */
export function knobs(names) {
  const node = el('div', {class: 'group sets'});
  let made = [];
  return {node, set(told) {
    const all = names.map(name => told.controls.find(c => c.id === V + name)).filter(Boolean);
    fill(node, all.map(c => [c.id, c.o]), () => (made = all.map((c, i) => {
      const now = () => made.find(m => m.id === c.id).now, one = control(c, value => put(now(), value)), says = el('span');
      const back = button({name: t('hand.back'), icon: 'undo', class: 'link', run: () => put(c, String(c.d))});
      const anew = c.h && !all.slice(0, i).some(before => before.h === c.h);
      return {id: c.id, one, says, back, now: c, node: el('div', {class: 'set', 'data-id': c.id}, one.node, anew && help(c.h),
        seeIt(c.id, c.n, () => used(now()), value => put(now(), value)), el('div', {class: 'from pairs'}, says, back))};
    })).map(m => m.node));
    for (const c of all) {
      const m = made.find(m => m.id === c.id), moved = String(c.use) !== String(c.d);
      m.now = c;
      m.one.set({...c, v: String(c.use)});
      set(m.node, {'data-from': c.from, 'data-changed': moved ? 'yes' : null});
      set(m.says, {text: moved ? SOURCE[c.from]() : ''});
      hide(m.back, !moved);
    }
  }};
}

function film(shell, node, have) {
  const eyes = analyser(node), told = profiles(node, now => paint(now)), why = because(shell, told.now);
  const curve = bend(have, eyes, told.now, w => w < 520 ? .86 : .6);
  const words = el('p', {class: 'cap', role: 'status'});
  const view = screen({cut: true, meters: eyes, spot: one => set(words, {text: pointed(curve, one)})});
  const point = button({name: t('hand.spot'), icon: 'search', class: 'btn', run: () => view.point(view.there() ? null : undefined)});
  const shape = knobs(SHAPE), scene = knobs(SCENE), whole = knobs(['saturation', 'hue']), dark = knobs(['raisedblack']), around = wheel();
  const bar = saving(() => told.now()), side = tries();
  const six = ['red', 'yellow', 'green', 'cyan', 'blue', 'magenta'].flatMap(name => [`sat${name}`, `hue${name}`]), each = knobs(six);
  const says = {curve: el('div'), scene: el('div'), colour: el('div'), black: el('div')}, way = el('p', {class: 'lead'});
  const numbers = el('div', {class: 'opens', hidden: true}, each.node), open = row({name: t('wheel.numbers'), 'aria-expanded': 'false', run: () => {
    set(open.node, {'aria-expanded': String(numbers.hidden)});
    hide(numbers, !numbers.hidden);
  }});
  const last = recent(w => w < 520 ? .5 : .3);
  eyes.add(around, last);
  set(words, {text: t('hand.spot.how')});
  node.append(el('div', {class: 'wide2'},
    el('div', {}, stage(view), words, el('div', {class: 'acts'}, point, hold()), el('section', {}, el('h2', {text: t('hand.curve')}), says.curve, way,
      curve.graph, curve.parts.key, curve.parts.pick, curve.parts.point, el('div', {class: 'group'}, curve.parts.more)),
    part(t('tuning.tries'), side.node, cap(t('tuning.tries.why')))),
    el('div', {}, part(t('hand.shape'), cap(t('hand.shape.why')), shape.node), part(t('hand.colour'), says.colour, whole.node, cap(t('wheel.why')),
      around.node, el('div', {class: 'group'}, el('div', {class: 'opener'}, open.node, numbers))),
    part(t('hand.scene'), says.scene, scene.node, el('h3', {text: t('last')}), last.node), part(t('hand.black'), says.black, dark.node))), bar.node);
  const paint = now => {
    shape.set(now);
    scene.set(now);
    whole.set(now);
    dark.set(now);
    each.set(now);
    around.set(now.controls);
  };
  const reasons = {curve: ['curve', ['curve', ...SHAPE]], scene: ['speed', SCENE], colour: ['colour', ['saturation']],
    black: ['black', ['raisedblack']]};
  return () => {
    told.update();
    curve.update();
    bar.update();
    side.update();
    for (const [name, [of, ids]] of Object.entries(reasons)) {
      const said = state.lut?.hand?.[of], more = name === 'scene' && !said ? state.lut?.hand?.peak : said;
      fill(says[name], [more, state.pic?.route, told.now()?.film, state.now?.s === 'none'], () => why(more === said ? of : 'peak', ids));
    }
    const text = state.now?.s === 'none' ? t('hand.nofilm') : route();
    set(way, {text, hidden: !text || says.curve.childNodes.length > 0});
    set(point, {disabled: state.now?.s === 'none'});
  };
}

const VIEWS = {film: [film, 'hand.title.film', 'hand.what.film'], screen: [display, 'hand.title.screen', 'hand.what.screen'],
  fit: [fit, 'fit.title', 'fit.what']};
export default function hand(shell, arg) {
  const which = VIEWS[arg] ? arg : 'film', [make, title, what] = VIEWS[which];
  const inside = el('div', {class: 'inside'}), have = hands(), undo = steps(), cannot = el('div');
  const tabs = seg(t('hand'), [['film', t('hand.of.film')], ['screen', t('hand.of.screen')], ['fit', t('hand.of.fit')]],
    id => shell.open('hand', id), which);
  const back = button({name: t('picture'), icon: 'left', class: 'btn back', run: () => shell.open('picture')});
  const node = el('div', {class: 'page pad'}, el('div', {class: 'tools'}, back, undo.node), el('h1', {text: t(title)}),
    el('p', {class: 'lead', text: t(what)}), tabs.node, cannot, inside);
  const update = make(shell, inside, have);
  return {node, update() {
    have.update();
    undo.update();
    fill(cannot, have.cannot(), () => have.cannot() && note(t(have.cannot() === 'level' ? 'no.level' : 'hand.cannot')));
    update();
  }};
}
