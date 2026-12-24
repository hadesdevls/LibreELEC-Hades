// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Library: what there is to watch (the library of Kodi, the favourites, and what the add-ons already put on
// Home), what comes next, and what the guests propose. Nothing of an add-on is run because this asks for it.
import {el, set, fill, button, icon, sheet, shut, say, hide} from './dom.js';
import {state, level, pull, order} from './link.js';
import {page, part, num, every} from './kit.js';
import {plays} from './now.js';
import {t} from './text.js';

// ------------------------------------------------------------------------------------------- the pictures

const MOST = 160; // pictures that are kept: the ones that were looked at first go first
const pictures = new Map(); // id: address, or null where there is none
async function picture(op, id) {
  const key = `${op}${id}`;
  if (pictures.has(key))
    return pictures.get(key);
  const came = await pull(op, id);
  if (came !== 'nothing' && !(came instanceof Uint8Array))
    return null; // (not now: it is asked for again when it is seen again)
  const url = came === 'nothing' ? null : URL.createObjectURL(new Blob([came], {type: 'image/jpeg'}));
  pictures.set(key, url);
  while (pictures.size > MOST) {
    const [old, address] = pictures.entries().next().value;
    pictures.delete(old);
    if (address)
      URL.revokeObjectURL(address);
  }
  return url;
}
const seen = new IntersectionObserver(all => {
  for (const {target, isIntersecting} of all)
    if (isIntersecting) {
      seen.unobserve(target);
      picture('art', +target.dataset.id).then(url => {
        if (url)
          target.replaceChildren(el('img', {src: url, alt: '', decoding: 'async'}));
        else if (!pictures.has(`art${target.dataset.id}`) && target.isConnected)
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

const said = {nothing: () => t('lib.gone'), not: () => t('lib.not'), busy: () => t('lib.enough'), window: () => t('no.settings'),
  question: () => t('no.question'), level: () => t('no.level')};
async function act(op, one, done) {
  const came = await order(op, one.id ?? one);
  if (came === 'done')
    done && say(done);
  else if (said[came])
    say(op === 'next' && came === 'nothing' ? t('lib.next.none') : said[came]());
  return came;
}

/** The sheet of a film: what it is about, and what can be done with it */
function open(shell, one) {
  const guest = level() < 2, big = el('div', {class: 'ph'}), facts = el('p', {class: 'soft num', dir: 'auto'}),
    plot = el('p', {class: 'plot', dir: 'auto'});
  const go = (name, drawn, on, run) => button({name, icon: drawn, class: on ? 'btn on' : 'btn', run: () => {
    shut();
    run();
  }});
  const put = op => async () => {
    if (await act(op, one) === 'done' && !one.dir)
      shell.open('now');
    else if (one.dir)
      shell.open('remote');
  };
  const next = !one.dir && (guest || plays()) && go(guest ? t('lib.propose') : t('lib.next'), 'queue', guest, () =>
    act('next', one, guest ? t('lib.proposed') : t('lib.nexted')));
  const node = sheet(title(one), [facts, plot, el('div', {class: 'acts'},
    !guest && go(one.dir ? t('lib.open') : one.at ? t('lib.go') : t('lib.play'), one.dir ? 'screen' : 'play', true, put('play')),
    !guest && one.at > 0 && go(t('lib.anew'), 'restart', false, put('playanew')), next)]);
  node.classList.add('film');
  node.querySelector('.sheet').prepend(big);
  pull('card', one.id).then(async told => {
    if (typeof told !== 'object' || !told)
      return set(plot, {text: told === 'nothing' ? t('lib.gone') : ''});
    set(facts, {text: [told.show && told.t, told.y, told.min && t('lib.minutes', {n: num(told.min)}), told.genres?.join(', '),
      told.rating && `★ ${num(told.rating, 1)}`].filter(Boolean).join(' · ')});
    set(plot, {text: told.plot || ''});
    const url = told.art ? await picture('cardart', one.id) : null;
    if (url)
      big.replaceChildren(el('img', {src: url, alt: ''}));
    big.classList.toggle('none', !url);
  });
}

export default function library(shell) {
  const guest = level() < 2, view = one => open(shell, one), found = el('div', {hidden: true}), rows = el('div'), next = el('div');
  const input = el('input', {type: 'search', id: 'find-film', autocomplete: 'off', enterkeyhint: 'search', placeholder: t('lib.search'),
    'aria-label': t('lib.search')});
  const count = el('p', {class: 'sr', role: 'status'});
  let typed = 0, asked = '';
  const search = async () => {
    const words = input.value.trim();
    hide(found, words.length < 2);
    rows.hidden = next.hidden = !found.hidden;
    if (found.hidden || words === asked)
      return;
    asked = words;
    const came = await pull('find', words);
    if (input.value.trim() !== words)
      return;
    const hits = Array.isArray(came) ? came : [];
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
  const node = page(t(guest ? 'lib.guest' : 'lib.what'), el('label', {class: 'find'}, icon('search'), input), count, found, next, rows);
  const rest = one => el('span', {class: 'm'}, el('b', {text: title(one), dir: 'auto'}),
    el('small', {text: one.by ? t('lib.by', {name: one.by}) : more(one), dir: 'auto'}));
  const small = (name, drawn, run) => button({name, icon: drawn, bare: true, class: 'round', run});
  // (Kodi says nothing when these are others: they are looked at again while somebody is here)
  const look = async () => {
    const came = await pull('rows');
    if (Array.isArray(came))
      fill(rows, came, () => came.length ? came.map(r => el('section', {}, el('h2', {text: r.n, dir: 'auto'}),
        el('div', {class: 'shelf'}, ...r.items.map(one => card(one, view))))) : el('p', {class: 'soft', text: t('lib.empty')}));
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
    const {items = [], asks = []} = state.next || {};
    fill(next, [items, asks, guest], () => (items.length || asks.length || !guest) && part(t('lib.queue'), el('div', {class: 'group'},
      ...asks.map(one => el('div', {class: 'row'}, cover(one), rest(one), !guest
        && small(t('lib.yes', {name: title(one)}), 'tick', () => act('proposal', one.n)),
        !guest && small(t('remove.this', {name: title(one)}), 'x', () => act('proposal', -one.n)))),
      ...items.map(one => el('div', {class: 'row'}, cover(one), rest(one), !guest
        && small(t('lib.now', {name: title(one)}), 'play', () => act('queueplay', one)),
        !guest && small(t('remove.this', {name: title(one)}), 'x', () => act('queueout', one)))),
      !items.length && !asks.length && el('div', {class: 'row'}, el('span', {class: 'm soft', text: t('lib.queue.none')})))));
  }};
}
