// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Library: what there is to watch (the library of Kodi, the favourites, and what the add-ons already put on
// Home), what comes next, and what the guests propose. Nothing of an add-on is run because this asks for it.
import {el, set, fill, each, button, icon, sheet, shut, say, hide} from './dom.js';
import {state, level, pull, order, inTouch} from './link.js';
import {page, num, every} from './kit.js';
import {filmNow, opens, plain, plays} from './now.js';
import {why} from './act.js';
import {upNext} from './queue.js';
import {t} from './text.js';

// ------------------------------------------------------------------------------------------- the pictures

const MOST = 160; // pictures that are kept: the ones that were looked at first go first
const pictures = new Map(); // id: address
const none = new Map(), AGAIN = 300000; // id: when there was none; the player looks for it again after as long
const SOON = [250, 500, 1000, 1500, 2000, 3000, 5000, 8000, 10000]; // ms, while the player brings one from where it is
/** there(): whether somebody still wants it */
async function picture(op, id, there) {
  const key = `${op}${id || filmNow()}`; // (0: what plays)
  let came = null;
  if (Date.now() - none.get(key) < AGAIN)
    return null;
  for (let times = 0; !pictures.has(key); ++times) {
    came = await pull(op, id, there);
    if (came !== 'busy' || times === SOON.length)
      break;
    await new Promise(done => setTimeout(done, SOON[times]));
    if (!there())
      return null;
  }
  if (pictures.has(key))
    return pictures.get(key);
  if (came === 'nothing')
    none.set(key, Date.now());
  if (!(came instanceof Uint8Array))
    return null; // (not now: it is asked for again when it is seen again)
  const url = URL.createObjectURL(new Blob([came], {type: 'image/jpeg'}));
  pictures.set(key, url);
  while (pictures.size > MOST) {
    const [old, address] = pictures.entries().next().value;
    pictures.delete(old);
    URL.revokeObjectURL(address);
  }
  return url;
}
const seen = new IntersectionObserver(all => {
  for (const {target, isIntersecting} of all)
    if (isIntersecting) {
      seen.unobserve(target);
      picture('art', +target.dataset.id, () => target.isConnected).then(url => {
        if (url)
          target.replaceChildren(el('img', {src: url, alt: '', decoding: 'async'}));
        else if (!none.has(`art${target.dataset.id}`) && target.isConnected)
          setTimeout(() => target.isConnected && seen.observe(target), 1500);
      });
    }
}, {rootMargin: '200px'});
/** The place of a picture: it comes when it is about to be seen */
function cover(one) {
  const node = el('span', {class: 'ph', 'data-id': one.id}, icon('library'));
  const url = pictures.get(`art${one.id}`);
  if (url)
    node.replaceChildren(el('img', {src: url, alt: ''}));
  else if (one.art)
    seen.observe(node);
  return node;
}

// ------------------------------------------------------------------------------------------- what is said of one

const title = one => one.show ? `${one.show}${one.ep ? ` ${one.ep}` : ''}` : one.t;
function more(one) {
  if (one.at)
    return t('now.minutes', {minutes: num(Math.ceil((one.of - one.at) / 60))});
  return one.show ? one.t : one.y ? String(one.y) : one.dir ? t('lib.folder') : '';
}

function card(one, open) {
  const pic = cover(one);
  const node = el('button', {type: 'button', class: 'card', on: {click: () => open(one)}}, el('span', {class: 'p'}, pic,
    one.at > 0 && el('u', {}, el('i')), one.seen && el('span', {class: 'seen'}, icon('tick'), el('span', {class: 'sr', text: t('lib.seen')}))),
  el('b', {text: title(one), dir: 'auto'}), el('small', {text: more(one), dir: 'auto'}));
  if (one.at > 0)
    node.querySelector('u i').style.width = Math.min(100, one.at / one.of * 100) + '%';
  return node;
}

async function act(op, one, done) {
  const came = await order(op, one.id ?? one);
  const word = {done, nothing: t(op === 'next' ? 'lib.next.none' : 'lib.gone'), not: t('lib.not'), busy: t(op === 'next' ? 'lib.enough' : 'no.busy'),
    window: t('no.settings')}[came] ?? why(came, op);
  if (word)
    say(word);
  return came;
}

/** What it is about, in a sheet, when it comes; id: 0 for what plays. nodes: what goes under it */
function story(id, name, nodes) {
  const big = el('div', {class: 'ph'}), facts = el('p', {class: 'soft num', dir: 'auto'}), plot = el('p', {class: 'plot', dir: 'auto'});
  const node = sheet(name, [facts, plot, ...nodes]);
  node.classList.add('film');
  node.querySelector('.sheet').prepend(big);
  pull('card', id, () => node.isConnected).then(async told => {
    if (typeof told !== 'object' || !told)
      return set(plot, {text: told === 'nothing' ? t('lib.gone') : why(told, 'card')});
    set(facts, {text: [told.show && told.t, told.y, told.min && t('lib.minutes', {n: num(told.min)}), told.genres?.join(', '),
      told.rating && `★ ${num(told.rating, 1)}`].filter(Boolean).join(' · ')});
    set(plot, {text: told.plot || ''});
    const url = told.art ? await picture('cardart', id, () => node.isConnected) : null;
    if (url)
      big.replaceChildren(el('img', {src: url, alt: ''}));
    big.classList.toggle('none', !url);
  });
}
/** ... of what is being watched */
export const film = () => story(0, plain(state.now.title), []);

/** The sheet of a film: what it is about, and what can be done with it */
function open(shell, one) {
  const guest = level() < 2;
  const go = (name, drawn, on, run) => button({name, icon: drawn, class: on ? 'btn on' : 'btn', run: () => {
    shut();
    run();
  }});
  const put = op => async () => {
    if (await act(op, one) === 'done' && !one.dir) {
      opens(title(one), pictures.get(`art${one.id}`));
      shell.open('now');
    } else if (one.dir)
      shell.open('remote');
  };
  const next = !one.dir && (guest || plays()) && go(guest ? t('lib.propose') : t('lib.next'), 'queue', guest, () =>
    act('next', one, guest ? t('lib.proposed') : t('lib.nexted')));
  story(one.id, title(one), [el('div', {class: 'acts'},
    !guest && go(one.dir ? t('lib.open') : one.at ? t('lib.go') : t('lib.play'), one.dir ? 'screen' : 'play', true, put('play')),
    !guest && one.at > 0 && go(t('lib.anew'), 'restart', false, put('playanew')), next)]);
}

export default function library(shell) {
  const guest = level() < 2, view = one => open(shell, one), found = el('div', {hidden: true}), rows = el('div');
  const input = el('input', {type: 'search', id: 'find-film', autocomplete: 'off', enterkeyhint: 'search', placeholder: t('lib.search'),
    'aria-label': t('lib.search')});
  const count = el('p', {class: 'sr', role: 'status'});
  const line = one => el('span', {class: 'm'}, el('b', {text: title(one), dir: 'auto'}),
    el('small', {text: one.by ? t('lib.by', {name: one.by}) : more(one), dir: 'auto'}));
  const next = upNext({cover, line, title, act, opens: one => opens(title(one), pictures.get(`art${one.id}`))});
  const waits = el('p', {class: 'soft', role: 'status', text: t('lib.finding'), hidden: true});
  const shelves = new Map(), none = el('p', {class: 'soft', text: t('lib.empty'), hidden: true}); // (each row by its name)
  let typed = 0, asked = '', cuts = 0;
  const search = async () => {
    const words = input.value.trim();
    hide(found, words.length < 2);
    rows.parentNode.hidden = next.node.hidden = !found.hidden;
    if (found.hidden || words === asked)
      return;
    asked = words;
    const late = setTimeout(hide, 300, waits, false), came = await pull('find', words);
    clearTimeout(late);
    if (input.value.trim() !== words)
      return;
    hide(waits, true);
    if (!Array.isArray(came)) {
      // (cut, there is nothing to say of those words: what there was stays, and they are looked for again)
      asked = '';
      if (++cuts < 3 && await inTouch(20000) && node.isConnected && input.value.trim() === words)
        return search();
      cuts = 0;
      return node.isConnected && say(t('lib.find.no'));
    }
    cuts = 0;
    const hits = came;
    set(count, {text: t('lib.count', {n: hits.length})});
    fill(found, [words, hits], () => [el('h2', {text: hits.length ? t('lib.count', {n: hits.length}) : t('lib.none')}),
      hits.length ? el('div', {class: 'shelf wrap'}, ...hits.map(one => card(one, view))) : el('p', {class: 'soft', text: t('lib.none.why')}),
      !guest && button({name: t('lib.there'), icon: 'search', class: 'btn', run: async () => {
        const got = await order('findthere', words);
        if (got === 'done')
          shell.open('remote');
        else
          say(got === 'nothing' ? t('lib.there.none') : got === 'window' ? t('no.settings') : t('no.question'));
      }})]);
  };
  input.addEventListener('input', () => {
    hide(waits, true);
    clearTimeout(typed);
    typed = setTimeout(search, 350);
  });
  input.addEventListener('keydown', e => {
    if (e.key === 'Enter') {
      clearTimeout(typed);
      search();
      input.blur();
    }
  });
  const node = page(t(guest ? 'lib.guest' : 'lib.what'), el('label', {class: 'find'}, icon('search'), input), count, waits, found, next.node,
    el('div', {}, rows, none));
  // (Kodi says nothing when these are others: they are looked at again while somebody is here)
  const look = async () => {
    const came = await pull('rows');
    if (Array.isArray(came))
      paint(came);
    else if (!shelves.size && await inTouch(20000) && node.isConnected)
      setTimeout(look, 500);
  };
  // (each row stays where a finger left it, and what is in it too, while it is the same)
  const paint = came => {
    const now = new Map();
    for (const {n: name, items} of came) {
      let key = name;
      while (now.has(key))
        key += ' ';
      const one = shelves.get(key) || el('section', {}, el('h2', {text: name, dir: 'auto'}), el('div', {class: 'shelf'}));
      each(one.lastChild, items, item => card(item, view));
      now.set(key, one);
    }
    for (const [key, one] of shelves)
      if (!now.has(key)) {
        one.remove();
        shelves.delete(key);
      }
    [...now].forEach(([key, one], i) => {
      shelves.set(key, one);
      if (rows.children[i] !== one)
        rows.insertBefore(one, rows.children[i] || null);
    });
    hide(none, came.length > 0);
  };
  let first = true;
  every(20000, node, () => {
    if (!first)
      return look();
  });
  return {node, update() {
    if (first && !state.lost) {
      first = false;
      look();
    }
    next.update();
  }};
}
