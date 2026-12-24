// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The library of the page (page/noble.js, as noble.py makes it) against OpenSSL, which is what the player has: random
// keys and texts, every length and alignment that takes another path in it, the points that give nothing, changed bits.
// usage: node openssl_test.mjs <noble.js> [<pairs of keys>]
import c from 'node:crypto';
import {pathToFileURL} from 'node:url';
const {x25519, chacha20poly1305, hmac, sha256} = await import(pathToFileURL(process.argv[2]));
const eq = (a, b) => Buffer.compare(Buffer.from(a), Buffer.from(b)) === 0;
let n = 0, bad = 0; const check = (g, w) => { ++n; if (!g && ++bad < 20) console.log('FAIL', w); };
const at = (len, off) => { const b = new Uint8Array(len + off + 8); c.randomFillSync(b); return b.subarray(off, off + len); };
const der = {sk: Buffer.from('302e020100300506032b656e04220420', 'hex'), pk: Buffer.from('302a300506032b656e032100', 'hex')};
for (let len = 0; len <= 1100; ++len) for (const off of [0, 1]) {
  const m = at(len, off), k = at(len % 200, 3);
  check(eq(sha256(m), c.createHash('sha256').update(m).digest()), `sha256 ${len}`);
  check(eq(hmac(sha256, k, m), c.createHmac('sha256', k).update(m).digest()), `hmac ${len}`);
}
for (const len of [4095, 4096, 4097, 65535, 65536, 1 << 20, (1 << 20) + 13]) {
  const m = at(len, 1);
  check(eq(sha256(m), c.createHash('sha256').update(m).digest()), `sha256 ${len}`);
}
const LENS = [...Array(330).keys(), 511, 512, 513, 1023, 1024, 4095, 4096, 4097, 4111, 8192 + 32, 65519, 65536, 262144 + 5];
for (const len of LENS) for (const off of [0, 1, 2, 4]) for (const aadLen of [0, 1, 12, 16, 127, 128, 129, 300]) {
  const key = at(32, off), nonce = at(12, 1), aad = at(aadLen, off ? 1 : 0), m = at(len, off);
  const e = c.createCipheriv('chacha20-poly1305', key, nonce, {authTagLength: 16}); e.setAAD(aad, {plaintextLength: len});
  const want = Buffer.concat([e.update(m), e.final(), e.getAuthTag()]);
  const got = chacha20poly1305(key, nonce, aad).encrypt(m); check(eq(got, want), `seal ${len}/${off}/${aadLen}`);
  const shifted = new Uint8Array(want.length + off); shifted.set(want, off);
  check(eq(chacha20poly1305(key, nonce, aad).decrypt(shifted.subarray(off)), m), `open ${len}/${off}/${aadLen}`);
  const bit = c.randomInt(want.length * 8), wrong = Uint8Array.from(want); wrong[bit >> 3] ^= 1 << (bit & 7);
  let opened = true; try { chacha20poly1305(key, nonce, aad).decrypt(wrong); } catch { opened = false; } check(!opened, `a changed bit opens ${len}`);
}
for (const len of [0, 1, 15]) { let o = true; try { chacha20poly1305(at(32, 0), at(12, 0)).decrypt(at(len, 0)); } catch { o = false; } check(!o, `short ${len}`); }
const P = 2n ** 255n - 19n, le = v => { const b = new Uint8Array(32); for (let i = 0; i < 32; ++i) b[i] = Number((v >> BigInt(8 * i)) & 255n); return b; };
const edge = [0n, 1n, 2n, 9n, P - 2n, P - 1n, P, P + 1n, P + 2n, 2n ** 255n - 1n, 2n ** 255n + 9n, 2n ** 256n - 1n].map(le);
const RUNS = Number(process.argv[3] || 4000);
for (let i = 0; i < RUNS; ++i) {
  const sk = i < 4 ? new Uint8Array(32).fill([0, 1, 255, 8][i]) : at(32, 0), priv = c.createPrivateKey({key: Buffer.concat([der.sk, sk]), format: 'der', type: 'pkcs8'});
  const pub = c.createPublicKey(priv).export({format: 'der', type: 'spki'}).subarray(12); check(eq(x25519.getPublicKey(sk), pub), `public ${i}`);
  const other = i < edge.length * 50 ? edge[i % edge.length] : at(32, 0);
  let want = null, got = null;
  try { want = c.diffieHellman({privateKey: priv, publicKey: c.createPublicKey({key: Buffer.concat([der.pk, other]), format: 'der', type: 'spki'})}); } catch {}
  try { got = x25519.getSharedSecret(sk, other); } catch {}
  check(want === null ? got === null : got !== null && eq(got, want), `shared ${i} ${Buffer.from(other).toString('hex')} openssl ${want === null ? 'refuses' : 'takes'}`);
}
console.log(`${bad ? 'FAILED' : 'PASSED'}: ${bad} failed of ${n} checks, OpenSSL ${process.versions.openssl}`);
process.exit(bad ? 1 : 0);
