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
const WHY = {1: 'unknown', 2: 'closed', 3: 'busy', 4: 'form', 5: 'session', 6: 'full'};
const BLOCK = 64;
const MOST_MISSED = 32; // answers that did not come, of the last ones, and still may

/**
 * What a phone may ask for (Orders.h of Kodi), and what goes with it: 'number'; 'text'; 'named' [a name, a text]; 'piece'
 * [where, bytes]. Then, what is not JSON of what it gives: 'words', a text; 'bytes'.
 */
export const OPS = {
  up: [1], down: [2], left: [3], right: [4], ok: [5], back: [6], home: [7], options: [8], info: [9],
  navup: [10], navdown: [11], navleft: [12], navright: [13], navok: [14], navback: [15],
  heldarrow: [217, 'number'], heard: [218], voices: [219], soundagain: [226], signalagain: [236], theme: [225, 'text'],
  heardfilm: [223, 'number'], heardscreen: [224, 'number', 'bytes'],
  earsin: [230, 'named'], earsdo: [231, 'named'], measure: [233], measuredo: [234, 'named'], measurein: [235, 'named'],
  playpause: [16], stop: [17], seekby: [18, 'number'], seekto: [19, 'number'], chapter: [20, 'number'], pauseto: [21, 'number'],
  jump: [22, 'named'],
  volumeby: [32, 'number'], volumeto: [33, 'number'], mute: [34],
  text: [48, 'text'], textdone: [49, 'text'],
  // (of an app, and not of this page: docs/phone-protocol.md)
  app: [50, 'named'], pagefiles: [51], pagefile: [52, 'number', 'bytes'], wake: [53], watch: [54, 'text'],
  cover: [64, undefined, 'bytes'], more: [65], upload: [66, 'piece'], moreof: [67, 'number'],
  settings: [80, 'named'], settingto: [81, 'named'], settingnormal: [82, 'named'], settingsnormal: [83, 'named'],
  settingkeep: [84, 'number'], step: [85, 'number'], settingsfind: [86], safe: [87, 'number'],
  audio: [96, 'number'], subtitle: [97, 'number'], audiodelay: [98, 'number'], subtitledelay: [99, 'number'],
  subtitlesearch: [100], subtitletake: [101, 'number'], subtitleadd: [102, 'named'], sleep: [103, 'number'],
  rest: [104, 'number'], restart: [105, 'number'], dark: [106, 'number'],
  rows: [112], art: [113, 'number', 'bytes'], card: [114, 'number'], play: [115, 'number'], playanew: [116, 'number'],
  next: [117, 'number'], queueout: [118, 'number'], queueplay: [119, 'number'], proposal: [120, 'number'], find: [121, 'text'],
  findthere: [122, 'text'], cardart: [123, 'number', 'bytes'], findpage: [124, 'named'], inside: [125, 'number'], queuemove: [215, 'text'],
  meters: [128, 'number'], look: [129, 'number', 'bytes'], live: [216, 'number', 'bytes'],
  try: [130, 'named'], trysave: [131, 'named'], trydrop: [132],
  tryside: [133, 'number'], profile: [134, 'number'], original: [135, 'number'], pattern: [136, 'number'], profiles: [137],
  profilesout: [138, null, 'words'], profilesin: [139], rulemove: [140, 'number'], ruleout: [141, 'number'], signal: [142],
  past: [143, 'number'], happened: [239, 'number'], profileput: [150, 'named'], profilerow: [157, 'named'],
  projector: [168], projectorset: [169, 'named'], projectordo: [170, 'named'], projectorkind: [171, 'named'],
  television: [220], tvset: [221, 'named'], tvdo: [222, 'text'],
  calibration: [172], calibrationadd: [173, 'named'], calibrationuse: [174, 'named'], calibrationout: [175, 'text'],
  calibrationhalf: [180, 'number'],
  equalizer: [144], equalizeron: [145, 'number'], equalizerin: [146, 'named'], equalizerundo: [147], speaker: [148, 'number'],
  equalizerown: [149, 'named'], room: [151], roomfile: [152, 'named'], roomlook: [153, 'text'], roomdo: [154, 'named'],
  speakerto: [155, 'named'], speakersdo: [156, 'named'],
  pc: [160], log: [161, 'number', 'words'], report: [162], reportpart: [163, 'number', 'bytes'], phones: [164],
  phonelevel: [165, 'named'], phoneout: [166, 'named'], update: [167, 'number'],
  moments: [176], moment: [177, 'number'], momentsave: [178, 'named'], momentout: [179, 'number'],
  keys: [184], keyadd: [185, 'text'], keyout: [186, 'named'],
  screen: [187], screenlast: [188], screenlink: [189], screenother: [190], screenseen: [191, 'number'], restartkodi: [192],
  screensecond: [194, 'number'],
  startclean: [193, 'number'],
  meter: [200], meterdo: [201, 'named'], metergive: [202, 'named'], meterout: [203, 'text'], meterreport: [204, 'text', 'words'],
  tvshow: [23, 'number'], tvinfo: [24], again: [25, 'number'], headphones: [26, 'number'], nextepisode: [27],
  startin: [35, 'text'], logbefore: [36, 'number', 'words'], versions: [37, 'number'], versiongo: [38, 'text'],
  copies: [39, 'number'], copydo: [40, 'named'], settingsout: [41, null, 'words'], settingsin: [42], settingsback: [43],
  what: [31, 'named'], scenes: [28], scenepicture: [29, 'number', 'bytes'], scenedo: [30, 'named'],
  hand: [210], handput: [211, 'named'], handcurve: [212, 'named'], handlines: [213, 'text'], trymany: [214, 'text'],
};
/** The most of a file that goes in one order */
export const PIECE = 32 * 1024;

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

/** What goes with an order */
function goes(kind, arg) {
  if (kind === 'number')
    return eight(arg | 0).slice(0, 4);
  if (kind === 'text')
    return letters(arg);
  if (kind === 'named') {
    const name = letters(arg[0]);
    return join(Uint8Array.of(name.length), name, letters(arg[1] ?? ''));
  }
  return kind === 'piece' ? join(eight(arg[0]).slice(0, 4), arg[1]) : new Uint8Array(0);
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
 * Uint8Array. Several orders may be out at once, each on a connection of its own. The player takes no number that is lower
 * than one that it took already: of two that arrive the other way round it refuses the first one, which is not done
 * (Refused, 'session'), and whoever asked for it sends it again.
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
    Object.assign(this, {sid, out, back, sent: 0, parts: 0, answers: 0, missed: new Set()});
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
    // What it is told comes one after another. An answer can be lost with its connection, and two of them can come the
    // other way round, each on its own: one that is late is taken if it is one that is missing, and none is taken twice
    if (kind === LISTEN ? high !== 0 || low !== this.parts : high !== ANSWERS || (low < this.answers && !this.missed.has(low)))
      throw new Strange('out of order');
    const plain = open(this.back, box.slice(0, 8), join(Uint8Array.of(kind), this.sid), box.slice(8));
    if (kind === LISTEN)
      ++this.parts;
    else if (!this.missed.delete(low)) {
      for (let n = Math.max(this.answers, low - MOST_MISSED); n < low; ++n)
        this.missed.add(n);
      for (const n of this.missed)
        if (this.missed.size > MOST_MISSED)
          this.missed.delete(n); // (in the order that they were put in: the oldest one)
      this.answers = low + 1;
    }
    return plain;
  }
  async ask(kind, message, shows = false) {
    return this.opened(Channel.body(await this.way.call(this.seal(kind, message), shows), ANSWER), ANSWER);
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

  /**
   * An order of OPS: what came of it (a word), or what was asked for: a picture (Uint8Array), or what the player tells
   * (an object, or as OPS has it). A long one comes in parts, that are asked for one after another, by the number of this
   * order: another long one may be coming at the same time. shows: it is not of a finger (link.js)
   */
  async order(op, arg, shows = false) {
    const [code, kind, gives] = OPS[op], came = await this.once(code, goes(kind, arg), shows);
    if (typeof came === 'string' || came.picture)
      return came.picture || came;
    const parts = [came.part], next = () => this.once(OPS.moreof[0], eight(came.of % 2 ** 31).slice(0, 4), shows);
    for (let rest = came; rest.more;) {
      // (refused, because another order went past it on the way, it goes again. What was asked for is done already: that is
      // never what is refused here)
      for (let i = 0; ; ++i)
        try {
          rest = await next();
          break;
        } catch (error) {
          if (!(error instanceof Refused) || i === 3)
            throw error;
        }
      if (!rest.part)
        throw new Strange('the rest did not come');
      parts.push(rest.part);
    }
    const whole = join(...parts);
    if (gives === 'bytes')
      return whole;
    const text = new TextDecoder().decode(whole);
    return gives === 'words' ? {text} : JSON.parse(text);
  }
  async once(code, more, shows) {
    const of = this.sent, number = eight(of), said = await this.ask(ORDER, join(Uint8Array.of(code), more), shows);
    if (said[0] === 0x69 || said[0] === 0x64) {
      if (!same(said.slice(1, 9), number))
        throw new Strange('the answer to another order');
      return said[0] === 0x69 ? {picture: said.slice(9)} : {of, more: said[9] === 1, part: said.slice(10)};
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
