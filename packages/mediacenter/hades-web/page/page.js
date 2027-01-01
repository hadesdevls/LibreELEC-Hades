// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The page: its sections, and where each thing goes on a phone, a tablet and a wide screen. page.css has the shapes.
import {el, set, fill, draw, hide, button, icon, shortcut, covered, shut, say, snugly} from './dom.js';
import {state, keyed, level, watch, hurry, picture} from './link.js';
import {start, gate} from './enter.js';
import {inside, onOpen, seen} from './app.js';
import {about, tongues, device} from './about.js';
import {plays, plain, left} from './now.js';
import {focusBox, disc, keys, begin} from './remote.js';
import {buttons} from './buttons.js';
import {SECTIONS} from './sections.js';
import {dark} from './dark.js';
import {write, update as writing, afterwards} from './write.js';
import {update as trial} from './trial.js';
import {act} from './act.js';
import {begin as drop} from './dropped.js';
import {update as plugged} from './plugged.js';
import {t, computer, begin as language} from './text.js';

const STORE = 'hades-web-section';
const wide = matchMedia('(min-width: 1180px) and (min-height: 560px)');
const app = document.getElementById('app');
// (while the player does not answer there is one, for every phone that is in: what happens, and what can be done. For one
// that came with a key there is no other)
const single = () => keyed || !!state.rescue;
const mine = () => single() ? SECTIONS.filter(s => s.id === 'unseen')
  : SECTIONS.filter(s => level() >= s.level && (!s.wide || wide.matches));
let bare = false; // (inside an app that has ways of its own to the rest)
let section = null, within, parts = [], built = '', worse = false, written = false;
const what = () => (state.phase === 'in' ? ['in', level(), wide.matches, single()]
  : [state.phase, !!state.lost, state.digits, level(), state.me?.until, state.me?.soon]).join();

const shell = {
  section: () => single() ? 'unseen' : section,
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
  television: () => brought(import('./tv.js')).then(m => m?.television()),
  calibration: file => brought(import('./calibration.js')).then(m => m?.calibration(shell, file)),
  meter: file => brought(import('./meter.js')).then(m => m?.meter(shell, file)),
  film: () => brought(import('./library.js')).then(m => m?.film()),
  room: files => brought(import('./room.js')).then(m => m?.correction(shell, files)),
  ears: files => brought(import('./ears.js')).then(m => m?.ears(shell, files)),
  measure: () => brought(import('./measure.js')).then(m => m?.measure(shell)),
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
/** The files of the sections come before they are opened, one by one, when there is nothing else to do: on a slow wifi that is
 *  what one waits for. Not for who pays for what comes, nor what is only for another screen */
async function ahead() {
  if (navigator.connection?.saveData)
    return;
  for (const one of SECTIONS.filter(s => s.load && !s.quiet)) {
    await new Promise(done => self.requestIdleCallback ? requestIdleCallback(done, {timeout: 5000}) : setTimeout(done, 1500));
    if (!mine().includes(one) || state.lost || document.hidden)
      continue;
    // (the browser remembers a module that did not come, and a file not)
    if (await fetch(`/${one.id}.js`, {credentials: 'same-origin'}).then(came => came.ok && came.text(), () => null))
      await one.load().catch(() => {});
  }
}
/** What is seen of a section while its file comes, if that is more than a moment */
const soon = () => el('div', {class: 'page pad soon', 'aria-hidden': 'true'}, el('i'), el('i'), el('i'), el('i'));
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
  if (!single() && !mine().some(s => s.id === section))
    section = first();
  const alone = single(), one = alone ? mine()[0] : mine().find(s => s.id === section);
  const docked = wide.matches && level() >= 2 && section !== 'remote' && !one.wide && !alone;
  const shown = mine().filter(s => !s.quiet), feet = shown.filter(s => !s.aside && !s.wide), aside = shown.filter(s => s.aside);
  const tab = s => button({name: t(s.name), icon: s.icon, 'data-tab': s.id, 'aria-current': s.id === section ? 'page' : null,
    run: () => shell.open(s.id)});
  const name = el('small', {dir: 'auto'}), more = () => about(shell);
  const main = el('main', {class: one.id, tabindex: -1});
  const lost = el('div', {class: 'lost', role: 'status', hidden: true}, el('span', {class: 'spin'}), el('span'));
  const film = {pic: el('span', {class: 'ph'}), title: el('b', {dir: 'auto'}), rest: el('span', {class: 'num'})};
  const pp = button({name: '', icon: 'play', bare: true, class: 'round', run: () => act('playpause')});
  // (beside the pause there is no room for a stop by its name, so the first touch only says what it is: it takes another)
  let sure = 0;
  const halt = level() >= 2 && button({name: t('stop'), icon: 'stop', class: 'round halt', title: t('stop.more'), run: () => {
    clearTimeout(sure);
    if (halt.classList.toggle('sure'))
      sure = setTimeout(() => halt.classList.remove('sure'), 4000);
    else
      act('stop');
  }});
  const mini = el('div', {class: 'mini'}, film.pic,
    el('button', {type: 'button', class: 't', on: {click: () => shell.open('now')}}, film.title, film.rest), halt, pp);
  const dock = docked && [focusBox(), disc(), keys(shell), buttons()];
  set(app, {class: ['in', docked ? 'docked' : '', bare ? 'bared' : '', `on-${one.id}`].join(' ')});
  app.replaceChildren(
    snugly(el('nav', {class: 'rail', 'aria-label': t('sections')}, wide.matches && button({name: t('desk.skip'), class: 'sr skip',
      run: () => main.focus()}), el('span', {class: 'ecl'}), ...shown.map(tab),
      level() >= 3 && !alone && button({name: t('find'), icon: 'search', class: 'end', run: shell.find}),
        button({name: device(), icon: computer() ? 'laptop' : 'phone', class: 'end', run: more}))),
    el('div', {class: 'body'},
      el('header', {class: 'head'}, el('span', {class: 'ecl'}), el('div', {class: 'where'}, 'Hades', name),
        level() >= 3 && !alone && button({name: t('find.setting'), icon: 'search', bare: true, class: 'round sys', run: shell.find}),
        ...aside.map(s => button({name: t(s.name), icon: s.icon, bare: true, class: 'round sys', 'data-tab': s.id,
          'aria-current': s.id === section ? 'page' : null, run: () => shell.open(s.id)})),
        button({name: device(), icon: computer() ? 'laptop' : 'phone', bare: true, class: 'round sys', run: more})), main),
    ...dock ? [el('aside', {class: 'dock', 'aria-label': t('remote')}, ...dock.map(p => p.node))] : [],
    el('div', {class: 'nav'}, mini, feet.length > 1 && snugly(el('nav', {class: 'tabs', 'aria-label': t('sections')}, ...feet.map(tab)))),
    lost);
  parts.push(...dock || [], {update() {
    set(name, {text: state.tv?.name || ''});
    set(app, {'data-lost': state.lost ? 'yes' : null});
    hide(lost, !state.lost);
    if (state.lost)
      set(lost.lastChild, {text: Date.now() - state.lost > (alone || one.id === 'unseen' ? 120000 : 20000) ? t('lost.long')
        : alone || one.id === 'unseen' ? t('unseen.waits') : t('lost')});
    hide(mini, alone || !plays() || section === 'now' || section === 'remote');
    if (!mini.hidden) {
      const url = picture(refresh), s = state.now.s === 'play';
      set(film.title, {text: plain(state.now.title)});
      set(film.rest, {text: left()});
      fill(film.pic, url || 'none', () => url ? el('img', {src: url, alt: ''}) : icon('play'));
      draw(pp, s ? 'pause' : 'play');
      set(pp, {'aria-label': s ? t('pause') : t('play')});
    }
  }});
  // (what plays, at the foot of the screen of a computer)
  if (wide.matches && !alone)
    import('./desk.js').then(m => {
      const foot = m.deck(shell);
      if (!main.isConnected)
        return;
      main.after(foot.node);
      parts.push(foot);
      foot.update();
    }, () => { /* (all of it is in Now, too) */ });
  seen(one.id);
  const shape = one.load && soon(), late = shape && setTimeout(() => main.append(shape), 150);
  const make = one.make || await load(one).then(m => m.default, () => missing);
  clearTimeout(late);
  if (!main.isConnected)
    return; // (another one was opened while this one came)
  if (shape)
    shape.remove();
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
const changed = () => {
  if (!written)
    return; // (the connection may be there before the texts)
  // (after more than a start, one is taken to where it is asked whether there is a picture)
  if (state.rescue)
    worse ||= state.rescue.state !== 'starting' || !!state.rescue.safe;
  else if (worse && state.phase === 'in' && !state.lost) {
    worse = false;
    if (level() >= 2)
      return shell.open('unseen');
  }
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
  plugged(shell);
  if (black)
    afterwards(dark);
};
watch(changed);
wide.addEventListener('change', () => written && state.phase === 'in' && build());
setInterval(() => written && !document.hidden && state.phase === 'in' && refresh(), 500);
const solid = () => app.querySelector('.head')?.classList.toggle('solid', scrollY > 30);
addEventListener('scroll', solid, {passive: true});
addEventListener('pointerdown', () => state.lost && hurry());
addEventListener('touchstart', () => {}, {passive: true}); // (without one, Safari does not show what a finger presses)
const uncovered = () => !covered() && state.phase === 'in';
shortcut({keys: ['?'], when: uncovered, run: () => about(shell), name: 'keys', shows: '?'});
shortcut({keys: ['/'], when: () => uncovered() && level() >= 3 && !single(), run: () => shell.find(), name: 'find', shows: '/'});
// (the sections, in their order; and the keyboard goes on inside the one that is opened)
shortcut({keys: ['1', '2', '3', '4', '5', '6', '7'], when: () => uncovered() && !single(), run: e => {
  const one = mine().filter(s => !s.quiet)[e.key - 1];
  if (!one)
    return;
  shell.open(one.id);
  app.querySelector('main').focus({preventScroll: true});
}, name: 'sections', shows: '1 – 7'});

// (the shortcuts of the page leave alone what has Ctrl in it; this one is of every program that has a finder)
addEventListener('keydown', e => {
  if ((e.ctrlKey || e.metaKey) && !e.altKey && !e.shiftKey && e.key.toLowerCase() === 'k' && state.phase === 'in' && level() >= 3) {
    e.preventDefault();
    shell.find();
  }
});

begin(shell);
drop(shell);
const texts = language();
start(texts);
await texts;
written = true;
document.title = 'LibreELEC Hades';
if (inside)
  onOpen(({open, alone}) => {
    bare = !!alone;
    if (SECTIONS.some(s => s.id === open))
      shell.open(open);
  });
changed();
setTimeout(ahead, 4000);
