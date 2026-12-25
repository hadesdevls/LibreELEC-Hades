// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Now: what plays, its time, its keys, its volume, and what the TV is getting.
import {el, set, draw, hide, button, icon, entire} from './dom.js';
import {state, level, picture, position} from './link.js';
import {act, volumeTo, volumeGoal} from './act.js';
import {t, locale, mode as written} from './text.js';

const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
/** 1:18:00, 4:05 */
export function hms(ms) {
  const s = Math.floor(ms / 1000), two = n => String(n).padStart(2, '0');
  return s >= 3600 ? `${Math.floor(s / 3600)}:${two(Math.floor(s / 60) % 60)}:${two(s % 60)}` : `${Math.floor(s / 60)}:${two(s % 60)}`;
}
export const hour = when => new Intl.DateTimeFormat(locale(), {hour: 'numeric', minute: '2-digit'}).format(when);
/** What Kodi writes inside a label for itself: colours, bold */
export const plain = text => (text || '').replace(/\[\/?(?:B|I|LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|COLOR|CR|TABS)\b[^\]]*\]/gi, '').trim();

export const plays = () => state.now !== undefined && state.now?.s !== 'none';
export function left() {
  const now = state.now, rest = now.d - position();
  if (!(now.d > 0))
    return '';
  const minutes = Math.ceil(rest / 60000);
  if (minutes > 1440)
    return ''; // (what does not end: a test picture, a channel)
  return now.speed === 1 || now.speed === 0
    ? t('now.left', {minutes, hour: hour(Date.now() + rest)})
    : t('now.minutes', {minutes});
}

/** What tells one film from another, of what the player says of it */
export const filmNow = () => plays() ? JSON.stringify([state.now.title, state.now.more]) : null;

let asked = null; // {ms, until}: where a finger took it, until the player is there
export function seek(ms) {
  asked = {ms, until: performance.now() + 1500};
  return act('seekto', Math.round(ms / 1000));
}

const OPENS_MS = 60000, OVER_MS = 15000; // so long it may take to begin; ... while another one is still there
let next = null; // {title, url, was: the film that there was, since, window}
/** That film is going to play: an add-on may take a while to find it, and until then nothing does */
export function opens(title, url) {
  next = {title, url, was: filmNow(), since: Date.now(), window: state.focus?.window};
}
/** What is opening, or null; late: it did not begin */
function opening() {
  if (!next)
    return null;
  const film = filmNow(), gone = Date.now() - next.since;
  if (!film)
    next.was = null; // (what there was has ended: the same one again is a new one)
  if (film && (film !== next.was || gone > OVER_MS) || gone > 5 * OPENS_MS)
    return next = null;
  const {window, question} = state.focus || {};
  return {...next, late: gone > OPENS_MS, asks: !!state.ask || question, at: window !== next.window && plain(window)};
}

/** The bar of the time, in the pieces that the chapters make: a finger, or the arrows and the page keys, move it */
function track(moved) {
  const bar = el('div', {class: 'bar'}), bead = el('span', {class: 'bead'}), says = el('span', {class: 'tip num'});
  const node = el('div', {class: 'track', role: 'slider', tabindex: 0, 'aria-label': t('now.position'), 'aria-valuemin': 0}, bar, bead, says);
  let marks = null, pieces = [], dragging = null;
  const from = () => state.marks?.length > 1 ? state.marks.map(m => m[0] * 1000) : [0];
  const show = ms => {
    const all = state.now.d, starts = from();
    if (marks !== JSON.stringify([starts, all])) {
      marks = JSON.stringify([starts, all]);
      pieces = starts.filter(s => s < all).map((s, i, some) => ({s: i ? s : 0, e: some[i + 1] ?? all, fill: el('u')}));
      bar.replaceChildren(...pieces.map(p => {
        const piece = el('i', {}, p.fill);
        piece.style.flexGrow = (p.e - p.s) / all;
        return piece;
      }));
    }
    for (const p of pieces)
      p.fill.style.width = clamp((ms - p.s) / (p.e - p.s), 0, 1) * 100 + '%';
    bead.style.left = says.style.left = ms / all * 100 + '%';
    set(node, {'aria-valuemax': Math.round(all / 1000), 'aria-valuenow': Math.round(ms / 1000), 'aria-valuetext': hms(ms)});
  };
  const go = ms => {
    show(ms);
    seek(ms);
    moved();
  };
  const may = () => level() >= 2 && state.now?.seek;
  set(node, {on: {
    pointerdown: e => {
      if (!may() || e.button)
        return;
      node.setPointerCapture(e.pointerId);
      const film = filmNow();
      const at = q => {
        const r = node.getBoundingClientRect();
        dragging = clamp((q.clientX - r.left) / r.width, 0, 1) * state.now.d;
        says.textContent = hms(dragging);
        show(dragging);
        moved();
      };
      const end = q => {
        node.removeEventListener('pointermove', at);
        node.classList.remove('held');
        const to = dragging;
        dragging = null;
        // (the next one began under the finger: what it pointed at was of the one before)
        if (q.type === 'pointerup' && film === filmNow())
          go(to);
        else
          moved();
      };
      node.classList.add('held');
      node.addEventListener('pointermove', at);
      node.addEventListener('pointerup', end, {once: true});
      node.addEventListener('pointercancel', end, {once: true});
      at(e);
    },
    keydown: e => {
      const step = {ArrowLeft: -10, ArrowRight: 10, ArrowDown: -10, ArrowUp: 10, PageDown: -300, PageUp: 300}[e.key];
      if (!step || !may())
        return;
      e.preventDefault();
      go(clamp(at() + step * 1000, 0, state.now.d));
    },
  }});
  // (while a finger holds it, and until the player is there: what was asked for)
  const at = () => dragging ?? (asked && performance.now() < asked.until ? asked.ms : position());
  return {node, at, update() {
    if (!(state.now?.d > 0) || dragging !== null)
      return;
    show(at());
    set(node, {'aria-disabled': may() ? null : 'true', class: may() ? 'track' : 'track still'});
  }};
}

/** The volume, as it is: hundredths; steps that nobody counts, of a receiver; or of what plays the sound */
export function volume() {
  const slider = el('input', {type: 'range', min: 0, max: 100, step: 1, id: 'volume', 'aria-label': t('volume')});
  const says = el('output', {for: 'volume', class: 'num'}), word = el('p', {class: 'small'});
  const less = button({name: t('volume.down'), icon: 'minus', bare: true, class: 'round', run: () => act('volumeby', -1)});
  const more = button({name: t('volume.up'), icon: 'plus', bare: true, class: 'round', run: () => act('volumeby', 1)});
  const mute = button({name: t('mute'), icon: 'speaker', bare: true, class: 'round', run: () => act('mute')});
  const node = el('div', {class: 'group volume'}, el('div', {class: 'l'}, el('span', {text: t('volume')}), says),
    el('div', {class: 'line'}, mute, slider, less, more), word);
  // (the line is as far as the volume is, and the bead where a finger wants it: Kodi goes up to it a little at a time)
  const paint = () => {
    const {muted, level: at = 0} = state.vol, goal = volumeGoal();
    slider.value = goal ?? at;
    slider.style.setProperty('--p', at + '%');
    set(says, {text: muted && goal === null ? t('muted') : String(goal ?? at)});
  };
  slider.addEventListener('input', () => {
    volumeTo(+slider.value);
    paint();
  });
  return {node, update() {
    const {form, muted} = state.vol || {};
    if (!form)
      return;
    hide(slider, form !== 'level');
    hide(less, form !== 'steps');
    hide(more, form !== 'steps');
    hide(mute, form === 'theirs');
    set(word, {text: form === 'theirs' ? t('volume.why') : form === 'steps' ? t('volume.steps') : '', hidden: form === 'level'});
    set(mute, {'aria-pressed': String(!!muted)});
    draw(mute, muted ? 'silent' : 'speaker');
    if (form === 'level')
      paint();
    else
      set(says, {text: muted ? t('muted') : ''});
  }};
}

export const FORMATS = {dv: 'Dolby Vision', hdr10plus: 'HDR10+', pq: 'HDR10', hlg: 'HLG', sdr: 'SDR', hdrgamma: 'HDR'};
const kindOf = badge => Object.keys(FORMATS).find(k => badge.split(',')[0] === FORMATS[k]);
/** What the TV gets, in a sentence, in three steps and in figures: of what the player says of it, and nothing more */
function story() {
  const say = el('p', {class: 'say'}), path = el('div', {class: 'path'}), facts = el('dl', {class: 'facts num', id: 'facts'});
  let open = false, shown = '';
  const toggle = button({name: '', class: 'link', 'aria-controls': 'facts', run: () => {
    open = !open;
    shown = '';
    update();
  }});
  const node = el('section', {class: 'story'}, el('h2', {text: t('tv')}), say, path, toggle, facts);
  const stop = (small, big, more) => el('div', {class: 'stop'}, el('i'),
    el('div', {}, el('small', {text: small}), el('b', {text: big}), more && el('p', {text: more})));
  function update() {
    const out = state.out || {}, key = JSON.stringify([out, state.now?.kind]);
    hide(node, !out.signal);
    if (!out.signal || shown === key)
      return;
    shown = key;
    const has = out.video || '', gets = FORMATS[out.signal], same = kindOf(has) === out.signal;
    const mode = written(out.mode);
    const sound = out.path === 'bitstream' ? t('tv.sound.whole') : out.path === 'pcm' ? t('tv.sound.decoded') : '';
    say.textContent = same ? t('tv.same', {format: gets}) : t('tv.other', {from: has.split(',')[0], format: gets});
    path.replaceChildren(
      stop(t('tv.brings'), has, [out.size?.replace('x', ' × '), out.audio].filter(Boolean).join(', ')),
      stop(t('tv.hades'), same ? t('tv.passes', {format: gets}) : t('tv.turns', {format: gets}), sound),
      stop(t('tv.gets'), [gets, mode].filter(Boolean).join(', '), ''));
    toggle.lastChild.textContent = open ? t('tv.less') : t('tv.more');
    set(toggle, {'aria-expanded': String(open)});
    facts.hidden = !open;
    facts.replaceChildren(...[[t('tv.mode'), mode], [t('tv.depth'), out.depth && t('tv.bits', {bits: out.depth})],
      [t('tv.size'), out.size?.replace('x', ' × ')], [t('tv.audio'), out.audio],
      [t('tv.channels'), out.channels], [t('tv.rate'), out.rate]]
      .filter(f => f[1]).map(f => el('div', {}, el('dt', {text: f[0]}), el('dd', {text: f[1]}))));
  }
  return {node, update};
}

/** When a guest's permission ends, in words */
export function until(end = state.me?.until) {
  if (!end)
    return '';
  const day = new Date(end * 1000), days = Math.round((new Date(day).setHours(0, 0, 0, 0) - new Date().setHours(0, 0, 0, 0)) / 864e5);
  const word = new Intl.RelativeTimeFormat(locale(), {numeric: 'auto'}).format(days, 'day');
  return t('guest.until', {day: word, hour: hour(day)});
}

export function now(shell) {
  const guest = level() < 2, bar = track(() => tick()), sound = volume(), tv = story();
  const back = el('img', {class: 'back', alt: '', hidden: true}), art = el('img', {class: 'art', alt: '', hidden: true});
  const title = el('h1'), more = el('p', {class: 'soft'});
  const tale = button({name: t('now.about'), class: 'link', hidden: true, run: () => shell.film()});
  const hero = el('div', {class: 'hero'}, back, art, el('span', {class: 'ecl huge'}), el('div', {class: 'txt'}, title, more, tale));
  const at = el('span'), rest = el('span', {dir: 'auto'});
  const time = el('div', {class: 'time', dir: 'ltr'}, bar.node, el('div', {class: 'times num'}, at, rest));
  const press = (name, drawn, op, arg, cls) => button({name: t(name), icon: drawn, bare: true, class: cls, run: () => act(op, arg)});
  const pp = press('play', 'play', 'playpause', undefined, 'big');
  const chapters = [press('chapter.back', 'prev', 'chapter', -1), press('chapter.on', 'next', 'chapter', 1)];
  const skips = [press('skip.back', 'back10', 'seekby', -10), press('skip.on', 'on10', 'seekby', 10)];
  for (const skip of skips)
    skip.append(el('em', {text: '10', 'aria-hidden': 'true'}));
  const keys = el('div', {class: 'trans', dir: 'ltr'}, ...guest ? [pp] : [chapters[0], skips[0], pp, skips[1], chapters[1]]);
  // (by its name, and a line below the pause: nobody stops a film who only wanted to pause it)
  const stop = !guest && button({name: t('stop'), icon: 'stop', class: 'btn', title: t('stop.more'), run: () => act('stop')});
  const under = !guest && el('div', {class: 'own'}, stop);
  const says = guest && el('span'), ends = guest && el('p', {class: 'note'}, icon('info'), says);
  const mine = el('section', {}, ends, sound.node), pad = el('div', {class: 'pad two'}, mine, tv.node);
  const remote = !guest && button({name: t('now.choose'), icon: 'remote', class: 'btn on', run: () => shell.open('remote')});
  const why = el('p', {class: 'soft', role: 'status'}), none = el('div', {class: 'none pad'}, why, remote);
  const node = el('div', {class: 'now'}, hero, none, time, keys, under, pad);
  let extra = null, drawn = '', said = '';
  new ResizeObserver(() => entire(title)).observe(hero);
  document.fonts.ready.then(() => entire(title));
  if (!guest)
    import('./playing.js').then(m => {
      extra = m.extra(shell);
      under.append(extra.own);
      mine.append(extra.rows);
      update();
    }, () => { /* (what is here works without it, and the page asks for it again when it is opened again) */ });
  const tick = () => {
    if (!plays() || opening())
      return;
    bar.update();
    set(at, {text: state.now.d > 0 ? hms(bar.at()) : ''});
    set(rest, {text: left()});
  };
  const update = () => {
    const is = state.now || {}, soon = opening(), on = plays() && !soon;
    set(node, {class: on ? 'now' : 'now empty'});
    set(title, {text: on ? plain(is.title) : soon ? plain(soon.title) : t('now.none')});
    set(why, {text: !soon ? t(guest ? 'now.none.guest' : 'now.none.more') : soon.late ? t('now.late') : soon.asks ? t('now.asks')
      : [t('now.opening'), soon.at && t('focus.on', {window: soon.at})].filter(Boolean).join(' ')});
    why.classList.toggle('waits', !!soon && !soon.late && !soon.asks);
    set(title, {dir: 'auto', class: title.textContent.length > 24 ? 'long' : null});
    const part = is.chapters ? t('now.chapter', {chapter: is.chapter, name: state.marks?.[is.chapter - 1]?.[1] || ''}).replace(/,\s*$/, '') : '';
    const words = on ? [plain(is.more), part].filter(Boolean) : [], can = !!extra && is.seek && state.marks?.length > 1;
    if (said !== (said = JSON.stringify([words, can])))
      more.replaceChildren(...words.flatMap((word, i) => [i ? ' · ' : '', word === part && can
        ? el('button', {type: 'button', class: 'in', 'aria-haspopup': 'dialog', on: {click: () => extra.chapters()}}, el('bdi', {text: word}))
        : el('bdi', {text: word})]));
    hide(tale, !on || !is.about);
    const url = on ? picture(update) : soon?.url || null;
    for (const img of [back, art])
      if (url ? img.getAttribute('src') !== url : !img.hidden) {
        hide(img, !url);
        url ? img.src = url : img.removeAttribute('src');
      }
    set(hero, {class: url ? 'hero' : 'hero bare'});
    // (the room that it has is another one beside a picture)
    if (drawn !== `${hero.className} ${title.textContent}`) {
      drawn = `${hero.className} ${title.textContent}`;
      entire(title);
    }
    hide(none, on);
    hide(time, !on || !(is.d > 0));
    hide(keys, !on);
    if (stop)
      hide(stop, !on);
    if (guest) {
      set(says, {text: state.me?.soon ? '' : `${t('guest.may')} ${until()}`});
      hide(ends, !!state.me?.soon);
    }
    draw(pp, is.s === 'play' ? 'pause' : 'play');
    set(pp, {'aria-label': is.s === 'play' ? t('pause') : t('play')});
    for (const one of chapters)
      set(one, {disabled: !(is.chapters > 1)});
    for (const one of skips)
      set(one, {disabled: !is.seek});
    sound.update();
    tv.update();
    extra?.update();
    tick();
  };
  return {node, update, tick};
}
