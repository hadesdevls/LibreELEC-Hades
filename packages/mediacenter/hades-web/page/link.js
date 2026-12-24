// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The phone in touch with the player: letting it in, staying there, coming back by itself, one order after another, and
// what is known of the TV (state). It draws nothing.
import {Channel, PIECE, Refused, Strange, join, random} from './channel.js';

const KIND = 'application/x-hades-box';
const STORE = 'hades-web';
const ANSWER_MS = 8000; // an answer that takes longer is not coming
const SILENT_MS = 25000; // the player says something every ten seconds
const LOST_MS = 1200; // (a short cut is not worth a word)
const HIDDEN_MS = 45000; // a page that nobody sees keeps nothing open
const WAITS = [0, 300, 1000, 2000, 4000];

/**
 * phase: 'start'; 'closed' nobody at the TV lets a phone in now, 'busy', 'asking', 'number' (digits), 'welcome', 'no';
 * 'in'; 'removed', 'ended', 'left': no longer; 'unknown', 'strange', 'other' (the page is open somewhere else).
 * The rest is what the player tells (CHadesWeb::Gather()), and lost: since when nothing is known of it.
 */
export const state = {phase: 'start', digits: '', lost: 0};
const watchers = new Set();
/** Tells fn what is new, until the function that this gives is called */
export const watch = fn => {
  watchers.add(fn);
  return () => watchers.delete(fn);
};
function change(more) {
  Object.assign(state, more);
  for (const fn of watchers)
    fn(state);
}
export const level = () => state.me?.level || 0;
/** This is the door of a phone that comes with a key made on another computer (hades-key-web.socket): nobody at the TV lets it in,
 *  and all that it has is what there is for a TV that shows nothing */
export const keyed = location.port === '8421';

// ------------------------------------------------------------------------------------------- what is kept on the phone

const pack = bytes => btoa(String.fromCharCode(...bytes));
const unpack = text => Uint8Array.from(atob(text), c => c.charCodeAt(0));
let kept = null; // {own: its key, kodi: the player's}
let trying = null; // the same, while it asks to be let in
try {
  const {own, kodi} = JSON.parse(localStorage.getItem(STORE)) || {};
  if (own && kodi)
    kept = {own: unpack(own), kodi: unpack(kodi)};
} catch { /* (a browser that keeps nothing: it asks each time) */ }
function keep(keys) {
  kept = keys;
  try {
    if (keys)
      localStorage.setItem(STORE, JSON.stringify({own: pack(keys.own), kodi: pack(keys.kodi)}));
    else
      localStorage.removeItem(STORE);
  } catch { /* the same */ }
}
export const isKnown = () => kept !== null;

// ------------------------------------------------------------------------------------------- the two requests

async function post(path, box, cut) {
  const answer = await fetch(path, {
    method: 'POST', body: box, headers: {'Content-Type': KIND}, signal: cut.signal,
    cache: 'no-store', credentials: 'omit', redirect: 'error',
  });
  if (!answer.ok)
    throw new Error(`status ${answer.status}`);
  return answer;
}

let line = null; // what ends the stream that is open
let heard = 0;
const way = {
  async call(box) {
    const cut = new AbortController(), late = setTimeout(() => cut.abort(), ANSWER_MS);
    try {
      return new Uint8Array(await (await post('/k', box, cut)).arrayBuffer());
    } finally {
      clearTimeout(late);
    }
  },
  async *listen(box) {
    const cut = line = new AbortController();
    let silent = 0;
    const alive = () => {
      heard = performance.now();
      clearTimeout(silent);
      silent = setTimeout(() => cut.abort(), SILENT_MS);
    };
    alive();
    try {
      const reader = (await post('/s', box, cut)).body.getReader();
      for (let got = new Uint8Array(0); ;) {
        const {done, value} = await reader.read();
        if (done)
          return;
        alive();
        got = join(got, value);
        if (got.length === 2 && got[0] === 31)
          throw new Refused(got[1]);
        while (got.length >= 4) {
          const size = new DataView(got.buffer, got.byteOffset).getUint32(0, true);
          if (got.length < 4 + size)
            break;
          yield got.slice(4, 4 + size);
          got = got.slice(4 + size);
        }
      }
    } finally {
      clearTimeout(silent);
      cut.abort();
    }
  },
};

// ------------------------------------------------------------------------------------------- staying in touch

let channel = null, turn = 0, tries = 0, wake = null, skew = 0;
const pause = ms => new Promise(done => {
  const timer = setTimeout(done, ms);
  wake = () => {
    clearTimeout(timer);
    done();
  };
});
/** Now, without the wait that there was going to be */
export const hurry = () => wake?.();

function told(news) {
  const {bye, clock, in: entered, asked, ...more} = news;
  if (clock !== undefined)
    skew = performance.now() - clock;
  if (trying && (entered !== undefined || more.me)) {
    keep(trying);
    trying = null;
    more.phase = keyed ? 'in' : 'welcome';
    // (what this phone may do is known already; the rest comes with the session that begins now: soon)
    more.me ||= {level: entered, soon: true};
    tries = -1;
  } else if (more.me && state.phase !== 'welcome')
    more.phase = 'in';
  if (bye) {
    // (said inside the channel: it is the player's word, not that of who is in between)
    if (bye === 'removed' || bye === 'ended' || bye === 'left')
      keep(null);
    more.phase = bye;
    ++turn;
  }
  change({...more, lost: 0});
}

function lose() {
  if (!state.lost && ['start', 'in', 'welcome'].includes(state.phase))
    change({lost: Date.now()});
}

/** Listens, and comes back when it is cut, until the player says that it is over or somebody else begins */
async function stay(mine) {
  let missing = 0;
  for (let first = channel.sid !== undefined; mine === turn; first = false) {
    const since = performance.now();
    try {
      if (!first) {
        const keys = trying || kept, next = new Channel(way, keys.own);
        await next.hello(keys.kodi);
        if (mine !== turn)
          return;
        channel = next;
      }
      for await (const news of channel.listen()) {
        clearTimeout(missing);
        missing = 0;
        if (mine !== turn)
          return;
        told(news);
      }
    } catch (error) {
      if (mine !== turn)
        return;
      if (error instanceof Refused && error.why === 'unknown')
        return instead ? instead() : change({phase: trying ? 'no' : 'unknown'});
      if (error instanceof Strange && !state.me)
        return change({phase: 'strange'});
    }
    if (mine !== turn)
      return;
    // (cut while it asked to be let in, it does not know what the TV said: saying hello tells)
    fail();
    missing ||= setTimeout(lose, LOST_MS);
    tries = performance.now() - since > 5000 ? 0 : Math.min(tries + 1, WAITS.length - 1);
    if (document.hidden)
      await new Promise(done => wake = done);
    else
      await pause(WAITS[tries]);
  }
}

let instead = null;
/** Comes in with the key that it has; otherwise: what is done where that one is not known any more */
export function enter(otherwise = null) {
  line?.abort();
  trying = null;
  instead = otherwise;
  channel = new Channel(way, kept.own);
  change({phase: state.me ? 'in' : 'start'});
  return stay(++turn);
}

/** Asks to be let in; secret: from the code on the TV, or null */
export async function ask(secret, name) {
  line?.abort();
  const mine = ++turn;
  trying = instead = null;
  const next = new Channel(way, kept?.own || random(32));
  change({phase: 'asking', digits: '', me: null});
  try {
    const digits = await next.meet(secret, name);
    if (mine !== turn)
      return;
    channel = next;
    // (with a key there is nobody at the TV to compare it with)
    if (!keyed)
      change({phase: 'number', digits});
  } catch (error) {
    if (mine !== turn)
      return;
    const why = error instanceof Refused ? error.why : error instanceof Strange ? 'strange' : 'silent';
    // (session: the TV closed its window while this went on)
    return change({phase: {closed: 'closed', session: 'closed', busy: 'busy', strange: 'strange'}[why] || 'silent'});
  }
  trying = {own: next.own, kodi: next.kodi};
  return stay(mine);
}
/** After the welcome */
export const begin = () => change({phase: 'in'});

let unseen = 0;
document.addEventListener('visibilitychange', () => {
  clearTimeout(unseen);
  if (document.hidden)
    unseen = setTimeout(() => line?.abort(), HIDDEN_MS);
  else {
    // A phone that slept does not know yet that its connection is gone
    if (performance.now() - heard > 12000)
      line?.abort();
    hurry();
  }
});
addEventListener('online', hurry);

// ------------------------------------------------------------------------------------------- orders

const queue = [], wanted = [];
let busy = false, ordered = false;
const MOST = 3; // presses that wait: more would go on after the finger stopped
const STEPS = {seekby: 86400, volumeby: 20}; // the most that the player takes at once

function fail() {
  for (const {done} of [...queue.splice(0), ...wanted.splice(0)])
    done('lost');
}

/**
 * Asks for an order: what came of it ('done', 'level', 'window', 'question', 'nothing', 'busy'), 'lost' with no
 * connection, 'late' if there were too many waiting, or the picture that it gave. What is only worth its last value
 * (a volume, a place, a text) takes the place of the one that waits.
 */
export function order(op, arg) {
  if (state.phase !== 'in' || state.lost) {
    hurry();
    return Promise.resolve('lost');
  }
  // (what waits for the same thing: of the orders with a name, the ones of that name)
  const waits = queue.find(o => o.op === op && (!Array.isArray(arg) || o.arg[0] === arg[0]));
  if (waits && (op.endsWith('to') || op === 'text')) {
    waits.arg = arg;
    return waits.result;
  }
  if (waits && op.endsWith('by')) {
    waits.arg = Math.max(-STEPS[op], Math.min(STEPS[op], waits.arg + arg));
    return waits.result;
  }
  if (queue.length >= MOST)
    return Promise.resolve('late');
  return add(queue, {op, arg});
}
/**
 * Asks for something to show: a list, a picture, what the meters say. It waits until no order of a finger does, however
 * many there are, and what is asked for twice comes once.
 */
export function pull(op, arg) {
  if (state.phase !== 'in' || state.lost)
    return Promise.resolve('lost');
  const key = JSON.stringify([op, arg]);
  return wanted.find(o => o.key === key)?.result || add(wanted, {op, arg, key});
}
let sending = Promise.resolve();
/** A file (Uint8Array) and the order that takes it, one after another: what came of it, as with order(); part(0 to 1) */
export function send(op, bytes, arg, part = () => {}) {
  const doing = async () => {
    if (state.phase !== 'in' || state.lost)
      return 'lost';
    for (let at = 0; at === 0 || at < bytes.length; at += PIECE) {
      const came = await add(wanted, {op: 'upload', arg: [at, bytes.slice(at, at + PIECE)]});
      if (came !== 'done')
        return came;
      part(Math.min(1, (at + PIECE) / bytes.length));
    }
    return add(wanted, {op, arg});
  };
  return sending = sending.then(doing, doing);
}
function add(list, one) {
  one.result = new Promise(done => one.done = done);
  list.push(one);
  next();
  return one.result;
}
async function next() {
  if (busy || !(queue.length || wanted.length))
    return;
  busy = true;
  ordered = queue.length > 0;
  const {op, arg, done} = (ordered ? queue : wanted).shift();
  try {
    done(await channel.order(op, arg));
  } catch {
    // Whatever it was, a new session settles it. It is not asked again: it may have been done
    done('lost');
    fail();
    line?.abort();
  }
  busy = ordered = false;
  next();
}
/** After a 'lost': whether the player is in touch again before this many ms */
export const inTouch = ms => new Promise(done => {
  const from = performance.now();
  const over = yes => {
    clearTimeout(end);
    off();
    done(yes);
  };
  const end = setTimeout(over, Math.max(0, ms), false), off = watch(() => heard > from && over(state.phase === 'in'));
});
/** Whether an order of a finger waits for its answer */
export const isBusy = () => ordered || queue.length > 0;

export async function leave() {
  try {
    await channel.leave();
  } catch { /* the player says it in what this phone is told, too */ }
  keep(null);
  ++turn;
  line?.abort();
  change({phase: 'left', me: null});
}

// ------------------------------------------------------------------------------------------- what comes of the state

/** Now, in the clock of the player (ms), that is the one of the times that it says */
export const clock = () => performance.now() - skew;

/** How far what plays is, in ms: worked out here, since the player says it only when it is not what one expects */
export function position() {
  const now = state.now;
  if (!now || now.s === 'none')
    return 0;
  const at = now.t + (clock() - now.at) * now.speed;
  return Math.max(0, now.d > 0 ? Math.min(at, now.d) : at);
}

let cover = {id: null, of: null, url: null, wanted: false, tell: new Set()};
/**
 * The picture of what plays, once for each: an address of this page, or null, and then ready() when there is one. What
 * comes at once is small; when the player has the original its name gets a "+", and the small one stays until that is here.
 */
export function picture(ready) {
  const id = state.now?.cover || null;
  if (id !== cover.id && !state.lost && state.phase === 'in') {
    const old = cover, of = id && id.replace('+', ''), better = !!of && of === old.of && !!old.url;
    const mine = cover = {id, of, url: better ? old.url : null, wanted: !!id, tell: new Set()};
    if (id)
      order('cover').then(async image => {
        if (image instanceof Uint8Array) {
          const url = URL.createObjectURL(new Blob([image], {type: 'image/jpeg'}));
          // (ready to be drawn before it takes the place of the other one)
          if (better)
            await Object.assign(new Image(), {src: url}).decode().catch(() => { /* it is shown as it is */ });
          if (mine !== cover)
            return drop(url);
          mine.url = url;
          mine.wanted = false;
          mine.tell.forEach(tell => tell());
          mine.tell.clear();
          if (better)
            drop(old.url);
        } else if (mine === cover && image !== 'nothing')
          mine.id = undefined; // (asked again with the next news)
      });
    if (!better)
      drop(old.url);
  }
  // (all that show it at once, not only the one that asked for it)
  if (cover.wanted)
    cover.tell.add(ready);
  return cover.url;
}
const drop = url => url && setTimeout(() => URL.revokeObjectURL(url), 3000);
