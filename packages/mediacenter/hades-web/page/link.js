// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The phone in touch with the player: letting it in, staying there, coming back by itself, one order after another, and
// what is known of the TV (state). It draws nothing.
import {Channel, PIECE, Refused, Strange, join, random} from './channel.js';
import {inside, pack, unpack, pair, Through} from './app.js';

const KIND = 'application/x-hades-box';
const STORE = 'hades-web';
const ANSWER_MS = 8000; // an answer that takes longer is not coming
const HELLO_MS = 3000; // ... and the first hello, that may have gone out before the wifi was there: it is said again
const SILENT_MS = 25000; // the player says something every ten seconds
const LOST_MS = 1200; // (a short cut is not worth a word)
const HIDDEN_MS = 45000; // a page that nobody sees keeps nothing open
const AWAY_MS = 5000; // ... and one that comes back after longer than this begins again: what it knows may be old
const JUMP_MS = 3000; // the clock of the phone went by more, or less, than what the page counted: it slept, or somebody set it
const WAITS = [0, 300, 1000, 2000, 4000];

/**
 * phase: 'start'; 'choose' here or in the app; 'closed' nobody at the TV lets a phone in now, 'busy', 'asking', 'number'
 * (digits), 'welcome', 'no';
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
  if (state.phase !== 'in')
    fail(); // (what waits is of a phone that is in)
  for (const fn of watchers)
    fn(state);
}
export const level = () => state.me?.level || 0;
/** This is the door of a phone that comes with a key made on another computer (hades-key-web.socket): nobody at the TV lets it in,
 *  and all that it has is what there is for a TV that shows nothing */
export const keyed = location.port === '8421';

// ------------------------------------------------------------------------------------------- what is kept on the phone

let kept = null; // {own: its key, kodi: the player's}
let trying = null; // the same, while it asks to be let in
try {
  const {own, kodi} = JSON.parse(localStorage.getItem(STORE)) || {};
  if (own && kodi)
    kept = {own: unpack(own), kodi: unpack(kodi)};
} catch { /* (a browser that keeps nothing: it asks each time) */ }
if (inside)
  kept = {}; // (the app was let in, and has them)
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

/**
 * shows: it is only to show it. A browser has up to six connections with the player for what is asked for as the files are,
 * and others for what is without credentials: there are none here. What is shown goes in the ones that brought the files,
 * so that a page has no more of them than it needs (hades-web.c has a limit); an order of a finger never waits for those
 */
async function post(path, box, cut, shows = false) {
  const answer = await fetch(path, {
    method: 'POST', body: box, headers: {'Content-Type': KIND}, signal: cut.signal,
    cache: 'no-store', credentials: shows ? 'same-origin' : 'omit', redirect: 'error',
  });
  if (!answer.ok)
    throw new Error(`status ${answer.status}`);
  return answer;
}

// The times are those of the clock of the phone (Date.now()): what the page counts by itself (performance.now()) stands still
// while a phone sleeps, in every browser but those of Windows
let line = null; // what ends the stream that is open
let heard = 0;
const way = {
  async call(box, shows = false, ms = ANSWER_MS) {
    const cut = new AbortController(), late = setTimeout(() => cut.abort(), ms);
    try {
      return new Uint8Array(await (await post('/k', box, cut, shows)).arrayBuffer());
    } finally {
      clearTimeout(late);
    }
  },
  async *listen(box) {
    const cut = line = new AbortController();
    let silent = 0;
    const apart = () => Date.now() - performance.now(), was = apart();
    const alive = () => {
      heard = Date.now();
      clearTimeout(silent);
      silent = setTimeout(() => cut.abort(), SILENT_MS);
      // (what was worked out with the clock, as how far a film is, is not so any longer: the next session says it again)
      if (Math.abs(apart() - was) > JUMP_MS)
        cut.abort();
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

/** A session of this page; inside an app, one of the app */
const session = (by, own) => inside ? new Through(cut => line = cut) : new Channel(by, own);

// ------------------------------------------------------------------------------------------- staying in touch

let channel = null, turn = 0, tries = 0, wake = null, skew = 0;
let ready = null; // the channel that orders go out on: one whose stream was heard, until it is cut
const pause = ms => new Promise(done => {
  const timer = setTimeout(done, ms);
  wake = () => {
    clearTimeout(timer);
    done();
  };
});
/** Now, without the wait that there was going to be */
export const hurry = () => wake?.();

const real = {}; // what the player said last: state has what a finger has just asked for too (expect())
function told(news) {
  const {bye, clock, in: entered, asked, ...more} = news;
  Object.assign(real, more);
  if (clock !== undefined)
    skew = Date.now() - clock;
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

/** What is cut may still seem to be there: nothing more goes out on it */
function cut() {
  loose();
  line?.abort();
}
const hopes = new Set(); // who waits for it, to be told once
function begins(on) {
  ready = on;
  for (const tell of hopes)
    tell();
  next();
}
function lose() {
  if (!state.lost && ['start', 'in', 'welcome'].includes(state.phase))
    change({lost: Date.now()});
}

/** Listens, and comes back when it is cut, until the player says that it is over or somebody else begins */
async function stay(mine) {
  let missing = 0;
  for (let first = channel.sid !== undefined; mine === turn; first = false) {
    const since = Date.now();
    try {
      if (!first) {
        const keys = trying || kept, next = session(tries > 0 ? way : {...way, call: box => way.call(box, false, HELLO_MS)}, keys.own);
        await next.hello(keys.kodi);
        if (mine !== turn)
          return;
        next.way = way;
        channel = next;
      }
      for await (const news of channel.listen()) {
        clearTimeout(missing);
        missing = 0;
        if (mine !== turn)
          return;
        told(news);
        // (from the first thing that it hears: an order that arrived before what asks to listen would have that one refused)
        if (mine === turn && ready !== channel && state.me && !state.me.soon)
          begins(channel);
      }
    } catch (error) {
      if (mine !== turn)
        return;
      if (error instanceof Refused && error.why === 'unknown')
        return instead ? instead() : change({phase: trying ? 'no' : 'unknown'});
      if (error instanceof Strange && !state.me)
        return change({phase: 'strange'});
    } finally {
      if (mine === turn)
        ready = null;
    }
    if (mine !== turn)
      return;
    // (cut while it asked to be let in, it does not know what the TV said: saying hello tells)
    loose();
    missing ||= setTimeout(lose, LOST_MS);
    tries = Date.now() - since > 5000 ? 0 : Math.min(tries + 1, WAITS.length - 1);
    if (document.hidden)
      await new Promise(done => wake = done);
    else
      await pause(WAITS[tries]);
  }
}

let instead = null;
/** Comes in with the key that it has; otherwise: what is done where that one is not known any more */
export function enter(otherwise = null) {
  // A reconnect code supplies no key. Offer the normal TV instructions without asking to pair.
  if (!kept)
    return change({phase: 'closed'});
  line?.abort();
  trying = ready = null;
  instead = otherwise;
  channel = session(way, kept.own);
  change({phase: state.me ? 'in' : 'start'});
  return stay(++turn);
}

/** Asks to be let in; secret: from the code on the TV, or null */
export async function ask(secret, name) {
  if (inside)
    return pair(); // (the app lets the phone in)
  line?.abort();
  const mine = ++turn;
  trying = instead = ready = null;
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
    return change({phase: {closed: 'closed', session: 'closed', busy: 'busy', full: 'full', strange: 'strange'}[why] || 'silent'});
  }
  trying = {own: next.own, kodi: next.kodi};
  return stay(mine);
}
/** Nothing is asked for yet: whoever has the phone says whether it goes on here or in the app */
export function choose() {
  ++turn;
  cut();
  change({phase: 'choose', me: null});
}
/** After the welcome */
export const begin = () => change({phase: 'in'});

let unseen = 0, left = 0;
document.addEventListener('visibilitychange', () => {
  clearTimeout(unseen);
  if (document.hidden) {
    left = Date.now();
    unseen = setTimeout(cut, HIDDEN_MS);
  } else {
    // A phone that slept does not know yet that its connection is gone, nor what happened meanwhile
    if (Date.now() - left > AWAY_MS || Date.now() - heard > 12000) {
      cut();
      tries = -1; // (at once)
    }
    hurry();
  }
});
// ... and one that was left for another keeps nothing open: a browser may have it stand still as it was, to come back to it
addEventListener('pagehide', cut);
addEventListener('pageshow', hurry);
addEventListener('online', hurry);

// ------------------------------------------------------------------------------------------- orders

/**
 * What goes out, in lines that do not wait for each other: the orders of a finger; what is asked for to show it; and what the
 * analyser sees, that the player keeps until there is something new. Of each one, one at a time. {op, arg, until: when nobody
 * wants it any more, again: it may be done twice, on: the only session that it is for, result: a promise, and done(what came)}
 */
const hand = {list: [], out: null, since: 0}, shown = {list: [], out: null, since: 0}, eyes = {list: [], out: null, since: 0};
const LINES = [hand, shown, eyes];
const MOST = 3; // presses that wait: more would go on after the finger stopped
const HOLD_MS = 4000; // so long an order waits for the connection, or for those before it: nobody wants a pause of ten seconds ago
const KEY_MS = 1500; // ... and a key of the remote control: what is chosen on the TV may be another thing by then
const SURE_MS = 150; // an order that went out so long ago has arrived
const CLEAR_MS = 300; // ... and until its answer comes, or for this long, no picture is asked for that would come before it
const STEPS = {seekby: 86400, volumeby: 20}; // the most that the player takes at once
const NAVIGATION = ['up', 'down', 'left', 'right', 'ok', 'back'];
const KEYS = [...NAVIGATION, ...NAVIGATION.map(op => 'nav' + op), 'heldarrow', 'home', 'options', 'info'];

// The number distinguishes two opens of the same title. Keep the title check for older players
// and live programs, and keep this key distinct from library artwork IDs.
export const currentFilm = () => state.now && state.now.s !== 'none'
  ? JSON.stringify([state.now.playback, state.now.title, state.now.more]) : null;
const jumps = ['seekby', 'seekto', 'chapter'];

// A preference of this browser. Never change Kodi's keymaps or another remote.
const DIRECT = 'hades-web-direct-navigation';
export let directNavigation = false;
try {
  directNavigation = localStorage.getItem(DIRECT) === '1';
} catch {} // the choice still works on this page
export function setDirectNavigation(on) {
  directNavigation = on;
  try {
    if (on)
      localStorage.setItem(DIRECT, '1');
    else
      localStorage.removeItem(DIRECT);
  } catch { /* e.g. a private tab without storage */ }
}

// A held key belongs to a single connection and navigation mode.
export function sameRemote() {
  const on = ready, direct = directNavigation;
  return () => on && on === ready && direct === directNavigation && state.phase === 'in' && !state.lost;
}

/** What is only worth its last value, and what can be done twice as well as once, if nobody knows whether it was */
const LAST = ['text', 'audiodelay', 'subtitledelay'], AGAIN = ['pauseto', 'volumeto', 'audiodelay', 'subtitledelay'];
const PICTURES = ['art', 'cardart', 'cover'];

/** Nothing goes out until there is another session. What waited for this one waits a little more */
function loose() {
  ready = null;
  for (const one of [...shown.list, ...eyes.list])
    one.until = Date.now() + HOLD_MS;
  later(HOLD_MS);
}
const later = ms => setTimeout(expire, ms + 20);
function expire() {
  for (const line of LINES)
    if (line === hand || !ready)
      for (const one of line.list.filter(o => o.until <= Date.now())) {
        line.list.splice(line.list.indexOf(one), 1);
        one.done('lost');
      }
}
function fail() {
  for (const one of LINES.flatMap(line => line.list.splice(0)))
    one.done('lost');
}

/**
 * Asks for an order: what came of it ('done', 'level', 'window', 'question', 'nothing', 'busy'), 'late' if there were too
 * many waiting, or what it gave. With no connection it waits for one, a little; then it is 'lost', as it is where it was cut
 * and nobody knows whether it was done. What is only worth its last value (a volume, a place, a text) takes the place of the
 * one that waits.
 */
export function order(op, arg) {
  if (state.phase !== 'in')
    return Promise.resolve('lost');
  if (!ready)
    hurry();
  // Decide at the time of the press. A queued key keeps its meaning and its short deadline.
  if (directNavigation && NAVIGATION.includes(op))
    op = 'nav' + op;
  // A queued picture answer belongs to one prompt on one connection.
  const trial = op === 'settingkeep' ? state.set?.trial : null;
  if (op === 'profilerow' && (!ready || state.lost))
    return Promise.resolve('lost');
  if (op === 'settingkeep' && (!ready || state.lost || !trial || !(trial.until > clock())))
    return Promise.resolve('late');
  const film = jumps.includes(op) ? currentFilm() : undefined;
  // (a player that numbers what it plays refuses a jump meant for something else: just after the phone wakes, the jump waits
  // for the connection, as a pause does. An older one does not know, and there it is only of the session that is there)
  const numbered = !!film && !!state.now.playback;
  if (film === null || film && !numbered && (!ready || state.lost))
    return Promise.resolve('nothing');
  // Expired jumps must not occupy the three available places, or merge with the next title's first press.
  for (const old of hand.list.filter(o => o.film && (o.on && o.on !== ready || o.film !== currentFilm()))) {
    hand.list.splice(hand.list.indexOf(old), 1);
    old.done('late');
  }
  // (what waits for the same thing: of the orders with a name, the ones of that name)
  const waits = hand.list.find(o => o.op === op && (!Array.isArray(arg) || o.arg[0] === arg[0]));
  if (waits && (op.endsWith('to') || LAST.includes(op))) {
    waits.arg = arg;
    return waits.result;
  }
  if (waits && op.endsWith('by')) {
    waits.arg = Math.max(-STEPS[op], Math.min(STEPS[op], waits.arg + arg));
    return waits.result;
  }
  if (hand.list.length >= MOST)
    return Promise.resolve('late');
  const on = op === 'heldarrow' || op === 'profilerow' || film && !numbered || trial ? ready : null;
  return add(hand, {op, arg, on, film, trial, again: AGAIN.includes(op)}, KEYS.includes(op) ? KEY_MS : HOLD_MS);
}
/**
 * Asks for something to show: a list, a picture, what the meters say. What is asked for twice comes once. The pictures of a
 * list come after all the rest, the last one that was asked for before the others, and one that is not there() any more, not
 * at all ('late').
 */
export function pull(op, arg, there = null) {
  if (state.phase !== 'in')
    return Promise.resolve('lost');
  const key = JSON.stringify([op, arg]), same = shown.list.find(o => o.key === key);
  if (same) {
    same.there = same.there && there && (one => () => one() || there())(same.there);
    return same.result;
  }
  return add(shown, {op, arg, key, there, again: true, picture: PICTURES.includes(op)});
}
/**
 * What the analyser has that is newer than what the page has: the player answers as soon as there is, or 'nothing' after half
 * a second. at once: it does not wait for the one that is on its way, which the player answers then (it is of what nobody
 * looks at any more).
 */
export function live(arg, atOnce = false) {
  if (state.phase !== 'in')
    return Promise.resolve('lost');
  for (const old of eyes.list.splice(0))
    old.done('late');
  if (atOnce)
    eyes.out = null;
  return add(eyes, {op: 'live', arg, again: true});
}
let sending = Promise.resolve();
/** A file (Uint8Array) and the order that takes it, one after another: what came of it, as with order(); part(0 to 1) */
export function send(op, bytes, arg, part = () => {}) {
  const doing = async () => {
    // (the player keeps the pieces with the session that they came in)
    if (state.phase !== 'in' || !await inTouch(HOLD_MS))
      return 'lost';
    const on = ready;
    for (let at = 0; at === 0 || at < bytes.length; at += PIECE) {
      const came = await add(shown, {op: 'upload', arg: [at, bytes.slice(at, at + PIECE)], on});
      if (came !== 'done')
        return came;
      part(Math.min(1, (at + PIECE) / bytes.length));
    }
    return add(shown, {op, arg, on});
  };
  return sending = sending.then(doing, doing);
}
function add(line, one, hold = HOLD_MS) {
  one.result = new Promise(done => one.done = done);
  one.until = Date.now() + hold;
  line.list.push(one);
  later(hold);
  next();
  return one.result;
}
/** Which one goes, of what is asked for to show it */
function first(list) {
  for (const one of list.filter(o => o.there && !o.there())) {
    list.splice(list.indexOf(one), 1);
    one.done('late');
  }
  const at = list.findIndex(o => !o.picture);
  return list.splice(at < 0 ? list.length - 1 : at, 1)[0];
}
function next() {
  if (!ready)
    return;
  // An order of a finger is never refused because of what the page shows (Channel): nothing goes out just after it, that
  // could arrive before; and where both may go, that one has the higher number
  for (const [line, ms] of [[eyes, CLEAR_MS], [shown, SURE_MS]]) {
    const wait = hand.out ? hand.since + ms - Date.now() : 0;
    if (wait <= 0)
      go(line);
    else if (line.list.length && !line.out)
      setTimeout(next, wait);
  }
  go(hand);
}
async function go(line) {
  if (line.out || !line.list.length)
    return;
  const on = ready, one = line === hand ? line.list.shift() : first(line.list);
  if (!one)
    return;
  if (one.on && one.on !== on) {
    one.done('lost');
    return go(line);
  }
  if (one.trial && (state.lost || state.phase !== 'in' || one.trial.id !== state.set?.trial?.id ||
      one.trial.until !== state.set?.trial?.until || !(one.trial.until > clock()))) {
    one.done('late');
    return go(line);
  }
  if (one.film && one.film !== currentFilm()) {
    one.done('late');
    return go(line);
  }
  line.out = one;
  line.since = Date.now();
  let came = 'lost', once = !one.again, anew = false; // (what comes may be anything that is written in JSON, null too)
  try {
    came = one.film && state.now.playback
      ? await on.order('jump', [state.now.playback, one.op + '/' + one.arg], false)
      : await on.order(one.op, one.arg, line !== hand);
  } catch (error) {
    // (refused with its session, it was not done, whatever it is)
    const refused = error instanceof Refused && error.why === 'session';
    once &&= !refused;
    // Another one may have gone past it on the way. The second time there is no such session any more, and whatever else it
    // was, a new one settles it
    if (refused && one.refused !== on)
      one.refused = on;
    else if (ready === on)
      cut();
    anew = !once && state.phase === 'in' && Date.now() < one.until;
  }
  const wanted = line.out === one; // (live(): or another one took its place)
  if (wanted)
    line.out = null;
  if (anew && wanted) {
    line.list.unshift(one);
    later(Math.max(0, one.until - Date.now()));
  } else
    one.done(anew ? 'late' : came);
  next();
}
/** After a 'lost': whether the player is in touch again before this many ms */
export const inTouch = ms => new Promise(done => {
  const over = yes => {
    clearTimeout(end);
    hopes.delete(good);
    done(yes);
  };
  const end = setTimeout(over, Math.max(0, ms), false), good = () => over(true);
  ready ? good() : hopes.add(good);
});
/** Whether an order of a finger waits for its answer */
export const isBusy = () => hand.out !== null || hand.list.length > 0;

/**
 * What a finger asked for is shown at once, before the player says it: name: which part of the state, now: how it is going
 * to be, asked: the order. It goes back to what the player said if it was not done, or if in so many ms it does not say so.
 */
export async function expect(name, now, asked, ms = 2500) {
  const back = () => state[name] === now && change({[name]: real[name]});
  change({[name]: now});
  const came = await asked;
  came === 'done' ? setTimeout(back, ms) : back();
  return came;
}

export async function leave() {
  try {
    await channel.leave();
  } catch { /* the player says it in what this phone is told, too */ }
  keep(null);
  ++turn;
  ready = null;
  line?.abort();
  change({phase: 'left', me: null});
}

// ------------------------------------------------------------------------------------------- what comes of the state

/** Now, in the clock of the player (ms), that is the one of the times that it says */
export const clock = () => Date.now() - skew;

/** How far what plays is, in ms: worked out here, since the player says it only when it is not what one expects */
export function position() {
  const now = state.now;
  if (!now || now.s === 'none')
    return 0;
  const at = now.t + (clock() - now.at) * now.speed;
  return Math.max(0, now.d > 0 ? Math.min(at, now.d) : at);
}
/**
 * What the bar of the time goes over, in the time of the player: all of what plays; or, of a channel, the programme that is
 * seen, by the guide. Without one it is what the player keeps to go back to, and nobody knows its end.
 */
export function stretch() {
  const {live, d = 0} = state.now || {};
  return live ? {from: 0, to: 0, ...live, ends: !!live.begins} : {from: 0, to: d, ends: true};
}

let cover = {id: null, of: null, url: null, wanted: false, tell: new Set()};
/**
 * The picture of what plays, once for each: an address of this page, or null, and then there() when there is one. What
 * comes at once is small; when the player has the original its name gets a "+", and the small one stays until that is here.
 */
export function picture(there) {
  const id = state.now?.cover || null;
  if (id !== cover.id && !state.lost && state.phase === 'in') {
    const old = cover, of = id && id.replace('+', ''), better = !!of && of === old.of && !!old.url;
    const mine = cover = {id, of, url: better ? old.url : null, wanted: !!id, tell: new Set()};
    if (id)
      pull('cover').then(async image => {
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
    cover.tell.add(there);
  return cover.url;
}
const drop = url => url && setTimeout(() => URL.revokeObjectURL(url), 3000);
