// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The phone's side of the channel with the player: what it is, box by box, is in xbmc/network/hadesweb/Channel.h of
// Kodi. The key agreement is the Noise Protocol Framework's (revision 34), with the X25519, ChaCha20-Poly1305 and
// SHA-256 of noble.js: a browser has its own only where the page comes over https.
import {x25519, chacha20poly1305, hmac, sha256} from './noble.js';

const letters = text => new TextEncoder().encode(text);
const PROLOGUE = letters('hades-web 1');
const HELLO = 1, CODE = 2, NUMBER = 3, NAME = 4, ORDER = 5, LISTEN = 6, HELLO_BACK = 17, MEET_BACK = 18, ANSWER = 21, REFUSED = 31;
const NONCE = 0xf0, LEAVE = 0xf1;
const WHY = {1: 'unknown', 2: 'closed', 3: 'busy', 4: 'form', 5: 'session'};
const BLOCK = 64;

/** What a phone may ask for, and what goes with it */
export const OPS = {
  up: [1], down: [2], left: [3], right: [4], ok: [5], back: [6], home: [7], options: [8], info: [9],
  playpause: [16], stop: [17], seekby: [18, 'number'], seekto: [19, 'number'], chapter: [20, 'number'],
  volumeby: [32, 'number'], volumeto: [33, 'number'], mute: [34],
  text: [48, 'text'], textdone: [49, 'text'], cover: [64],
};

/** The player does not take it. Nobody signs this: whoever is in between can say it too */
export class Refused extends Error {
  constructor(code) {
    super(`refused: ${WHY[code] || code}`);
    this.why = WHY[code] || 'form';
  }
}
/** What came is not of the player that this phone knows */
export class Strange extends Error {}

export function join(...parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const part of parts) {
    out.set(part, at);
    at += part.length;
  }
  return out;
}
const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
const mac = (key, ...parts) => hmac(sha256, key, join(...parts));
export const random = n => crypto.getRandomValues(new Uint8Array(n));
export const idOf = pub => sha256(join(letters('hades-web phone'), pub)).slice(0, 16);

// A number of 8 bytes, little endian, in two halves: those of the answers start at 2^56, which has no exact place next
// to its neighbours in a number of JavaScript
function eight(low, high = 0) {
  const out = new DataView(new ArrayBuffer(8));
  out.setUint32(0, low, true);
  out.setUint32(4, high, true);
  return new Uint8Array(out.buffer);
}
const ANSWERS = 1 << 24;
const aead = (key, number, head) => chacha20poly1305(key, join(new Uint8Array(4), number), head);

function open(key, number, head, sealed) {
  try {
    return aead(key, number, head).decrypt(sealed);
  } catch {
    throw new Strange('it does not open');
  }
}

function hkdf(chain, input, n) {
  const key = mac(chain, input), out = [];
  for (let i = 1, last = new Uint8Array(0); i <= n; ++i)
    out.push(last = mac(key, last, Uint8Array.of(i)));
  return out;
}

/** Who begins a handshake of Noise, of the three that are used */
class Noise {
  static TOKENS = {KK: ['e es ss', 'e ee se'], XX: ['e', 'e ee s es', 's se'], XXpsk0: ['psk e', 'e ee s es', 's se']};

  constructor(pattern, own, {prologue = PROLOGUE, remote = null, psk = null} = {}) {
    const name = letters(`Noise_${pattern}_25519_ChaChaPoly_SHA256`);
    this.h = name.length <= 32 ? join(name, new Uint8Array(32 - name.length)) : sha256(name);
    this.ck = this.h;
    this.k = null;
    this.tokens = Noise.TOKENS[pattern].map(t => t.split(' '));
    Object.assign(this, {own, rs: remote, psk});
    this.mixHash(prologue);
    if (pattern === 'KK') {
      this.mixHash(x25519.getPublicKey(own));
      this.mixHash(remote);
    }
  }
  mixHash(data) {
    this.h = sha256(join(this.h, data));
  }
  mixKey(input) {
    [this.ck, this.k] = hkdf(this.ck, input, 2);
    this.n = 0;
  }
  seal(plain) {
    const out = this.k ? aead(this.k, eight(this.n++), this.h).encrypt(plain) : plain;
    this.mixHash(out);
    return out;
  }
  open(sealed) {
    const out = this.k ? open(this.k, eight(this.n++), this.h, sealed) : sealed;
    this.mixHash(sealed);
    return out;
  }
  mix(token) {
    if (token === 'psk') {
      const [ck, more, k] = hkdf(this.ck, this.psk, 3);
      this.ck = ck;
      this.mixHash(more);
      this.k = k;
      this.n = 0;
    } else
      this.mixKey(x25519.getSharedSecret(token[0] === 'e' ? this.e : this.own, token[1] === 'e' ? this.re : this.rs));
  }
  ephemeral(pub) {
    this.mixHash(pub);
    if (this.psk)
      this.mixKey(pub);
  }
  write(payload = new Uint8Array(0)) {
    const out = [];
    for (const token of this.tokens.shift()) {
      if (token === 'e') {
        this.e = random(32);
        const pub = x25519.getPublicKey(this.e);
        out.push(pub);
        this.ephemeral(pub);
      } else if (token === 's')
        out.push(this.seal(x25519.getPublicKey(this.own)));
      else
        this.mix(token);
    }
    return join(...out, this.seal(payload));
  }
  read(message) {
    for (const token of this.tokens.shift()) {
      if (token === 'e') {
        this.re = message.slice(0, 32);
        message = message.slice(32);
        this.ephemeral(this.re);
      } else if (token === 's') {
        this.rs = this.open(message.slice(0, 48));
        message = message.slice(48);
      } else
        this.mix(token);
    }
    return this.open(message);
  }
  split() {
    return hkdf(this.ck, new Uint8Array(0), 2);
  }
}

/**
 * A session with the player. way: {call(box): the answer; listen(box): an async iterable of what comes}, both of
 * Uint8Array. One order at a time: the next one is asked when the one before was answered.
 */
export class Channel {
  constructor(way, own) {
    this.way = way;
    this.own = own;
  }

  /** The body of a box of that kind, or why there is none */
  static body(box, kind) {
    if (box[0] === REFUSED)
      throw new Refused(box[1]);
    if (box[0] !== kind)
      throw new Strange('it is not what was asked for');
    return box.slice(1);
  }
  begin(sid, [out, back]) {
    Object.assign(this, {sid, out, back, sent: 0, parts: 0, answers: 0});
  }
  seal(kind, message) {
    const size = message.length + 2, plain = new Uint8Array(Math.ceil(size / BLOCK) * BLOCK);
    plain.set([message.length & 255, message.length >> 8]);
    plain.set(message, 2);
    const head = join(Uint8Array.of(kind), this.sid), number = eight(this.sent++);
    return join(head, number, aead(this.out, number, head).encrypt(plain));
  }
  opened(box, kind) {
    const view = new DataView(box.buffer, box.byteOffset), low = view.getUint32(0, true), high = view.getUint32(4, true);
    // What it is told comes one after another; an answer can be lost with its connection, but none comes twice
    if (kind === LISTEN ? high !== 0 || low !== this.parts : high !== ANSWERS || low < this.answers)
      throw new Strange('out of order');
    const plain = open(this.back, box.slice(0, 8), join(Uint8Array.of(kind), this.sid), box.slice(8));
    kind === LISTEN ? ++this.parts : this.answers = low + 1;
    return plain;
  }
  async ask(kind, message) {
    return this.opened(Channel.body(await this.way.call(this.seal(kind, message)), ANSWER), ANSWER);
  }

  /** A phone that was let in by the player that has the key kodi */
  async hello(kodi) {
    const id = idOf(x25519.getPublicKey(this.own));
    const noise = new Noise('KK', this.own, {prologue: join(PROLOGUE, id), remote: kodi});
    const back = Channel.body(await this.way.call(join(Uint8Array.of(HELLO), id, noise.write())), HELLO_BACK);
    noise.read(back.slice(16));
    this.begin(back.slice(0, 16), noise.split());
  }

  /**
   * A phone that asks to be let in; secret: of the code on the TV, or null if its address was written. Returns the six
   * digits that the TV shows too. Each side chose its part of them before it saw the other's, so nobody in between can
   * look for two that match.
   */
  async meet(secret, name) {
    const noise = new Noise(secret ? 'XXpsk0' : 'XX', this.own, {psk: secret && mac(secret, letters('hades-web code'))});
    const back = Channel.body(await this.way.call(join(Uint8Array.of(secret ? CODE : NUMBER), noise.write())), MEET_BACK);
    const sid = back.slice(0, 16);
    noise.read(back.slice(16));
    const last = await this.way.call(join(Uint8Array.of(NAME), sid, noise.write(letters(name))));
    this.begin(sid, noise.split());
    this.kodi = noise.rs;
    const promised = this.opened(Channel.body(last, ANSWER), ANSWER);
    const ours = random(32), theirs = await this.ask(ORDER, join(Uint8Array.of(NONCE), ours));
    if (promised[0] !== 0x63 || theirs[0] !== 0x6e ||
        !same(mac(theirs.slice(1), letters('hades-web commitment'), noise.h), promised.slice(1)))
      throw new Strange('it changed its part of the number');
    const digits = new DataView(mac(noise.h, letters('hades-web number'), ours, theirs.slice(1)).slice(0, 8).buffer);
    const million = 1e6, rest = digits.getUint32(4, true) % million * (2 ** 32 % million) + digits.getUint32(0, true);
    return String(rest % million).padStart(6, '0');
  }

  /** What it is told, until it ends */
  async *listen() {
    for await (const box of this.way.listen(this.seal(LISTEN, new Uint8Array(0))))
      yield JSON.parse(new TextDecoder().decode(this.opened(box, LISTEN)));
  }

  /** An order of OPS: what came of it, or the picture that was asked for (Uint8Array) */
  async order(op, arg) {
    const [code, kind] = OPS[op];
    const more = kind === 'number' ? eight(arg | 0).slice(0, 4) : kind === 'text' ? letters(arg) : new Uint8Array(0);
    const number = eight(this.sent), said = await this.ask(ORDER, join(Uint8Array.of(code), more));
    if (said[0] === 0x69) {
      if (!same(said.slice(1, 9), number))
        throw new Strange('the answer to another order');
      return said.slice(9);
    }
    const told = JSON.parse(new TextDecoder().decode(said.slice(1)));
    if (told.re !== new DataView(number.buffer).getUint32(0, true))
      throw new Strange('the answer to another order');
    return told.result;
  }

  /** This phone takes itself off the list of the TV */
  leave() {
    return this.ask(ORDER, Uint8Array.of(LEAVE));
  }
}
