// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The look of the TV, chosen from here while the TV shows it: a theme, a colour, what is behind, shapes and movement; its
// code, to copy or to write; and whether this page is dark or light.
import {el, set, fill, hide, button, sheet, shut, say} from './dom.js';
import {state, order} from './link.js';
import {act} from './act.js';
import {page, part, cap, note, seg, pills, slider, toggle, sure, copy, last, num} from './kit.js';
import {THEMES, TONES, GROUNDS, SHAPES, MOTIONS, lookOf, pageColors, hex, code, fromCode} from './palette.js';
import {HADES, now, trying, onPaint} from './theme.js';
import {t} from './text.js';

const THEME = 0, OWN = 1, HUE = 2, VIVID = 3, FILM = 4, GROUND = 5, SHAPE = 6, CARDS = 7, TEXT = 8, MOTION = 9;
const SIZES = ['default', 'large'], SIZE_NAMES = ['theme.size.default', 'theme.size.large'];
const GROUND_NAMES = ['theme.ground.landscape', 'theme.ground.landscape', 'theme.ground.glow', 'theme.ground.slope', 'theme.ground.crown',
  'theme.ground.horizon', 'theme.ground.curtains', 'theme.ground.dusk', 'theme.ground.plain'];
const groundName = (id, i) => GROUND_NAMES[i] ? t(GROUND_NAMES[i]) : t('theme.ground.drawing', {n: i - GROUND_NAMES.length + 1});
const lit = (theme, accent) => hex(pageColors(lookOf(THEMES[theme], accent)).light);

/** A code that somebody shared, as it is written */
function enter() {
  const input = el('input', {type: 'text', maxlength: 24, autocomplete: 'off', autocapitalize: 'characters', spellcheck: false, enterkeyhint: 'done',
    autofocus: true, dir: 'ltr', placeholder: '400-02A-89S', 'aria-label': t('theme.enter')});
  const wrong = el('p', {class: 'soft', role: 'alert', hidden: true, text: t('theme.enter.no')});
  sheet(t('theme.enter'), [el('form', {on: {submit: async e => {
    e.preventDefault();
    const style = fromCode(input.value);
    hide(wrong, style);
    if (!style)
      return input.focus();
    shut();
    trying(style);
    act('theme', `code=${code(style)}`);
  }}}, el('p', {class: 'soft', text: t('theme.enter.how')}), el('div', {class: 'find'}, input), wrong,
  el('button', {class: 'btn on wide', text: t('theme.enter.yes')}))]);
}

export default function looks() {
  const style = () => now()?.style || state.theme?.style;
  /** Asks for it; what comes of it is on this page at once */
  const ask = last(async (what, next) => {
    if (next)
      trying(next);
    return order('theme', what);
  });
  const change = (what, more) => {
    const next = [...style()];
    for (const [at, value] of more)
      next[at] = value;
    trying(next);
    ask(what);
  };
  const tiles = THEMES.map((theme, i) => {
    const {bg, g26282e: card, paper, ash, light} = pageColors(lookOf(theme, null));
    const mini = el('span', {class: 'mini-look', 'aria-hidden': 'true'}, el('i'), el('i'), el('i'), el('i'));
    for (const [name, color] of Object.entries({bg, card, paper, ash, light}))
      mini.style.setProperty(`--${name}`, hex(color));
    return el('button', {type: 'button', class: 'theme', 'aria-pressed': 'false', on: {click: () =>
      change(`theme=${theme.id.toLowerCase()}`, [[THEME, i]])}}, mini, el('b', {text: theme.name}));
  });
  const tone = (name, run) => el('button', {type: 'button', class: 'tone', 'aria-pressed': 'false', 'aria-label': name, title: name,
    on: {click: run}});
  const none = tone(t('theme.own.none'), () => change('own=0', [[OWN, 0], [HUE, 0], [VIVID, 0]]));
  const tones = TONES.map(([hue, vivid], i) => {
    const node = tone(`${t('theme.colour')} ${i + 1}`, () => change(`accent=${hue} ${vivid}`, [[OWN, 1], [HUE, hue], [VIVID, vivid]]));
    node.style.setProperty('--c', lit(0, [hue, vivid / 100]));
    return node;
  });
  const accent = () => {
    const s = style(), of = THEMES[s[THEME]].accent;
    return s[OWN] ? [s[HUE], s[VIVID]] : [of[0], Math.round(100 * of[1])];
  };
  const moved = (at, value) => {
    const next = accent();
    next[at] = value;
    if (!next[1] && at === 0)
      next[1] = 62; // (a hue with no strength at all would show nothing)
    change(`accent=${next[0]} ${next[1]}`, [[OWN, 1], [HUE, next[0]], [VIVID, next[1]]]);
  };
  const hue = slider({name: t('theme.hue'), min: 0, max: 359, words: () => '', run: v => moved(0, v)});
  const vivid = slider({name: t('theme.vivid'), min: 0, max: 100, words: v => `${num(v)} %`, run: v => moved(1, v)});
  hue.node.classList.add('hues');
  hue.node.style.setProperty('--track', 'linear-gradient(90deg,' + Array.from({length: 19}, (_, i) => lit(0, [i * 20 % 360, .62])).join() + ')');
  const film = toggle({name: t('theme.film'), help: t('theme.film.why'), run: on => change(`film=${on ? 1 : 0}`, [[FILM, on ? 1 : 0]])});
  const grounds = pills(t('theme.ground'), id => change(`ground=${id}`, [[GROUND, GROUNDS.indexOf(id)]]));
  const few = (name, what, at, names, words) => seg(name, names.map((id, i) => [id, t(words[i])]), id =>
    change(`${what}=${id}`, [[at, names.indexOf(id)]]));
  const shape = few(t('theme.shape'), 'shape', SHAPE, SHAPES, ['theme.shape.default', 'theme.shape.round', 'theme.shape.straight']);
  const motion = few(t('theme.motion'), 'motion', MOTION, MOTIONS, ['theme.motion.default', 'theme.motion.soft', 'theme.motion.none']);
  const cards = few(t('theme.cards'), 'cards', CARDS, SIZES, SIZE_NAMES), text = few(t('theme.text'), 'text', TEXT, SIZES, SIZE_NAMES);
  const back = () => sure(t('theme.reset'), t('theme.reset.why'), t('theme.reset.yes'), () => {
    trying(HADES);
    ask('reset=all');
  });
  const says = el('output', {class: 'look-code', dir: 'ltr'});
  const mine = el('div', {},
    cap(t('theme.why')),
    part(t('theme.themes'), el('div', {class: 'themes', role: 'group', 'aria-label': t('theme.themes')}, ...tiles)),
    part(t('theme.colour'), el('div', {class: 'tones', role: 'group', 'aria-label': t('theme.colour')}, none, ...tones), hue.node, vivid.node,
      el('div', {class: 'group'}, film.node)),
    part(t('theme.ground'), grounds.node),
    part(t('theme.shape'), shape.node), part(t('theme.cards'), cards.node), part(t('theme.text'), text.node, cap(t('theme.text.why'))),
    part(t('theme.motion'), motion.node),
    part(t('theme.code'), says, el('div', {class: 'acts'}, button({name: t('copy'), class: 'btn', run: () => copy(says.textContent)}),
      button({name: t('theme.enter'), class: 'btn', run: enter})), cap(t('theme.code.why'))),
    el('div', {class: 'acts'}, button({name: t('theme.reset'), class: 'btn', run: back})));
  const other = note(t('theme.other'));
  const node = page(t('theme'), other, mine);
  function update() {
    const s = style();
    hide(mine, !s);
    hide(other, s);
    if (!s)
      return;
    tiles.forEach((one, i) => set(one, {'aria-pressed': String(s[THEME] === i)}));
    none.style.setProperty('--c', lit(s[THEME], null));
    set(none, {'aria-pressed': String(!s[OWN])});
    tones.forEach((one, i) => set(one, {'aria-pressed': String(!!s[OWN] && s[HUE] === TONES[i][0] && s[VIVID] === TONES[i][1])}));
    const [h, v] = accent();
    hue.set({value: h});
    vivid.set({value: v});
    film.set({on: !!s[FILM]});
    // (the landscape is that of every theme already, and is not said twice)
    const some = GROUNDS.map((id, i) => [id, groundName(id, i)]).filter(([id]) => id !== 'landscape');
    grounds.set(some, s[GROUND] === 1 ? 'default' : GROUNDS[s[GROUND]]);
    shape.set(SHAPES[s[SHAPE]]);
    motion.set(MOTIONS[s[MOTION]]);
    cards.set(SIZES[s[CARDS]]);
    text.set(SIZES[s[TEXT]]);
    set(says, {text: code(s)});
  }
  onPaint(update);
  return {node, update};
}
