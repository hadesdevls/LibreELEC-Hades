// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The page: its sections, and where each thing goes on a phone, a tablet and a wide screen. page.css has the shapes.
import {el, set, fill, draw, hide, button, icon, shortcut, covered, shut, say} from './dom.js';
import {state, level, watch, hurry, picture} from './link.js';
import {start, gate} from './enter.js';
import {about, tongues} from './about.js';
import {plays, plain, left} from './now.js';
import {focusBox, disc, keys, begin} from './remote.js';
import {SECTIONS} from './sections.js';
import {dark} from './dark.js';
import {write, update as writing, afterwards} from './write.js';
import {update as trial} from './trial.js';
import {act} from './act.js';
import {begin as drop} from './dropped.js';
import {t, computer, begin as language} from './text.js';

const STORE = 'hades-web-section';
const wide = matchMedia('(min-width: 1180px) and (min-height: 560px)');
const app = document.getElementById('app');
const mine = () => SECTIONS.filter(s => level() >= s.level && (!s.wide || wide.matches));
let section = null, within, parts = [], built = '';
const what = () => (state.phase === 'in' ? ['in', level(), wide.matches]
  : [state.phase, !!state.lost, state.digits, level(), state.me?.until, state.me?.soon]).join();

const shell = {
  section: () => section,
  open(id, arg) {
    section = id;
    within = arg;
    try {
      localStorage.setItem(STORE, id);
    } catch { /* (nothing is kept) */ }
    build();
    scrollTo(0, 0);
  },
  dark,
  write,
  rebuild: () => build(),
  // (each of these brings a file that a phone may never need)
  find: () => brought(import('./find.js')).then(m => m?.find(shell)),
  signal: () => brought(import('./signal.js')).then(m => m?.signal(shell)),
  moments: () => brought(import('./moments.js')).then(m => m?.moments()),
  // (with none chosen, where one chooses it)
  projector: () => state.projector?.brand ? brought(import('./projector.js')).then(m => m?.projector(shell))
    : shell.open('settings', 'system.projector'),
  calibration: file => brought(import('./calibration.js')).then(m => m?.calibration(shell, file)),
};
const brought = one => one.catch(() => say(t('part.no')));
/** The file of a section: asked for once more when it did not come, for a wifi that was cut for a moment */
async function load(one) {
  try {
    return await one.load();
  } catch {
    await new Promise(done => setTimeout(done, 600));
    return one.load();
  }
}
/** In the place of a section whose file did not come. The browser remembers that, so the page is loaded again, and it opens here */
const missing = () => ({node: el('div', {class: 'page pad'}, el('h1', {text: t('part.no')}), el('p', {class: 'soft', text: t('part.no.why')}),
  button({name: t('retry'), class: 'btn on', run: () => location.reload()})), update() {}});

function first() {
  let last = null;
  try {
    last = localStorage.getItem(STORE);
  } catch { /* (nothing is kept) */ }
  return mine().find(s => s.id === last)?.id || (level() === 2 ? 'remote' : 'now');
}

/** Everything again, for this language, this permission, this section and this width */
async function build() {
  const kept = document.activeElement?.dataset?.tab;
  parts = [];
  built = what();
  if (state.phase !== 'in') {
    set(app, {class: 'gate'});
    app.replaceChildren(gate(), button({name: t('language'), icon: 'globe', bare: true, class: 'round corner', run: () => tongues(shell)}));
    app.querySelector('[tabindex="-1"]').focus({preventScroll: true});
    return;
  }
  if (!mine().some(s => s.id === section))
    section = first();
  const one = mine().find(s => s.id === section), docked = wide.matches && level() >= 2 && section !== 'remote' && !one.wide;
  const shown = mine().filter(s => !s.quiet), feet = shown.filter(s => !s.aside && !s.wide), aside = shown.filter(s => s.aside);
  const tab = s => button({name: t(s.name), icon: s.icon, 'data-tab': s.id, 'aria-current': s.id === section ? 'page' : null,
    run: () => shell.open(s.id)});
  const name = el('small', {dir: 'auto'}), more = () => about(shell);
  const main = el('main', {class: one.id});
  const lost = el('div', {class: 'lost', role: 'status', hidden: true}, el('span', {class: 'spin'}), el('span'));
  const film = {pic: el('span', {class: 'ph'}), title: el('b', {dir: 'auto'}), rest: el('span', {class: 'num'})};
  const pp = button({name: '', icon: 'play', bare: true, class: 'round', run: () => act('playpause')});
  const mini = el('div', {class: 'mini'}, film.pic,
    el('button', {type: 'button', class: 't', on: {click: () => shell.open('now')}}, film.title, film.rest), pp);
  const dock = docked && [focusBox(), disc(), keys(shell)];
  set(app, {class: ['in', docked ? 'docked' : '', `on-${section}`].join(' ')});
  app.replaceChildren(
    el('nav', {class: 'rail', 'aria-label': t('sections')}, el('span', {class: 'ecl'}), ...shown.map(tab),
      level() >= 3 && button({name: t('find'), icon: 'search', class: 'end', run: shell.find}),
        button({name: t('about'), icon: computer() ? 'laptop' : 'phone', class: 'end', run: more})),
    el('div', {class: 'body'},
      el('header', {class: 'head'}, el('span', {class: 'ecl'}), el('div', {class: 'where'}, 'Hades', name),
        level() >= 3 && button({name: t('find.setting'), icon: 'search', bare: true, class: 'round sys', run: shell.find}),
        ...aside.map(s => button({name: t(s.name), icon: s.icon, bare: true, class: 'round sys', 'data-tab': s.id,
          'aria-current': s.id === section ? 'page' : null, run: () => shell.open(s.id)})),
        button({name: t('about'), icon: computer() ? 'laptop' : 'phone', bare: true, class: 'round sys', run: more})), main),
    ...dock ? [el('aside', {class: 'dock', 'aria-label': t('remote')}, ...dock.map(p => p.node))] : [],
    el('div', {class: 'nav'}, mini, feet.length > 1 && el('nav', {class: 'tabs', 'aria-label': t('sections')}, ...feet.map(tab))),
    lost);
  parts.push(...dock || [], {update() {
    set(name, {text: state.tv?.name || ''});
    set(app, {'data-lost': state.lost ? 'yes' : null});
    hide(lost, !state.lost);
    if (state.lost)
      set(lost.lastChild, {text: Date.now() - state.lost > 20000 ? t('lost.long') : t('lost')});
    hide(mini, !plays() || section === 'now' || section === 'remote');
    if (!mini.hidden) {
      const url = picture(refresh), s = state.now.s === 'play';
      set(film.title, {text: plain(state.now.title)});
      set(film.rest, {text: left()});
      fill(film.pic, url || 'none', () => url ? el('img', {src: url, alt: ''}) : icon('play'));
      draw(pp, s ? 'pause' : 'play');
      set(pp, {'aria-label': s ? t('pause') : t('play')});
    }
  }});
  const make = one.make || await load(one).then(m => m.default, () => missing);
  if (!main.isConnected)
    return; // (another one was opened while this one came)
  const part = make(shell, within);
  main.append(part.node);
  parts.push(part);
  refresh();
  solid();
  if (kept)
    app.querySelector(`[data-tab="${kept}"]:not([hidden])`)?.focus({preventScroll: true});
}

function refresh() {
  for (const part of parts)
    part.update();
}
watch(() => {
  if (what() !== built) {
    // (what was open over the page was of what there was before)
    if (what().split(',')[0] !== built.split(',')[0])
      shut();
    build();
  } else
    refresh();
  trial();
  if (state.phase !== 'in')
    return;
  const black = !!document.querySelector('.dark');
  writing();
  if (black)
    afterwards(dark);
});
wide.addEventListener('change', () => state.phase === 'in' && build());
setInterval(() => !document.hidden && state.phase === 'in' && refresh(), 500);
const solid = () => app.querySelector('.head')?.classList.toggle('solid', scrollY > 30);
addEventListener('scroll', solid, {passive: true});
addEventListener('pointerdown', () => state.lost && hurry());
shortcut({keys: ['?'], when: () => !covered() && state.phase === 'in', run: () => about(shell), name: 'keys', shows: '?'});

// (the shortcuts of the page leave alone what has Ctrl in it; this one is of every program that has a finder)
addEventListener('keydown', e => {
  if ((e.ctrlKey || e.metaKey) && !e.altKey && !e.shiftKey && e.key.toLowerCase() === 'k' && state.phase === 'in' && level() >= 3) {
    e.preventDefault();
    shell.find();
  }
});

begin(shell);
drop(shell);
await language();
document.title = 'LibreELEC Hades';
start();
