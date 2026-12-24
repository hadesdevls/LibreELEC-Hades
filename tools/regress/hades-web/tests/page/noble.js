// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// ONLY FOR TESTS, and never in an image: in the place of the library of the page (page/noble.js), with its functions.
// Written from RFC 6234 (SHA-256), RFC 2104 (HMAC), RFC 7748 (X25519) and RFC 8439 (ChaCha20-Poly1305) to be read, not
// to keep a secret: its time says what its keys are. crypto_test.mjs has the vectors of those documents.

// ---- SHA-256
const K = [], H0 = [];
for (let n = 2; K.length < 64; ++n) {
  let prime = true;
  for (let d = 2; d * d <= n; ++d)
    prime &&= n % d !== 0;
  if (!prime)
    continue;
  // (the first 32 bits of the fraction of a root, worked out with whole numbers)
  const root = (power, bits) => {
    let low = 0n, high = 1n << BigInt(bits + 10);
    while (high - low > 1n) {
      const middle = (low + high) / 2n;
      middle ** BigInt(power) <= BigInt(n) << BigInt(power * bits) ? low = middle : high = middle;
    }
    return Number(low & 0xffffffffn);
  };
  if (H0.length < 8)
    H0.push(root(2, 32));
  K.push(root(3, 32));
}
const turn = (x, n) => (x >>> n) | (x << (32 - n));
export function sha256(data) {
  const size = data.length, all = new Uint8Array(Math.ceil((size + 9) / 64) * 64), view = new DataView(all.buffer);
  all.set(data);
  all[size] = 0x80;
  view.setUint32(all.length - 4, size * 8);
  const h = [...H0];
  for (let at = 0; at < all.length; at += 64) {
    const w = Array.from({length: 16}, (_, i) => view.getUint32(at + i * 4));
    for (let i = 16; i < 64; ++i) {
      const a = w[i - 15], b = w[i - 2];
      w.push((w[i - 16] + (turn(a, 7) ^ turn(a, 18) ^ (a >>> 3)) + w[i - 7] + (turn(b, 17) ^ turn(b, 19) ^ (b >>> 10))) >>> 0);
    }
    let [a, b, c, d, e, f, g, i] = h;
    for (let r = 0; r < 64; ++r) {
      const one = i + (turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)) + ((e & f) ^ (~e & g)) + K[r] + w[r];
      const two = (turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      [i, g, f, e, d, c, b, a] = [g, f, e, (d + one) >>> 0, c, b, a, (one + two) >>> 0];
    }
    [a, b, c, d, e, f, g, i].forEach((v, k) => h[k] = (h[k] + v) >>> 0);
  }
  const out = new DataView(new ArrayBuffer(32));
  h.forEach((v, k) => out.setUint32(k * 4, v));
  return new Uint8Array(out.buffer);
}

// ---- HMAC, of SHA-256
const join = (...parts) => Uint8Array.from(parts.flatMap(p => [...p]));
export function hmac(hash, key, message) {
  const k = new Uint8Array(64);
  k.set(key.length > 64 ? hash(key) : key);
  return hash(join(k.map(b => b ^ 0x5c), hash(join(k.map(b => b ^ 0x36), message))));
}

// ---- X25519
const P = 2n ** 255n - 19n, mod = v => ((v % P) + P) % P;
const number = bytes => bytes.reduceRight((n, b) => (n << 8n) | BigInt(b), 0n);
const bytes = (n, size) => Uint8Array.from({length: size}, (_, i) => Number((n >> BigInt(8 * i)) & 255n));
function power(v, e) {
  let out = 1n;
  for (; e; e >>= 1n, v = mod(v * v))
    if (e & 1n)
      out = mod(out * v);
  return out;
}
function ladder(secret, u) {
  const k = Uint8Array.from(secret);
  k[0] &= 248;
  k[31] = (k[31] & 127) | 64;
  const e = number(k), x1 = mod(number(u) & ((1n << 255n) - 1n));
  let [x2, z2, x3, z3, swap] = [1n, 0n, x1, 1n, 0n];
  for (let t = 254n; t >= 0n; --t) {
    const bit = (e >> t) & 1n;
    if (swap ^ bit)
      [x2, x3, z2, z3] = [x3, x2, z3, z2];
    swap = bit;
    const a = mod(x2 + z2), b = mod(x2 - z2), aa = mod(a * a), bb = mod(b * b), d = mod(aa - bb);
    const da = mod((x3 - z3) * a), cb = mod((x3 + z3) * b);
    [x3, z3] = [mod((da + cb) ** 2n), mod(x1 * (da - cb) ** 2n)];
    [x2, z2] = [mod(aa * bb), mod(d * (aa + 121665n * d))];
  }
  return bytes(mod((swap ? x3 : x2) * power(swap ? z3 : z2, P - 2n)), 32);
}
export const x25519 = {
  getPublicKey: secret => ladder(secret, bytes(9n, 32)),
  getSharedSecret(secret, pub) {
    const out = ladder(secret, pub);
    if (out.every(b => b === 0))
      throw new Error('a point of low order');
    return out;
  },
};

// ---- ChaCha20-Poly1305
function chacha(key, nonce, counter) {
  const words = [0x61707865, 0x3320646e, 0x79622d32, 0x6b206574], read = b => new DataView(Uint8Array.from(b).buffer);
  const k = read(key), n = read(nonce);
  for (let i = 0; i < 8; ++i)
    words.push(k.getUint32(i * 4, true));
  words.push(counter, n.getUint32(0, true), n.getUint32(4, true), n.getUint32(8, true));
  const s = Uint32Array.from(words), left = (x, r) => (x << r) | (x >>> (32 - r));
  const quarter = (a, b, c, d) => {
    s[a] += s[b], s[d] = left(s[d] ^ s[a], 16), s[c] += s[d], s[b] = left(s[b] ^ s[c], 12);
    s[a] += s[b], s[d] = left(s[d] ^ s[a], 8), s[c] += s[d], s[b] = left(s[b] ^ s[c], 7);
  };
  for (let i = 0; i < 10; ++i) {
    quarter(0, 4, 8, 12), quarter(1, 5, 9, 13), quarter(2, 6, 10, 14), quarter(3, 7, 11, 15);
    quarter(0, 5, 10, 15), quarter(1, 6, 11, 12), quarter(2, 7, 8, 13), quarter(3, 4, 9, 14);
  }
  const out = new DataView(new ArrayBuffer(64));
  s.forEach((v, i) => out.setUint32(i * 4, (v + words[i]) >>> 0, true));
  return new Uint8Array(out.buffer);
}
function poly(key, message) {
  const r = number(key.slice(0, 16)) & 0x0ffffffc0ffffffc0ffffffc0fffffffn, p = 2n ** 130n - 5n;
  let a = 0n;
  for (let i = 0; i < message.length; i += 16)
    a = ((a + number(join(message.slice(i, i + 16), [1]))) * r) % p;
  return bytes((a + number(key.slice(16, 32))) & ((1n << 128n) - 1n), 16);
}
export function chacha20poly1305(key, nonce, head = new Uint8Array(0)) {
  const flow = data => data.map((b, i) => (i % 64 || (block = chacha(key, nonce, 1 + i / 64)), b ^ block[i % 64]));
  let block;
  const fill = data => new Uint8Array((16 - data.length % 16) % 16);
  const tag = sealed => poly(chacha(key, nonce, 0), join(head, fill(head), sealed, fill(sealed),
    bytes(BigInt(head.length), 8), bytes(BigInt(sealed.length), 8)));
  return {
    encrypt(plain) {
      const sealed = flow(Uint8Array.from(plain));
      return join(sealed, tag(sealed));
    },
    decrypt(all) {
      const sealed = Uint8Array.from(all.slice(0, -16)), said = all.slice(-16);
      if (all.length < 16 || !tag(sealed).every((b, i) => b === said[i]))
        throw new Error('it does not open');
      return flow(sealed);
    },
  };
}
