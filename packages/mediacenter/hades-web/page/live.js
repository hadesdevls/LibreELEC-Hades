// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What the analyser of the player sees, as it goes (CLive, in WebPicture.cpp): its numbers, its graphs and the small
// picture, of one moment and in one answer. There is one request at a time for all that is looked at, also in a window of
// its own: the player answers as soon as it has something newer, and the next one goes out once that is drawn. So a phone, a
// line or a PC that is slow has fewer of them, and never a late one.
import {currentFilm, state, live, watch} from './link.js';

const SIZES = [3, 0, 1, 2], WIDTHS = [240, 480, 960, 1440]; // of the picture, as they are asked for (LiveAsk) and how wide they are
const REST_MS = 200; // with nobody looking
const WAY_MS = 80; // a picture that takes longer on its way, and to be read, is too large: an order would wait behind it
const TRY_MS = 4000, TRY_MOST_MS = 60000; // before a larger one is tried again: each time that it was too large, twice as long
const LARGER = 2.5; // what the next size takes, for the one before

/** Whether some of it is in sight, or nearly, in the window that it is in */
export const inSight = node => {
  const at = node.getBoundingClientRect(), win = node.ownerDocument.defaultView;
  return !!win && at.width > 0 && at.bottom > -60 && at.top < win.innerHeight + 60;
};
/** The size of the picture that is enough for so many pixels, in the order of WIDTHS */
export const sizeFor = wide => {
  const enough = WIDTHS.findIndex((w, i) => i && wide <= w * 1.15);
  return enough < 0 ? WIDTHS.length - 1 : enough;
};

/** A picture that several may have, let go of as soon as none has it: it is not of the memory that is cleaned by itself */
class Shared {
  #users = 1;
  constructor(image) {
    this.image = image;
  }
  keep() {
    ++this.#users;
    return this;
  }
  drop() {
    if (!--this.#users)
      this.image.close();
  }
}

/**
 * Those that look: {node, wants(): null, nobody sees it now, or {graphs, size: of the picture (0: none), before, limits,
 * still: once, as large as it can be, anew: it has nothing yet}; take(told): the answer; none(): there is no picture to look at}
 */
const eyes = new Set();
let turn = 0, asked = 0, has = 0, waits = false, soon = 0;
/** The same title can start again. Older players did not identify an open. */
const opening = () => {
  const id = currentFilm();
  return !id || state.now.playback ? id : JSON.stringify([id, state.now.d]);
};

let film = opening();
export const measuredFilm = () => film;
watch(() => {
  const next = opening();
  if (next === film)
    return;
  film = next;
  has = 0;
  for (const eye of eyes)
    eye.none();
});

/** How large a picture this phone, and its line, are good for: found out as they come */
const fit = {size: 1, way: 0, count: 0, next: 0, rest: TRY_MS, since: 0};

export function look(eye) {
  eyes.add(eye);
  again();
}
/** Something else is looked at: it is asked for now, not once what was asked for before has come */
export function again() {
  soon ||= setTimeout(() => {
    soon = 0;
    const want = wanted();
    if (!waits || want && (want.still || want.anew || want.key & ~asked))
      run(++turn, waits);
  }, 0);
}

function wanted() {
  const all = {graphs: 0, size: 0, before: false, limits: false, still: false, anew: false, node: null};
  for (const eye of eyes) {
    const there = eye.node.isConnected && eye.node.ownerDocument.defaultView !== null;
    if (eye.there && !there) {
      eyes.delete(eye);
      continue;
    }
    eye.there = there;
    const one = there && !eye.node.ownerDocument.hidden ? eye.wants() : null;
    if (!one)
      continue;
    all.node ||= eye.node;
    all.graphs |= one.graphs;
    all.size = Math.max(all.size, one.size);
    for (const name of ['before', 'limits', 'still', 'anew'])
      all[name] ||= one[name];
  }
  if (!all.node)
    return null;
  // (the light of the last pictures too: who begins to look at it has all of them, and then those that come)
  all.key = all.graphs | (all.size ? 32 : 0) | (all.limits ? 64 : 0) | (all.before ? 128 : 0);
  return all;
}

const wait = ms => new Promise(done => setTimeout(done, ms));
async function run(mine, atOnce = false) {
  waits = false;
  while (mine === turn && eyes.size) {
    const want = state.phase === 'in' && !state.lost ? wanted() : null;
    if (want && state.now?.s === 'none') {
      has = 0;
      for (const eye of eyes)
        eye.none();
    }
    if (!want || state.now?.s === 'none') {
      await wait(REST_MS);
      continue;
    }
    if (want.still || want.anew || want.key & ~asked)
      has = 0; // (more than what it has of that one: all of it again)
    asked = want.key;
    // (one that stays may be as large as it is shown)
    const still = want.still || state.now?.s === 'pause', size = still ? want.size : Math.min(want.size, fit.size);
    waits = true;
    const opened = film;
    const from = performance.now(), came = await live(want.graphs + SIZES[want.size ? size : 0] * 32 + (want.before ? 128 : 0) +
      (want.size ? 256 : 0) + (want.limits ? 512 : 0) + has * 1024, atOnce);
    if (mine !== turn)
      return;
    waits = atOnce = false;
    if (!(came instanceof Uint8Array)) {
      // (nothing newer: it was held for as long as the player holds one. What answers sooner is not the analyser)
      if (came !== 'nothing' || performance.now() - from < REST_MS)
        await wait(REST_MS);
      continue;
    }
    const told = await read(came).catch(() => null);
    if (mine !== turn || !told) {
      told?.drop();
      if (mine !== turn)
        return;
      await wait(REST_MS);
      continue;
    }
    const way = performance.now() - from - (told.held || 0);
    await frame(want.node.ownerDocument.defaultView, () => {
      // An open can change while waiting for the reply, decoding its picture or waiting to paint.
      if (mine !== turn || opened !== film || state.lost || state.phase !== 'in')
        return;
      if (told.state)
        has = told.g;
      for (const eye of eyes)
        eye.take(told);
    });
    told.drop();
    if (told.image && !still && mine === turn)
      await suits(way, want.size);
  }
}

/** What there is in an answer: what is said, with its bytes under their names, and its pictures ready to be drawn */
async function read(came) {
  const at = new DataView(came.buffer, came.byteOffset, came.length), size = at.getUint32(0, true);
  const told = JSON.parse(new TextDecoder().decode(came.subarray(4, 4 + size))), parts = {};
  let from = 4 + size;
  for (const [name, count] of told.with)
    parts[name] = came.subarray(from, from += count);
  if (from !== came.length)
    throw new Error('cut short');
  for (const name of ['hist', 'histin', 'wave', 'rgb', 'chart'])
    if (parts[name])
      told[name] = parts[name];
  if (parts.last)
    told.last.f = parts.last;
  else
    delete told.last;
  if (parts.cells)
    told.cells = {rows: told.rows, of: parts.cells};
  const [image, was] = await Promise.all([parts.look, parts.was].map(async one => one
    ? new Shared(await createImageBitmap(new Blob([one], {type: 'image/jpeg'}))) : null));
  return Object.assign(told, {image, was, drop() {
    image?.drop();
    was?.drop();
  }});
}

/** Drawn with the next frame of the window that it is in; a window that somebody closed, or hid, has none */
const frame = (win, draw) => new Promise(done => {
  let over = false;
  const go = () => {
    if (over)
      return;
    over = true;
    clearTimeout(end);
    try {
      draw();
    } finally {
      done();
    }
  };
  const end = setTimeout(go, 250);
  win?.requestAnimationFrame(go);
});

/** After a picture that took so long to come and to be read: a smaller one, or a larger one, from the next */
async function suits(way, most) {
  const now = performance.now();
  fit.way = fit.count++ ? fit.way * .6 + way * .4 : way;
  const change = by => {
    fit.size += by;
    Object.assign(fit, {way: 0, count: 0, since: now});
  };
  if (fit.way > WAY_MS && fit.count > 1) {
    if (!fit.size)
      return wait(fit.way); // (the least there is: half of the time is for the rest)
    fit.next = now + fit.rest;
    fit.rest = Math.min(fit.rest * 2, TRY_MOST_MS);
    change(-1);
  } else if (fit.size < most && fit.count > 4 && fit.way * LARGER < WAY_MS && now > fit.next)
    change(1);
  else if (now - fit.since > TRY_MOST_MS)
    fit.rest = TRY_MS;
}
