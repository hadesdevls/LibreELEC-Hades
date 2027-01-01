// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The room of the speakers in the page: in three dimensions, as on the TV (room3d.js), turned with a finger or with the
// arrows; or flat and from above (roomplan.js), where this browser cannot draw it or somebody asked for less movement. It is
// drawn while it is in sight and something in it moves, thirty times a second at most, and keeps nothing of the GPU otherwise.
//
// In the picture there are only the short names, each beside its speaker and never over anything (written(), in room3d.js);
// what each one has set is said outside of it, by whoever shows the room.
import {el, set, fill, hide, button, buzz} from './dom.js';
import {clamp, num, INK} from './kit.js';
import {state, pull} from './link.js';
import {inSight} from './live.js';
import {roomplan} from './roomplan.js';
import {room3d, speaker as stand, written, shape, outline, between, solids, camera, columns, across, fromWhere, glowOf, worn,
  nearer, shareOf, aside, PAST, KEPT, LISTENER, RIM, KINDS} from './room3d.js';
import {t} from './text.js';

/** Where each one is from above, to the right and to the back, from -1 to 1; its short name; what it looks like; and the
 *  part of the room that it is in. In the order that somebody reads them. As the TV has them (HadesSoundPlan.h of Kodi) */
export const PLACES = {
  FL: [-.64, -.84, 'L', 'front', 'front'], FLOC: [-.32, -.9, 'LC', 'beside', 'front'], FC: [0, -.92, 'C', 'centre', 'front'],
  FROC: [.32, -.9, 'RC', 'beside', 'front'], FR: [.64, -.84, 'R', 'front', 'front'],
  WL: [-.9, -.46, 'WL', 'around', 'front'], WR: [.9, -.46, 'WR', 'around', 'front'],
  BFL: [-.7, -.5, 'BFL', 'low', 'front'], BFC: [0, -.7, 'BFC', 'low', 'front'], BFR: [.7, -.5, 'BFR', 'low', 'front'],
  LFE: [-.32, -.54, 'SUB', 'bass', 'bass'], LFE2: [.32, -.54, 'SUB2', 'bass', 'bass'],
  SL: [-.88, .52, 'SL', 'around', 'sides'], SR: [.88, .52, 'SR', 'around', 'sides'],
  SDL: [-.7, .44, 'SDL', 'around', 'sides'], SDR: [.7, .44, 'SDR', 'around', 'sides'],
  BL: [-.56, .88, 'BL', 'around', 'back'], BC: [0, .92, 'BC', 'around', 'back'], BR: [.56, .88, 'BR', 'around', 'back'],
  TFL: [-.46, -.22, 'TFL', 'above', 'above'], TFC: [0, -.46, 'TFC', 'above', 'above'], TFR: [.46, -.22, 'TFR', 'above', 'above'],
  TSL: [-.46, .15, 'TSL', 'above', 'above'], TC: [0, -.16, 'TC', 'above', 'above'], TSR: [.46, .15, 'TSR', 'above', 'above'],
  TBL: [-.46, .52, 'TBL', 'above', 'above'], TBC: [0, .55, 'TBC', 'above', 'above'], TBR: [.46, .52, 'TBR', 'above', 'above']};
const EARS = .12; // where somebody listens, to the back
/** Those of a room: {n, x, y, short, kind, zone}. One that has no place that anybody knows has no kind */
export function spots(names) {
  // (the only pair behind the front ones goes where 5.1 has it, whichever of its two names it has; and with two, one is at the sides)
  const four = names.includes('SL') && names.includes('BL'), other = {BL: 'SL', BR: 'SR'};
  return names.map(n => {
    const place = PLACES[!four && other[n] || n];
    if (!place)
      return {n, short: n, zone: 'other'};
    const [x, y, short, kind, zone] = place, side = four && (n === 'SL' || n === 'SR');
    return {n, x: side ? Math.sign(x) * .95 : x, y: side ? EARS : y, short, kind, zone};
  });
}
const ORDER = Object.keys(PLACES), rank = n => PLACES[n] ? ORDER.indexOf(n) : ORDER.length;
/** ... in the order that somebody reads them */
export const inOrder = names => [...names].sort((a, b) => rank(a) - rank(b));

const YAW = -.12, PITCH = .86, FIRST_YAW = -.56, ABOVE = 1.52, LOWEST = .2; // as on the TV (GUIHadesRoomControl)
const MARGIN = 1, FILM_MS = 480, PATIENCE_MS = 3000, FILM = [64, 36];
const FRAME_MS = 1000 / 30, LATE = .14; // s: behind what came last, so that there is always a next one
const REST_MS = 4000; // out of sight for so long, it lets go of the GPU
const MOST = 1.3e6; // pixels: what a phone has in the hand is not seen better with more
const NEAR = 34; // pixels: as far as a finger may be from what it means
const LONG_MS = 400; // a turn that takes so long goes somewhere by itself
const NEW_MS = 110; // a name that goes to the other side of its speaker goes out for so long, and is not seen on its way
const HAND = 9; // pixels, from the speaker that a finger can take to the marks that say so
const SEAT = .37; // of the picture's halves of the room, for a metre around who listens

const calm = matchMedia('(prefers-reduced-motion: reduce)');
let source = null;
const shading = () => source ||= fetch('/room.glsl').then(answer => answer.ok ? answer.text() : Promise.reject(new Error(answer.status)))
  .catch(() => (source = null, ''));

/** From one value to another, at once at first and slower as it arrives */
class Way {
  constructor(at) {
    [this.from, this.to, this.since, this.takes] = [at, at, 0, 0];
  }
  at(now) {
    const left = this.takes ? 1 - clamp((now - this.since) / this.takes, 0, 1) : 0;
    return this.to + (this.from - this.to) * left ** 3;
  }
  go(to, now, takes) {
    [this.from, this.to, this.since, this.takes] = [this.at(now), to, now, takes];
  }
  moves = now => this.takes > 0 && now < this.since + this.takes + FRAME_MS;
}

/**
 * pick(name): somebody chose one, or null: none. move(name, metres, goes): somebody takes the one that is chosen nearer or
 * farther; goes: it is the same finger as before. snap(metres): the ones that can be. above: it is seen from above, with a
 * light of its own while nothing sounds. corner: whether the button to see it from above is in its corner (or whoever shows
 * the room has it somewhere else: top). film: its screen has what plays; still(): it stays as it is
 */
export function roomView({pick = () => {}, move = null, snap = m => m, above = false, corner = true, film = false, still = () => false}) {
  const seats = el('div', {class: 'seats', role: 'group', 'aria-label': t('speakers')});
  const lines1 = el('div', {class: 'lines', 'aria-hidden': 'true'}), spots2 = el('div', {class: 'marks', 'aria-hidden': 'true'});
  const turns = el('div', {class: 'turns', role: 'slider', tabindex: 0, 'aria-label': t('heard.turn'), 'aria-valuemin': -180, 'aria-valuemax': 180});
  const grip = el('div', {class: 'grip', 'aria-hidden': 'true', hidden: true}, el('i'), el('i'));
  const top = button({name: t('heard.top'), icon: 'above', bare: true, class: 'round top', 'aria-pressed': 'false', run: () =>
    pitch.to < 1.3 ? turn(0, ABOVE, 700) : turn(YAW, PITCH, 700)});
  const node = el('div', {class: 'hall', dir: 'ltr'}, turns, spots2, lines1, seats, grip, corner && top);
  const yaw = new Way(above ? 0 : FIRST_YAW), pitch = new Way(above ? ABOVE : PITCH), near = new Way(1);
  const lamp = new Way(above ? 1 : 0), glow = [[0, 0, 0], [0, 0, 0], [0, 0, 0]];
  let list = [], spots1 = [], standing = [], marks = [], chosen = null, size = [0, 0], told1 = [], ends1 = {};
  let canvas = null, room = null, plain = false, opening = false, broken = false, anew = true, dirty = true, drawn = null, view = null;
  let past = [], skew = null, heldAt = null, sounds = null, risen = false, light1 = '';
  let moved1 = false, turning = false, frame = 0, last = -1e9, due = 0, idle = 0, fine = 1, slow = 0, seen = -1e9, shown = 0;
  // (how far each one is drawn, for where it would be; the size of each name; and on which side of its speaker it is seen)
  const reach = new Map(), lengths = new Map(), sides = new Map();

  const win = () => node.ownerDocument.defaultView || window, clock = () => performance.now();
  const flat = () => broken || calm.matches;
  const goOn = () => {
    frame ||= win().requestAnimationFrame(tick);
  };
  const wake = () => {
    dirty = true;
    goOn();
  };
  function turn(to, high, takes) {
    const now = clock(), whole = 2 * Math.PI;
    yaw.go(yaw.at(now) + ((to - yaw.at(now) + Math.PI) % whole + whole) % whole - Math.PI, now, takes);
    pitch.go(clamp(high, LOWEST, ABOVE), now, takes);
    const at = Math.round(((yaw.to * 180 / Math.PI + 180) % 360 + 360) % 360 - 180);
    set(turns, {'aria-valuenow': at, 'aria-valuetext': t(pitch.to > 1.3 ? 'heard.turn.top' : 'heard.turn.at', {n: num(at)})});
    set(top, {'aria-pressed': String(pitch.to > 1.3), class: pitch.to > 1.3 ? 'round top on' : 'round top'});
    if (risen !== pitch.to > 1.3) {
      risen = pitch.to > 1.3;
      set(node, {'data-from': risen ? 'above' : null});
    }
    wake();
  }

  // ---- where each one is
  const most = () => Math.max(...list.map(s => s.metres || 0), 0);
  /** 1: where it is on the plan, the one that is farthest; the others, as much nearer as they are */
  const share = (s, of) => s.metres && of ? Math.min(s.metres / of, 1) : 1;
  let farthest = 0;
  function place(now, takes = 0) {
    // (one that a finger takes farther than all of them stays by the wall, and the rest come in)
    farthest = drag ? Math.max(drag.farthest, most()) : most();
    spots1 = spots(list.map(s => s.n));
    list.forEach((s, i) => {
      const to = share(s, farthest), one = reach.get(s.n);
      if (!one)
        reach.set(s.n, new Way(to));
      else if (one.to !== to)
        one.go(to, now, takes);
      Object.assign(spots1[i], {i, known: s.known || 0});
    });
    anew = true;
    wake();
  }
  /** What stands in the room, each one as far as it is now */
  function stands(now) {
    const own = spots1.filter(s => s.kind), all = own.map((s, i) => stand(s, i, move ? nearer(s, reach.get(s.n)?.at(now) ?? 1) : undefined));
    const at = move && all.some((s, i) => reach.get(own[i].n)?.at(now) !== 1) ? aside(all) : null;
    return own.map((s, i) => ({...at ? stand(s, i, at[i]) : all[i], n: s.n, known: s.known, short: s.short, spot: s}));
  }

  // ---- its life in the GPU
  async function open() {
    if (opening || room)
      return;
    opening = true;
    const next = el('canvas', {'aria-hidden': 'true'}), text = flat() ? null : await shading();
    let made = null;
    try {
      made = flat() ? roomplan(next) : text && await room3d(next, text);
    } catch (error) {
      set(node, {'data-why': error.message.slice(0, 200)});
    }
    opening = false;
    if (!made)
      broken = !!text || broken; // (a file that did not come is asked for again)
    else if (!node.isConnected || !inSight(node) || made.gl && flat())
      made.end(); // (meanwhile it went out of sight, or somebody asked for less movement: look() makes the other)
    else {
      canvas = next;
      room = made;
      plain = !made.gl;
      canvas.addEventListener('webglcontextlost', () => room === made && close());
      turns.append(canvas);
      [anew, drawn] = [true, null];
      shown = clock();
      if (plain)
        [yaw, pitch].forEach((one, i) => Object.assign(one, new Way([0, ABOVE][i])));
      else if (!yaw.takes)
        above ? turn(0, ABOVE, 0) : turn(YAW, PITCH, 1600);
    }
    paint();
    wake();
  }
  function close() {
    const was = room;
    room = null;
    canvas?.remove();
    canvas = null;
    was?.end();
    paint();
  }

  // ---- the picture of what plays, for its screen
  const plate = (w, h) => el('canvas', {width: w, height: h}).getContext('2d', {willReadFrequently: true});
  let screens = null, screenAt = 0, screenHas = 0, screenMoves = false, lit = 0, looked = 0, asks = false, asked = -1e9;
  /** From what it has to what is drawn now */
  function towards(draws) {
    screens.before.drawImage(screens.between.canvas, 0, 0);
    screens.now.fillRect(0, 0, ...FILM);
    draws?.(screens.now);
    [screenAt, screenMoves] = [clock(), true];
    set(node, {'data-screen': draws ? 'on' : null});
    wake();
  }
  async function screen(now) {
    if (!film || still())
      return;
    // (where the PC is short of time there are no more pictures, and the last one is not what plays: the screen goes out)
    // (its time goes on only while the film does, and somebody sees it)
    if (state.now?.s !== 'play' || now - looked > 1000)
      lit &&= now;
    else if (lit && now - lit > PATIENCE_MS) {
      lit = 0;
      towards(null);
    }
    looked = now;
    if (asks || now - asked < FILM_MS)
      return;
    asks = true;
    asked = now;
    const came = await pull('heardscreen', screenHas, () => node.isConnected);
    try {
      const number = came instanceof Uint8Array && came.length > 4 ? new DataView(came.buffer, came.byteOffset).getUint32(0, true) : screenHas;
      if (number !== screenHas) {
        const image = await createImageBitmap(new Blob([came.slice(4)], {type: 'image/jpeg'})), [w, h] = FILM;
        screens ||= {before: plate(w, h), now: plate(w, h), between: plate(w, h)};
        const by = Math.min(w / image.width, h / image.height);
        towards(to => to.drawImage(image, (w - image.width * by) / 2, (h - image.height * by) / 2, image.width * by, image.height * by));
        image.close();
        screenHas = number;
        lit = clock();
      }
    } catch { /* (the next one) */ }
    asks = false;
  }
  function screenGoes(now) {
    if (!screenMoves)
      return;
    const part = clamp((now - screenAt) / FILM_MS, 0, 1), {before, now: to, between} = screens;
    between.globalAlpha = 1;
    between.drawImage(before.canvas, 0, 0);
    between.globalAlpha = part;
    between.drawImage(to.canvas, 0, 0);
    room.film(between.canvas);
    glow.splice(0, 3, ...glowOf(between.getImageData(0, 0, ...FILM).data, ...FILM));
    screenMoves = part < 1;
    dirty = true;
  }

  // ---- each time that there is something new to see
  const time = now => heldAt ?? (sounds ? now / 1000 : now / 1000 + (skew ?? 0) - LATE);
  function tick() {
    const now = clock();
    frame = 0;
    if (now - seen > 700)
      return; // (look() wakes it)
    if (now < due - 4)
      return goOn();
    if (sounds)
      hear({at: now / 1000, level: {[sounds]: -15 + 4 * Math.sin(now / 130)}});
    const levels = columns(past, time(now), spots1.map(s => s.known || !s.kind ? -1 : s.i));
    const heard = !drawn || levels.some((v, i) => v !== drawn[i]);
    const goes = [yaw, pitch, near, lamp, ...reach.values()].some(w => w.moves(now));
    if (heard || goes || dirty || screenMoves || now - shown < 400) {
      // (a GPU, or a browser, that is late has fewer points to draw, and the same room)
      slow = room && now - last < 400 && now - last > 60 ? slow + 1 : Math.max(0, slow - .5);
      if (slow > 8) {
        fine = Math.max(.5, fine * .8);
        slow = 0;
      }
      // (thirty a second at most, whatever this screen does)
      due = Math.max(due + FRAME_MS, now);
      last = idle = now;
      dirty = false;
      if (room)
        draw(now, levels, goes);
      light(levels);
      drawn = levels;
    }
    if (now - idle < 900 || sounds)
      goOn();
  }
  function draw(now, levels, goes) {
    const [w, h] = size;
    if (!w || !h)
      return;
    const by = Math.min(win().devicePixelRatio || 1, 2.5, Math.sqrt(MOST / (w * h))) * fine, wide = Math.round(w * by), high = Math.round(h * by);
    if (canvas.width !== wide || canvas.height !== high)
      Object.assign(canvas, {width: wide, height: high});
    if (anew || [...reach.values()].some(one => one.moves(now))) {
      standing = stands(now);
      room.furnish(standing, standing.map(s => s.known));
      anew = false;
      goes = true;
    }
    screenGoes(now);
    view = camera(yaw.at(now), pitch.at(now), w / h, MARGIN);
    const own = spots1.filter(s => s.kind), level = own.map(s => s.known ? -120 : levels[s.i * PAST] ? levels[s.i * PAST] / 255 * 60 - 60 : -120);
    // (a row for each one that stands there: one with no place has none)
    const rows = own.length === spots1.length ? levels : new Uint8Array(levels.length);
    if (rows !== levels)
      own.forEach((s, i) => rows.set(levels.subarray(s.i * PAST, (s.i + 1) * PAST), i * PAST));
    // (its own light goes down while something sounds, so that this is what is seen)
    const dims = above && level.some(v => v > -50) ? .35 : above ? 1 : 0;
    if (lamp.to !== dims)
      lamp.go(dims, now, 700);
    room.draw({heard: rows, glow, view, chosen: standing.findIndex(s => s.n === chosen), near: near.at(now), from: fromWhere(standing, level),
      fade: calm.matches ? 1 : clamp((now - shown) / 350, 0, 1), worn: worn(light1 = INK.light), lamp: lamp.at(now)});
    // (while something moves a name stays where it is if it can, and once it is still each one goes to its best place)
    if (goes || moved1 || turning || !names.done)
      names(goes);
    moved1 = goes;
    dirty ||= goes;
  }
  /** Each name beside its speaker, where there is nothing else (written()) */
  function names(moves) {
    const wide = standing.map(s => {
      if (!lengths.has(s.n)) {
        const one = seat(s.n);
        if (one?.offsetWidth)
          lengths.set(s.n, [one.offsetWidth, one.offsetHeight]);
      }
      return lengths.get(s.n) || [24, 11];
    });
    names.done = lengths.size >= standing.length;
    turning = false;
    const now = clock(), first = standing.findIndex(s => s.n === chosen), also = [], lines = [], seen = p => view.seen(p).map((v, k) => v * size[k]);
    if (corner && !plain)
      also.push(shape([[size[0] - 58, 10], [size[0] - 10, 10], [size[0] - 58, 58], [size[0] - 10, 58]]));
    standing.forEach(s => s.body = seen(s.at));
    hold(first < 0 ? null : standing[first], also);
    if (first >= 0) {
      // (the way to the one that is chosen)
      const by = [0, 1].map(k => standing[first].at[k] - LISTENER[k]), long = Math.hypot(...by);
      const on = v => seen([0, 1].map(k => LISTENER[k] + by[k] / long * v).concat(0));
      const [a, b] = [on(RIM), on(Math.max(long - .20, RIM + .01))];
      lines.push(shape([a, b, [a[0] + 1, a[1] + 1], [b[0] + 1, b[1] + 1]]));
    }
    // (a turn that goes somewhere by itself: what is written there already goes to where it will be)
    const known = moves && told1.length === standing.length, all = {speakers: standing, size, sizes: wide, first, also};
    const ends = known && yaw.moves(now) && yaw.takes >= LONG_MS && [yaw.to, pitch.to, ...size, first].join();
    if (ends && ends !== ends1.of)
      ends1 = {of: ends, all: written({...all, view: camera(yaw.to, pitch.to, size[0] / size[1], MARGIN), pitch: pitch.to})};
    told1 = written({...all, view, pitch: pitch.at(now), before: known ? told1 : [], then: ends ? ends1.all : [], lines});
    standing.forEach((s, i) => {
      const to = told1[i], was = sides.get(s.n), one = seat(s.n);
      let is = was;
      if (!was || was.id === to?.id)
        is = here(to, s);
      else if (was && !was.since)
        is = {...was, since: now};
      else if (was && now - was.since > (calm.matches ? 0 : NEW_MS))
        is = here(to, s);
      sides.set(s.n, is);
      if (is?.since)
        turning = dirty = true; // (it is out, and comes in on its other side)
      s.name = is && !is.since ? [0, 1].map(k => s.body[k] + is.off[k]) : null;
      set(one, {'data-out': !s.name});
      goesTo(one, is ? [0, 1].map(k => s.body[k] + is.off[k]) : s.body);
      // (one that is not right beside its speaker has a line to it)
      led(lines1.children[i], is?.far && s.name ? is.off : null, s);
    });
    [...spots2.children].forEach((one, i) => goesTo(one, seen([LISTENER[0] + marks[i].x * SEAT, LISTENER[1] + marks[i].y * SEAT, .16])));
  }
  const here = (to, s) => to && {id: to.id, far: to.far, off: [0, 1].map(k => to.at[k] - s.body[k]), since: 0};
  /** The line from a name to its speaker, from edge to edge */
  function led(line, off, s) {
    set(line, {hidden: !off});
    if (!off)
      return;
    const long = Math.hypot(...off), way = off.map(v => v / long), [w, h] = lengths.get(s.n) || [24, 11];
    const own = Math.min(w / 2 / Math.max(Math.abs(way[0]), 1e-3), h / 2 / Math.max(Math.abs(way[1]), 1e-3)) + 2, its = 7;
    goesTo(line, s.name);
    line.style.setProperty('--long', `${Math.max(long - own - its, 0).toFixed(1)}px`);
    line.style.setProperty('--turn', `${Math.atan2(-way[1], -way[0]).toFixed(3)}rad`);
    line.style.setProperty('--from', `${own.toFixed(1)}px`);
  }
  /** Its middle there: moved by the compositor, and nothing is laid out again */
  const goesTo = (one, [x, y]) => ['--x', '--y'].forEach((name, k) => one?.style.setProperty(name, `${[x, y][k].toFixed(1)}px`));
  const seat = n => seats.querySelector(`[data-n="${CSS.escape(n)}"]`);
  const light = levels => spots1.forEach(s => seat(s.n)?.style.setProperty('--l', (levels[s.i * PAST] / 255).toFixed(3)));

  function paint() {
    set(node, {'data-as': !room ? null : plain ? 'plan' : 'room', 'data-of': list.length > 12 ? 'many' : null});
    hide(top, !room || plain);
    const turned = room && !plain;
    set(turns, {tabindex: turned ? 0 : null, role: turned ? 'slider' : null, 'aria-hidden': turned ? null : 'true'});
    if (fill(seats, spots1.map(s => [s.n, s.short, s.kind]), () => spots1.filter(s => s.kind).map(s =>
      el('button', {type: 'button', class: s.kind === 'above' ? 'seat up' : 'seat', 'data-n': s.n, 'data-out': true, text: s.short,
        on: {click: () => choose(s.n)}})))) {
      lines1.replaceChildren(...spots1.filter(s => s.kind).map(() => el('i', {hidden: true})));
      lengths.clear();
      sides.clear();
    }
    fill(spots2, marks.length, () => marks.map(() => el('i')));
    marks.forEach((m, i) => set(spots2.children[i], {class: m.is || null}));
    for (const s of spots1)
      set(seat(s.n) || el('i'), {'aria-label': list[s.i].name, 'aria-pressed': String(s.n === chosen), 'data-known': s.known || null,
        'data-speaks': s.n === sounds});
    names.done = false;
    wake();
  }
  /** What there is under a finger: its name and its body count the same */
  function under([x, y], within = NEAR) {
    let best = null, least = within;
    for (const s of standing)
      for (const [at, less] of [[s.name, 0], [s.body, 4]]) {
        const by = at ? Math.hypot(at[0] - x, at[1] - y) - less : 1e9;
        if (by < least)
          [best, least] = [s.n, by];
      }
    return best;
  }
  function choose(n) {
    buzz(8);
    pick(n);
  }

  // ---- a finger
  let drag = null;
  const at = e => {
    const r = node.getBoundingClientRect();
    return [e.clientX - r.left, e.clientY - r.top];
  };
  turns.addEventListener('pointerdown', e => {
    if (e.button)
      return;
    const from = at(e), [y0, p0] = [yaw.at(clock()), pitch.at(clock())];
    let moved = false;
    turns.setPointerCapture(e.pointerId);
    const goes = q => {
      const [x, y] = at(q);
      moved ||= Math.hypot(x - from[0], y - from[1]) > 6;
      if (moved && room && !plain)
        turn(y0 - (x - from[0]) / size[0] * 2.6, e.pointerType === 'mouse' ? p0 + (y - from[1]) / size[1] * 1.6 : pitch.to, 0);
    };
    const ends = q => {
      turns.removeEventListener('pointermove', goes);
      for (const end of ['pointerup', 'pointercancel'])
        turns.removeEventListener(end, ends);
      if (!moved && q.type === 'pointerup')
        choose(under(from));
    };
    turns.addEventListener('pointermove', goes);
    for (const end of ['pointerup', 'pointercancel'])
      turns.addEventListener(end, ends);
  });
  turns.addEventListener('pointermove', e => set(turns, {'data-over': !e.buttons && e.pointerType === 'mouse' && !!under(at(e))}));
  turns.addEventListener('keydown', e => {
    const by = {ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1], Home: [0, 0]}[e.key];
    if (!by || !room || plain)
      return;
    e.preventDefault();
    e.stopPropagation();
    if (e.key === 'Home')
      return above ? turn(0, ABOVE, 500) : turn(YAW, PITCH, 500);
    turn(yaw.to + by[0] * Math.PI / 12, pitch.to + by[1] * .24, 220);
  });

  /** What a finger takes nearer or farther: the one that is chosen, with a mark on each side of it, along its way */
  function hold(s, also) {
    const of = s && list.find(one => one.n === chosen);
    hide(grip, !move || !of?.metres);
    set(node, {'data-holds': !grip.hidden});
    if (grip.hidden)
      return;
    const by = [0, 1].map(k => s.at[k] - LISTENER[k]), long = Math.hypot(...by);
    const seen = view.seen([0, 1].map(k => s.at[k] + by[k] / long * .1).concat(s.at[2]));
    const way = seen.map((v, k) => v * size[k] - s.body[k]), one = Math.hypot(...way) || 1, turn = way.map(v => v / one);
    // (from side to side of what is seen of it and of what it stands on, along that way)
    const its = [[...s.at, s.round, ...s.half, s.made, s.yaw, s.down],
      ...s.stands ? [[s.at[0], s.at[1], .008, 0, .062, .062, .008, 0, s.yaw, 0]] : []];
    const own = its.flatMap(one => outline(view, size, one).corners).map(c => (c[0] - s.body[0]) * turn[0] + (c[1] - s.body[1]) * turn[1]);
    const out = Math.max(...own) + HAND, inside = HAND - Math.min(...own);
    goesTo(grip, s.body);
    grip.style.setProperty('--turn', `${Math.atan2(turn[1], turn[0]).toFixed(3)}rad`);
    grip.style.setProperty('--out', `${out.toFixed(1)}px`);
    grip.style.setProperty('--in', `${inside.toFixed(1)}px`);
    // (over the sofa there is none: one of the ceiling that is by it comes no nearer)
    const sofa = solids([]).filter(one => one[7] === KINDS.CLOTH).map(one => outline(view, size, one));
    [-inside, out].forEach((by, i) => {
      const [x, y] = [0, 1].map(k => s.body[k] + turn[k] * by), over = sofa.some(one => between(one, [x, y], [12, 12], 1) < 1);
      set(grip.children[i], {hidden: over});
      if (!over)
        also.push(shape([[x - 5, y - 5], [x + 5, y - 5], [x - 5, y + 5], [x + 5, y + 5]]));
    });
  }
  /** What of the room is under a finger, as far from who listens as it is on the line of that speaker */
  function along(point, s) {
    const on = view.under([point[0] / size[0], point[1] / size[1]], s.at[2]), by = [s.at[0] - LISTENER[0], s.at[1] - LISTENER[1]];
    return ((on[0] - LISTENER[0]) * by[0] + (on[1] - LISTENER[1]) * by[1]) / Math.hypot(...by);
  }
  grip.addEventListener('pointerdown', e => {
    const s = standing.find(one => one.n === chosen), of = list.find(one => one.n === chosen);
    if (e.button || !s || !of?.metres)
      return;
    e.preventDefault();
    grip.setPointerCapture(e.pointerId);
    const from = at(e), first = along(from, s), before = of.metres, each = most() * shareOf(s.spot);
    drag = {moved: false, goes: false, farthest: most()};
    const goes = q => {
      const to = at(q);
      drag.moved ||= Math.hypot(to[0] - from[0], to[1] - from[1]) > 5;
      const metres = drag.moved ? snap(Math.max(before + (along(to, s) - first) * each, 0)) : of.metres;
      if (metres === of.metres)
        return;
      of.metres = metres;
      set(node, {'data-moves': true});
      place(clock());
      paint();
      move(of.n, metres, drag.goes);
      drag.goes = true;
    };
    const ends = q => {
      grip.removeEventListener('pointermove', goes);
      for (const end of ['pointerup', 'pointercancel'])
        grip.removeEventListener(end, ends);
      const {moved} = drag;
      drag = null;
      set(node, {'data-moves': null});
      if (!moved && q.type === 'pointerup')
        return choose(of.n);
      place(clock(), 450);
      paint();
    };
    grip.addEventListener('pointermove', goes);
    for (const end of ['pointerup', 'pointercancel'])
      grip.addEventListener(end, ends);
  });

  // ---- what it is told
  /** A reading: at: when, in seconds of the player; level: {name: dB} */
  function hear({at: when, level}) {
    const now = clock() / 1000, one = {at: when, level: spots1.map(s => level[s.n] ?? -120)}, before = past.at(-1);
    if (before && (when < before.at || when - before.at > 3))
      [past, skew] = [[], null];
    else if (before?.at === when)
      return;
    skew = sounds ? 0 : Math.max((skew ?? -1e12) - .002, when - now);
    past.push(one);
    while (past.length > 2 && past[1].at < when - KEPT - .4)
      past.shift();
    // (it is drawn where that changes something)
    goOn();
  }

  new ResizeObserver(() => {
    size = [node.clientWidth, node.clientHeight];
    paint();
    wake();
  }).observe(node);
  // (the other way to draw it: look() opens it)
  calm.addEventListener('change', close);
  const look = () => {
    const now = clock(), sees = node.isConnected && !node.ownerDocument.hidden && inSight(node);
    if (sees) {
      seen = now;
      if (list.length)
        open();
      if (room) {
        const goes = heldAt === null && still();
        if (goes)
          heldAt = time(now);
        else if (heldAt !== null && !still())
          [heldAt, past] = [null, []];
        screen(now);
      }
      // (the look of the TV can change, and with the film it does)
      if (light1 !== INK.light)
        dirty = true;
      if (dirty || past.length || screenMoves)
        goOn();
    } else if (room && now - seen > REST_MS)
      close();
    // (one that is nowhere any more has nobody who looks: what it is told starts it again)
    looks = node.isConnected || room || now - told < REST_MS ? setTimeout(look, node.isConnected ? 120 : 400) : 0;
  };
  let looks = 0, told = 0, known1 = '';
  const lives = () => {
    told = clock();
    looks ||= setTimeout(look, 0);
  };
  lives();
  paint();
  return {node, top,
    /** list: {n, name, metres, known: 0 it is measured, 1 only the receiver knows, 2 it only says that it has it}; marks: places
     * around who listens: {x, y: in metres, to the right and to the front; is: how it is seen} */
    set({list: next, chosen: one = null, marks: more = []}) {
      lives();
      // (the same as before, as almost each time that its levels come)
      const all = JSON.stringify([next, one, more]);
      if (all === known1)
        return;
      known1 = drag ? '' : all;
      marks = more;
      const now = clock(), names1 = JSON.stringify(next.map(s => [s.n, s.known]));
      if (names1 !== JSON.stringify(list.map(s => [s.n, s.known])))
        [past, drawn] = [[], null];
      const moved = drag && list.find(s => s.n === chosen)?.metres;
      list = next.map(s => ({...s}));
      // (what a finger holds is where the finger has it)
      if (moved)
        list.find(s => s.n === chosen).metres = moved;
      if (chosen !== one) {
        if (one && !chosen)
          Object.assign(near, new Way(0)).go(1, now, 250);
        chosen = one;
        wake();
      }
      place(now, 450);
      paint();
    },
    hear(reading) {
      lives();
      hear(reading);
    },
    /** One that is heard by itself, in the test; or none */
    speaks(n) {
      if (n === sounds)
        return;
      sounds = n;
      [past, skew] = [[], null];
      paint();
      wake();
    },
    held: () => !!drag,
    /** What is drawn now, and from where: for whoever has to know what is in each place of it */
    seen: () => ({speakers: standing, view, size}),
    level: across};
}
