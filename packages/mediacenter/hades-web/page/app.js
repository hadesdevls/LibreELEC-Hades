// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The page inside an app of the phone (docs/phone-protocol.md, "The page inside an app"), and the way from a browser to that
// app. The app has the key of this phone and the connection, and the page neither: it says what it asks the player for, and
// the app seals it. The app puts window.hadesApp in its own view, which no browser has: there is nothing of this in one.
import {Channel, Refused, join} from './channel.js';

const app = globalThis.hadesApp;
export const inside = typeof app?.postMessage === 'function';
const ANSWER_MS = 12000; // (the app has a shorter limit of its own: this one is for an app that says nothing)
const PIECE = 192 * 1024; // of a file that the phone keeps, in one message

let at = location.host;
/** Where the player is, for whoever writes it down: inside an app the address of the page is another thing */
export const address = () => at;
export const origin = () => inside ? ['http:', '', at].join('/') : location.origin;

export function pack(bytes) {
  let text = '';
  for (let i = 0; i < bytes.length; i += 0x8000)
    text += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(text);
}
export const unpack = text => Uint8Array.from(atob(text), c => c.charCodeAt(0));

// ------------------------------------------------------------------------------------------- what is said, both ways

const waits = new Map(); // who hears of each thing that was asked, by its number
let last = 0, opens = null, wanted = null;
const tell = what => app.postMessage(JSON.stringify(what));
if (inside)
  app.onmessage = event => {
    let said = null;
    try {
      said = JSON.parse(event.data);
    } catch { /* (it is not of these) */ }
    if (typeof said?.open === 'string') {
      wanted = said;
      opens?.(wanted);
    } else
      waits.get(said?.id)?.(said);
  };
/** Asks the app for something that has one answer */
const ask = what => new Promise((done, no) => {
  const id = ++last, late = setTimeout(() => over(no, new Error('the app does not answer')), ANSWER_MS);
  const over = (end, value) => {
    clearTimeout(late);
    waits.delete(id);
    end(value);
  };
  waits.set(id, said => said.refused ? over(no, new Refused(said.refused)) : said.lost ? over(no, new Error('lost')) : over(done, said));
  tell({id, ...what});
});

/** What the app wants to be seen: fn({open: a section, alone: only it, without the ways to the others}), now and later */
export function onOpen(fn) {
  opens = fn;
  if (wanted)
    fn(wanted);
}

/** Another player of the house, whose address the page has: {at}; and there is no player for this phone: pair() */
export const visit = where => inside ? tell({do: 'visit', at: where}) : location.assign(`${location.protocol}//${where}/`);
export const pair = () => tell({do: 'pair'});

/** The section that is seen now, for the way back and the title of an app */
export const seen = id => inside && tell({do: 'section', section: id});

/** A session with the player, as Channel, that the app has. opened: given what cuts what is listened to */
export class Through extends Channel {
  constructor(opened) {
    super(null, null);
    this.opened = opened;
  }
  async hello() {
    const said = await ask({do: 'hello'});
    if (typeof said.at === 'string')
      at = said.at;
    this.sid = true;
  }
  async *listen() {
    const cut = new AbortController(), id = ++last, came = [];
    let more = () => {};
    this.opened(cut);
    cut.signal.addEventListener('abort', () => more());
    waits.set(id, said => {
      came.push(said);
      more();
    });
    tell({id, do: 'listen'});
    try {
      while (!cut.signal.aborted) {
        const said = came.shift();
        if (!said)
          await new Promise(done => more = done);
        else if (said.refused)
          throw new Refused(said.refused);
        else if (said.told)
          yield said.told;
        else
          return;
      }
    } finally {
      waits.delete(id);
      tell({id, do: 'stop'});
    }
  }
  async ask(kind, message) {
    return unpack((await ask({do: 'order', order: pack(message)})).said);
  }
  async once(code, more) {
    const said = await this.ask(null, join(Uint8Array.of(code), more));
    if (said[0] === 0x69)
      return {picture: said.slice(9)};
    // (the number of the order is the one that the app gave it: the rest of a long answer is asked for by it)
    if (said[0] === 0x64)
      return {of: new DataView(said.buffer, said.byteOffset).getUint32(1, true), more: said[9] === 1, part: said.slice(10)};
    return JSON.parse(new TextDecoder().decode(said.slice(1))).result;
  }
}

/** A file that the page gives the phone: a view of an app has no downloads of its own */
export async function keep(name, parts, type) {
  const whole = new Uint8Array(await new Blob(parts).arrayBuffer()), id = ++last;
  for (let from = 0; from === 0 || from < whole.length; from += PIECE)
    tell({id, do: 'keep', name, type, size: whole.length, from, part: pack(whole.subarray(from, from + PIECE))});
}

// ------------------------------------------------------------------------------------------- from a browser to the app

// After the code on the TV, where there is an app (App.h of Kodi). A version of the page that does not know it asks for
// the code again, and goes on as always.
const MARK = '.app', PACKAGE = 'io.github.hadesdevls.hades';
/** The code of the address, {secret: its 22 letters, app: there is one for this phone}, or null */
export function codeIn(hash) {
  const [, secret, mark] = /^#([\w-]{22})(\.app)?$/.exec(hash) || [];
  return secret ? {secret, app: mark === MARK && /Android/.test(navigator.userAgent) && !inside} : null;
}
/**
 * What opens the app with that code. The package is written in it, so that Android gives it to no other app, and the code is
 * not in the address of the link, that a phone may write down. With no such app, the browser comes back here with the code.
 */
export function wayToApp(secret) {
  const back = encodeURIComponent(`${location.origin}/#${secret}`);
  return `intent://${location.host}/#Intent;scheme=hades;action=android.intent.action.VIEW;category=android.intent.category.BROWSABLE;` +
    `package=${PACKAGE};S.code=${secret};S.browser_fallback_url=${back};end`;
}
