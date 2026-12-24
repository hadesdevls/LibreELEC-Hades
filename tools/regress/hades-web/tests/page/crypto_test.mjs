// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What the page takes from its library (page/noble.js), with the vectors of the documents: for the library, and for
// the stand-in of the tests. usage: node crypto_test.mjs <noble.js>
import {pathToFileURL} from 'node:url';

const {sha256, hmac, x25519, chacha20poly1305} = await import(pathToFileURL(process.argv[2]));
const hex = b => Buffer.from(b).toString('hex'), un = h => Uint8Array.from(Buffer.from(h.replace(/\s/g, ''), 'hex'));
const text = s => new TextEncoder().encode(s);
let checks = 0, failed = 0;
function check(good, what) {
  ++checks;
  if (!good) {
    ++failed;
    console.log(`FAIL: ${what}`);
  }
}
const throws = fn => {
  try {
    fn();
    return false;
  } catch {
    return true;
  }
};

check(hex(sha256(text('abc'))) === 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad', 'SHA-256: abc');
check(hex(sha256(text(''))) === 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'SHA-256: nothing');
check(hex(sha256(text('abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq'))) ===
  '248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1', 'SHA-256: 448 bits');
check(hex(hmac(sha256, un('0b'.repeat(20)), text('Hi There'))) ===
  'b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7', 'HMAC: RFC 4231, 1');
check(hex(hmac(sha256, un('aa'.repeat(131)), text('Test Using Larger Than Block-Size Key - Hash Key First'))) ===
  '60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54', 'HMAC: RFC 4231, 6');

const alice = un('77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a');
const bob = un('5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb');
check(hex(x25519.getPublicKey(alice)) === '8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a', 'X25519: Alice');
check(hex(x25519.getPublicKey(bob)) === 'de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f', 'X25519: Bob');
for (const [mine, theirs] of [[alice, bob], [bob, alice]])
  check(hex(x25519.getSharedSecret(mine, x25519.getPublicKey(theirs))) ===
    '4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742', 'X25519: what both have');
check(hex(x25519.getSharedSecret(un('a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4'),
  un('e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c'))) ===
  'c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552', 'X25519: RFC 7748, 5.2');
check(throws(() => x25519.getSharedSecret(alice, new Uint8Array(32))), 'X25519: a point that gives nothing is refused');

const key = un('808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f'), nonce = un('070000004041424344454647');
const head = un('50515253c0c1c2c3c4c5c6c7');
const plain = text("Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.");
const sealed = chacha20poly1305(key, nonce, head).encrypt(plain);
check(hex(sealed) === 'd31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e06' +
  '0b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b61161ae10b' +
  '594f09e26a7e902ecbd0600691', 'ChaCha20-Poly1305: RFC 8439, 2.8.2');
check(hex(chacha20poly1305(key, nonce, head).decrypt(sealed)) === hex(plain), 'ChaCha20-Poly1305: and back');
for (const at of [0, 60, sealed.length - 1]) {
  const other = Uint8Array.from(sealed);
  other[at] ^= 1;
  check(throws(() => chacha20poly1305(key, nonce, head).decrypt(other)), `ChaCha20-Poly1305: a bit changed at ${at} does not open`);
}
check(throws(() => chacha20poly1305(key, nonce, un('00')).decrypt(sealed)), 'ChaCha20-Poly1305: another head does not open');
check(hex(chacha20poly1305(key, nonce).decrypt(chacha20poly1305(key, nonce).encrypt(new Uint8Array(0)))) === '', 'ChaCha20-Poly1305: nothing');

console.log(`${failed ? 'FAILED' : 'PASSED'}: ${failed} failed of ${checks} checks`);
process.exit(failed ? 1 : 0);
