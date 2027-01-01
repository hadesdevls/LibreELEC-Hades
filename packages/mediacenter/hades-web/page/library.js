// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Library: what there is to watch (the library of Kodi, the favourites, and what the add-ons already put on
// Home), what comes next, and what the guests propose. Nothing of an add-on is run because this asks for it.
import {el, set, fill, each, button, icon, sheet, shut, say, hide} from './dom.js';
import {state, level, pull, order, inTouch} from './link.js';
import {page, num, every, pills} from './kit.js';
import {filmNow, hour, opens, plain, plays} from './now.js';
import {why} from './act.js';
import {upNext} from './queue.js';
import {locale, t} from './text.js';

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
  const node = el('span', {class: 'ph', 'data-id': one.id}, icon(one.who ? 'person' : one.tv ? 'screen' : 'library'));
  const url = pictures.get(`art${one.id}`);
  if (url)
    node.replaceChildren(el('img', {src: url, alt: ''}));
  else if (one.art)
    seen.observe(node);
  return node;
}

// ------------------------------------------------------------------------------------------- what is said of one

const title = one => one.show ? `${one.show}${one.ep ? ` ${one.ep}` : ''}` : one.t;
const day = at => new Intl.DateTimeFormat(locale(), {day: 'numeric', month: 'short', year: 'numeric'}).format(at * 1000);
/** How much of what is on in a channel has gone by, from 0 to 1; of what comes next, and with a code before it, nothing is told */
const goneBy = ({tv}) => tv?.to > tv?.from && !tv.next ? Math.min(1, Math.max(0, (Date.now() / 1000 - tv.from) / (tv.to - tv.from))) : null;
/** What is said of a channel, or of a recording */
const aired = ({tv, rec}) => rec ? [rec.t, day(rec.from), rec.c] : [tv.next && hour(tv.from * 1000), tv.t];
function more(one) {
  if (one.tv || one.rec && !one.at)
    return aired(one).filter(Boolean).join('    ');
  if (one.at)
    return t('now.minutes', {minutes: num(Math.ceil((one.of - one.at) / 60))});
  if (one.who || one.as)
    return one.as || '';
  return one.show ? one.t : one.y ? String(one.y) : one.dir && !one.in ? t('lib.folder') : ''; // (what is looked at here is not opened there)
}

function card(one, open) {
  const pic = cover(one), part = one.at > 0 ? one.at / one.of : goneBy(one);
  const kind = one.who ? 'card who' : one.tv ? 'card tv' : 'card';
  const node = el('button', {type: 'button', class: kind, on: {click: () => open(one)}}, el('span', {class: 'p'}, pic,
    part !== null && el('u', {}, el('i')), one.seen && el('span', {class: 'seen'}, icon('tick'), el('span', {class: 'sr', text: t('lib.seen')}))),
  el('b', {dir: 'auto'}, ...one.tv?.n ? [el('span', {class: 'num', text: one.tv.n}), ' '] : [], title(one)),
  el('small', {text: more(one), dir: 'auto'}));
  if (part !== null)
    node.querySelector('u i').style.width = Math.min(1, part) * 100 + '%';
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
    const {tv, rec} = told;
    const when = tv ? [tv.t, tv.to && `${hour(tv.from * 1000)} - ${hour(tv.to * 1000)}`] : rec ? aired(told) : [];
    set(facts, {text: [...when, told.show && told.t, told.y, told.min && t('lib.minutes', {n: num(told.min)}), told.genres?.join(', '),
      told.rating && `★ ${num(told.rating, 1)}`].filter(Boolean).join(', ')});
    set(plot, {text: told.plot || tv?.plot || ''});
    const url = told.art ? await picture('cardart', id, () => node.isConnected) : null;
    if (url)
      big.replaceChildren(el('img', {src: url, alt: ''}));
    big.classList.toggle('none', !url);
  });
  return node;
}
/**
 * What there is in one: the seasons of a series and the episodes of one of them, the films of a collection or of somebody,
 * and who is in it. It is looked at here, and the TV goes on with what it has. first(one): what there is to watch now
 */
async function inside(box, one, view, first) {
  const get = id => pull('inside', id, () => box.isConnected);
  const told = await get(one.id);
  if (!box.isConnected || typeof told !== 'object' || !told)
    return; // (a player from before does not know: it has the button that opens it on the TV)
  const {next, seasons = [], items = [], people = []} = told;
  if (next)
    first(next);
  const episode = one => el('button', {type: 'button', class: 'row', on: {click: () => view(one)}}, cover(one),
    el('span', {class: 'm'}, el('b', {text: `${one.ep || ''} ${one.t}`.trim(), dir: 'auto'}), one.at > 0 && el('small', {text: more(one)})),
    one.seen && el('span', {class: 'v'}, icon('tick'), el('span', {class: 'sr', text: t('lib.seen')})));
  const lines = el('div', {class: items[0]?.ep ? 'group' : 'shelf wrap'});
  const paint = all => each(lines, all, items[0]?.ep ? episode : one => card(one, view));
  paint(items);
  let on = seasons.find(s => s.on)?.id;
  const list = seasons.map(s => [s.id, s.t]);
  const line = pills(t('lib.seasons'), async id => {
    const was = on;
    line.set(list, on = id);
    const came = await get(id);
    if (on !== id || !box.isConnected)
      return;
    if (came?.items)
      return paint(came.items);
    line.set(list, on = was);
    say(why(came, 'inside'));
  });
  line.set(list, on);
  box.replaceChildren(...[seasons.length > 1 && line.node, items.length > 0 && lines,
    people.length > 0 && el('h2', {text: t('lib.people')}),
    people.length > 0 && el('div', {class: 'shelf'}, ...people.map(who => card(who, view)))].filter(Boolean));
}
/** ... of what is being watched */
export const film = () => story(0, plain(state.now.title), []);

/** The sheet of a film: what it is about, and what can be done with it; way: those that it was come to from */
function open(shell, one, way = []) {
  const guest = level() < 2;
  const go = (name, drawn, on, run) => button({name, icon: drawn, class: on ? 'btn on' : 'btn', run: () => {
    shut();
    run();
  }});
  const put = (op, what = one) => async () => {
    // (the code of the parents is asked for on the TV)
    if (await act(op, what) === 'done' && !what.dir && !what.tv?.lock) {
      opens(title(what), pictures.get(`art${what.id}`));
      shell.open('now');
    } else if (what.dir || what.tv?.lock)
      shell.open('remote');
  };
  const next = !one.dir && !one.tv && (guest || plays()) && go(guest ? t('lib.propose') : t('lib.next'), 'queue', guest, () =>
    act('next', one, guest ? t('lib.proposed') : t('lib.nexted')));
  const acts = el('div', {class: 'acts'},
    !guest && go(one.dir ? t('lib.open') : one.at ? t('lib.go') : t('lib.play'), one.dir ? 'screen' : 'play', !one.in || !one.dir, put('play')),
    !guest && one.at > 0 && go(t('lib.anew'), 'restart', false, put('playanew')), next);
  const box = el('div', {class: 'within'});
  const node = story(one.id, title(one), [acts, box]);
  const from = way.at(-1);
  if (from)
    node.querySelector('.top').prepend(button({name: t('lib.back', {name: title(from)}), icon: 'left', bare: true, class: 'round', run: () =>
      open(shell, from, way.slice(0, -1))}));
  if (one.in)
    inside(box, one, other => open(shell, other, [...way, one]), first => !guest &&
      acts.prepend(go(t(first.at ? 'lib.one.go' : 'lib.one', {name: first.ep || first.t}), 'play', true, put('play', first))));
}

export default function library(shell) {
  const guest = level() < 2, view = one => open(shell, one), found = el('div', {class: 'found', hidden: true}), rows = el('div');
  const input = el('input', {type: 'search', id: 'find-film', autocomplete: 'off', enterkeyhint: 'search', placeholder: t('lib.search'),
    'aria-label': [t('find'), t('library'), t('lib.search')].join(', ')});
  const count = el('p', {class: 'sr', role: 'status'});
  const line = one => el('span', {class: 'm'}, el('b', {text: title(one), dir: 'auto'}),
    el('small', {text: one.by ? t('lib.by', {name: one.by}) : more(one), dir: 'auto'}));
  const next = upNext({cover, line, title, act, opens: one => opens(title(one), pictures.get(`art${one.id}`))});
  const waits = el('p', {class: 'soft', role: 'status', text: t('lib.finding'), hidden: true});
  const shelves = new Map(), none = el('p', {class: 'soft', text: t('lib.empty'), hidden: true}); // (each row by its name)
  let typed = 0, asked = '', cuts = 0, serial = 0, composing = false;
  const pages = [], known = new Set();
  let loading = false, locked = false;
  const changed = () => {
    ++serial;
    clearTimeout(typed);
    hide(waits, true);
    set(count, {text: ''});
    asked = '';
    cuts = 0;
    loading = false;
    pages.length = 0;
    known.clear();
  };
  const search = async (cursor = '0', follow = true, move = cursor !== '0') => {
    if (loading || composing || !node.isConnected)
      return;
    const words = input.value.trim(), request = serial;
    const current = () => request === serial && node.isConnected && !composing && input.value.trim() === words;
    hide(found, words.length < 2);
    rows.parentNode.hidden = next.node.hidden = !found.hidden;
    if (found.hidden || cursor === '0' && words === asked)
      return;
    loading = true;
    asked = words;
    const late = setTimeout(() => current() && hide(waits, false), 300);
    const reply = state.next?.pages ? await pull('findpage', [cursor, words], current) : await pull('find', words, current);
    const came = Array.isArray(reply) ? reply : reply?.items;
    clearTimeout(late);
    if (!current())
      return;
    hide(waits, true);
    if (!Array.isArray(came)) {
      // (cut, there is nothing to say of those words: what there was stays, and they are looked for again)
      const retry = ++cuts < 3 && await inTouch(20000);
      if (!current())
        return;
      loading = false;
      asked = '';
      if (retry)
        return search(cursor, follow, move);
      cuts = 0;
      return node.isConnected && say(t('lib.find.no'));
    }
    loading = false;
    cuts = 0;
    if (Array.isArray(reply)) {
      // Earlier players return one list. A locked library returns the empty list.
      pages.length = 0;
      known.clear();
    }
    // A movie can also turn up in its plot or on Home. Cards are distinct by Kodi's number, never by title.
    const hits = [];
    for (const one of came)
      if (known.size < 6000 && !known.has(one.id)) {
        known.add(one.id);
        hits.push(one);
      }
    const after = known.size < 6000 && reply.next !== cursor && reply.next;
    // One automatic continuation for a page with no new visible items. A further read needs another tap.
    if (!hits.length && after && follow)
      return search(after, false, move);
    if (pages.length && !pages.at(-1).hits.length)
      pages.pop();
    if (hits.length || !pages.length)
      pages.push({hits, after, first: known.size - hits.length + 1});
    else
      pages.at(-1).after = after;
    const show = (at, move) => {
      if (!current() || loading)
        return;
      if (at === pages.length)
        return search(pages.at(-1).after);
      const {hits, first, after} = pages[at];
      const range = pages.length > 1 || after ? num(first) + ' - ' + num(first + hits.length - 1) : num(hits.length);
      const title = hits.length ? t('lib.count', {n: range}) : after ? t('find') : t('lib.none');
      set(count, {text: title});
      // What is found by its name comes in rows, one for each kind of thing, and the rest is under them
      const kinds = new Map();
      for (const one of hits)
        kinds.set(one.g, [...kinds.get(one.g) || [], one]);
      fill(found, [request, at, after, hits], () => [el('h2', {text: title, tabindex: -1}),
        ...[...kinds].flatMap(([kind, ones]) => [
          kinds.size > 1 && el('h3', {text: kind || t('lib.else'), dir: 'auto'}),
          el('div', {class: kind && kinds.size > 1 ? 'shelf' : 'shelf wrap'}, ...ones.map(one => card(one, view)))]),
        !hits.length && !after && el('p', {class: 'soft', text: t('lib.none.why')}),
        (at > 0 || after) && el('div', {class: 'acts'},
          at > 0 && button({name: t('test.back'), icon: 'prev', class: 'btn', run: () => show(at - 1, true)}),
          after && button({name: t('test.on'), icon: 'next', class: 'btn', run: () => show(at + 1, true)})),
        !guest && button({name: t('lib.there'), icon: 'search', class: 'btn', run: async () => {
          if (!current())
            return;
          const got = await order('findthere', words);
          if (got === 'done')
            shell.open('remote');
          else
            say(got === 'nothing' ? t('lib.there.none') : got === 'window' ? t('no.settings') : t('no.question'));
        }})]);
      if (move)
        found.firstElementChild.focus();
    };
    show(pages.length - 1, move);
  };
  const schedule = () => {
    changed();
    if (!composing)
      typed = setTimeout(search, 350);
  };
  input.addEventListener('compositionstart', () => {
    composing = true;
    changed();
  });
  input.addEventListener('compositionend', () => {
    composing = false;
    schedule();
  });
  input.addEventListener('input', e => {
    if (!e.isComposing)
      schedule();
  });
  input.addEventListener('keydown', e => {
    if (e.key === 'Enter' && !composing && !e.isComposing && e.keyCode !== 229) {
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
    if (state.next?.pages === false && !locked) {
      changed();
      paint([]);
      fill(found, 'locked', () => []);
    }
    locked = state.next?.pages === false;
    if (first && !state.lost) {
      first = false;
      look();
    }
    next.update();
  }};
}
