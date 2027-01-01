// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The controls that the sections share. Each one is {node, set(...)}: what it shows is given to it with set(), and it
// touches only what changes. What it does is given to it with run.
import {INK as inks} from './theme.js';
import {el, set, fill, hide, button, icon, sheet, shut, say, buzz, draw, runs, snug, snugly} from './dom.js';
import {state, inTouch, hurry} from './link.js';
import {inside, keep as give} from './app.js';
import {locale, t} from './text.js';

export const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

// ------------------------------------------------------------------------------------------- figures, as each language
const kinds = new Map();
const kind = (key, more) => {
  const name = locale() + key;
  if (!kinds.has(name))
    kinds.set(name, new Intl.NumberFormat(locale(), more));
  return kinds.get(name);
};
export const num = (v, digits = 0) => kind(`n${digits}`, {minimumFractionDigits: digits, maximumFractionDigits: digits}).format(v);
export const signed = (v, digits = 0) =>
  kind(`s${digits}`, {minimumFractionDigits: digits, maximumFractionDigits: digits, signDisplay: 'exceptZero'}).format(v);
/** With the digits that a light or a frequency deserves: 0.05, 4.6, 230 */
export const some = v => num(v, Math.abs(v) >= 10 || Number.isInteger(v) ? 0 : Math.abs(v) >= 1 ? 1 : 2);
/** 46 GB, in powers of ten as disks are sold */
export function size(bytes) {
  const units = ['byte', 'kilobyte', 'megabyte', 'gigabyte', 'terabyte'];
  let n = 0;
  for (; bytes >= 999.5 && n < units.length - 1; ++n)
    bytes /= 1000;
  return kind(`u${n}${bytes < 10}`, {style: 'unit', unit: units[n], maximumFractionDigits: n > 1 && bytes < 10 ? 1 : 0}).format(bytes);
}
/** How long ago (seconds since 1970): 3 hours ago, yesterday */
export function ago(when) {
  const s = Math.round(when - Date.now() / 1000), words = new Intl.RelativeTimeFormat(locale(), {numeric: 'auto'});
  for (const [unit, of] of [['day', 86400], ['hour', 3600], ['minute', 60]])
    if (Math.abs(s) >= of)
      return words.format(Math.round(s / of), unit);
  return words.format(0, 'minute');
}
/** What a list says with commas and an and */
export const list = words => new Intl.ListFormat(locale(), {type: 'conjunction'}).format(words);

// ------------------------------------------------------------------------------------------- pages and rows

export const page = (title, ...inside) => el('div', {class: 'page pad'}, title && el('h1', {text: title}), ...inside);
export const part = (title, ...inside) => el('section', {}, title && el('h2', {text: title}), ...inside);
export const note = (text, ...more) => el('div', {class: 'note'}, icon('info'), el('span', {}, el('span', {text}), ...more));
export const cap = text => el('p', {class: 'cap', text});

/** A line of a group: its name, a word more, its value, and what it does */
export function row({icon: drawn, name = '', help = '', value = '', run, go = !!run, ...more}) {
  const b = el('b', {text: name, dir: 'auto'}), small = el('small', {text: help, hidden: !help, dir: 'auto'});
  const v = el('span', {class: 'v', text: value, hidden: !value, dir: 'auto'});
  const node = el(run ? 'button' : 'div', {class: 'row', type: run ? 'button' : null, ...more, on: run ? {click: runs(run)} : {}},
    drawn && icon(drawn), el('span', {class: 'm'}, b, small), v, go && el('span', {class: 'go'}, icon('go')));
  return {node, set({name: n, help: h, value: w, ...rest}) {
    if (n !== undefined)
      set(b, {text: n});
    if (h !== undefined)
      set(small, {text: h, hidden: !h});
    if (w !== undefined)
      set(v, {text: w, hidden: !w});
    set(node, rest);
  }};
}

export function toggle({name, help = '', run, icon: drawn}) {
  const b = el('b', {text: name, dir: 'auto'}), small = el('small', {text: help, hidden: !help, dir: 'auto'});
  const node = el('button', {type: 'button', class: 'row', role: 'switch', 'aria-checked': 'false',
    on: {click: runs(() => run(node.getAttribute('aria-checked') !== 'true'))}},
  drawn && icon(drawn), el('span', {class: 'm'}, b, small), el('span', {class: 'sw'}));
  return {node, set({on, name: n = name, help: h = help, off = false}) {
    set(node, {'aria-checked': String(!!on), disabled: off});
    set(b, {text: n});
    set(small, {text: h, hidden: !h});
  }};
}

/** A line that opens what is in it, in its place */
export function opener(name, help, ...inside) {
  const opens = el('div', {class: 'opens', hidden: true}, ...inside);
  const line = row({name, help, 'aria-expanded': 'false', run: () => {
    line.set({'aria-expanded': String(opens.hidden)});
    hide(opens, !opens.hidden);
  }});
  return el('div', {class: 'opener'}, line.node, opens);
}

/** The one that is chosen, into sight, in a line that may be longer than what holds it */
const chosen = node => {
  const one = node.querySelector('[aria-pressed=true]')?.getBoundingClientRect(), all = node.getBoundingClientRect();
  if (one?.width && (one.left < all.left + 4 || one.right > all.right - 4))
    node.scrollLeft += (one.left + one.right - all.left - all.right) / 2;
  if (one?.height && (one.top < all.top || one.bottom > all.bottom))
    node.scrollTop += (one.top + one.bottom - all.top - all.bottom) / 2;
};
/** One of a few, in sight: options [[id, name]] */
export function seg(name, options, pick, now) {
  const node = el('div', {class: 'seg', role: 'group', 'aria-label': name});
  const use = id => {
    for (const one of node.children)
      set(one, {'aria-pressed': String(one.dataset.id === String(id))});
    chosen(node);
  };
  node.append(...options.map(([id, text]) => el('button', {type: 'button', 'data-id': id, text, on: {click: () => {
    use(id);
    pick(id);
  }}})));
  use(now);
  return {node, set: use};
}
/** The same in one line that moves: for names that somebody wrote, of which there may be many */
export function pills(name, pick) {
  const node = el('div', {class: 'pills', role: 'group', 'aria-label': name});
  let was = null;
  return {node, set(options, now) {
    const made = fill(node, options, () => options.map(([id, text]) =>
      el('button', {type: 'button', 'data-id': id, text, dir: 'auto', on: {click: () => pick(id)}})));
    for (const one of node.children)
      set(one, {'aria-pressed': String(one.dataset.id === String(now))});
    if (made || was !== now)
      requestAnimationFrame(() => chosen(node)); // (and then the line stays where a finger leaves it)
    was = now;
  }};
}

/** The arrows go from one to the next, as in any list of which one is chosen */
export function radios(name, rows) {
  const node = el('div', {class: 'group', role: 'radiogroup', 'aria-label': name, on: {keydown: e => {
    const step = {ArrowDown: 1, ArrowUp: -1}[e.key], all = [...node.querySelectorAll('[role=radio]:not(:disabled)')];
    if (!step || !all.length)
      return;
    e.preventDefault();
    e.stopPropagation();
    all[(all.indexOf(document.activeElement) + step + all.length) % all.length].focus();
  }}}, ...rows);
  return node;
}
export const radio = ({name, help = '', on, run, ...more}) => el('button', {type: 'button', class: 'row', role: 'radio',
  'aria-checked': String(!!on), autofocus: on, ...more, on: {click: runs(run)}},
el('span', {class: 'm'}, el('b', {text: name, dir: 'auto'}), help && el('small', {text: help, dir: 'auto'})), icon('tick'));

/** A panel to choose one: options [[id, name, help]]; pick(id) */
export function choose(title, options, now, pick, ...more) {
  sheet(title, [radios(title, options.map(([id, name, help]) => radio({name, help, on: id === now, run: () => {
    shut();
    pick(id);
  }}))), ...more]);
}

// ------------------------------------------------------------------------------------------- what is moved

const AGAIN_MS = 20000; // for so long, what a finger did is still what somebody wants

/**
 * Does the last of what is asked for, one at a time: a finger moves faster than an answer comes. Where run() says that it
 * was 'lost' with the connection, it is asked for again as soon as there is one: it is for values, that can be put twice.
 * waits(): whether it is not done yet, or was only now, and the player has not said so.
 */
export function last(run) {
  let busy = false, waits = null, until = 0, rests = 0;
  const go = async (...args) => {
    waits = args;
    until = performance.now() + AGAIN_MS;
    if (busy)
      return;
    busy = true;
    // (with no connection it waits here, where the last one takes the place of the one before)
    hurry();
    const there = async () => await inTouch(0) || (rests = Infinity) && inTouch(until - performance.now());
    while (waits && await there()) {
      const mine = waits;
      waits = null;
      if (await run(...mine) === 'lost') {
        waits ||= mine;
        rests = Infinity;
      } else if (rests)
        rests = performance.now() + 1500;
    }
    if (waits)
      rests = performance.now() + 1500;
    waits = null;
    busy = false;
  };
  go.waits = () => busy || performance.now() < rests;
  return go;
}

let ids = 0;
/**
 * A number that a finger moves. words(v): how it is said; zero: where the line begins, if not at its start; run(v): as
 * it moves, the last one when the one before is done. It does not move under a finger when the player says another.
 */
export function slider({name, help = '', min, max, step = 1, words = v => num(v), zero, run, id = `slide-${++ids}`}) {
  const input = el('input', {type: 'range', min, max, step, id}), says = el('output', {for: id, class: 'num'});
  const small = el('small', {text: help, hidden: !help, dir: 'auto'});
  const node = el('div', {class: 'sl'}, el('div', {class: 'l'}, el('label', {for: id, text: name, dir: 'auto'}), says), input, small);
  const at = v => clamp((v - input.min) / (input.max - input.min || 1), 0, 1) * 100, go = last(run);
  let until = 0;
  const paint = v => {
    const p = at(v), z = zero === undefined ? 0 : at(zero);
    input.style.setProperty('--p', Math.max(p, z) + '%');
    input.style.setProperty('--z', Math.min(p, z) + '%');
    set(says, {text: words(v)});
    set(input, {'aria-valuetext': words(v)});
  };
  input.addEventListener('input', () => {
    until = performance.now() + 1500;
    paint(+input.value);
    go(+input.value);
  });
  return {node, input, set({value, help: h = help, off = false, min: low, max: high}) {
    if (low !== undefined)
      set(input, {min: low, max: high});
    set(input, {disabled: off});
    set(small, {text: h, hidden: !h});
    if (performance.now() > until && !go.waits()) {
      input.value = value;
      paint(value);
    }
  }, held: () => performance.now() < until || go.waits()};
}

/** Two buttons, and between them what it is at: for what is told by the ear, a little at a time */
export function stepper({less, more, by}) {
  const big = el('span'), small = el('small');
  const press = (name, drawn, n) => button({name, icon: drawn, bare: true, class: 'round', run: () => {
    buzz(8);
    by(n);
  }});
  const node = snugly(el('div', {class: 'big3'}, press(less, 'minus', -1),
    el('div', {class: 'num', role: 'status'}, big, small), press(more, 'plus', 1)), '.num');
  return {node, set(text, help) {
    set(small, {text: help});
    if (big.textContent !== text) {
      set(big, {text});
      snug(node, '.num');
    }
  }};
}

// ------------------------------------------------------------------------------------------- asking, and files

/** Before what cannot be taken back, or would surprise: yes: what the button says, a verb */
export function sure(title, text, yes, run) {
  sheet(title, [text && el('p', {class: 'soft', text}), el('div', {class: 'acts end'},
    button({name: t('cancel'), class: 'btn', autofocus: true, run: shut}), button({name: yes, class: 'btn on', run: () => {
      shut();
      run();
    }}))]);
}

/** The same in a place of a panel, that stays where it is */
export function question(place, text, yes, run) {
  const close = () => fill(place, '', () => null);
  fill(place, [text, yes], () => note(text, el('div', {class: 'acts'}, button({name: t('cancel'), class: 'btn', run: close}),
    button({name: yes, class: 'btn on', run: () => {
      close();
      run();
    }}))));
  place.querySelector('button').focus();
}

/** A name, as somebody writes it; the most: as Kodi takes it */
export function named(title, text, before, yes, run) {
  const input = el('input', {type: 'text', value: before, maxlength: 60, autocomplete: 'off', enterkeyhint: 'done', autofocus: true,
    'aria-label': title});
  sheet(title, [el('form', {on: {submit: e => {
    e.preventDefault();
    const name = input.value.trim();
    if (!name)
      return input.focus();
    shut();
    run(name);
  }}}, text && el('p', {class: 'soft', text}), el('div', {class: 'find'}, input), el('button', {class: 'btn on wide', text: yes}))]);
  input.select();
}

/** Files of this phone, for take([File]); what the browser shows first is of accept, and what they are is looked at anyway */
export function pickFiles(accept, take, multiple = true) {
  const input = el('input', {type: 'file', accept, multiple, hidden: true});
  input.addEventListener('change', () => {
    input.remove();
    if (input.files.length)
      take([...input.files]);
  });
  input.addEventListener('cancel', () => input.remove());
  document.body.append(input);
  input.click();
}
/** One, with what is in it */
export const pickFile = (accept, most, take, large) => pickFiles(accept, ([file]) => readFile(file, most, take, large), false);
/** \param large what to say of one that is too large, where there is more to say than that */
export async function readFile(file, most, take, large = () => say(t('file.large', {most: size(most)}))) {
  if (file.size > most)
    return large();
  try {
    take(new Uint8Array(await file.arrayBuffer()), file.name);
  } catch {
    say(t('file.no'));
  }
}
/** Something that this phone keeps, as any other download */
export function keepFile(name, parts, type) {
  if (inside)
    return give(name, parts, type);
  const url = URL.createObjectURL(new Blob(parts, {type}));
  const link = el('a', {href: url, download: name, hidden: true});
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(url), 60000);
}

/** To paste it somewhere else. The way of today asks for https, that a page of the house has not: then as it was before */
export async function copy(text) {
  let good = false;
  try {
    await navigator.clipboard.writeText(text);
    good = true;
  } catch {
    const box = el('textarea', {class: 'sr', readonly: true}), from = document.activeElement;
    box.value = text;
    (from?.closest('.sheet') || document.body).append(box);
    box.select();
    good = document.execCommand('copy');
    box.remove();
    from?.focus({preventScroll: true});
  }
  say(good ? t('copied') : t('copied.not'));
}

// ------------------------------------------------------------------------------------------- what is looked at

/** Every so often, one after another, while the node is on the page, somebody looks, and the player is there */
export function every(ms, node, run) {
  let there = false;
  // (it may be in a window of its own, that somebody closes)
  const isThere = () => node.isConnected && node.ownerDocument.defaultView !== null;
  const look = async () => {
    there ||= isThere();
    if (there && !isThere())
      return;
    // (what goes wrong once does not end it: it is seen in the console, and it goes on)
    try {
      if (there && !node.ownerDocument.hidden && !state.lost && state.phase === 'in')
        await run();
    } finally {
      setTimeout(look, there ? ms : 50);
    }
  };
  look();
}

export const INK = inks;
/**
 * A drawing as large as its place: ratio: its height for its width, or 0 to fill what holds it; draw(ctx, width, height).
 * grows: that height is the least, and it takes what is left where page.css lets it.
 * It is always from left to right: figures and curves are, in every language.
 */
export function drawing(name, ratio, draw, grows = false) {
  const canvas = el('canvas', {role: 'img', 'aria-label': name}), x = canvas.getContext('2d'), after = [];
  const node = el('div', {class: grows ? 'graph grows' : ratio ? 'graph' : 'graph fill', dir: 'ltr'}, canvas);
  let wide = 0, high = 0, least = 0, said = name, later = 0;
  const measure = () => [wide, high] = [node.clientWidth, node.clientHeight];
  const paint = () => {
    // (its size is only read when it changes: to read it lays the page out, and this may be drawn with each picture. What
    // is in a window of its own is not told)
    if (!wide || node.ownerDocument !== document)
      measure();
    const w = wide, own = ratio && Math.round(w * (typeof ratio === 'function' ? ratio(w) : ratio));
    if (grows && least !== own)
      node.style.minHeight = (least = own) + 'px';
    const h = own && !grows ? own : high;
    if (!w || !h)
      return;
    const r = Math.min(3, devicePixelRatio || 1), [cw, ch] = [Math.round(w * r), Math.round(h * r)];
    if (canvas.width !== cw || canvas.height !== ch) {
      canvas.width = cw;
      canvas.height = ch;
      if (ratio && !grows)
        canvas.style.height = h + 'px';
    }
    x.setTransform(r, 0, 0, r, 0, 0);
    x.clearRect(0, 0, w, h);
    x.font = '400 14px Jost, sans-serif';
    x.lineWidth = 1;
    x.lineJoin = 'round';
    draw(x, w, h);
    after.forEach(run => run());
  };
  new ResizeObserver(() => {
    measure();
    paint();
  }).observe(node);
  document.fonts?.ready.then(paint);
  // (what it is, in words, for who listens: a function, or the words; once a second at most)
  const speak = () => set(canvas, {'aria-label': typeof said === 'function' ? said() : said});
  return {node, canvas, paint, then: run => after.push(run), tell(text) {
    said = text;
    if (later)
      return;
    speak();
    later = setTimeout(() => {
      later = 0;
      speak();
    }, 1000);
  }};
}
/** A box with its corners rounded, where the browser knows how to */
export const rounded = (x, left, top, wide, high, corners) =>
  x.roundRect ? x.roundRect(left, top, wide, high, corners) : x.rect(left, top, wide, high);
/**
 * What there is under the mouse, or under a finger that rests on a drawing or goes along it, in words, with a line there.
 * read(x, y) returns null or the text, plot bounds and either x (vertical) or y (horizontal).
 */
export function reads(graph, read) {
  const tip = el('span', {class: 'tip num'}), line = el('i', {class: 'tip-line'});
  const node = el('div', {class: 'tips', 'aria-hidden': 'true', hidden: true}, line, tip);
  let at = null, bye = 0;
  const show = () => {
    const now = at && read(...at);
    hide(node, !now);
    if (!now)
      return;
    set(tip, {text: now.text});
    // Reuse the drawing's bounds, even after zooming or resizing. Keep the guide off both axes.
    const {bounds: b, x, y} = now, vertical = y === undefined;
    line.style.width = vertical ? '1px' : `${Math.max(0, b.r - b.l)}px`;
    line.style.height = vertical ? `${Math.max(0, b.b - b.t)}px` : '1px';
    line.style.transform = vertical ? `translate(${x - .5}px, ${b.t}px)` : `translate(${b.l}px, ${y - .5}px)`;
  };
  const move = e => {
    clearTimeout(bye);
    const r = graph.canvas.getBoundingClientRect();
    // (while something is dragged over it, that says its own)
    at = e.pointerType === 'mouse' && e.buttons ? null : [e.clientX - r.left, e.clientY - r.top];
    show();
  };
  const leave = ms => {
    clearTimeout(bye);
    bye = setTimeout(() => {
      at = null;
      show();
    }, ms);
  };
  graph.canvas.addEventListener('pointerdown', e => e.pointerType !== 'mouse' && move(e));
  graph.canvas.addEventListener('pointermove', move);
  graph.canvas.addEventListener('pointerleave', e => leave(e.pointerType === 'mouse' ? 0 : 2500));
  graph.canvas.addEventListener('pointercancel', () => leave(0));
  graph.node.classList.add('reads');
  graph.node.append(node);
  graph.then(() => at && show());
}
/** A line through points [[x, y]] */
export function line(x, points, color, width, dash = []) {
  x.beginPath();
  x.setLineDash(dash);
  points.forEach((p, i) => x[i ? 'lineTo' : 'moveTo'](p[0], p[1]));
  x.strokeStyle = color;
  x.lineWidth = width;
  x.stroke();
  x.setLineDash([]);
}
/** What this phone remembers for itself; none of it is needed: a browser may keep nothing */
export function kept(name, otherwise) {
  try {
    return JSON.parse(localStorage.getItem(`hades-web-${name}`)) ?? otherwise;
  } catch {
    return otherwise;
  }
}
export function keep(name, value) {
  try {
    localStorage.setItem(`hades-web-${name}`, JSON.stringify(value));
  } catch { /* (only until it is closed) */ }
}
