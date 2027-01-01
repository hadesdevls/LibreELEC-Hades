// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section Now: what plays, its time, its keys, its volume, and the PC's video output.
import {el, set, draw, hide, button, icon, entire, buzz} from './dom.js';
import {state, level, picture, position, stretch, watch, currentFilm, sameRemote} from './link.js';
import {act, toChapter, volumeTo, volumeGoal} from './act.js';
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
  const now = state.now, {to, ends} = stretch(), rest = Math.max(0, to - position());
  if (!(to > 0) || !ends)
    return '';
  const minutes = Math.ceil(rest / 60000);
  if (minutes > 1440)
    return ''; // (what does not end: a test picture, a channel)
  return now.speed === 1 || now.speed === 0
    ? t('now.left', {minutes, hour: hour(Date.now() + rest)})
    : t('now.minutes', {minutes});
}

/** Whether there is a bar to show */
export const long = () => stretch().to > stretch().from;
/** What a place of the bar is called: how far the film is, or the hour of a programme */
const placed = ms => {
  const {from, begins} = stretch();
  return begins ? hour(begins * 1000 + ms - from) : hms(Math.max(0, ms - from));
};
/** What is at the beginning of the bar: how far the film is, or when the programme began */
export const since = at => placed(stretch().begins ? stretch().from : at);

/** What tells one film from another, of what the player says of it */
export const filmNow = currentFilm;

/** Track one finger until it lifts or the gesture is interrupted. The other fingers keep their own handlers. */
export function followPointer(node, down, move, end, leave = false) {
  const film = filmNow(), id = down.pointerId, connected = sameRemote();
  const current = () => connected() && node.isConnected && !node.closest('[inert]') && !document.hidden && filmNow() === film;
  const remove = [], listen = (target, type, fn) => {
    target.addEventListener(type, fn);
    remove.push(() => target.removeEventListener(type, fn));
  };
  const finish = e => {
    if (!remove.length || e && e.pointerId !== id)
      return;
    for (const off of remove.splice(0))
      off();
    end(e?.type === 'pointerup' && current());
  };
  const cancel = () => finish();
  const check = () => {
    if (!current())
      cancel();
    return remove.length > 0;
  };
  remove.push(watch(check));
  if (move)
    listen(window, 'pointermove', e => e.pointerId === id && check() && move(e));
  for (const type of ['pointerup', 'pointercancel', 'lostpointercapture'])
    listen(window, type, finish);
  if (leave) {
    listen(node, 'pointerleave', finish);
    listen(node, 'hades-swipe', finish);
  }
  listen(window, 'blur', cancel);
  listen(window, 'pagehide', cancel);
  listen(document, 'visibilitychange', check);
  // A panel can also end all its contacts together before any finger lifts.
  return Object.assign(check, {cancel});
}

let asked = null; // {ms, until, film}: where a finger took it, until the player is there
export function seek(ms, mark) {
  const goal = asked = {ms, until: performance.now() + 1500, film: filmNow()};
  // (where it was not done, the bar goes back to where the film is)
  return (mark ? toChapter(mark) : act('seekto', Math.round(ms / 1000))).then(came => {
    if (came !== 'done' && asked === goal)
      asked = null;
    return came;
  });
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

/** The chapter that a place is in, by its name or by its number; none: there are none */
function chapterOf(ms) {
  const marks = state.marks || [], n = marks.findLastIndex(m => m[0] * 1000 <= ms);
  return marks.length > 1 && n >= 0 ? plain(marks[n][1]) || t('chapter.n', {n: n + 1}) : '';
}

const RESTS_MS = 250, STILL_PX = 2; // a finger that has moved no more than that, for so long, has found its place
const NEAR_PX = 12, LEAVES_PX = 8; // ... which is the beginning of a chapter so near, until it goes on
/**
 * The bar of the time, in the pieces that the chapters make: a finger, or the arrows and the page keys, move it. Above the
 * finger, the time and the chapter. One that stops beside a cut falls on it, once: whoever goes on wants another place
 */
export function track(moved) {
  const time = el('b'), name = el('small', {dir: 'auto'});
  const bar = el('div', {class: 'bar'}), bead = el('span', {class: 'bead'}), says = el('span', {class: 'tip num'}, time, name);
  const node = el('div', {class: 'track', role: 'slider', tabindex: 0, 'aria-label': t('now.position'), 'aria-valuemin': 0}, bar, bead, says);
  let marks = null, pieces = [], dragging = null;
  const from = () => state.marks?.length > 1 ? state.marks.map(m => m[0] * 1000) : [stretch().from];
  const show = ms => {
    const {from: first, to} = stretch(), all = to - first, starts = from();
    if (marks !== JSON.stringify([starts, first, to])) {
      marks = JSON.stringify([starts, first, to]);
      pieces = starts.filter(s => s < to).map((s, i, some) => ({s: i ? s : first, e: some[i + 1] ?? to, fill: el('u')}));
      bar.replaceChildren(...pieces.map(p => {
        const piece = el('i', {}, p.fill);
        piece.style.flexGrow = (p.e - p.s) / all;
        return piece;
      }));
    }
    for (const p of pieces)
      p.fill.style.width = clamp((ms - p.s) / (p.e - p.s), 0, 1) * 100 + '%';
    const part = clamp((ms - first) / all, 0, 1), chapter = chapterOf(ms);
    bead.style.left = part * 100 + '%';
    if (dragging !== null) {
      set(time, {text: placed(ms)});
      set(name, {text: chapter});
      hide(name, !chapter);
      const wide = node.clientWidth, half = says.offsetWidth / 2;
      says.style.left = clamp(part * wide, half, wide - half) + 'px';
    }
    set(node, {'aria-valuemax': Math.round(all / 1000), 'aria-valuenow': Math.round((ms - first) / 1000),
      'aria-valuetext': [placed(ms), chapter].filter(Boolean).join(', ')});
  };
  const go = (where, mark) => {
    const ms = Math.max(0, where); // (a programme may have begun before the player had it)
    show(ms);
    seek(ms, mark);
    moved();
  };
  const may = () => level() >= 2 && state.now?.seek;
  set(node, {on: {
    pointerdown: e => {
      if (!may() || e.button || dragging !== null || document.hidden || !long())
        return;
      node.setPointerCapture(e.pointerId);
      let rests = null, still = null, cut = null, been = null; // cut: {x, mark}, where it fell; been: and where it went on from
      const put = ms => {
        dragging = ms;
        show(ms);
        moved();
      };
      const fall = x => {
        const {from: first, to} = stretch(), wide = node.clientWidth, all = state.marks || [];
        const far = mark => Math.abs((mark[0] * 1000 - first) / (to - first) * wide - x);
        const near = all.length > 1 && all.reduce((a, b) => far(b) < far(a) ? b : a);
        if (!near || far(near) > NEAR_PX || near[0] === been)
          return;
        cut = {x, mark: near};
        buzz(8);
        put(near[0] * 1000);
      };
      const at = q => {
        const r = node.getBoundingClientRect(), {from: first, to} = stretch(), x = clamp(q.clientX - r.left, 0, r.width);
        if (cut && Math.abs(x - cut.x) <= LEAVES_PX)
          return;
        if (cut)
          been = cut.mark[0];
        cut = null;
        if (still === null || Math.abs(x - still) > STILL_PX) {
          still = x;
          clearTimeout(rests);
          rests = setTimeout(fall, RESTS_MS, x);
        }
        put(first + x / r.width * (to - first));
      };
      node.classList.add('held');
      followPointer(node, e, at, up => {
        node.classList.remove('held');
        clearTimeout(rests);
        const to = dragging;
        dragging = null;
        if (up && may() && long())
          go(to, cut?.mark);
        else if (node.isConnected)
          moved();
      });
      at(e);
    },
    keydown: e => {
      const step = {ArrowLeft: -10, ArrowRight: 10, ArrowDown: -10, ArrowUp: 10, PageDown: -300, PageUp: 300}[e.key];
      if (!step || !may())
        return;
      e.preventDefault();
      go(clamp(at() + step * 1000, stretch().from, stretch().to));
    },
  }});
  // (while a finger holds it, and until the player is there: what was asked for)
  const at = () => dragging ?? (asked && performance.now() < asked.until && asked.film === filmNow() ? asked.ms : position());
  return {node, at, update() {
    if (!long() || dragging !== null)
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
    const steps = state.vol.tv ? t('volume.theirs') : t('volume.steps');
    set(word, {text: form === 'theirs' ? t('volume.why') : form === 'steps' ? steps : '', hidden: form === 'level'});
    set(mute, {'aria-pressed': muted === undefined ? null : String(muted)});
    draw(mute, muted ? 'silent' : 'speaker');
    if (form === 'level')
      paint();
    else
      set(says, {text: muted ? t('muted') : ''});
  }};
}

export const FORMATS = {dv: 'Dolby Vision', hdr10plus: 'HDR10+', pq: 'HDR10', hlg: 'HLG', sdr: 'SDR', hdrgamma: 'HDR'};
export const DV_MODES = {'dv.std': 'Dolby Vision, Standard', 'dv.ll': 'Dolby Vision, Low-Latency', 'dv.old': 'Dolby Vision, HDMI 1.4b'};
/** Missing transport details do not identify Standard, even if the display offers it. */
export function dvMode(transport, vsif) {
  if (transport === 'lowlatency')
    return vsif ? '' : 'dv.ll';
  if (!['source', 'bt2020', 'fallback'].includes(transport))
    return '';
  return !vsif ? 'dv.std' : vsif === 'hdmi14b' ? 'dv.old' : '';
}

/** The player reports a carrier, an upper bound or an actual depth. Low-Latency signals 12-bit YCbCr, or RGB of 8 bits
 *  through a display converter (carries: 'rgb'). */
export function outputDepth(bits, kind, signal, variant, carries) {
  if (signal === 'dv' && !kind)
    return '';
  if (kind === 'dv') {
    if (signal !== 'dv' || !variant || bits !== '8')
      return '';
    if (variant !== 'dv.ll')
      return t('signal.depth.dv');
    return carries === 'rgb' ? 'RGB, ' + t('tv.bits', {bits}) : 'YCbCr 4:2:2, ' + t('tv.bits', {bits: 12});
  }
  if (kind === 'driver')
    return t('signal.depth.driver');
  if (!bits)
    return '';
  if (kind === 'upto')
    return t('signal.depth.upto', {bits});
  const value = t('tv.bits', {bits});
  return kind === 'reported' ? [value, t('signal.driver.says')].join(', ') : value;
}

/** Only a settled Dolby Vision summary identifies the current transport. */
export function outputLabel(out) {
  const format = Object.keys(FORMATS).includes(out.signal) ? FORMATS[out.signal] : '';
  const variant = out.signal === 'dv' && out.state === 'ready' ? dvMode(out.transport, out.vsif) : '';
  const depth = outputDepth(out.depth, out.depthkind, out.signal, variant, out.carries);
  return {format, label: DV_MODES[variant] || format, depth};
}

// The file badge and the output format tell us neither how the picture was processed nor what the display received.
function story() {
  const say = el('p', {class: 'say'}), path = el('div', {class: 'path'}), facts = el('dl', {class: 'facts num', id: 'facts'});
  let open = false, shown = '';
  const toggle = button({name: '', class: 'link', 'aria-controls': 'facts', run: () => {
    if (node.hidden || !state.out?.signal)
      return;
    open = !open;
    shown = '';
    update();
  }});
  const node = el('section', {class: 'story'}, el('h2', {text: t('signal')}), say, path, toggle, facts);
  const stop = (small, big, more) => el('div', {class: 'stop'}, el('i'),
    el('div', {}, el('small', {text: small}), el('b', {text: big}), more && el('p', {text: more})));
  function fold() {
    toggle.lastChild.textContent = open ? t('tv.less') : t('tv.more');
    set(toggle, {'aria-expanded': String(open)});
    facts.hidden = !open;
  }
  function update() {
    const out = state.out || {};
    hide(node, !out.signal);
    if (!out.signal) {
      if (shown) {
        shown = '';
        open = false;
        set(say, {text: '', dir: null});
        path.replaceChildren();
        facts.replaceChildren();
        fold();
      }
      return;
    }
    const key = JSON.stringify([out, state.now?.kind]);
    if (shown === key)
      return;
    shown = key;
    const video = out.video || '', source = video.split(',')[0], mode = written(out.mode);
    const {format: output, label, depth} = outputLabel(out);
    const both = output && source !== output && Object.values(FORMATS).includes(source);
    const details = [out.size?.replace('x', ' × '), out.audio].filter(Boolean).join(', ');
    const sound = out.path === 'bitstream' ? t('tv.sound.whole')
      : out.path !== 'pcm' ? '' : out.format === 'binaural' ? 'PCM 2.0 (HRTF)' : t('tv.sound.decoded');
    set(say, {dir: output ? 'ltr' : null, text: both ? [source, output].join(' → ') : output || t('f.sum.unknown_output')});
    const stops = [];
    if (video || details)
      stops.push(stop(t('signal.film'), video || details, video && details));
    if (output || sound)
      stops.push(stop(t('signal.hades'), label || sound, output && sound));
    if (mode)
      stops.push(stop(t('tv.mode'), mode));
    path.replaceChildren(...stops);
    fold();
    facts.replaceChildren(...[[t('tv.mode'), mode], [t('tv.depth'), depth],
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
  const says = guest && el('span'), ends = guest && el('p', {class: 'note'}, icon('info'), says);
  const mine = el('section', {}, ends, sound.node), pad = el('div', {class: 'pad two'}, mine, tv.node);
  const remote = !guest && button({name: t('now.choose'), icon: 'remote', class: 'btn on', run: () => shell.open('remote')});
  const why = el('p', {class: 'soft', role: 'status'}), none = el('div', {class: 'none pad'}, why, remote);
  const node = el('div', {class: 'now'}, hero, none, time, keys, pad);
  let extra = null, drawn = '', said = '';
  new ResizeObserver(() => entire(title)).observe(hero);
  document.fonts.ready.then(() => entire(title));
  if (!guest)
    import('./playing.js').then(m => {
      extra = m.extra(shell);
      mine.prepend(extra.tv);
      mine.append(extra.rows);
      update();
    }, () => { /* (what is here works without it, and the page asks for it again when it is opened again) */ });
  const tick = () => {
    if (!plays() || opening())
      return;
    bar.update();
    set(at, {text: long() ? since(bar.at()) : ''});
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
      more.replaceChildren(...words.flatMap((word, i) => [i ? ', ' : '', word === part && can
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
    hide(time, !on || !long());
    hide(keys, !on);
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
