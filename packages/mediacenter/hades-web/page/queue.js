// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What comes next: what the guests propose, and the titles that follow the one that plays, with their order. The order is
// changed by dragging a line, or one place at a time with its buttons: for a keyboard, for who hears the page, and for
// who cannot drag. Kodi is told which title goes after which one, and not only their places: the list may be another one
// by then, on the TV or from another phone (NextUp.h).
import {el, set, fill, button, icon, buzz} from './dom.js';
import {state, level} from './link.js';
import {clamp, part} from './kit.js';
import {t} from './text.js';

const KEPT = 2500; // ms that an order that was given is shown before Kodi says it too
const EDGE = 110; // pixels: a line that is held so near to the top or the end of the screen takes the page along

const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
/** Where a title is in a list, or -1: of the same one twice, the nearest to where it was */
const find = (list, id, place, but = -1) => list.reduce((best, one, i) => one.id === id && i !== but &&
  (best < 0 || Math.abs(i - place) < Math.abs(best - place)) ? i : best, -1);

/** {node, update()}. What the section Library has for each film: cover(one), line(one), title(one), act(op, what), and
 *  opens(one): that it is going to play */
export function upNext({cover, line, title, act, opens}) {
  const guest = level() < 2, node = el('div'), says = el('p', {class: 'sr', role: 'status'});
  let sorting = false, held = false;
  let mine = null; // {list, seen, until}: the order that was just given here, and what Kodi said when it was

  function paint() {
    if (held)
      return; // (nothing changes under a finger)
    const {items = [], asks = []} = state.next || {};
    // (what Kodi said before does not count: there and back again is the same list, and it has not said the way yet)
    if (mine && (state.next !== mine.seen && same(mine.list, items) || performance.now() > mine.until))
      mine = null;
    const list = mine ? mine.list : items, many = !guest && list.length > 1;
    sorting = sorting && many;
    const on = document.activeElement, was = node.contains(on) && on.dataset.k;
    if (fill(node, [list, asks, sorting], () => (list.length || asks.length || !guest) && part('',
      el('div', {class: 'h2r'}, el('h2', {text: t('lib.queue')}),
        many && button({name: sorting ? t('done') : t('lib.order'), class: sorting ? 'btn on' : 'btn', 'data-k': 'sort', run: () => {
          sorting = !sorting;
          paint();
        }})),
      el('div', {class: sorting ? 'group moves' : 'group'},
        ...asks.map(one => el('div', {class: 'row'}, cover(one), line(one),
          !guest && small(t('lib.yes', {name: title(one)}), 'tick', `yes ${one.n}`, () => act('proposal', one.n)),
          !guest && small(t('remove.this', {name: title(one)}), 'x', `no ${one.n}`, () => act('proposal', -one.n)))),
        ...list.map((one, i) => el('div', {class: 'row', 'data-at': i}, cover(one), line(one), ...guest ? [] : sorting
          ? [el('span', {class: 'sorts'}, step('up', i, i - 1, list), step('down', i, i + 1, list),
            el('span', {class: 'grip', on: {pointerdown: e => drag(e, i)}}, icon('grip')))]
          : [small(t('lib.now', {name: title(one)}), 'play', `play ${one.id}`, async () => await act('queueplay', one) === 'done' && opens(one)),
            small(t('remove.this', {name: title(one)}), 'x', `out ${one.id}`, () => act('queueout', one))])),
        !list.length && !asks.length && el('div', {class: 'row'}, el('span', {class: 'm soft', text: t('lib.queue.none')}))))) && was)
      node.querySelector(`[data-k="${was}"]`)?.focus({preventScroll: true});
  }
  const small = (name, drawn, k, run, more) => button({name, icon: drawn, bare: true, class: 'round', 'data-k': k, run, ...more});
  const step = (way, from, to, list) => small(`${t(way === 'up' ? 'rule.up' : 'rule.down')}: ${title(list[from])}`, way, `${way} ${from}`,
    e => move(from, to, e.detail ? '' : way), {disabled: !list[to]});

  /** From one place to another: it is seen at once, and who hears the page is told; way: the button, where a key pressed it */
  async function move(from, to, way) {
    const was = mine ? mine.list : state.next.items, one = was[from], list = was.filter((_, i) => i !== from), after = list[to - 1];
    list.splice(to, 0, one);
    mine = {list, seen: state.next};
    paint();
    if (way) {
      // (the keyboard goes with the title; at the end of the way, to the button that goes back)
      const [here, back] = [way, way === 'up' ? 'down' : 'up'].map(w => node.querySelector(`[data-k="${w} ${to}"]`));
      (here.disabled ? back : here).focus();
    }
    set(says, {text: `${title(one)}: ${t('test.of', {n: to + 1, all: list.length})}`});
    const came = await act('queuemove', [one.id, from, ...after ? [after.id, to > from ? to : to - 1] : [0, 0]].join(' '));
    if (came !== 'done')
      mine = null;
    else if (mine)
      mine.until = performance.now() + KEPT;
    paint();
  }

  /** A line that is dragged: it follows the finger, and the others make room for it */
  function drag(e, from) {
    if (held || e.button > 0)
      return;
    e.preventDefault();
    const grip = e.currentTarget, rows = [...node.querySelectorAll('[data-at]')], row = rows[from], was = mine ? mine.list : state.next.items;
    const tops = rows.map(r => r.offsetTop), highs = rows.map(r => r.offsetHeight), high = highs[from];
    const least = tops[0] - tops[from], most = tops.at(-1) + highs.at(-1) - tops[from] - high, start = e.clientY + scrollY;
    let to = from, y = e.clientY;
    const follow = () => {
      const by = clamp(y + scrollY - start, least, most), top = tops[from] + by;
      to = from;
      rows.forEach((_, i) => {
        const middle = tops[i] + highs[i] / 2;
        if (i > from ? top + high > middle : i < to && top < middle)
          to = i;
      });
      rows.forEach((r, i) => r.style.transform = i === from ? `translateY(${by}px)`
        : i > from && i <= to ? `translateY(${-high}px)` : i < from && i >= to ? `translateY(${high}px)` : '');
    };
    const along = () => {
      if (!held)
        return;
      const by = y < EDGE ? y - EDGE : Math.max(0, y - innerHeight + EDGE), at = y + scrollY - start;
      if (by < 0 ? at > least : by > 0 && at < most) {
        scrollTo(0, scrollY + by / 7);
        follow();
      }
      requestAnimationFrame(along);
    };
    const end = dropped => {
      if (!held)
        return;
      held = false;
      row.classList.remove('lifted');
      rows.forEach(r => r.style.transform = '');
      // the list may be another one by now: it goes after the nearest of those above it that are still there
      const now = mine ? mine.list : state.next?.items || [], at = find(now, was[from].id, from);
      const above = was.filter((_, i) => i !== from).slice(0, to);
      let after = -1;
      while (after < 0 && above.length) {
        const one = above.pop(), i = above.length;
        after = find(now, one.id, i < from ? i : i + 1, at);
      }
      const place = after < at ? after + 1 : after;
      if (dropped && to !== from && at >= 0 && place !== at)
        move(at, place);
      else
        paint();
    };
    held = true;
    grip.setPointerCapture(e.pointerId);
    row.classList.add('lifted');
    buzz(8);
    grip.addEventListener('pointermove', m => {
      y = m.clientY;
      follow();
    });
    grip.addEventListener('pointerup', () => end(true));
    for (const cut of ['pointercancel', 'lostpointercapture'])
      grip.addEventListener(cut, () => end(false));
    along();
  }
  return {node: el('div', {}, node, says), update: paint};
}
