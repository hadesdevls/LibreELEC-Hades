// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The sections of the page that are for more than the remote control, used: Library, Picture, Sound, The PC, the settings
// and Picture tuning, with the answers of kodi.mjs. sections(tools): the scenarios and the mutants, for page_test.mjs.
import {createHash, randomBytes} from 'node:crypto';
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {KEYED, NAME, sleep} from './browser.mjs';
import {pq} from '../../../../../packages/mediacenter/hades-web/page/shape.js';
import {CORRECTION, FILM, answers, byHand, guided, lines, measured, pixels, told} from './kodi.mjs';

export function sections({CODES, LAYOUT, longer, tree, pictures, check, same, enters, phase, film, idle, orders, does, URL_}) {
  const words = code => JSON.parse(readFileSync(join(tree, 'lang', `${code}.json`), 'utf8')), T = words('en_gb');
  const text = (key, more = {}) => (T[key] ?? key).replace(/\{(\w+)\}/g, (_, mark) => more[mark]);

  /** Kodi with a house in it: what it gives for each order that only looks, and what it tells by itself */
  const made = new Map();
  async function house(far, browser, l = 0, change = a => a, tells = told(l)) {
    if (!made.size) {
      const page = await browser.page({touch: false});
      const jpeg = async (width, height, kind, lift) => Buffer.from(await page.run(`(() => {
        const c = document.createElement('canvas'), b = atob('${pixels(kind, width, height, lift)}');
        c.width = ${width}; c.height = ${height};
        c.getContext('2d').putImageData(new ImageData(Uint8ClampedArray.from(b, x => x.charCodeAt(0)), ${width}, ${height}), 0, 0);
        return c.toDataURL('image/jpeg', .86).split(',')[1];
      })()`), 'base64');
      for (let i = 0; i < 5; ++i)
        made.set(`art${i}.jpg`, await jpeg(400, 225, i, 0));
      made.set('look.jpg', await jpeg(480, 201, 0, .012));
      made.set('before.jpg', await jpeg(480, 201, 0, 0));
      made.set('cells', measured().cells);
      await page.close();
    }
    for (const [name, data] of made)
      far.file(name, data);
    const all = change(answers(l));
    for (const key of Object.keys(all))
      gives(far, key, all[key]);
    const art = [0, 1, 2, 3, 4].map(i => `@FAR/art${i}.jpg`).join(' ');
    [`give 113 picture ${art}`, `give 123 picture ${art}`, 'give 216.look data @FAR/look.jpg', 'give 216.was data @FAR/before.jpg',
      'give 216.cells data @FAR/cells', 'seen 3'].forEach(c => far.kodi(c));
    for (const part of tells)
      far.tell(...part);
    return all;
  }
  /** What Kodi answers to an order from now on: its number, or number.name for one of its categories */
  function gives(far, key, data) {
    // (what the analyser says goes with its graphs beside it, as they are: phone_stand_in.cpp)
    const parts = {};
    if (key === '216') {
      const {last, ...told} = data;
      for (const name of ['hist', 'histin', 'wave', 'rgb', 'chart'])
        if (told[name]) {
          parts[name] = told[name];
          delete told[name];
        }
      if (last)
        parts.last = last.f;
      data = {...told, ...last && {last: {s: last.s}}};
    }
    far.file(`give-${key}`, typeof data === 'string' ? data : JSON.stringify(data));
    for (const name of Object.keys(parts))
      far.file(`give-${key}.${name}`, Buffer.from(parts[name], 'base64'));
    far.kodi([`give ${key} data @FAR/give-${key}`, ...Object.keys(parts).map(name => `${name}=@FAR/give-${key}.${name}`)].join(' '));
  }
  /** What is asked for of the analyser: {graphs, size, before, picture, limits, has} (LiveAsk of Orders.h) */
  const live = n => ({graphs: n & 31, size: n >> 5 & 3, before: !!(n & 128), picture: !!(n & 256), limits: !!(n & 512), has: n >>> 10});
  const lives = list => list.filter(o => o[0] === 'live').map(o => live(o[1]));

  /** Presses what is in sight and says that, or else what begins so: the key of a text of the page, a text, or a selector */
  const PRESS = (what, words, doing) => `(() => {
    const over = document.querySelector('.veil:last-of-type'), sought = ${JSON.stringify(/^[.#[]/.test(what) ? what : 'button, label, a.btn')};
    const all = [...document.querySelectorAll(sought)].filter(b => b.checkVisibility() && !b.disabled && (!over || over.contains(b)));
    const says = b => (b.ariaLabel || b.innerText).trim().replace(/\\s+/g, ' '), words = ${JSON.stringify(words)};
    const b = ${/^[.#[]/.test(what)} ? all[0] : all.findLast(b => says(b) === words) || all.findLast(b => says(b).startsWith(words));
    if (b) { ${doing} }
    return !!b;
  })()`;
  const click = (page, what, w = T) => page.until(PRESS(what, w[what] || what, 'b.click();'), 4000);
  const press = async (page, what, more) => check(await click(page, more ? text(what, more) : what), `there is a button: ${what}`);
  /** ... with the mouse or a finger, where it is */
  async function touch(page, what, more) {
    const there = await page.until(PRESS(what, more ? text(what, more) : T[what] || what, `document.querySelectorAll('[data-mine]').forEach(o => delete o.dataset.mine);
      b.dataset.mine = '1'; b.scrollIntoView({block: 'center'});`), 4000);
    return check(there, `there is a button: ${what}`) && page.tap('[data-mine]');
  }
  /** Opens a section by its button, and waits for it */
  async function section(page, id, sure = 'h1') {
    await page.run(`(document.querySelector('[data-tab=${id}]:not([hidden])') || {}).click?.()`);
    return check(await page.until(`document.querySelector('main.${id} ${sure}')`), `${id}: it opens`);
  }
  const reads = (page, what, words, ms) => page.until(`[...document.querySelectorAll('${what}')].some(e => e.checkVisibility() && e.textContent.includes(${
    JSON.stringify(words)}))`, ms);
  const says = (page, key, more) => page.until(`document.querySelector('#say.on')?.textContent === ${JSON.stringify(text(key, more))}`, 4000);
  const slide = (page, what, value) => page.run(`(() => { const i = document.querySelector('${what}'); i.value = ${value};
    i.dispatchEvent(new Event('input', {bubbles: true})); i.dispatchEvent(new Event('change', {bubbles: true})); })()`);
  const pic = (more = {}) => ({...told(0).find(p => p[0] === 'pic')[2], ...more});
  const later = (far, ms) => orders(far, ms, true);
  /** Presses what asks for a file, and gives it one of so many bytes: the page's own way, and not the browser's window */
  const chooses = async (page, what, name, bytes) => {
    await page.run(`{ const was = HTMLInputElement.prototype.click; HTMLInputElement.prototype.click = function () { HTMLInputElement.prototype.click = was;
      const d = new DataTransfer(); d.items.add(new File([new Uint8Array(${bytes})], ${JSON.stringify(name)})); this.files = d.files; this.dispatchEvent(new Event('change', {bubbles: true})); }; }`);
    return press(page, what);
  };
  const DESK = {width: 1440, height: 900, touch: false, scale: 1};

  /** [name of the capture, section, what is pressed: the key of its text, its text, or a selector]; _ all of the page */
  const PANELS = [['film', 'library', '.card'], ['audio', 'now', 'track.audio'], ['subs', 'now', 'track.subs'], ['sleep', 'now', 'sleep'],
    ['power', 'now', 'power.now'], ['own', 'now', 'own.add'], ['_meters', 'picture', 'meters'], ['_rules', 'picture', 'rules'],
    ['rule', 'picture', 'rules', 'rule.add'], ['_tests', 'picture', 'tests'], ['save', 'picture', 'look', 'save'], ['signal', 'picture', 'look', 'signal'],
    ['moments', 'picture', 'look', 'moments'], ['projector', 'picture', 'look', 'projector'], ['room', 'sound', 'room.open'], ['_speaker', 'sound', '.spk'],
    ['calibration', 'picture', 'tests', 'test.lut'], ['update', 'pc', 'update'], ['seal', 'pc', 'seal'], ['report', 'pc', 'report.make'], ['log', 'pc', 'log'],
    ['add', 'pc', 'phone.add'], ['homes', 'pc', 'homes'], ['programs', 'pc', 'programs'], ['power2', 'pc', 'power.all'], ['language', 'pc', 'language'],
    ['_settings', 'pc', 'settings'], ['_dv', 'pc', 'settings', 'Dolby Vision'], ['_subtitles', 'pc', 'settings', 'track.subs'],
    ['pick', 'pc', 'settings', 'Dolby Vision', '[data-id="videoscreen.hadesdvbrighter"] .row'], ['find', 'now', '.sys, .rail .end'],
    ['about', 'now', '.sys:last-child, .rail .end:last-child']];

  /** What is known of a TV that shows nothing, and what it is when the player does not answer */
  const FACTS = {displays: [{out: 'DP-2', name: '', on: false, used: false, sleeps: false}, {out: 'HDMI-A-1', name: 'LG TV SSCR2', on: true, used: true, sleeps: false},
    {out: 'HDMI-A-2', name: 'EPSON PJ', on: true, used: false, sleeps: false}], since: 180, refused: 170, sleeps: false, saver: false,
    mode: '3840x2160 @ 119.880 Hz', signal: 'dv', depth: '8', other: true, seen: Math.floor(Date.now() / 1000) - 90000, plays: false};
  const titled = (page, key) => page.until(`document.querySelector('main.unseen h1')?.textContent === ${JSON.stringify(T[key])}`);
  const offers = page => page.run(`[...document.querySelectorAll('main.unseen button.row b')].filter(b => b.checkVisibility()).map(b => b.textContent)`);
  /** Those and no others, in that order, once it knows what there is */
  const offered = async (page, what, ...keys) => check(await page.until(`JSON.stringify([...document.querySelectorAll('main.unseen button.row b')]
    .filter(b => b.checkVisibility()).map(b => b.textContent)) === ${JSON.stringify(JSON.stringify(those(...keys)))}`), `${what}: ${await offers(page)}`);
  const those = (...keys) => keys.map(k => T[`unseen.${k}`] ?? T[k]);

  /** Opens the page where it was left the last time, in one of the sections that have no button of their own */
  const opens = async (page, id) => {
    await page.run(`localStorage.setItem('hades-web-section', '${id}')`);
    await page.go('about:blank');
    await page.go(URL_);
    return check(await page.until(`document.querySelector('main.${id} h1')`, 8000), `${id}: it opens`);
  };
  /** The picture by hand: a film on whose curve somebody drew, two that are kept, and what corrects the screen */
  const CURVE = 'videoscreen.hadescurve';
  const hand = {
    curve: {id: 800, n: '-', fixed: false, peak: 800, p: [[2, 1.6], [40, 48], [180, 230], [700, 640]]},
    kept: l => [{id: 1, n: l ? 'Noche' : 'Night', fixed: false, peak: 800, p: [[5, 8], [100, 120]], by: [l ? 'Sala a oscuras' : 'Dark room'], all: false},
      {id: 2, n: l ? 'Proyector' : 'Projector', fixed: true, peak: 150, p: [[10, 9], [100, 70], [1000, 145]], by: [], all: false}],
    drawn(all, l) {
      all[210] = byHand(l, {screen: {shape: 239, at: 1}, curves: hand.kept(l), now: 800, draft: hand.curve, hdr: {v: {black: .4, red: -1.2, temperature: 6300}, greys: 'Night.cal'}, colours: [.681, .3195, .264, .691, .149, .057, .3131, .3292]});
      all[213] = lines(hand.curve);
      all[216] = {...all[216], at: [0, 0, 1000, 744.4, 2.3881]};
      const moved = {hadesmapmidtones: 10, hadessatred: -20, hadeshuered: 6, hadessatblue: 15, hadessaturation: 5};
      all[137].controls = all[137].controls.map(c => c.id.slice(12) in moved ? {...c, use: moved[c.id.slice(12)], from: 'try'} : c);
      return all;
    },
    tells(far, l) {
      far.tell('pic', 3, pic({v: 2, name: l ? 'Sala a oscuras' : 'Dark room', try: {'videoscreen.hadescurve': 800, 'videoscreen.hadesmapmidtones': 10}}));
      const s = {s: 'applied'};
      far.tell('lut', 3, {...LUT(l), n: 2, h: 5, now: {k: 'hdr', s: 'other', f: ''}, hand: {curve: s, fine: s, colour: s, greys: s, screen: s, black: {s: 'learning'}}});
    },
    /** What was sent of a curve, in its parts; null: that was something else */
    sent(o) {
      const [kind, peak, points, ...name] = (o?.[2] || '').split('|');
      return o?.[0] !== 'handcurve' || !points ? null : {way: o[1], fixed: kind === 'fixed', peak: +peak, p: points.split(',').map(one => one.split(':').map(Number)), name: name.join('|')};
    },
    /** A player that has something of it, and says that it is another thing: (what order 210 answers, what else it tells of it) */
    player(far, l = 0, there = {curves: hand.kept(l)}) {
      let h = 10;
      return (more = {}, lut = {}) => {
        Object.assign(there, more);
        gives(far, '210', byHand(l, there));
        gives(far, '213', lines([...there.curves, there.draft].find(c => c && c.id === there.now) || null));
        far.tell('lut', 3, {...LUT(l), h: ++h, ...lut});
      };
    },
    /** The film goes on: another picture of it, for who has one already */
    goes: (far, n) => [`give 216.look data @FAR/look.jpg`, `seen ${n}`].forEach(c => far.kodi(c)),
    /** Where the points are, in the window */
    dots: page => page.run(`(() => { document.querySelector('main .bend:not(.wheel)').scrollIntoView({block: 'center'});
      return [...document.querySelectorAll('main .bend:not(.wheel) .dot')].map(d => { const r = d.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; }); })()`),
    /** ... and what the drawing goes from and to: [left, top, right, bottom] */
    box: page => page.run(`(() => { const r = document.querySelector('main .bend:not(.wheel) canvas').getBoundingClientRect(); return [r.left, r.top, r.right, r.bottom]; })()`),
  };
  const LUT = l => told(l).find(p => p[0] === 'lut')[2];
  const near = (a, b, most = 3) => !!a && !!b && a.every((v, i) => Math.abs(v - b[i]) <= most);
  /** The mouse, pressed in the first place, moved to the others and let go; times: 2, a double click */
  async function mouse(page, places, times = 1) {
    const does = (type, [x, y], clickCount) => page.ask('Input.dispatchMouseEvent', {type, x, y, button: 'left', buttons: type === 'mouseReleased' ? 0 : 1, clickCount});
    for (let i = 1; i <= times; ++i) {
      await does('mousePressed', places[0], i);
      for (let k = 1; k < places.length; ++k)
        for (let n = 1; n <= 8; ++n) {
          await does('mouseMoved', places[k].map((v, at) => places[k - 1][at] + (v - places[k - 1][at]) * n / 8), i);
          await sleep(15);
        }
      await does('mouseReleased', places.at(-1), i);
    }
  }
  const wrote = (page, where, words) => page.run(`(() => { const i = document.querySelector('${where}'); i.focus(); i.value = ${JSON.stringify(words)};
    i.dispatchEvent(new Event('input', {bubbles: true})); i.dispatchEvent(new Event('change', {bubbles: true})); i.blur(); })()`);
  const seen = (page, key, more) => page.run(`[...document.querySelectorAll('main *')].some(e => !e.children.length && e.checkVisibility() && e.textContent.includes(${JSON.stringify(text(key, more))}))`);

  const SCENARIOS = {
    /** A phone that nobody at the TV let in, with a key made on another computer: its own door, and what it has there */
    async keyed(far, browser) {
      const there = `http://${NAME}:${KEYED}/`, secret = randomBytes(16), url = `${there}#${secret.toString('base64url')}`;
      const over = async (page, what) => check(await reads(page, 'h1', T['key.over']) && await reads(page, 'p', T['key.over.why']), `keyed: ${what}`);
      far.say('keyed on');
      gives(far, '187', FACTS);
      far.tell('rescue', 0, {state: 'runs', key: 23});
      far.tell('pc', 0, {report: {state: 'none'}});
      const page = await browser.page(), other = await browser.page();
      await page.go(there);
      await over(page, 'with the address and no key');
      check((await page.run(`[...document.querySelectorAll('.pair .btn')].map(b => b.textContent)`)).length === 0, 'keyed: with no key there is nothing to try again');
      far.kodi(`bykey ${secret.toString('hex')}`);
      await page.go('about:blank');
      await page.go(url);
      const ask = (await far.expect('ask ') || '0 0 0').split(' ');
      await sleep(200);
      check(await page.run(`!document.querySelector('.code') && document.body.textContent.includes(${JSON.stringify(T.start)})`), 'keyed: there is no number to compare');
      // (from here on the page gets nothing that it asks for: it listens already)
      await sleep(1000);
      await page.run(`(() => { const asks = window.fetch, gate = new Promise(open => window.opens = open); window.fetch = (...a) => gate.then(() => asks(...a)); })()`);
      far.kodi(`answer ${ask[1]} key`);
      check(await page.until(`localStorage.getItem('hades-web') !== null`), 'keyed: that it is in is kept as soon as it is told so: the key is spent');
      await page.run('window.opens()');
      check(await titled(page, 'unseen') && await reads(page, '.lead', T['unseen.runs.why']), 'keyed: it is in, and is told what happens');
      check(await reads(page, '.cap', text('key.left', {n: 23})) && await reads(page, '.cap', T['key.may']) && await reads(page, '.cap', T['key.whole']),
        'keyed: what it may, how long, and how to have the rest');
      check(await page.run('location.href') === there, 'keyed: the key is not left in the address');
      check(await reads(page, '.group', 'LG TV SSCR2, on HDMI 1'), 'keyed: what the PC knows');
      check(await page.run(`!document.querySelector('[data-tab]') && !document.querySelector('.tabs')`), 'keyed: there is no other section');
      await offered(page, 'keyed: what can be done', 'safe', 'report.make');
      await page.shot(join(pictures, '390-keyed.png'));
      await does(far, 'keyed: the safe picture', [['safe', 1]], () => press(page, 'unseen.safe'));
      check(!await page.run(`!!document.querySelector('.ask')`), 'keyed: nothing is asked that only the player could use');
      far.tell('rescue', 0, {state: 'starting', safe: true, key: 23});
      check(await reads(page, '.lead', T['unseen.safe.waits']), 'keyed: it starts with the safe picture');
      far.tell('rescue', 0, {state: 'failing', n: 4, key: 22});
      check(await titled(page, 'unseen.failing') && await reads(page, '.cap', text('key.left', {n: 22})), 'keyed: a player that closes');
      await offered(page, 'keyed: what can be done with it', 'safe', 'report.make');
      await does(far, 'keyed: the report', [['report']], async () => {
        await press(page, 'report.make');
        await page.until(`document.querySelector('.report .btn')`);
        await page.run(`document.querySelector('.report .btn').click()`);
      });
      const inReport = () => page.run(`JSON.stringify([...document.querySelectorAll('.report button')].map(b => b.textContent))`);
      check(await inReport() === JSON.stringify([T['report.make']]), `keyed: in the report, what a phone with a key can do: ${await inReport()}`);
      far.tell('pc', 0, {report: {state: 'ready', files: 21, bytes: 1500000, part: 1 << 20, name: 'hades-report.zip'}});
      await page.until(`document.querySelectorAll('.report button').length > 1`);
      check(await inReport() === JSON.stringify([T['report.keep'], T['report.again']]), `keyed: with the report made, it is offered no log: ${await inReport()}`);
      await page.go('about:blank');
      await page.go(url);
      check(await titled(page, 'unseen.failing'), 'keyed: the same code read again on the phone that is in');
      await press(page, '.sys:last-child');
      check(await reads(page, '.veil b', T.key) && await reads(page, '.veil small', T['key.may']), 'keyed: what is said of this phone');
      await page.shot(join(pictures, '390-keyed-about.png'));
      await other.go(url);
      await over(other, 'the same key on another phone');
      await other.shot(join(pictures, '390-keyed-over.png'));
      check(await reads(other, '.pair .btn', T.retry), 'keyed: that can try again');
      far.kodi('phones');
      const pub = (await far.expect('phones ')).split('|').filter(l => l.startsWith('phone ')).at(-1).split(' ');
      check(pub[2] === '0', `keyed: its permission: ${pub[2]}`);
      far.kodi(`remove ${createHash('sha256').update('hades-web phone').update(Buffer.from(pub[1], 'hex')).digest('hex').slice(0, 32)}`);
      await over(page, 'taken away at the TV');
      check(await page.run('localStorage.getItem("hades-web")') === null, 'keyed: and nothing is kept');
      return [page, other];
    },

    /** A TV that shows nothing: with the player there, by permission, and with who answers in its place */
    async unseen(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      film(far);
      await house(far, browser);
      gives(far, '187', FACTS);
      far.tell('screen', 2, {refused: true});
      await section(page, 'now');
      check(await reads(page, '.odd', T['unseen.odd']), 'unseen: Now says that a signal could not be set');
      await press(page, 'unseen');
      check(await titled(page, 'unseen') && await reads(page, '.group', 'LG TV SSCR2, on HDMI 1') && await reads(page, '.group', 'EPSON PJ, on HDMI 2') &&
        await reads(page, '.group', '3840 × 2160, 119.88 Hz, Dolby Vision, 8 bits') && await reads(page, '.group', '3 minutes ago'), 'unseen: what the PC knows');
      check(await reads(page, '.cap', T['unseen.sure']), 'unseen: what it does not know');
      await offered(page, 'unseen: what can be done, the softest first', 'last', 'safe', 'link', 'other', 'kodi', 'restart', 'clean', 'report.make', 'log');
      for (const [key, op] of [['last', ['screenlast']], ['link', ['screenlink']], ['safe', ['safe', 1]]]) {
        await does(far, `unseen: ${key}`, [op], () => press(page, `unseen.${key}`));
        check(await reads(page, '.ask b', T['unseen.ask']), `unseen: whether it is seen after ${key}`);
        await does(far, 'unseen: not yet', [['screenseen', 0]], () => press(page, 'unseen.ask.no'));
        check(await says(page, 'unseen.next') && !await page.run(`!!document.querySelector('.ask')`), 'unseen: and then the next one');
      }
      await does(far, 'unseen: the other screen, that the TV asks about', [['screenother']], () => press(page, 'unseen.other'));
      check(!await page.run(`!!document.querySelector('.ask')`), 'unseen: one question at a time');
      far.kodi('comes 190 nothing');
      await far.sure();
      await press(page, 'unseen.other');
      check(await says(page, 'unseen.not'), 'unseen: what could not be done');
      await does(far, 'unseen: the safe picture again', [['safe', 1]], () => press(page, 'unseen.safe'));
      far.tell('screen', 2, {safe: true});
      await does(far, 'unseen: it is seen', [['screenseen', 1]], () => press(page, 'unseen.ask.yes'));
      check(await reads(page, '.ask b', T['unseen.safe.is']) && !(await offers(page)).includes(T['unseen.safe']), 'unseen: with the safe picture on, what to do with it');
      await does(far, 'unseen: back to mine', [['safe', 0]], () => press(page, 'unseen.safe.back'));
      far.kodi('tell set 3 {"n":4,"trial":{"id":"safe","n":"","until":@IN14000}}');
      check(await reads(page, '.trial', T['trial.mine']) && await page.until(`!document.querySelector('.ask')`), 'unseen: mine is tried, and that is the only question');
      await page.shot(join(pictures, '390-unseen-mine-en_gb.png'));
      far.tell('set', 3, {n: 4});
      check(await page.until(`!document.querySelector('.trial')`), 'unseen: and it goes');
      far.kodi('tell set 3 {"n":5,"trial":{"id":"","n":"","until":@IN14000}}');
      check(await reads(page, '.trial', T['trial.many']), 'unseen: several settings are tried');
      far.tell('set', 3, {n: 5});
      check(await page.until(`!document.querySelector('.trial')`) && await reads(page, '.ask b', T['unseen.safe.is']), 'unseen: nobody said that it is seen');
      await does(far, 'unseen: keep this one', [['safe', 2]], () => press(page, 'unseen.safe.stays'));
      far.tell('screen', 2, {});
      for (const [key, op] of [['kodi', ['restartkodi']], ['restart', ['restart', 1]], ['clean', ['startclean', 1]]]) {
        await does(far, `unseen: ${key}, asked first`, [], () => press(page, `unseen.${key}`));
        await does(far, `unseen: ${key}`, [op], () => press(page, 'power.restart'));
      }
      far.tell('screen', 2, {clean: true});
      await does(far, 'unseen: first whether it is seen, now that it is back', [['screenseen', 1]], () => press(page, 'unseen.ask.yes'));
      await does(far, 'unseen: out of a clean start', [['startclean', 0]], () => press(page, 'unseen.clean.back'));
      check(!(await offers(page)).includes(T['unseen.clean']), 'unseen: a clean start inside another');
      far.tell('screen', 2, {});

      // the player does not answer
      gives(far, '187', {displays: FACTS.displays.slice(0, 2)});
      await section(page, 'library');
      const alone = `!document.querySelector('.tabs, [data-tab], .mini:not([hidden])')`;
      far.tell('rescue', 1, {state: 'starting'});
      check(await titled(page, 'unseen.starting') && await page.run(alone), 'rescue: it only starts');
      await offered(page, 'rescue: and nothing is offered while it does', 'report.make', 'log');
      far.tell('rescue', 1, null);
      check(await page.until(`document.querySelector('main.library')`), 'rescue: and then the page is where it was');
      far.tell('rescue', 1, {state: 'failing', n: 4});
      check(await titled(page, 'unseen.failing') && await reads(page, '.lead', text('unseen.failing.why', {n: 4})) && await page.run(alone), 'rescue: a player that closes');
      await offered(page, 'rescue: what can be done', 'safe', 'kodi', 'restart', 'clean', 'report.make', 'log');
      await does(far, 'rescue: the player again, at once', [['restartkodi']], () => press(page, 'unseen.kodi'));
      check(!await page.run(`!!document.querySelector('.ask')`), 'rescue: whether it is seen, before there is a picture');
      await does(far, 'rescue: the safe picture', [['safe', 1]], () => press(page, 'unseen.safe'));
      far.tell('rescue', 1, {state: 'starting', safe: true});
      check(await reads(page, '.lead', T['unseen.safe.waits']), 'rescue: that it starts with the safe picture');
      await does(far, 'rescue: the report', [['report']], async () => {
        await press(page, 'report.make');
        await press(page, '.sheet .btn.on');
      });
      await page.key('Escape');
      far.tell('screen', 2, {safe: true});
      far.tell('rescue', 1, null);
      check(await titled(page, 'unseen') && await reads(page, '.ask b', T['unseen.ask']), 'rescue: the player is back, and it asks whether it is seen');
      check(await page.run(`!!document.querySelector('[data-tab=now]')`), 'rescue: with the rest of the page');

      // who may do less
      const pages = [page];
      for (const [level, can, told] of [[3, ['last', 'safe', 'link', 'other'], 'unseen.more'], [2, ['link'], 'unseen.more']]) {
        gives(far, '187', FACTS);
        far.tell('screen', 2, {});
        const less = await enters(far, await browser.page(), level);
        await section(less, 'now');
        await press(less, 'unseen');
        check(await titled(less, 'unseen') && await reads(less, '.cap', T[told]), `unseen: with level ${level}: that there is more`);
        await offered(less, `unseen: with level ${level}`, ...can);
        far.tell('rescue', 1, {state: 'silent'});
        check(await titled(less, 'unseen.silent'), `rescue: with level ${level}: what happens`);
        await offered(less, `rescue: with level ${level}`, ...level === 3 ? ['safe', 'kodi'] : ['kodi']);
        far.tell('rescue', 1, null);
        // (all of them come from one address, that has so many connections and no more)
        await less.close();
        pages.push(less);
      }
      const guest = await enters(far, await browser.page(), 1);
      check(!await guest.run(`document.body.textContent.includes(${JSON.stringify(T.unseen)})`), 'unseen: a guest has nothing of it');
      far.tell('rescue', 1, {state: 'stopped'});
      check(await titled(guest, 'unseen.stopped') && await reads(guest, '.cap', T['unseen.guest']) && (await offers(guest)).length === 0, 'rescue: a guest is told what happens');
      far.tell('rescue', 1, null);
      return [...pages, guest];
    },
    /** The same, to look at it: on a phone and on a computer, in the two languages, and with the layout looked at */
    async unseentour(far, browser) {
      const pages = [];
      for (const [l, code] of [[0, 'en_gb'], [1, 'es_es'], [0, 'es_ar'], [0, 'es_mx']]) {
        const page = await enters(far, await browser.page(), 4, 'Start');
        film(far, l);
        await house(far, browser, l);
        await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
        for (const [width, height, touch] of [[390, 844, true], [1440, 900, false]]) {
          await page.size(width, height, touch, touch ? 2 : 1);
          for (const [name, facts, screen, rescue] of [['odd', FACTS, {refused: true}, null], ['safe', {...FACTS, refused: undefined, signal: 'sdr', mode: '1920x1080 @ 60.000 Hz'}, {safe: true}, null],
            ['clean', FACTS, {clean: true}, null], ['failing', {displays: FACTS.displays}, {}, {state: 'failing', n: 4}], ['none', {displays: [FACTS.displays[0]]}, {}, {state: 'silent'}],
            ['starting', {displays: FACTS.displays}, {}, {state: 'starting', safe: true}]]) {
            gives(far, '187', facts);
            far.tell('screen', 2, screen);
            far.tell('rescue', 1, rescue);
            await far.sure();
            await page.run(`localStorage.setItem('hades-web-section', 'unseen')`);
            await page.go('about:blank');
            await page.go(URL_);
            const title = rescue ? {failing: 'unseen.failing', silent: 'unseen.silent', starting: 'unseen.starting'}[rescue.state] : 'unseen';
            check(await page.until(`document.querySelector('main.unseen h1')?.textContent === ${
              JSON.stringify(JSON.parse(readFileSync(join(tree, 'lang', `${code}.json`), 'utf8'))[title])}`), `${width} ${code}: ${name}`);
            await sleep(1300);
            const bad = await page.run(LAYOUT);
            check(!bad.length, `${width} ${code}: ${name}: ${bad.slice(0, 3)}`);
            if (code.startsWith('e') && l === (code === 'es_es') * 1 && ['en_gb', 'es_es'].includes(code))
              await page.shot(join(pictures, `${width}-unseen-${name}-${code}.png`), {whole: true});
          }
          far.tell('rescue', 1, null);
        }
        pages.push(page);
      }
      return pages;
    },
    /** The light of a scene, in each way to look at it: a bright one and one of the night, on a phone and on a computer */
    async lighttour(far, browser) {
      const pages = [];
      for (const [l, code] of [[1, 'es_es'], [0, 'en_gb'], [1, 'es_ar']]) {
        const page = await enters(far, await browser.page(), 4, 'Start'), words = JSON.parse(readFileSync(join(tree, 'lang', `${code}.json`), 'utf8'));
        film(far, l);
        await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
        for (const [name, most, kind] of code === 'es_ar' ? [['bright', 1000, 0]] : [['bright', 1000, 0], ['night', 5, 0]]) {
          const {told: numbers, cells} = measured(most, kind);
          await house(far, browser, l, all => ({...all, 216: numbers}));
          far.file('cells', cells);
          far.kodi('give 216.cells data @FAR/cells');
          for (const [width, height, touch] of [[390, 844, true], [820, 1180, true], [1440, 900, false]]) {
            await page.size(width, height, touch, touch ? 2 : 1);
            await page.go(URL_);
            await phase(page, 'in');
            await section(page, 'picture');
            await click(page, 'meters', words);
            for (const view of ['light', 'wave', 'chart', 'film', 'all']) {
              await click(page, `meter.${view}`, words);
              await page.run(`document.querySelector('.recent').scrollIntoView()`);
              await sleep(900);
              await page.run(`scrollTo(0, 0)`);
              const bad = await page.run(LAYOUT);
              check(!bad.length, `${width} ${code}: ${name}, ${view}: ${bad.slice(0, 3)}`);
              await page.shot(join(pictures, `${width}-meters-${view}-${name}-${code}.png`), {whole: true});
            }
            await click(page, 'meter.light', words);
            await page.run(`document.querySelector('.stats .at').click()`);
            await click(page, 'meter.hist', words);
            await sleep(900);
            await page.shot(join(pictures, `${width}-meters-limit-${name}-${code}.png`), {whole: true});
            if (width > 1180) {
              await section(page, 'tuning', '*');
              await sleep(1200);
              await page.shot(join(pictures, `${width}-tuning-light-${name}-${code}.png`));
            }
          }
        }
        pages.push(page);
      }
      return pages;
    },
    /** What opens over the sections, the same way */
    async panels(far, browser) {
      const pages = [];
      for (const [l, code] of [[0, 'en_gb'], [1, 'es_es']]) {
        const page = await enters(far, await browser.page(), 4, 'Start'), words = JSON.parse(readFileSync(join(tree, 'lang', `${code}.json`), 'utf8'));
        film(far, l);
        await house(far, browser, l);
        await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
        for (const [width, height, touch] of [[390, 844, true], [1440, 900, false]]) {
          await page.size(width, height, touch, touch ? 2 : 1);
          await page.go(URL_);
          await phase(page, 'in');
          for (const [name, id, ...steps] of PANELS) {
            await section(page, id, '*');
            for (const what of steps) {
              await sleep(150);
              check(await click(page, what, words), `${width} ${code}: ${name}: ${what}`);
            }
            await sleep(500);
            await page.shot(join(pictures, `${width}-${name}-${code}.png`), {whole: name[0] === '_'});
            for (let i = 0; i < 3 && await page.run("!!document.querySelector('.veil')"); ++i) {
              await page.key('Escape');
              await sleep(120);
            }
          }
        }
        pages.push(page);
      }
      return pages;
    },
    /** Every section as it is seen, on a phone and on a computer, in the two languages: to look at them (the captures) */
    async tour(far, browser) {
      const pages = [];
      for (const [l, code] of [[0, 'en_gb'], [1, 'es_es']]) {
        const page = await enters(far, await browser.page(), 4, 'Start');
        film(far, l);
        await house(far, browser, l);
        await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
        for (const [width, height, touch] of [[390, 844, true], [1440, 900, false]]) {
          await page.size(width, height, touch, touch ? 2 : 1);
          await page.go(URL_);
          await phase(page, 'in');
          for (const id of ['now', 'remote', 'library', 'picture', 'sound', 'pc', ...touch ? [] : ['tuning']]) {
            await section(page, id, '*');
            await sleep(1300);
            await page.shot(join(pictures, `${width}-${id}-${code}.png`), {whole: id !== 'remote' && id !== 'tuning'});
          }
        }
        pages.push(page);
      }
      return pages;
    },
    /** The picture by hand, the same way: the film, the screen and Picture tuning, with a curve, and with nothing on */
    async handtour(far, browser) {
      const pages = [];
      for (const [l, code] of [[0, 'en_gb'], [1, 'es_es'], [1, 'es_ar'], [1, 'es_mx']]) {
        const page = await enters(far, await browser.page(), 4, 'Start'), shows = ['en_gb', 'es_es'].includes(code);
        film(far, l);
        await house(far, browser, l, a => hand.drawn(a, l));
        hand.tells(far, l);
        await page.run(`localStorage.setItem('hades-web-language', '${code}'); localStorage.setItem('hades-web-advanced', 'true')`);
        for (const [width, height, touch] of [[390, 844, true], [1440, 900, false]]) {
          await page.size(width, height, touch, touch ? 2 : 1);
          for (const [name, id, arg, open] of [['film', 'hand', '', false], ['all', 'hand', '', true], ['screen', 'hand', 'hand.of.screen', false], ['fit', 'hand', 'hand.of.fit', false], ['look', 'picture', '', false],
            ...touch ? [] : [['tuning', 'tuning', '', false], ['colour', 'tuning', '', true]]]) {
            await page.run(`localStorage.setItem('hades-web-curve', '${open}'); localStorage.setItem('hades-web-tuning.curve', '"hand"')`);
            await opens(page, id);
            if (arg)
              await press(page, words(code)[arg]);
            if (name === 'all')
              await page.until(`document.querySelectorAll('.pills [aria-pressed]').length > 6`);
            if (name === 'colour')
              await press(page, words(code)['tuning.colour']);
            await sleep(1500);
            const bad = await page.run(LAYOUT);
            check(!bad.length, `${width} ${code}: ${name}: ${bad.slice(0, 4)}`);
            if (shows)
              await page.shot(join(pictures, `${width}-hand-${name}-${code}.png`), {whole: id !== 'tuning'});
          }
        }
        pages.push(page);
      }
      return pages;
    },
    /** The film to the taste of somebody: its curve with a mouse, with the keys and in numbers, kept, beside others, its colours, and why something does not act */
    async hand(far, browser) {
      const page = await enters(far, await browser.page(DESK), 4), {sent, dots} = hand;
      film(far);
      const all = await house(far, browser, 0, a => ({...a, 210: byHand(0, {curves: hand.kept(0)}), 137: {...a[137], list: [...a[137].list, {...a[137].list[1], n: 'By day'}]}}));
      const player = hand.player(far);
      far.tell('pic', 3, pic({try: {}}));
      // who does not look for it does not find it; with something of it on, it is said where the picture is
      await section(page, 'picture');
      const there = `[...document.querySelectorAll('main .row b')].some(b => b.checkVisibility() && b.textContent === ${JSON.stringify(T.hand)})`;
      await sleep(300);
      check(!await page.run(there), 'hand: it is among what is advanced');
      player({}, {hand: {curve: {s: 'applied'}, greys: {s: 'applied'}}});
      check(await page.until(there) && await reads(page, 'main .row small', text('hand.on', {what: `${T['hand.part.curve']}, ${T['hand.part.greys']}`})), 'hand: with something of it on, what it is');
      player();
      check(await page.until(`!(${there})`), 'hand: and gone again without it');
      await press(page, 'advanced');
      await press(page, 'hand');
      check(await page.until(`document.querySelector('main.hand h1')?.textContent === ${JSON.stringify(T['hand.title.film'])}`), 'hand: it opens');
      check((await later(far, 900)).some(o => o[0] === 'handlines'), 'hand: the whole curve is asked for');

      // ---- a point where the curve goes: nothing moves by it
      await does(far, 'hand: a point, on the curve', o => o.length === 1 && sent(o[0])?.way === 'draw' && !sent(o[0]).fixed && sent(o[0]).name === '-' &&
        sent(o[0]).p.length === 1 && Math.abs(sent(o[0]).p[0][0] / sent(o[0]).p[0][1] - 1) < .001, () => press(page, 'hand.add'));
      let [at] = await dots(page);
      check(await page.run(`document.activeElement.matches('.dot') && document.activeElement.ariaLabel === ${JSON.stringify(text('hand.point', {n: 1, all: 1}))}`), 'hand: the point has the focus, and its name');
      await does(far, 'hand: up with the keys, in the film as it moves', o => o.length > 0 && o.every(q => sent(q)?.way === 'drag') && sent(o.at(-1)).p[0][1] > 120 && Math.abs(sent(o.at(-1)).p[0][0] - 100) < .2, async () => {
        for (let i = 0; i < 5; ++i)
          await page.key('ArrowUp');
      }, 700);
      check((await dots(page))[0][1] < at[1] - 6, 'hand: and it goes up on the page');
      await does(far, 'hand: without its last point it is the automatic one', [['try', CURVE, '0']], () => page.key('Delete', {windowsVirtualKeyCode: 46}));
      check(!(await dots(page)).length, 'hand: and there is no point');

      // ---- the mouse: the line, a double click, a point away
      let to = [at[0] + 30, at[1] - 40];
      await does(far, 'hand: the line itself, taken with the mouse', o => o.length > 1 && sent(o[0])?.way === 'draw' && o.slice(1).every(q => sent(q)?.way === 'drag'), () => mouse(page, [at, to]), 700);
      [at] = await dots(page);
      check(near(at, to), `hand: its point is under the mouse: ${at} ${to}`);
      to = [at[0] + 90, at[1] - 38];
      let last = null;
      await does(far, 'hand: another where it is clicked twice', o => (last = sent(o.at(-1)))?.p.length === 2 && last.p[1][0] > last.p[0][0] && last.p[1][1] > last.p[0][1], () => mouse(page, [to], 2), 700);
      check(near((await dots(page))[1], to), `hand: and it is there: ${await dots(page)} ${to}`);
      await does(far, 'hand: a point stays between the others, and never lower than the one before', o => (last = sent(o.at(-1)))?.p.length === 2 && last.p[1][0] > last.p[0][0] && last.p[1][0] < last.p[0][0] * 1.08 && last.p[1][1] >= last.p[0][1], () =>
        mouse(page, [to, [at[0] - 60, at[1] + 60]]), 700);
      const box = await hand.box(page), away = (await dots(page))[1];
      await does(far, 'hand: a point out of the drawing goes away', o => sent(o.at(-1))?.p.length === 1, () => mouse(page, [away, [away[0], box[3] + 40]]), 700);
      check((await dots(page)).length === 1, 'hand: and there is one left');

      // ---- in numbers
      const point = n => `main .point label:nth-of-type(${n}) input`, says1 = `document.querySelector('main .bend .dot').getAttribute('aria-valuetext')`;
      await does(far, 'hand: the light of the film, as a number', o => Math.abs(sent(o.at(-1))?.p[0][0] - 150.4) < .1, () => wrote(page, point(1), '150,4'), 700);
      await does(far, 'hand: and the one that it has on the screen', o => sent(o.at(-1))?.p.length === 1, () => wrote(page, point(2), '200'), 700);
      check(await page.run(says1) === text('hand.point.shown', {film: '150', shown: '200'}), `hand: what a point says: ${await page.run(says1)}`);
      await press(page, 'hand.more');
      await does(far, 'hand: a curve that somebody pastes', o => o.length === 1 && same({...sent(o[0]), peak: 0}, {way: 'draw', fixed: false, peak: 0, p: [[10, 12], [100, 120], [400.5, 420]], name: '-'}), async () => {
        await wrote(page, 'main textarea', '# film screen\n100 120\n10 12\n400,5 420');
        await press(page, 'hand.numbers.use');
      }, 700);
      await does(far, 'hand: what is no curve is said, and not sent', [], async () => {
        for (const no of ['10 20 30', '10 12\n100 5', 'light', Array.from({length: 17}, (_, i) => `${i + 1} ${i + 1}`).join('\n')]) {
          await wrote(page, 'main textarea', no);
          await page.run(`document.querySelector('#say').classList.remove('on')`);
          await press(page, 'hand.numbers.use');
          check(await says(page, 'hand.numbers.not', {most: 16}), `hand: ${no.slice(0, 12)}`);
        }
      }, 400);
      await does(far, 'hand: nor one that leaves the film in the dark', [], async () => {
        await wrote(page, 'main textarea', '100 2');
        await press(page, 'hand.numbers.use');
        check(await reads(page, 'main .note', T['hand.curve.dark']), 'hand: which is said before');
      }, 700);
      await wrote(page, 'main textarea', '10 12\n100 120');
      await press(page, 'hand.numbers.use');
      check(await page.until(`![...document.querySelectorAll('main .note')].some(n => n.checkVisibility() && n.textContent.includes(${JSON.stringify(T['hand.curve.dark'])}))`), 'hand: and not once it is another');

      // ---- kept, with a name
      const draft = {id: 800, n: '-', fixed: false, peak: 800, p: [[10, 12], [100, 120]]};
      far.tell('pic', 3, pic({v: 2, try: {[CURVE]: 800}}));
      player({now: 800, draft});
      await later(far, 700);
      await does(far, 'hand: kept with a name that the list can have', o => o.length === 1 && same({...sent(o[0]), peak: 0}, {way: 'keep.0', fixed: false, peak: 0, p: draft.p, name: 'Late films'}), async () => {
        await press(page, 'hand.save');
        await page.until(`document.activeElement?.matches('.sheet input')`);
        await page.type('Late; |films');
        await page.run(`(() => { const i = document.querySelector('.sheet input'); i.value = i.value.replace('; |', ';'); })()`);
        await page.key('Enter');
      });
      await does(far, 'hand: one of those that are kept', [['try', CURVE, '1']], () => press(page, 'Night'));
      far.tell('pic', 3, pic({v: 3, try: {[CURVE]: 1}}));
      player({now: 1, draft: undefined});
      const manage = text('hand.manage', {name: 'Night'});
      await does(far, 'hand: its name, a copy, and out', o => same(o[0], ['handcurve', 'name.1', 'Late']) && sent(o[1])?.way === 'keep.0' && sent(o[1]).name === 'Night' && same(o[2], ['handcurve', 'out.1', '']) && o.length === 3, async () => {
        await press(page, manage);
        check(await reads(page, '.sheet p', text('hand.used', {names: 'Dark room'})) && await reads(page, '.sheet small', T['hand.delete.used']), 'hand: who uses it, before it goes');
        await press(page, 'hand.rename');
        await page.until(`document.activeElement?.matches('.sheet input')`);
        await page.run(`document.activeElement.value = 'Late'`);
        await page.key('Enter');
        for (const what of ['hand.copy', 'hand.delete']) {
          await page.until(`!document.querySelector('.sheet')`);
          await press(page, manage);
          await press(page, what);
        }
      }, 500);
      await page.run(`document.querySelectorAll('main .bend .dot')[1].focus()`);
      await page.key('ArrowUp');
      await page.key('ArrowUp');
      check(await reads(page, 'main .pills [aria-pressed=true]', text('hand.of', {name: 'Night'})), 'hand: one that is kept and was changed says whose it is');
      await does(far, 'hand: and goes in the place of the one it was', o => o.length === 1 && sent(o[0])?.way === 'keep.1' && sent(o[0]).name === 'Night', async () => {
        await later(far, 300);
        far.lines.length = 0;
        await press(page, 'hand.save');
        await press(page, 'save.in', {name: 'Night'});
      });

      // ---- the two kinds, and beside others: the film does not change by looking
      player({now: 1, curves: hand.kept(0).map(c => c.id === 1 ? {...c, p: [[5, 8], [100, 130], [900, 1200]]} : c)});
      await sleep(1700);
      await does(far, 'hand: in the place of the automatic one, with the light that it had', o => (last = sent(o.at(-1)))?.fixed && last.peak === 800 && last.p.length === 3 && last.p[2][1] <= 800 && Math.abs(last.p[1][0] - 100) < .1 && Math.abs(last.p[1][1] - 130) < 1.5,
        () => press(page, 'hand.fixed'), 700);
      check(await seen(page, 'hand.fixed.why') && !await seen(page, 'hand.whole'), 'hand: what that is, in words');
      await does(far, 'hand: made for another display', o => sent(o.at(-1))?.peak === 150, () => wrote(page, 'main .opens > .lit input', '150'), 700);
      await does(far, 'hand: and over it again', o => (last = sent(o.at(-1))) && !last.fixed && last.p.length === 3, () => press(page, 'hand.over'), 700);
      await does(far, 'hand: beside others nothing goes to the film', [], async () => {
        gives(far, '213', lines(hand.kept(0)[0], 4000, null, hand.kept(0)[1]));
        for (const [what, asks] of [[text('nits.of', {n: '4,000'}), '4000'], ['Dark room', '4000;0'], ['Old films', '4000;0;1'], ['By day', '4000;1;2'], ['By day', '4000;1']]) {
          await press(page, what);
          check((await later(far, 500)).filter(o => o[0] === 'handlines').at(-1)?.[1] === asks, `hand: beside: ${what}`);
        }
      });
      check(await reads(page, 'main .lines li', text('hand.other.is', {n: '4,000'})) && await reads(page, 'main .lines li', 'Old films'), 'hand: what each line is');
      await does(far, 'hand: the other of two tries', [['tryside', 1]], () => press(page, 'tuning.b'));
      await does(far, 'hand: a step back', [['step', -1]], () => press(page, '.steps2 button'));

      // ---- a place of the picture
      player({now: 0, draft: undefined});
      const told1 = `document.querySelector('main .stage + .cap').textContent`;
      hand.goes(far, 9);
      await page.run(`document.querySelector('main .screen').scrollIntoView({block: 'center'})`); // (out of sight it is not asked for)
      check(await page.until(`document.querySelector('main .screen:not([data-empty])')`), 'hand: the picture');
      await press(page, 'hand.spot');
      check(await page.until(`${told1}.startsWith('There, ') && ${told1}.includes('In the film, ')`), `hand: the light of a place: ${await page.run(told1)}`);
      const middle = await page.run(told1);
      for (let i = 0; i < 12; ++i)
        await page.key('ArrowDown');
      check(await page.run(told1) !== middle, 'hand: and of another, with the keys');
      await press(page, 'hand.spot');
      check(await page.run(told1) === T['hand.spot.how.pc'], 'hand: and none');

      // ---- the colours, and the values one by one
      const [SAT, HUE] = ['videoscreen.hadessatred', 'videoscreen.hadeshuered'];
      await page.run(`document.querySelector('.wheel .dot').focus()`);
      await does(far, 'hand: the reds stronger, and turned, in one order', o => same(o.at(-1), ['trymany', `${SAT}=4;${HUE}=1`]) && o.every(q => q[0] === 'trymany'), async () => {
        for (const key of ['ArrowUp', 'ArrowUp', 'ArrowLeft'])
          await page.key(key);
      }, 700);
      const red = await page.at('.wheel .dot');
      await does(far, 'hand: and with the mouse, away from the middle', o => +/red=(-?\d+)/.exec(o.at(-1)?.[1])?.[1] > 20, () => mouse(page, [red, [red[0] - 8, red[1] - 40]]), 700);
      await does(far, 'hand: twice, and it is as it was', o => same(o.at(-1), ['trymany', `${SAT}=0;${HUE}=0`]), async () => mouse(page, [await page.at('.wheel .dot')], 2), 700);
      const MID = 'videoscreen.hadesmapmidtones', change = (use, from) => gives(far, '137', {...all[137], controls: all[137].controls.map(c => c.id === MID ? {...c, use, from} : c)});
      await does(far, 'hand: the midtones', o => same(o.at(-1), ['try', MID, '25']), () => slide(page, `[data-id="${MID}"] input`, 25));
      change(25, 'try');
      far.tell('pic', 3, pic({v: 5, try: {[MID]: 25}}));
      check(await page.until(`document.querySelector('[data-id="${MID}"] output')?.textContent === '+25 %'`), 'hand: with its sign, as the TV writes it');
      await does(far, 'hand: and back to the middle', [['try', MID, '0']], () => press(page, `[data-id="${MID}"] .link`));
      change(0, 'normal');

      // ---- why something does nothing: always said, with what can be done, and never of the PC
      const why = `[...document.querySelectorAll('main section')].find(s => s.querySelector('h2')?.textContent === ${JSON.stringify(T['hand.curve'])}).querySelector('.note')?.textContent || ''`;
      for (const [s, key] of [['tv', 'hand.why.tv'], ['prime', 'hand.why.prime'], ['asitis', 'hand.why.asitis'], ['inhdr', 'hand.why.inhdr'], ['notmeasured', 'hand.why.notmeasured'], ['metadata', 'hand.why.metadata'],
        ['loading', 'hand.why.loading'], ['gpu', 'hand.why.gpu'], ['slow', 'hand.why.slow'], ['bad', 'hand.why.bad'], ['novideo', 'hand.why.novideo'], ['another', 'hand.why.bad']]) {
        player({}, {hand: {curve: {s}}});
        check(await page.until(`(${why}).startsWith(${JSON.stringify(T[key])})`), `hand: ${s}: ${await page.run(why)}`);
        check(!/\b(PC|GPU|power|weak)\b/i.test(await page.run(why)), `hand: ${s}: nothing about the PC`);
      }
      player({}, {hand: {curve: {s: 'applied'}}});
      check(await page.until(`!(${why})`), 'hand: nothing to say where it acts');
      player({}, {hand: {curve: {s: 'tv'}}});
      await does(far, 'hand: to where the TV is given something else to do', () => true, () => press(page, 'look.fit'));
      check(await page.until(`document.querySelector('main.settings h1')?.textContent === 'HDR'`), 'hand: the settings of HDR');

      // ---- nothing on: it is drawn here, and kept
      gives(far, '210', byHand(0, {curves: hand.kept(0)}));
      idle(far);
      far.tell('pic', 3, pic({v: 6, can: false, try: {}, route: ''}));
      far.tell('lut', 3, {...LUT(0), h: 90, now: {k: 'hdr', s: 'novideo', f: '', d: ''}});
      gives(far, '213', 'null');
      await opens(page, 'hand');
      check(await reads(page, 'main .lead', T['hand.nofilm']), 'hand: with nothing on, what happens with what is drawn');
      await does(far, 'hand: with nothing on, a curve goes nowhere until it is kept', o => o.length === 1 && sent(o[0])?.way === 'keep.0' && sent(o[0]).p.length === 2 && sent(o[0]).name === 'Later', async () => {
        await press(page, 'hand.add');
        await press(page, 'hand.add');
        await sleep(400);
        await press(page, 'hand.save');
        await page.until(`document.activeElement?.matches('.sheet input')`);
        await page.type('Later');
        await page.key('Enter');
      });
      await press(page, 'Projector');
      await does(far, 'hand: one for every film', [['settingto', CURVE, '2']], () => press(page, 'hand.everywhere'));

      // ---- a phone that may only use the remote control
      const other = await enters(far, await browser.page({...DESK}), 2);
      far.lines.length = 0;
      await other.run(`localStorage.setItem('hades-web-section', 'hand')`);
      await other.go('about:blank');
      await other.go(URL_);
      await phase(other, 'in');
      check(!await other.run(`!!document.querySelector('main.hand')`) && !(await later(far, 600)).some(o => o[0].startsWith('hand')), 'hand: not without the permission of the picture');
      return [page, other];
    },
    /** The curve with a finger, on a phone */
    async handfinger(far, browser) {
      const page = await enters(far, await browser.page(), 3), {sent, dots} = hand;
      film(far);
      await house(far, browser, 0, a => ({...a, 210: byHand(0, {curves: hand.kept(0)})}));
      await opens(page, 'hand');
      await page.until(`document.querySelector('main .bend canvas')`);
      await later(far, 900);
      const box = await (async () => (await dots(page), hand.box(page)))(), first = [(box[0] + box[2]) / 2 + 30, (box[1] + box[3]) / 2 - 20];
      const tap = async at => (await page.touch('touchStart', [at]), page.touch('touchEnd', []));
      await does(far, 'hand: a finger, twice', o => sent(o.at(-1))?.way === 'draw' && sent(o.at(-1)).p.length === 1, async () => {
        await tap(first);
        await sleep(60);
        await tap(first);
      }, 700);
      check(near((await dots(page))[0], first, 4), `hand: its point is there: ${await dots(page)} ${first}`);
      const top = await page.run('scrollY'), to = [first[0] + 40, first[1] - 50];
      await does(far, 'hand: a finger that moves it', o => o.length > 1 && o.every(q => sent(q)?.p.length === 1) && sent(o.at(-1)).p[0][1] > 100, () => page.drag([first], [to]), 700);
      check(near((await dots(page))[0], to, 4), `hand: and it is under the finger: ${await dots(page)} ${to}`);
      check(await page.run('scrollY') === top, 'hand: and the page stays where it was');
      const chip = await page.run(`(() => { const all = [...document.querySelectorAll('main .pills')].find(p => p.checkVisibility()), r = all.querySelector('[aria-pressed=true]').getBoundingClientRect(); return [r.left, innerWidth - r.right, all.scrollWidth - all.clientWidth]; })()`);
      check(chip[0] >= 0 && chip[1] >= 0 && chip[2] > 0, `hand: the curve that is chosen is in sight, in a line that is longer than the phone: ${chip}`);
      // (over the line itself, a finger is only passing by: with a mouse, it would take it)
      const on = await page.run(`(() => { const c = document.querySelector('main .bend:not(.wheel) canvas'), r = c.getBoundingClientRect(), x = Math.round(c.width * .3);
        const all = c.getContext('2d').getImageData(x, 0, 1, c.height).data, lit = Array.from({length: c.height}, (_, y) => (all[4 * y] + all[4 * y + 1] + all[4 * y + 2]) * all[4 * y + 3]);
        return [r.left + r.width * .3, r.top + lit.indexOf(Math.max(...lit)) / c.height * r.height]; })()`);
      await does(far, 'hand: a finger that passes over the line', [], () => page.drag([on], [[on[0] + 70, on[1]]]), 700);
      return [page];
    },
    /**
     * A connection that is cut while a finger is at something, and a film that goes to another place: what was put last is
     * put when the player is back, if that is soon, and what is shown stays until there is something else
     */
    async handlost(far, browser) {
      const page = await enters(far, await browser.page(), 3), there = {curves: hand.kept(0), now: 1}, top = 'main [data-id="top"]';
      const player = hand.player(far, 0, there);
      film(far);
      await house(far, browser, 0, a => ({...a, 210: byHand(0, there), 137: {...a[137], controls: a[137].controls.map(c => ({...c, here: false}))}}));
      player({}, {hand: {}});
      const cuts = async () => {
        far.say('porter off');
        await page.until(`document.querySelector('.lost:not([hidden])')`, 6000);
      };
      const back = async () => {
        far.say('porter on');
        await page.until(`document.querySelector('.lost[hidden]')`, 9000);
      };
      const says = `document.querySelector('${top} output')?.textContent`, put = o => o.filter(q => q[0] === 'handput');
      await opens(page, 'hand');
      await press(page, 'hand.of.fit');
      await page.until(`document.querySelector('${top} input')`);
      await cuts();
      await slide(page, `${top} input`, 1);
      await sleep(200);
      await slide(page, `${top} input`, 2.4);
      await sleep(2500);
      check(await page.run(says) === '2.4 %', `handlost: it stays where the finger left it: ${await page.run(says)}`);
      await does(far, 'handlost: the last value, once, when the player is back', o => same(put(o), [['handput', 'screen.top', '2.4']]), back, 1500);
      await cuts();
      await slide(page, `${top} input`, 3);
      await sleep(20500);
      await does(far, 'handlost: nothing of long ago', o => !put(o).length, back, 1500);
      check(await page.until(`${says} === '0.0 %'`), `handlost: and it is as the player has it: ${await page.run(says)}`);
      // (one that was on its way: nobody knows whether it was done, and a value can be put twice)
      far.kodi('slow 211 1500');
      await does(far, 'handlost: one that is done, and whose answer is cut', o => same(put(o), [['handput', 'screen.top', '1.6']]), async () => {
        await slide(page, `${top} input`, 1.6);
        await sleep(300);
        await cuts();
      }, 2000);
      far.kodi('slow 211 0');
      await does(far, 'handlost: what was on its way, again', o => same(put(o), [['handput', 'screen.top', '1.6']]), back, 1500);

      // ---- a slider, that shows what the player says as soon as no finger is at it
      const black = `main [data-id="black"]`, was = `window.was`;
      await press(page, 'hand.of.screen');
      await page.until(`document.querySelector('${black} input')`);
      await cuts();
      await slide(page, `${black} input`, .5);
      await page.run(`${was} = [document.querySelector('${black} output').textContent], new MutationObserver(() => ${was}.push(document.querySelector('${black} output').textContent)).observe(document.querySelector('${black}'), {subtree: true, childList: true, characterData: true, attributes: true}), 1`);
      await sleep(1700);
      await does(far, 'handlost: another one', o => same(put(o).map(q => q[2]), ['0.5']), back, 1000);
      check((await page.run(was)).every(v => v === '+0.5 %'), `handlost: it does not go back to go there again: ${await page.run(was)}`);

      // ---- the lines of a film that is searched
      await press(page, 'hand.of.film');
      const shown = `[...document.querySelectorAll('main .bend .dot')].some(d => /on your display/.test(d.getAttribute('aria-valuetext')))`;
      check(await page.until(shown), 'handlost: what a point does, on this display');
      far.kodi('comes 213 nothing');
      check((await later(far, 1500)).some(o => o[0] === 'handlines') && await page.run(shown), 'handlost: with no picture for a moment, what there is stays');
      far.tell('pic', 3, pic({v: 6, route: 'dvtv'}));
      check(await page.until(`!(${shown})`), 'handlost: and goes where Hades does not fit the film');

      // ---- why something does nothing, only where it is known
      const why = JSON.stringify(T['hand.why.tv']), told = `document.querySelector('main').innerText.includes(${why})`;
      far.tell('pic', 3, pic({v: 7, route: 'dvtv'}));
      check(await page.until(told), 'handlost: the TV makes it');
      far.tell('pic', 3, pic({v: 8, route: ''}));
      check(await page.until(`!(${told})`), 'handlost: nothing is said of a film that has no picture yet');
      return [page];
    },
    /** What the display does not get right: its values, the white over greys that are put up for it, the greys and the colours of a meter */
    async display(far, browser) {
      const page = await enters(far, await browser.page(), 3), {fine} = {fine: name => `main [data-id="${name}"]`};
      film(far);
      const all = await house(far, browser, 0, a => ({...a, 210: byHand(0, {curves: []})})), player = hand.player(far, 0, {curves: []});
      await opens(page, 'hand');
      await press(page, 'hand.of.screen');
      check(await page.until(`document.querySelector('main.hand h1')?.textContent === ${JSON.stringify(T['hand.title.screen'])}`), 'display: it opens');
      check(await reads(page, 'main .cap', text('hand.kept', {name: 'LG TV SSCR2'})) && await page.run(`document.querySelector('main [role=radio][aria-checked=true], main .seg [aria-pressed=true]') !== null`), 'display: which one it is kept for');
      await does(far, 'display: a value, as it is moved', o => same(o.at(-1), ['handput', 'hdr.black', '0.5']), () => slide(page, `${fine('black')} input`, .5), 700);
      player({hdr: {v: {black: .5, temperature: 6300}}});
      check(await page.until(`document.querySelector('${fine('black')} output').textContent === '+0.5 %'`) && await reads(page, `${fine('temperature')} output`, '6,300 K'), 'display: and as the player has it');
      await does(far, 'display: back to the middle', [['handput', 'hdr.black', '']], () => press(page, '[data-id="black"] .link'));
      await does(far, 'display: all of it, not with one press', [['handput', 'hdr', '']], async () => {
        await press(page, 'hand.all.back');
        check(!(await later(far, 200)).some(o => o[0] === 'handput'), 'display: it is asked');
        await press(page, 'hand.back');
      });
      await press(page, 'hand.sdr');
      check(await reads(page, 'main .note', T['hand.now.hdr']), 'display: what is on is of the other kind, and that is said');
      await does(far, 'display: the same value of SDR', o => same(o.at(-1), ['handput', 'sdr.gamma', '-0.05']), () => slide(page, `${fine('gamma')} input`, -.05), 700);
      await press(page, 'hand.hdr');
      check(await page.until(`[...document.querySelectorAll('main [data-id] .help')].filter(h => h.checkVisibility()).length === 7`), 'display: what each one does, once');

      // ---- the white: a light grey, a dark one, and the end; each of them with its three colours
      const there = name => page.run(`document.querySelector('${fine(name)}').checkVisibility()`), marks = [[0, 'PLUGE'], [100.2, 'Window 10 %: 5 cd/m2 (Y 191)'], [160.2, 'Window 10 %: 50 cd/m2 (Y 450)'], [300.4, 'Window 10 %: 203 cd/m2 (Y 573)']];
      check(await there('red') && await there('redlow'), 'display: the white by hand, all of it');
      await does(far, 'display: the light grey is put up', [['pattern', 2]], () => press(page, 'white.start'));
      await does(far, 'display: at its place', [['seekto', 302]], async () => {
        far.tell('pic', 3, pic({v: 8, try: {}, pattern: 2}));
        far.tell('marks', 1, marks);
        await reads(page, 'main .note', T['white.high']);
      }, 700);
      check(await there('red') && !await there('redlow'), 'display: with the colours of the light');
      await does(far, 'display: and then the dark one', [['seekto', 102]], () => press(page, 'white.next'), 700);
      check(await reads(page, 'main .note', T['white.low']) && !await there('red') && await there('redlow'), 'display: with those of the dark');
      far.tell('marks', 1, marks.map(m => [...m]));
      check(!(await later(far, 500)).some(o => o[0] === 'seekto'), 'display: and it does not go there again by itself');
      await does(far, 'display: its end', [['pattern', 0]], () => press(page, 'test.end'));
      far.tell('pic', 3, pic({v: 9, try: {}}));
      check(await page.until(`document.querySelector('${fine('red')}').checkVisibility() && document.querySelector('${fine('redlow')}').checkVisibility()`), 'display: and all of them again');
      far.kodi('comes 136 nothing');
      await far.sure();
      await press(page, 'white.start');
      check(await says(page, 'test.missing') && !await seen(page, 'white.high'), 'display: a PC without the test pictures says so');

      // ---- the greys and the colours of a meter
      check(await reads(page, 'main [role=radio] b', 'Night.cal') && !await page.run(`[...document.querySelectorAll('main [role=radio] b')].some(b => b.textContent === 'C5 HDR.cube')`), 'display: a table of greys can be what has only a curve');
      await does(far, 'display: a table of greys', [['handput', 'greys.hdr', 'Night.cal']], () => page.run(`[...document.querySelectorAll('main [role=radio]')].find(r => r.textContent.startsWith('Night.cal')).click()`));
      player({hdr: {greys: 'Gone.cal'}});
      check(await reads(page, 'main [role=radio][aria-checked=true]', text('lut.now.unreadable', {name: 'Gone.cal'})), 'display: one that is not there any more is said');
      const xy = `main .xy input`, use = `(() => [...document.querySelectorAll('main button')].filter(b => b.textContent === ${JSON.stringify(T['colours.use'])}).at(-1).click())()`;
      const type8 = numbers => page.run(`document.querySelectorAll('${xy}').forEach((i, n) => i.value = ${JSON.stringify(numbers)}[n])`);
      const mine = ['0,68', '0.32', '0.265', '0.69', '0.15', '0.06', '0.3127', '0.329'];
      check((await page.run(`[...document.querySelectorAll('${xy}')].map(i => i.value).join()`)) === '0.6400,0.3300,0.3000,0.6000,0.1500,0.0600,0.3127,0.3290', 'display: the colours of the films, where none were measured');
      await does(far, 'display: its colours, also with commas', [['handput', 'colours', '0.6800 0.3200 0.2650 0.6900 0.1500 0.0600 0.3127 0.3290']], async () => {
        await type8(mine);
        await page.run(use);
      });
      await does(far, 'display: what is no number is not sent', [], async () => {
        await type8([...mine.slice(0, 7), 'x']);
        await page.run(use);
        check(await reads(page, 'main .note', T['colours.numbers']), 'display: and it says so');
      });
      gives(far, '211', {ok: false, why: 'its colours are not a triangle'});
      await far.sure();
      await type8(mine);
      await page.run(use);
      check(await reads(page, 'main .note', T['colours.not']) && await reads(page, 'main .note small', 'not a triangle'), 'display: those that no display has are refused, with why');
      player({hdr: {v: {}, bad: true}, colours: mine.map(v => +v.replace(',', '.'))}, {hand: {fine: {s: 'gpu'}, greys: {s: 'tv'}}});
      check(await reads(page, 'main .note', T['hand.fine.bad']) && await reads(page, 'main .note', T['hand.why.gpu']) && await reads(page, 'main .note', T['hand.why.tv']), 'display: what is wrong, each thing in its place');
      gives(far, '211', 'null');
      await does(far, 'display: and those that it says itself', [['handput', 'colours', '']], () => press(page, 'colours.none'));
      far.kodi('comes 210 nothing');
      far.tell('lut', 3, {...LUT(0), h: 99});
      check(await reads(page, 'main .note', T['hand.cannot']), 'display: a PC that cannot says so');
      return [page];
    },
    /** The shape of the screen: its drawing, that goes with the finger, what is told to the player and what it says */
    async fit(far, browser) {
      const page = await enters(far, await browser.page(), 3), there = {curves: []};
      film(far);
      await house(far, browser, 0, a => ({...a, 210: byHand(0)}));
      const player = hand.player(far, 0, there);
      const box = what => page.run(`(() => { const e = document.querySelector('main .frame ${what}'); return !e?.checkVisibility() ? null : ['left', 'top', 'width', 'height'].map(k => +parseFloat(e.style[k]).toFixed(1)); })()`);
      const film1 = () => box('.screen'), sees = more => page.until(`document.querySelector('main .frame + .lines + .cap')?.textContent === ${JSON.stringify(text('fit.size', {of: '3,840 × 2,160', ...more}))}`);
      const line = k => `main [data-id="${k}"] input`;
      await opens(page, 'hand');
      await press(page, 'hand.of.fit');
      check(await page.until(`document.querySelector('main.hand h1')?.textContent === ${JSON.stringify(T['fit.title'])}`), 'fit: it opens');
      check(await reads(page, 'main .frame + .lines + .cap', text('fit.none', {of: '3,840 × 2,160'})) && !await seen(page, 'fit.back') && !await seen(page, 'Its place') && !await seen(page, 'Make native Dolby Vision smaller'), 'fit: none was set, and nothing is asked for that does nothing');
      check(await page.until(`document.querySelector('main .frame .screen:not([data-empty])')`) && near(await film1(), [0, 12.8, 100, 74.4], .1), `fit: the film where the player has it: ${await film1()}`);
      const offers = await page.run(`[...document.querySelectorAll('main .pills button')].map(b => b.textContent)`);
      check(same(offers, ['The whole picture', '1.85:1', '2.00:1', '2.20:1', '2.35:1', '2.37:1', '2.39:1', '2.40:1', '2.55:1', '2.76:1']), `fit: the shapes of the TV, as it writes them: ${offers}`);
      await does(far, 'fit: a shape', [['handput', 'screen.shape', '276']], () => press(page, '2.76:1'), 500);
      check(near(await film1(), [6.7, 17.8, 86.5, 64.4], .15), `fit: the film goes there at once: ${await film1()}`);
      check(await sees({w: '3,840', h: '1,391'}), 'fit: how much of the picture that is');
      const [low, end] = await page.run(`(() => { const f = document.querySelector('main .frame').getBoundingClientRect(), w = document.querySelector('main .frame .words').getBoundingClientRect();
        return [(w.bottom - f.top) / f.height, (w.left + w.right) / 2 - f.left - f.width / 2]; })()`);
      check(near(await box('.menus'), [17.8, 17.8, 64.4, 64.4], .15) && Math.abs(low - (.822 - .05)) < .004 && Math.abs(end) < 1, `fit: and where the menus and the subtitles go: ${await box('.menus')} ${low} ${end}`);
      far.tell('lut', 3, {...LUT(0), h: 7});
      gives(far, '210', byHand(0, {screen: {shape: 276}}));
      far.tell('lut', 3, {...LUT(0), h: 8});
      await sleep(1700);
      check(near(await film1(), [0, 12.8, 100, 74.4], .1), `fit: and in the end, it is where the player says: ${await film1()}`);
      await does(far, 'fit: its place, once it has one', [['handput', 'screen.at', '1']], () => press(page, 'At the top'), 500);
      check(near(await film1(), [6.7, 0, 86.5, 64.4], .15), `fit: at the top: ${await film1()}`);

      // ---- another shape, and what is none
      const type = what => page.run(`(() => { const i = document.querySelector('main .lit input'); i.value = ${JSON.stringify(what)}; i.dispatchEvent(new Event('change', {bubbles: true})); })()`);
      await does(far, 'fit: one that is typed, also with a comma', [['handput', 'screen.shape', '237']], () => type('2,37'), 400);
      await does(far, 'fit: and as it is written', [['handput', 'screen.shape', '241']], () => type('2.41:1'), 400);
      check(await page.until(`[...document.querySelectorAll('main .pills button')].some(b => b.textContent === '2.41:1' && b.ariaPressed === 'true')`), 'fit: it is among the others, and it is the one');
      await does(far, 'fit: what no screen has is not sent', [], async () => {
        for (const no of ['5', '0.5', 'wide']) {
          await type(no);
          check(await reads(page, 'main .note', T['fit.wrong']), `fit: and it says so: ${no}`);
        }
      }, 300);

      // ---- the edges
      await does(far, 'fit: an edge, as it is moved', o => same(o.at(-1), ['handput', 'screen.left', '3.5']), () => slide(page, line('left'), 3.5), 700);
      check(await reads(page, 'main [data-id="left"] output', '3.5 %'), 'fit: with its number');
      check((await page.run(`[...document.querySelectorAll('main [data-id]:not([data-id=smaller]) .help')].filter(h => h.checkVisibility()).length`)) === 1, 'fit: what an edge is, once');
      const [up, down] = await page.run(`(() => { document.querySelector('${line('right')}').scrollIntoView({block: 'end'}); const r = document.querySelector('main .frame').getBoundingClientRect(); return [r.top, innerHeight - r.bottom]; })()`);
      check(up >= 0 && down > 0, `fit: the drawing stays in sight of what is moved: ${up}, ${down}`);
      there.screen = {shape: 239, left: 3.5, top: 2};
      player();
      await sleep(1700);
      check(await sees({w: '3,706', h: '1,550'}), 'fit: and as the player has it');
      check(await page.run(`document.querySelector('${line('top')}').value === '2' && document.querySelector('main .lit input').value === ''`), 'fit: each value in its place');

      // ---- a film that goes out as it is, a TV without a film, and back to the whole
      player({}, {hand: {screen: {s: 'stays'}}});
      check(await reads(page, 'main .note', T['fit.stays']), 'fit: a film that stays where it is, and what can be done');
      const was = await film1(), small = `[...document.querySelectorAll('main .row[role=switch]')].find(b => b.textContent.includes('Make native Dolby Vision smaller'))`;
      check(await page.run(`${small}?.ariaChecked === 'false' && ${small}.closest('.set')?.querySelector('.help')?.textContent.startsWith('For a film in native Dolby Vision')`), 'fit: and what makes it go in too is off, with what it does');
      await does(far, 'fit: a film made smaller', [['handput', 'screen.smaller', '1']], () => press(page, 'Make native Dolby Vision smaller'), 500);
      check(await page.run(`${small}.ariaChecked === 'true'`), 'fit: and it shows at once');
      there.screen = {...there.screen, smaller: 1};
      player({}, {hand: {screen: {s: 'smaller'}}});
      check(await reads(page, 'main .note', T['fit.smaller']) && await page.until(`${small}.ariaChecked === 'true'`), 'fit: it goes in, and what is lost');
      await sleep(1700);
      await does(far, 'fit: an edge, with that film in it', o => same(o.at(-1), ['handput', 'screen.top', '3']), () => slide(page, line('top'), 3), 500);
      check(!near(await film1(), was, .1), 'fit: and it goes with the finger');
      player({}, {hand: {screen: {s: 'stayssmooth'}}});
      check(await reads(page, 'main .note', T['fit.notsmooth']), 'fit: one that did not play smoothly there, back where it was');
      await sleep(1700);
      await does(far, 'fit: and off again', [['handput', 'screen.smaller', '']], () => press(page, 'Make native Dolby Vision smaller'), 500);
      there.screen = {...there.screen, smaller: 0};
      player({}, {hand: {screen: {s: 'stays'}}});
      await sleep(1700);
      await does(far, 'fit: an edge of it', o => same(o.at(-1), ['handput', 'screen.top', '6']), () => slide(page, line('top'), 6), 500);
      check(near(await film1(), was, .1), 'fit: that film does not move');
      player({}, {hand: {screen: {s: 'novideo'}}});
      idle(far);
      check(await page.until(`document.querySelector('main .frame .menus:not(.only)')?.checkVisibility()`) && !await film1() && !await page.run(`!!document.querySelector('main .note')`), `fit: with no film, the menus, and no complaint: ${await film1()} ${await page.run(`document.querySelector('main .note')?.textContent`)}`);
      await sleep(1700);
      const m = await box('.menus');
      check(near([m[2], m[3]], [71.8, 71.8], .2) && near([m[0] + m[2] / 2], [3.5 + 96.5 / 2], .1), `fit: they keep their proportions, in the middle of it: ${m}`);
      await does(far, 'fit: the whole picture again', [['handput', 'screen', '']], () => press(page, 'fit.back'));
      check(await reads(page, 'main .frame + .lines + .cap', text('fit.none', {of: '3,840 × 2,160'})), 'fit: and it shows at once');
      gives(far, '211', 'null');

      // ---- the numbers, against those of the player (shapes.txt)
      const all = readFileSync(join(import.meta.dirname, 'shapes.txt'), 'utf8').trim().split('\n').map(l => l.split(' ').map(Number));
      const far1 = await page.run(`(async all => { const {seen} = await import('/fit.js'); return all.map(([shape, at, top, bottom, left, right, w, h, x1, y1, x2, y2, ...is]) =>
        Math.max(...seen({shape, at, top, bottom, left, right}, [w, h, ...[x1 / w, y1 / h, x2 / w, y2 / h].map(v => v * 1000)]).map((v, i) => Math.abs(v / 1000 * (i % 2 ? h : w) - is[i])))); })(${JSON.stringify(all)})`);
      check(far1.length === 288 && Math.max(...far1) <= 3, `fit: what is drawn is what the TV does, within the pixels that it rounds to: ${Math.max(...far1)}`);
      return [page];
    },
    /** What the page works out by itself while a finger moves, against what the player draws: curves.txt and pixels.txt */
    async handnumbers(far, browser) {
      const page = await enters(far, await browser.page(), 3), here = import.meta.dirname;
      const read = name => readFileSync(join(here, name), 'utf8').trim().split('\n').map(l => l.split(name === 'curves.txt' ? '\t' : ' '));
      const curves = await page.run(`(async all => { const s = await import('/shape.js'); return all.map(([text, most, peak, taken, values]) => {
        const [way, drawn, points, name] = text.split('|'), curve = {fixed: way === 'fixed', peak: +drawn, p: points.split(',').map(one => one.split(':').map(Number))};
        const ok = s.rises(curve.p) && !s.dark(curve), f = curve.fixed ? s.fixedOn(curve, s.pq(+peak)) : s.before(curve, s.pq(+most));
        const again = s.typed(s.listed(curve.p));
        return {ok: ok === (taken === 'yes'), same: s.written(curve, name) === text, again: !ok || JSON.stringify(again) === JSON.stringify(curve.p),
          far: taken === 'yes' ? Math.max(...values.split(' ').map((v, i) => Math.abs(v - f(i / 32)))) : 0}; }); })(${JSON.stringify(read('curves.txt'))})`);
      check(curves.length === 120 && curves.every(one => one.ok), 'numbers: a curve that the player does not take is not sent');
      check(curves.every(one => one.same), 'numbers: and one is written as it writes it');
      const most = Math.max(...curves.map(one => one.far));
      check(most < 2e-6, `numbers: what is drawn while a finger moves is what the player draws: ${most}`);
      check(curves.every(one => one.again), 'numbers: the points taken somewhere else, and brought back');
      const lights = await page.run(`(async all => { const s = await import('/shape.js'); return all.map(([white, knee, top, light, ...pixel]) => {
        const at = more => s.lightOf(pixel.map(v => Math.max(0, Math.min(255, v + more))), [white, knee, top]), {light: is, over} = at(0);
        return {light, is, over, good: over ? light >= is * .98 : light >= at(-1).light * .99 - .01 && (light <= at(1).light * 1.01 + .01 || at(1).over)}; }); })(${
        JSON.stringify(read('pixels.txt').map(l => l.map(Number)))})`);
      const wrong = lights.filter(one => !one.good);
      check(lights.length === 87 && lights.some(one => one.over) && !wrong.length, `numbers: the light of a place of the small picture: ${JSON.stringify(wrong.slice(0, 3))}`);
      const list = await page.run(`(async () => { const {typed} = await import('/shape.js'); return ['1 2\\n100 120', '1;1', '0 0\\n0,5 0,4\\n100 90,5', '100,120\\n1,1',
        '# nits\\n5:8\\n100:130', '1 1\\n1 2', '5 9\\n100 3', 'hello', '1 2 3', '', '1 1\\n20000 1', '-1 2\\n100 120', '1e2 120'].map(typed); })()`);
      check(same(list, [[[1, 2], [100, 120]], null, [[.5, .4], [100, 90.5]], [[1, 1], [100, 120]], [[5, 8], [100, 130]], null, null, null, null, null, null, null, [[100, 120]]]),
        `numbers: a list of points, however it is written: ${JSON.stringify(list)}`);
      const grey = await page.run(`(async () => { const s = await import('/shape.js'); return [...s.side(.3127, .329), ...s.side(.3127, .329, 1000), s.nits(s.pq(203)), s.pq(100), s.pq(1e4)]; })()`);
      check(grey.slice(0, 4).every(v => Math.abs(v) < 1e-3) && Math.abs(grey[4] - 203) < 1e-6 && Math.abs(grey[5] - .508078) < 1e-5 && grey[6] === 1,
        `numbers: white is grey, and 100 nits are where ST 2084 has them: ${grey}`);
      return [page];
    },
    /** The curve by hand in Picture tuning, where it is chosen and stays, and what goes with it */
    async tuninghand(far, browser) {
      const page = await enters(far, await browser.page(DESK), 4), {sent, dots} = hand;
      film(far);
      await house(far, browser, 0, a => ({...a, 210: byHand(0, {curves: hand.kept(0)})}));
      await section(page, 'tuning', '.st-body');
      const bends = `[...document.querySelectorAll('.st-mid .bend')].some(b => b.checkVisibility())`;
      check(!await page.run(bends) && !await seen(page, 'hand.add') && !await seen(page, 'hand.spot.how.pc'), 'tuning: the measured curve, for who has asked for nothing else');
      await press(page, 'tuning.hand');
      check(await page.until(bends) && !await seen(page, 'curve.what'), 'tuning: the one that is drawn, in its place');
      await page.go(URL_);
      await phase(page, 'in');
      check(await page.until(bends), 'tuning: and it stays so in this browser');
      await later(far, 900);
      const box = await (async () => (await dots(page), hand.box(page)))(), at = [box[0] + (box[2] - box[0]) * .55, box[1] + (box[3] - box[1]) * .4];
      await does(far, 'tuning: a point', o => sent(o.at(-1))?.p.length === 1, () => mouse(page, [at], 2), 700);
      check(near((await dots(page))[0], at), `tuning: where it was clicked: ${await dots(page)} ${at}`);
      const said = `document.querySelector('.st-left .stage + .cap').textContent`, r = await page.run(`(() => { const r = document.querySelector('.st-left .screen canvas').getBoundingClientRect(); return [r.left + r.width * .7, r.top + r.height * .6]; })()`);
      hand.goes(far, 9);
      await page.until(`document.querySelector('.st-left .screen:not([data-empty])')`);
      await mouse(page, [r]);
      check(await page.until(`${said}.startsWith('There, ')`), `tuning: the light of a place of the picture: ${await page.run(said)}`);
      await press(page, 'hand.shape');
      check(await page.until(`document.querySelector('.st-right [data-id="videoscreen.hadesmapmidtones"]')?.checkVisibility()`), 'tuning: the light, in the settings beside it');
      await press(page, 'tuning.colour');
      check(await page.until(`document.querySelector('.st-right .wheel')?.checkVisibility() && document.querySelector('.st-right [data-id="videoscreen.hadessaturation"]')`), 'tuning: and the colours');
      check(await page.run(`document.documentElement.scrollHeight <= innerHeight && document.documentElement.scrollWidth <= innerWidth`), 'tuning: still in one screen');
      await press(page, 'tuning.measured');
      check(await page.until(`!(${bends})`), 'tuning: and the measured one again');
      return [page];
    },
    async library(far, browser) {
      const page = await enters(far, await browser.page(), 2);
      film(far);
      await house(far, browser);
      await section(page, 'library');
      check(await page.text('h1') === T['lib.what'], 'library: its question');
      check(await page.until(`document.querySelectorAll('.shelf').length === 2 && document.querySelectorAll('.card img').length > 2`), 'library: its rows and their pictures');
      check(await page.run(`document.querySelector('.card small').textContent`) === '48 min left', 'library: how much is left of one');
      await does(far, 'library: a film goes on where it was', [['play', 1]], async () => {
        await touch(page, '.card');
        check(await reads(page, '.sheet .plot', 'lighthouse') && await page.until(`document.querySelector('.sheet .ph img')`), 'library: what it is about');
        await touch(page, 'lib.go');
      });
      check(await page.until(`document.querySelector('main.now')`), 'library: and the page goes to what plays');
      await section(page, 'library');
      await does(far, 'library: from the start', [['playanew', 1]], async () => {
        await press(page, '.card');
        await press(page, 'lib.anew');
      });
      await section(page, 'library');
      await does(far, 'library: after what plays', [['next', 2]], async () => {
        await press(page, 'The salt road');
        await press(page, 'lib.next');
      });
      check(await says(page, 'lib.nexted'), 'library: it says so');
      await does(far, 'library: what is proposed, yes and no', [['proposal', 1], ['proposal', -1]], async () => {
        await press(page, 'lib.yes', {name: 'Paper lanterns'});
        await sleep(100);
        await press(page, 'remove.this', {name: 'Paper lanterns'});
      });
      await does(far, 'library: what comes next, now or never', [['queueplay', 4], ['queueout', 4]], async () => {
        await press(page, 'lib.now', {name: 'A house in the wind'});
        await sleep(100);
        await press(page, 'remove.this', {name: 'A house in the wind'});
      });
      await does(far, 'library: a search', [['find', 'salt']], async () => {
        await page.tap('#find-film');
        await page.type('salt');
        check(await reads(page, 'h2', 'Found: 4'), 'library: what it finds');
      }, 600);
      await does(far, 'library: in the add-ons, on the TV', [['findthere', 'salt']], () => press(page, 'lib.there'));
      check(await page.until(`document.querySelector('main.remote')`), 'library: and it is chosen there with the remote');
      // who has neither a library nor anything on Home: what there is is said, and nothing is broken
      gives(far, '112', []);
      far.tell('next', 1, {items: [], asks: []});
      await section(page, 'library');
      check(await reads(page, 'main p', T['lib.empty']) && await reads(page, 'main .row', T['lib.queue.none']), 'library: with nothing in it');
      return [page];
    },

    /** The order of what comes next: a place at a time, with a finger, with the mouse and with the keyboard; and the list that changes meanwhile */
    async sorts(far, browser) {
      const film5 = (id, t) => ({id, t, dir: false, art: false, show: '', ep: '', y: 2020 + id, at: 0, of: 6900, seen: false});
      const [wind, salt, light, paper, bell] = [film5(4, 'A house in the wind'), film5(2, 'The salt road'), film5(1, 'First light'), film5(3, 'Paper lanterns'), film5(5, 'The bell')];
      const tells = (...items) => far.tell('next', 1, {items, asks: []});
      const order = page => page.run(`[...document.querySelectorAll('[data-at] b')].map(b => b.textContent[0] === 'T' ? b.textContent[4] : b.textContent[0]).join('')`);
      const is = (page, want, ms) => page.until(`[...document.querySelectorAll('[data-at] b')].map(b => b.textContent[0] === 'T' ? b.textContent[4] : b.textContent[0]).join('') === '${want}'`, ms);
      const grip = (page, i) => page.run(`(() => { const r = document.querySelector('[data-at="${i}"] .grip').getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; })()`);
      const page = await enters(far, await browser.page(), 2);
      film(far);
      await house(far, browser);
      tells(wind, salt, light, paper, bell);
      await section(page, 'library');
      check(await is(page, 'AsFPb'), `sorts: the titles in their order: ${await order(page)}`);
      check(await page.run(`!document.querySelector('.sorts') && document.querySelectorAll('[data-at] .round').length === 10`), 'sorts: the lines are as always until it is asked for');
      await touch(page, 'lib.order');
      check(await page.until(`document.querySelectorAll('.sorts').length === 5 && document.querySelectorAll('[data-at] .round').length === 10`), 'sorts: each one with its buttons and where to take it from');
      check(await page.run(`[...document.querySelectorAll('[data-at] .round')].map((b, i) => b.disabled ? i : '').join('')`) === '09', 'sorts: the first one does not go up, nor the last one down');
      check(await page.run(`document.querySelector('[data-k="down 1"]').ariaLabel`) === `${T['rule.down']}: The salt road`, 'sorts: a button says what it moves');
      const out = await page.run(LAYOUT);
      check(out.length === 0, `sorts: ${out.join('; ')}`);
      const title = await page.run(`document.querySelector('[data-at] .m').clientWidth`);
      check(title >= 150, `sorts: room for the title on a phone: ${title}`);

      // one place at a time: seen at once, though the player has not said it, and said to who hears the page
      await does(far, 'sorts: up by one place', [['queuemove', '1 2 4 0']], async () => {
        await page.tap('[data-k="up 2"]');
        check(await is(page, 'AFsPb', 250), `sorts: it is seen at once: ${await order(page)}`);
      });
      check(await page.run(`[...document.querySelectorAll('main .sr')].some(e => e.role === 'status' && e.textContent === 'First light: 2 of 5')`), 'sorts: where it is now, for who hears it');
      await sleep(900);
      check(await order(page) === 'AFsPb', 'sorts: and stays so until the player says it');
      tells(wind, light, salt, paper, bell);
      await far.sure();
      await does(far, 'sorts: two at once', [['queuemove', '1 1 2 2'], ['queuemove', '1 2 3 3']], async () => {
        await page.run(`document.querySelector('[data-k="down 1"]').click(); document.querySelector('[data-k="down 2"]').click();`);
        await sleep(100);
        tells(wind, salt, light, paper, bell);
        await sleep(400);
        check(await order(page) === 'AsPFb', `sorts: not what the player says half way: ${await order(page)}`);
      });
      tells(wind, salt, paper, light, bell);
      await far.sure();
      await does(far, 'sorts: there and back', [['queuemove', '2 1 3 2'], ['queuemove', '2 2 4 0']], async () => {
        await page.run(`document.querySelector('[data-k="down 1"]').click(); document.querySelector('[data-k="up 2"]').click();`);
        await sleep(100);
        tells(wind, paper, salt, light, bell);
        await sleep(400);
        check(await order(page) === 'AsPFb', `sorts: there and back, and not what the player says on the way: ${await order(page)}`);
      });
      tells(wind, salt, paper, light, bell);
      await far.sure();

      // with the keyboard: it stays with the title that it moves
      await page.run(`document.querySelector('[data-k="up 2"]').focus()`);
      await does(far, 'sorts: with the keyboard', [['queuemove', '3 2 4 0']], () => page.key('Enter'));
      check(await page.run(`document.activeElement.dataset.k`) === 'up 1', `sorts: the keyboard goes with it: ${await page.run(`document.activeElement.dataset.k`)}`);
      tells(wind, paper, salt, light, bell);
      await far.sure();
      await does(far, 'sorts: to the first', [['queuemove', '3 1 0 0']], () => page.key('Enter'));
      check(await page.run(`document.activeElement.dataset.k`) === 'down 0', `sorts: and turns round at the end: ${await page.run(`document.activeElement.dataset.k`)}`);
      tells(paper, wind, salt, light, bell);
      await far.sure();
      check(await page.until(`document.activeElement.dataset.k === 'down 0'`), 'sorts: and is not lost when the player says it');

      // with a finger, and the list as it was
      let [from, to] = [await grip(page, 4), await grip(page, 1)];
      await does(far, 'sorts: dragged up', [['queuemove', '5 4 3 0']], () => page.drag([from], [[to[0], to[1] - 14]], {before: async () => {
        check(await page.run(`document.querySelector('.lifted b').textContent`) === 'The bell', 'sorts: the line follows the finger');
        await page.shot(join(pictures, '390-sorts-drag.png'));
      }}));
      check(await is(page, 'PbAsF', 250), `sorts: and stays where it is left: ${await order(page)}`);
      tells(paper, bell, wind, salt, light);
      await far.sure();
      await does(far, 'sorts: left where it was', [], async () => {
        [from, to] = [await grip(page, 2), await grip(page, 2)];
        await page.drag([from], [[to[0], to[1] + 12]]);
      });
      // ... and one that changes under the finger: the first one begins, and another title is added
      await does(far, 'sorts: the list changes meanwhile', [['queuemove', '4 1 2 2']], async () => {
        [from, to] = [await grip(page, 2), await grip(page, 3)];
        await page.drag([from], [[to[0], to[1] + 14]], {before: async () => {
          tells(bell, wind, salt, light, paper);
          await far.sure();
          await sleep(400);
          check(await order(page) === 'PbAsF', `sorts: nothing changes under a finger: ${await order(page)}`);
        }});
        check(await is(page, 'bsAFP', 300), `sorts: and then it is among those that there are: ${await order(page)}`);
      });
      tells(bell, salt, wind, light, paper);
      await far.sure();
      await does(far, 'sorts: what goes away under the finger', [], async () => {
        [from, to] = [await grip(page, 0), await grip(page, 3)];
        await page.drag([from], [to], {before: async () => {
          tells(salt, wind, light, paper);
          await far.sure();
          await sleep(200);
        }});
        check(await is(page, 'sAFP', 300), `sorts: is gone: ${await order(page)}`);
      });

      // what the player says that it did and never shows: what there is comes back by itself
      await does(far, 'sorts: said to be done', [['queuemove', '2 0 4 1']], () => page.tap('[data-k="down 0"]'));
      check(await is(page, 'AsFP', 300) && await is(page, 'sAFP', 4000), `sorts: and not seen in the list, it is as it was: ${await order(page)}`);

      // what the player does not do: it says so, and shows what there is
      far.kodi('comes 215 nothing');
      await far.sure();
      await touch(page, `${T['rule.down']}: The salt road`);
      check(await says(page, 'lib.gone'), 'sorts: the title is not there any more');
      check(await is(page, 'sAFP', 1000), `sorts: and the list is what there is: ${await order(page)}`);
      far.kodi('comes 215 done');

      // the same film twice: the one that is moved
      tells(salt, wind, salt, paper);
      await far.sure();
      await is(page, 'sAsP');
      await does(far, 'sorts: the same film twice', [['queuemove', '2 2 0 0']], async () => {
        [from, to] = [await grip(page, 2), await grip(page, 0)];
        await page.drag([from], [[to[0], to[1] - 20]]);
      });
      tells(salt);
      check(await page.until(`!document.querySelector('.sorts') && !document.querySelector('[data-k=sort]')`), 'sorts: with one title there is no order');

      // a long list, longer than the screen: the page goes along
      tells(...Array.from({length: 20}, (_, i) => film5(20 + i, `Film ${i}`)));
      await far.sure();
      await touch(page, 'lib.order');
      await page.run(`document.querySelector('[data-at="2"]').scrollIntoView({block: 'center'})`);
      await does(far, 'sorts: as far as the end of a long list', o => o.length === 1 && o[0][1] === '22 2 39 19', async () => {
        from = await grip(page, 2);
        await page.drag([from], [[from[0], 830]], {before: () => page.until(`document.querySelector('[data-at="19"]').getBoundingClientRect().bottom < 820`, 9000)});
      }, 600);

      const desk = await enters(far, await browser.page(DESK), 2);
      tells(wind, salt, light, paper);
      await section(desk, 'library');
      await is(desk, 'AsFP');
      await press(desk, 'lib.order');
      await desk.until(`document.querySelector('.grip')`);
      await does(far, 'sorts: with the mouse', [['queuemove', '4 0 1 2']], async () => {
        [from, to] = [await grip(desk, 0), await grip(desk, 2)];
        await mouse(desk, [from, [to[0], to[1] + 10]]);
      });
      check(await desk.run(`getSelection().toString()`) === '', 'sorts: and no text is chosen on the way');
      await press(desk, 'done');
      check(await desk.until(`!document.querySelector('.sorts') && document.querySelectorAll('[data-at] .round').length === 8`), 'sorts: and the lines are as always');

      const guest = await enters(far, await browser.page(), 1);
      await section(guest, 'library');
      check(await guest.until(`document.querySelectorAll('[data-at]').length === 4`) && await guest.run(`!document.querySelector('[data-at] button, [data-k=sort]')`), 'sorts: a guest only sees the order');
      return [page, desk, guest];
    },

    async proposes(far, browser) {
      const page = await enters(far, await browser.page(), 1);
      film(far);
      await house(far, browser);
      await section(page, 'library');
      check(await page.text('h1') === T['lib.guest'], 'proposes: the page of a guest');
      check(await page.run(`![...document.querySelectorAll('main .round')].length`), 'proposes: the queue is only to be seen');
      await does(far, 'proposes: one', [['next', 2]], async () => {
        await press(page, 'The salt road');
        check(await page.until(`[...document.querySelectorAll('.sheet .btn')].map(b => b.innerText).join() === '${T['lib.propose']}'`), 'proposes: and nothing else can be done with it');
        await press(page, 'lib.propose');
      });
      check(await says(page, 'lib.proposed'), 'proposes: it says so');
      far.kodi('comes 117 busy');
      await far.sure();
      await press(page, 'Paper lanterns');
      await press(page, 'lib.propose');
      check(await says(page, 'lib.enough'), 'proposes: too many');
      return [page];
    },

    async film(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      await house(far, browser);
      await section(page, 'now');
      check(await reads(page, '.row', 'Dolby TrueHD Atmos · 7.1 · original'), 'film: its sound track, said once');
      await does(far, 'film: another sound track', [['audio', 1]], async () => {
        await press(page, 'track.audio');
        await press(page, 'Spanish');
      });
      await page.key('Escape');
      await does(far, 'film: subtitles, and later', [['subtitle', 1], ['subtitledelay', 100], ['subtitledelay', 200], ['subtitle', -1]], async () => {
        await press(page, 'track.subs');
        await press(page, 'English');
        await sleep(100);
        await press(page, 'subs.more');
        await sleep(100);
        await press(page, 'subs.more');
        check(await reads(page, '.sheet .big3', '+0.2 s'), 'film: how much later');
        await press(page, 'subs.off');
      });
      await does(far, 'film: other subtitles', [['subtitlesearch'], ['subtitletake', 1]], async () => {
        await press(page, 'subs.search');
        check(await reads(page, '.sheet', T['subs.waits']), 'film: it is looking for them');
        far.tell('subs', 2, {n: 1, waits: 0, none: false, taking: -1, found: [{l: 'English', n: 'First.Light.2025', by: 'OpenSubtitles.com', sync: true},
          {l: 'Spanish', n: 'Primera.luz.2025', by: 'OpenSubtitles.com', deaf: true}]});
        await press(page, 'Primera.luz.2025');
      });
      // (they come from a site: the player says when they are there)
      const subs = more => far.tell('subs', 2, {n: 1, waits: 0, none: false, taking: -1, found: [{l: 'English', n: 'First.Light.2025', by: 'OpenSubtitles.com', sync: true},
        {l: 'Spanish', n: 'Primera.luz.2025', by: 'OpenSubtitles.com', deaf: true}], ...more});
      // (one that failed, taken again: how it ended before is not how it ends now)
      subs({took: 1, good: false});
      check(await says(page, 'subs.not'), 'film: they did not come');
      await does(far, 'film: the same subtitles again', [['subtitletake', 1]], () => press(page, 'Primera.luz.2025'));
      await page.until(`!document.querySelector('#say.on')`, 9000);
      far.tell('sleep', 2, {});
      await sleep(300);
      check(await page.run(`!document.querySelector('#say.on')`), 'film: not how it ended before');
      subs({taking: 1});
      await sleep(300);
      check(await page.run(`!document.querySelector('#say.on')`), 'film: nothing is said while they come');
      subs({took: 1, good: true});
      check(await says(page, 'subs.added'), 'film: they came');
      await does(far, 'film: turns off by itself', [['sleep', -1], ['sleep', 45]], async () => {
        await press(page, 'sleep');
        await press(page, 'sleep.chapter');
        await sleep(200);
        await press(page, 'sleep');
        await press(page, 'sleep.minutes', {n: 45});
      });
      far.tell('sleep', 2, {at: 'chapter'});
      check(await reads(page, '.row', T['sleep.chapter']), 'film: and it says when');
      await does(far, 'film: turned off, asked twice', [['rest', 2]], async () => {
        await press(page, 'power.now');
        check(await page.run(`!document.querySelector('.sheet').innerText.includes('Windows')`), 'film: what only an administrator may is not there');
        await press(page, 'power.off');
        check((await later(far, 200)).every(o => o[0] !== 'rest'), 'film: not with one press');
        await press(page, 'power.off');
      });
      // the buttons of one's own
      await press(page, 'own.add');
      await press(page, 'own.back30');
      await press(page, 'Night');
      await page.key('Escape');
      await does(far, 'film: buttons of one\'s own', [['seekby', -30], ['moment', 1]], async () => {
        await press(page, 'own.back30');
        await sleep(100);
        await press(page, 'Night');
      });
      // a file dropped on the page
      const drop = (name, body) => page.run(`(() => { const d = new DataTransfer();
        d.items.add(new File([${JSON.stringify(body)}], ${JSON.stringify(name)}));
        for (const type of ['dragenter', 'dragover', 'drop']) document.body.dispatchEvent(new DragEvent(type, {bubbles: true, cancelable: true, dataTransfer: d})); })()`);
      const subtitles = '1\n00:00:01,000 --> 00:00:02,000\nHello\n'.repeat(1500);
      await does(far, 'film: subtitles of here', o => same(o.at(-1), ['subtitleadd', 'srt', 'First light', `${subtitles.length} bytes`]) &&
        o.slice(0, -1).every(q => q[0] === 'upload'), async () => {
        await drop('First light.srt', subtitles);
        check(await reads(page, '.sheet p', 'For what is playing: First light'), 'film: it asks before');
        await press(page, 'drop.use');
      }, 900);
      await drop('holiday.zip', 'PK');
      check(await says(page, 'drop.no'), 'film: a file that is for nothing');
      const filters = 'Filter 1: ON PK Fc 100 Hz Gain -3 dB Q 1\n';
      gives(far, '146', {lowered: 0, changes: true, speakers: [{n: 'FL FR', bands: [['peak', 100, -3, 1, true]], curve: Array(97).fill(-1)}]});
      await does(far, 'film: a file of filters, only for this output', o => o.length === 2 && o[0][1] === 'look' && same(o[1].slice(0, 3), ['equalizerin', 'own', 'LG TV SSCR2']), async () => {
        await drop('Room.txt', filters);
        await press(page, 'drop.use');
        await press(page, 'eq.use.own', {name: 'LG TV SSCR2'});
      }, 900);
      return [page];
    },

    async picture(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      const all = await house(far, browser);
      far.tell('pic', 3, pic({try: {}}));
      await section(page, 'picture');
      check(await page.until(`document.querySelector('.screen:not([data-empty])') && document.querySelector('.cut').hidden`), 'picture: it is seen, and there is no other to compare');
      check(lives(await later(far, 700)).every(o => !o.before), 'picture: the other is not even asked for');
      // while it rests: what the film had last, dim, or its cover, with why and the pause that shows it; and nothing to make large
      const box = `(() => { const s = document.querySelector('.screen'), shown = e => !!e?.checkVisibility({visibilityProperty: true}); return [s.dataset.still || '', shown(s.querySelector('canvas')), shown(s.querySelector('.still')),
        s.querySelector('.why p').textContent, [...s.querySelectorAll('.why button')].filter(shown).map(b => b.textContent).join(), shown(document.querySelector('.stage .large'))]; })()`;
      const rests = {state: 'stop', late: false, lost: 0}, is = wanted => page.until(`JSON.stringify(${box}) === ${JSON.stringify(JSON.stringify(wanted))}`, 9000);
      gives(far, '216', rests);
      far.kodi('give 216.look');
      far.kodi('seen 90');
      check(await is(['last', true, false, T['screen.stop'], T.pause, false]), `picture: at rest, what there was last: ${JSON.stringify(await page.run(box))}`);
      await does(far, 'picture: and the pause that shows it', [['pauseto', 1]], () => press(page, 'pause'));
      far.tell('now', 1, {...FILM, title: 'Another film'});
      check(await is(['cover', false, true, T['screen.stop'], T.pause, false]), `picture: of another film, its cover: ${JSON.stringify(await page.run(box))}`);
      far.tell('now', 1, {...FILM, title: 'Another film', s: 'pause', speed: 0});
      gives(far, '216', all[216]);
      far.kodi('give 216.look data @FAR/look.jpg');
      far.kodi('seen 91');
      check(await page.until(`JSON.stringify(${box}).startsWith('["",true,false,"","",')`, 4000), `picture: paused, it is seen: ${JSON.stringify(await page.run(box))}`);
      far.tell('now', 1, FILM);
      await does(far, 'picture: a control tries it', o => o.length > 0 && same(o.at(-1), ['try', 'videoscreen.hadesdvblacklift', '20']), () =>
        slide(page, '[data-id="videoscreen.hadesdvblacklift"] input', 20));
      far.tell('pic', 3, pic({v: 2, try: {'videoscreen.hadesdvblacklift': 20}}));
      check(await page.until(`!document.querySelector('.cut').hidden && !document.querySelector('.save').hidden`), 'picture: before and now, and how to keep it');
      check(lives(await later(far, 900)).some(o => o.before), 'picture: the one before is asked for');
      const cut = `document.querySelector('.cut').getAttribute('aria-valuenow')`, at = +await page.run(cut);
      await page.run(`document.querySelector('.cut').focus()`);
      await page.key('ArrowRight');
      check(+await page.run(cut) > at, 'picture: the cut moves with a key');
      await does(far, 'picture: the original while it is held', o => o.length >= 3 && same(o.at(-1), ['original', 0]) && o.slice(0, -1).every(q => same(q, ['original', 1])), async () => {
        const here = await page.at('.hold');
        await page.touch('touchStart', [here]);
        await sleep(2300);
        await page.touch('touchEnd', []);
      });
      await does(far, 'picture: kept in a new profile', [['trysave', 'new', 'Lamps on']], async () => {
        await press(page, 'save');
        await press(page, 'save.new');
        await page.until(`document.activeElement?.matches('.sheet input')`);
        await page.type('Lamps on');
        await page.key('Enter');
      });
      await does(far, 'picture: undone', [['trydrop']], () => press(page, 'undo'));
      await does(far, 'picture: a profile for this film', [['profile', 1], ['profile', -2], ['profile', -1]], async () => {
        for (const which of ['Old films', 'look.without', 'look.rules']) {
          await press(page, which);
          await sleep(100);
        }
      });
      await press(page, 'rules');
      check(await reads(page, '.rule.now', 'Dolby Vision, 1000 nits or less'), 'picture: the rule in use, in words');
      const chosen = name => page.run(`document.querySelector('[aria-label="${T[name]}"]').value`);
      const chooses = (name, value) => page.run(`(() => { const s = document.querySelector('[aria-label="${T[name]}"]'); s.value = '${value}';
        s.dispatchEvent(new Event('change')); })()`);
      await does(far, 'picture: a line for what is shown in 3D, of the same size', o => o.length === 1 && o[0][1] === '2' &&
        same(JSON.parse(o[0][2]).v, {w: 1920, h: 1080, r: 0, s: 0, e: 2}), async () => {
        await touch(page, '.rule:not(.now)');
        check(await chosen('rule.seen') === '1' && await page.run(`document.querySelector('[aria-label="${T['rule.video']}"]').selectedOptions[0].text`) === '1920×1080',
          'picture: its size, and apart whether it is shown in 3D');
        await chooses('rule.seen', 2);
        await press(page, 'save');
        check(await page.until(`!document.querySelector('.sheet')`), 'picture: it closes when it is saved');
      });
      await does(far, 'picture: a line up, and out', [['rulemove', 2], ['ruleout', 2]], async () => {
        for (const what of ['rule.up', 'rule.out']) {
          await touch(page, '.rule:not(.now)');
          await press(page, what);
          check(await page.until(`!document.querySelector('.sheet')`), 'picture: it closes when it is done');
        }
      });
      await does(far, 'picture: a new line', o => o.length === 1 && o[0][1] === '0' && same(JSON.parse(o[0][2]), {n: 'Dolby Vision', f: 'dv', p: [0, 1000], d: 'any',
        v: {w: 0, h: 0, r: 0, s: 0, e: 0}, s: {'videoscreen.hadesdvblacklift': 20}}), async () => {
        await press(page, 'rule.add');
        await chooses('rule.peak', '0,1000');
        await press(page, 'save');
      });
      await press(page, 'tests');
      await does(far, 'picture: a test picture', [['pattern', 2]], () => press(page, 'HDR10'));
      far.tell('pic', 3, pic({v: 3, pattern: 2}));
      check(await reads(page, '.group.on', 'A light far out'), 'picture: which one is on');
      await does(far, 'picture: and its end', [['pattern', 0]], () => press(page, 'test.end'));
      // an SDR film: what there is for it in sight, with nothing else to open, and a sharpness, that is only of the profiles
      const mine = all[137], seen = `[...document.querySelectorAll('main .set')].filter(s => s.checkVisibility()).map(s => s.dataset.id.slice(12))`;
      const OF_SDR = ['hadeschromaedges', 'hadesdeband', 'hadessharpness'];
      gives(far, '137', {...mine, film: {w: 1920, h: 1080, r: 25000, s: 0, f: 'sdr'}, controls: mine.controls.map(c => ({...c, here: OF_SDR.includes(c.id.slice(12))}))});
      far.tell('pic', 3, pic({v: 4, try: {}, profile: -1, name: '', route: 'asis'}));
      await press(page, 'look');
      check(await page.until(`${seen}.join() === '${OF_SDR.join()}'`, 5000), `picture: what an SDR film has: ${await page.run(seen)}`);
      check(!await page.run(`document.querySelector('main').innerText.includes(${JSON.stringify(T['look.asis'])})`), 'picture: and nothing about a TV that fits its light');
      await does(far, 'picture: its sharpness is tried', o => same(o.at(-1), ['try', 'videoscreen.hadessharpness', '20']), () =>
        slide(page, '[data-id="videoscreen.hadessharpness"] input', 20));
      far.tell('pic', 3, pic({v: 5, try: {'videoscreen.hadessharpness': 20}, profile: -1, name: '', route: 'asis'}));
      await press(page, 'save');
      check(await reads(page, '.sheet .cap', text('save.all.not', {name: 'Sharpness'})) && !await page.run(`document.querySelector('.sheet').innerText.includes('${T['save.all.why']}')`),
        'picture: it is kept in a profile, and not for every film');
      await page.key('Escape');
      await press(page, 'rules');
      await press(page, 'rule.add');
      check(await page.until(`document.querySelector('.sheet [aria-label="${T['rule.format']}"]')?.value === 'sdr' && !document.querySelector('.sheet [aria-label="${T['rule.peak']}"]').checkVisibility()`),
        'picture: a line for SDR does not ask for a light that it does not say');
      await does(far, 'picture: a line for SDR', o => o.length === 1 && same(JSON.parse(o[0][2]), {n: 'SDR', f: 'sdr', d: 'any', v: {w: 0, h: 0, r: 0, s: 0, e: 0}, s: {'videoscreen.hadessharpness': 20}}), () => press(page, 'save'));
      // HDR that goes as it is: the light is of the TV
      gives(far, '137', {...mine, film: {...mine.film, f: 'hdr10'}, controls: mine.controls.map(c => ({...c, here: c.id.endsWith('hadeschromaedges')}))});
      far.tell('pic', 3, pic({v: 6, try: {}, profile: -1, name: '', route: 'asis'}));
      await press(page, 'look');
      check(await reads(page, '.note', T['look.asis']), 'picture: HDR that the TV fits is said');
      return [page];
    },

    /** What is measured, on a phone: what each figure says, where it is at its limit, one picture held, and what is not known */
    async analyser(far, browser) {
      const page = await enters(far, await browser.page(), 4), bright = measured().told, night = measured(5).told;
      let n = 20;
      const goes = (more, last = bright) => {
        gives(far, '216', {...last, ...more});
        far.kodi(`seen ${++n}`);
      };
      const marks = (known, ...some) => {
        const cells = Buffer.alloc(2304);
        for (const [c, l, what] of some)
          cells[l * 32 + (c >> 2)] |= what << (6 - (c & 3) * 2);
        far.file('cells', cells);
        far.kodi(known ? 'give 216.cells data @FAR/cells' : 'give 216.cells');
      };
      const lead = `document.querySelector('.view.light .lead').textContent`, says2 = `document.querySelector('.figures > .cap').checkVisibility() ? document.querySelector('.figures > .cap').textContent : ''`;
      const figure = i => `(() => { const d = document.querySelectorAll('.stats dd')[${i}]?.cloneNode(true); d?.querySelectorAll('.sr, [hidden]').forEach(e => e.remove());
        return d?.textContent.replace(/\\s+/g, ' ').trim(); })()`;
      const is = (what, words) => page.until(`(${what}) === ${JSON.stringify(words)}`);
      /** What is asked for meanwhile, all together: the graphs, and what goes with the picture */
      const asked = async (ms = 1300) => lives(await later(far, ms)).reduce((all, one) => ({n: all.n + 1, graphs: all.graphs | one.graphs, limits: all.limits || one.limits,
        size: Math.max(all.size, one.size), picture: all.picture || one.picture}), {n: 0, graphs: 0, limits: false, size: 0, picture: false});
      film(far);
      await house(far, browser);
      await section(page, 'picture');
      await press(page, 'meters');
      goes({});
      check(await is(figure(0), '981 \u2192 788 nits') && await is(figure(1), '71 \u2192 71 nits'), `analyser: in the film, and on the screen: ${await page.run(figure(0))}, ${await page.run(figure(1))}`);
      check(await is(lead, text('light.down.above', {from: '420 nits'})), `analyser: what became of the light: ${await page.run(lead)}`);
      // (from 6 to 18 nits this scene has nothing: no line says where that goes)
      const inkOf = (from, to) => page.run(`import('/shape.js').then(({pq}) => { const c = document.querySelector('.view.light canvas:not([hidden])'), r = devicePixelRatio, w = c.width / r, h = c.height / r;
        const lo = pq(.03), X = n => 12 + (pq(n) - lo) / (pq(1000) - lo) * (w - 24), y = 8 + (h - 40) * .5, d = c.getContext('2d').getImageData(Math.round(X(${from}) * r), Math.round(y * r), Math.round((X(${to}) - X(${from})) * r), 1).data;
        let n = 0; for (let i = 3; i < d.length; i += 4) n += d[i - 1] > 24; return n; })`);
      const kept2 = [await inkOf(6, 18), await inkOf(40, 300)];
      check(kept2[0] === 0 && kept2[1] > 8, `analyser: a line for each light that the scene has, and for no other: ${kept2}`);
      let one = await asked();
      check(one.graphs === 1 && !one.limits && one.size === 0 && one.picture, `analyser: only what is in sight is asked for: ${JSON.stringify(one)}`);
      for (const [what, graphs] of [['meter.wave', 2], ['meter.colours', 8], ['meter.chart', 4], ['meter.film', 0], ['meter.light', 1]]) {
        await press(page, what);
        await later(far, 600);
        one = await asked();
        check(one.graphs === graphs, `analyser: ${what}: ${JSON.stringify(one)}`);
      }
      await page.run(`document.querySelector('.recent').scrollIntoView({block: 'center'})`);
      await later(far, 700);
      one = await asked();
      check(one.graphs === 17, `analyser: the last seconds, while they are in sight: ${JSON.stringify(one)}`);
      check(await page.until(`/^${T.last}\\. ${T['light.film']}: \\d+ nits\\. ${T['light.shown']}: \\d+ nits\\. ${T['last.counted']}: \\d+ nits$/.test(document.querySelector('.recent canvas').ariaLabel)`),
        `analyser: and they say what they show: ${await page.run(`document.querySelector('.recent canvas').ariaLabel`)}`);
      await page.run('scrollTo(0, 0)');
      // where it is at its limit: over the picture, only while it is wanted
      const inked = (c, l) => page.run(`(() => { const o = document.querySelector('.limits'); if (!o.checkVisibility()) return null; const x = o.getContext('2d'), k = [o.width / 128, o.height / 72];
        const d = x.getImageData(${c} * k[0] + 2, ${l} * k[1] + 2, 8 * k[0] - 4, 8 * k[1] - 4).data; let n = 0; for (let i = 3; i < d.length; i += 4) n += d[i] > 40; return 4 * n / d.length; })()`);
      const block = (c, l, what) => Array.from({length: 64}, (_, i) => [c + i % 8, l + (i >> 3), what]);
      marks(true, ...block(64, 16, 1), ...block(8, 48, 2), ...block(96, 16, 3));
      await page.run(`document.querySelector('.stats .at[data-id=high]').click()`);
      check(await is(says2, T['limit.high']) && await page.run(`document.querySelector('.stats .at').ariaPressed`) === 'true', `analyser: what the lines are: ${await page.run(says2)}`);
      check(await page.until(`document.querySelector('.limits').checkVisibility()`), 'analyser: the lines come');
      for (let i = 0; i < 60 && !await inked(64, 16); ++i)
        await sleep(50);
      one = [await inked(64, 16), await inked(8, 48), await inked(30, 30), await inked(96, 16)];
      check(one[0] > .15 && one[0] < .8 && one[1] === 0 && one[2] === 0 && one[3] > one[0] * 1.2, `analyser: over the brightest and nothing else, and twice where detail is lost: ${one}`);
      check((await asked()).limits, 'analyser: they are asked for while they are wanted');
      goes({out: {...bright.out, lost: .3}});
      check(await is(says2, `${T['limit.high']} ${T['limit.lost']}`) && await is(figure(3), '0.3 %'), `analyser: and what it loses is said where it is known: ${await page.run(says2)}`);
      // how much of it is in the shadows, in the midtones and in the highlights
      const parts = `[...document.querySelectorAll('.zones')].filter(z => z.checkVisibility()).map(z => z.innerText.split(/\\s*\\n\\s*/).join(' ')).join('|')`;
      check(await page.run(parts) === '', `analyser: no parts of the light where they are not told: ${await page.run(parts)}`);
      goes({zones: {film: [62, 31, 7]}});
      check(await is(parts, `${T['light.shades']} 62 % ${T['light.mids']} 31 % ${T['light.highs']} 7 %`), `analyser: the parts of the light: ${await page.run(parts)}`);
      goes({});
      await press(page, 'meter.more');
      await page.run(`document.querySelector('.stats .at[data-id=low]').click()`);
      check(await is(says2, T['limit.low']), 'analyser: and what is black');
      one = [await inked(64, 16), await inked(8, 48)];
      check(one[0] === 0 && one[1] > .15, `analyser: over the black and nothing else: ${one}`);
      marks(false);
      goes({pending: true});
      check(await is(says2, T['limit.bars']) && await page.until(`!document.querySelector('.limits').checkVisibility()`) && await is(figure(2), '\u2026'), `analyser: while the black bars are not known: ${await page.run(says2)}`);
      marks(true, ...block(64, 16, 1));
      goes({});
      check(await page.until(`document.querySelector('.limits').checkVisibility()`), 'analyser: and once they are');
      await page.run(`document.querySelector('.stats .at[data-id=low]').click()`);
      await later(far, 600);
      one = await asked();
      check(!one.limits && await page.run(`!document.querySelector('.limits').checkVisibility()`) && await is(says2, ''), `analyser: nothing of it once it is not wanted: ${JSON.stringify(one)}`);
      await press(page, 'meter.more');
      // a TV that fits it: what goes to it is the film
      await page.run(`document.querySelector('.stats .at[data-id=high]').click()`);
      goes({tvmaps: true, in: undefined, histin: undefined, curve: undefined});
      check(await is(lead, T['light.tv']) && await is(figure(0), '788 nits') && await is(says2, T['limit.tv']) && await page.run(`document.querySelectorAll('.stats dd').length === 2 && !document.querySelector('.limits').checkVisibility()`),
        `analyser: of a TV that fits the film itself, nothing is made up: ${await page.run(lead)} ${await page.run(says2)}`);
      // as it is: SDR has no nits of its own, and one side is not measured
      far.tell('pic', 3, pic({v: 20, try: {}, profile: -1, name: '', route: 'asis'}));
      goes({in: undefined, histin: undefined, curve: undefined, limit: 0, top: undefined, out: {...bright.out, t: 'SDR', c: 'BT.709', scale: [0, 1, 100, 2.4], peak: 96, avg: 31, p99: 90}});
      check(await is(lead, T['light.same']) && await is(figure(0), '96 %') && await is(figure(1), '31 %'), `analyser: SDR that goes out as it comes: ${await page.run(lead)} ${await page.run(figure(0))}`);
      // HDR10 as it comes, with more light than the TV reaches: what it does with it is its own; and with no more than it, nothing
      goes({in: undefined, histin: undefined, curve: undefined, limit: 800, out: {...bright.out, peak: 1000}});
      check(await is(lead, text('light.beyond', {from: '800 nits'})), `analyser: HDR10 as it comes, over what the TV reaches: ${await page.run(lead)}`);
      goes({in: undefined, histin: undefined, curve: undefined, limit: 800, out: {...bright.out, peak: 820}});
      check(await is(lead, T['light.same']), `analyser: HDR10 as it comes, within what the TV reaches: ${await page.run(lead)}`);
      goes({in: undefined, histin: undefined, curve: undefined, limit: 0, top: undefined, out: {...bright.out, t: 'SDR', c: 'BT.709', scale: [0, 1, 100, 2.4], peak: 96, avg: 31, p99: 90}});
      // and where Hades does work on it, but its film could not be measured: said so
      far.tell('pic', 3, pic({v: 21, try: {}}));
      check(await is(lead, T['light.only']) && await is(figure(0), '96 %'), `analyser: one side alone, and it is said: ${await page.run(lead)}`);
      // from one kind of picture to another: each side with its own figures, both on the scale of the light
      const steps = at => Buffer.from(Array.from({length: 256}, (_, i) => Math.round(255 * at(i / 255)))).toString('base64'), sdr = {t: 'SDR', c: 'BT.709', scale: [0, 1, 100, 2.4]};
      const hump = steps(v => v < .92 ? Math.exp(-((v - .45) ** 2) / .02) : 0), drawn = async (name, want, words) => {
        check(await is(figure(0), want) && await is(lead, words), `analyser: ${name}: ${await page.run(figure(0))}, ${await page.run(lead)}`);
        // (both are there, and they reach as far as their light does: a tenth of the height over and under where they meet)
        const reach = await page.run(`(() => { const c = document.querySelector('.view.light canvas:not([hidden])'), r = devicePixelRatio, x = c.getContext('2d'), h = c.height / r, both = (h - 40) * .38;
          return [8 + both * .97, 8 + both + (h - 40) * .24 + both * .03].map(y => { const d = x.getImageData(0, Math.round(y * r), c.width, 1).data; let last = 0; for (let i = 0; i < c.width; ++i) if (d[4 * i] > 100) last = i; return last / c.width; }); })()`);
        await page.shot(join(pictures, `390-light-${name}.png`), {whole: true});
        return reach;
      };
      goes({in: {...sdr, peak: 92, avg: 24, p99: 88}, histin: hump, limit: 0, top: undefined, curve: [[0, 0], [1, 1.6], [10, 18], [50, 110], [82, 203]], out: {...bright.out, peak: 203, avg: 40}});
      one = await drawn('sdr-to-hdr', '92 % \u2192 203 nits', T['light.up.all']);
      check(one[0] > .5 && one[0] < one[1], `analyser: SDR to HDR: that of the screen reaches further: ${one}`);
      goes({in: {...bright.in, t: 'HLG', scale: [0, 1, 0, 0], peak: 700}, histin: steps(v => v < .92 ? .4 + v / 2 : 0)});
      one = await drawn('hlg', '700 \u2192 788 nits', text('light.down.above', {from: '420 nits'}));
      check(one[0] > .5 && one[0] <= one[1] + .02, `analyser: HLG on its own scale: ${one}`);
      goes({out: {...sdr, peak: 100, avg: 22, p99: 97}, hist: hump, limit: 0, top: undefined, curve: [[0, 0], [1, 1], [10, 10], [100, 52], [1000, 100]]});
      one = await drawn('hdr-to-sdr', '981 nits \u2192 100 %', text('light.down.above', {from: '10 nits'}));
      check(one[1] < one[0], `analyser: HDR to SDR: that of the screen ends before: ${one}`);
      goes({}, night);
      check(await is(lead, T['light.same']) && await is(figure(0), '4.9 \u2192 4.9 nits'), `analyser: a scene of the night: ${await page.run(lead)} ${await page.run(figure(0))}`);
      goes({state: 'none', out: undefined, in: undefined, hist: undefined, histin: undefined, curve: undefined, last: undefined});
      check(await is(lead, '') && await page.run(`document.querySelectorAll('.stats dd').length === 0`), 'analyser: with nothing on, nothing is said');
      // and paused where nothing was seen before: the one light that was read, as a dot
      goes({last: undefined, sec: 900});
      await page.run(`document.querySelector('.recent').scrollIntoView({block: 'center'})`);
      const dot = await later(far, 1200).then(() => page.run(`(() => { const c = document.querySelector('.recent canvas:not([hidden])'), r = devicePixelRatio, w = c.width / r, d = c.getContext('2d').getImageData(Math.round((w - 20) * r), 0, Math.round(12 * r), Math.round((c.height / r - 30) * r)).data;
        let n = 0; for (let i = 0; i < d.length; i += 4) n += d[i] > 200 && d[i + 3] > 200; return n; })()`));
      check(dot > 12 && dot < 400, `analyser: one that was read alone is a dot: ${dot}`);
      // a scene with one light alone has its line too
      goes({curve: [[500, 300]]});
      await is(lead, T['light.down.all']);
      const alone = [await inkOf(40, 250), await inkOf(330, 460)];
      check(alone[0] === 0 && alone[1] > 0, `analyser: one light alone has its line: ${alone}`);
      // while the analyser rests for the film's sake, the light of its pictures goes on: the player has it without measuring
      const some2 = (s, nits) => ({s, f: Buffer.from(Uint16Array.from([0, 500, 1000].flatMap(ms => [ms, ...[nits, 100, nits].map(n => Math.round(pq(n) * 65534))])).buffer).toString('base64')});
      gives(far, '216', {state: 'stop', late: true, lost: 0, last: some2(950, 700)});
      far.kodi(`seen ${++n}`);
      const told2 = `document.querySelector('.recent canvas').ariaLabel`, of = nits => `${T.last}. ${T['light.film']}: ${nits} nits. ${T['light.shown']}: 100 nits. ${T['last.counted']}: ${nits} nits`;
      check(await is(told2, of(700)), `analyser: the last seconds go on while it rests: ${await page.run(told2)}`);
      gives(far, '216', {state: 'stop', late: true, lost: 0, last: some2(951.5, 300)});
      far.kodi(`seen ${++n}`);
      await is(told2, of(300));
      // (12 s from side to side: from 950 to 952.5)
      const long2 = await page.run(`(() => { const c = document.querySelector('.recent canvas:not([hidden])'), r = devicePixelRatio, w = c.width / r, d = c.getContext('2d').getImageData(62 * r, 4 * r, (w - 74) * r, (c.height / r - 36) * r);
        let n = 0; for (let x = 0; x < d.width; ++x) for (let y = 0; y < d.height; ++y) if (d.data[4 * (y * d.width + x)] > 150 && d.data[4 * (y * d.width + x) + 3] > 200) { ++n; break; } return n / d.width; })()`);
      check(Math.abs(long2 - 2.5 / 12) < .03, `analyser: with those of before: ${long2}`);
      gives(far, '216', {state: 'stop', late: true, lost: 0});
      far.kodi(`seen ${++n}`);
      check(await is(told2, T.last), `analyser: and nothing old is left where they are not known: ${await page.run(told2)}`);
      // one picture held, of a film that goes on: its figures and every graph are those of that picture, and nothing more is asked for
      // (each picture is of one grey, and its peak says which: 100, 101...)
      const greys = await page.run(`Promise.all([0, 1, 2, 3, 4, 5, 6, 7].map(i => { const c = document.createElement('canvas'), x = c.getContext('2d'); c.width = 480; c.height = 201;
        x.fillStyle = 'rgb(' + [i * 30 + 20, i * 30 + 20, i * 30 + 20] + ')'; x.fillRect(0, 0, 480, 201); return c.toDataURL('image/jpeg', .9).split(',')[1]; }))`);
      greys.forEach((data, i) => far.file(`grey${i}.jpg`, Buffer.from(data, 'base64')));
      far.kodi(`give 216.look data ${greys.map((_, i) => `@FAR/grey${i}.jpg`).join(' ')}`);
      gives(far, '216', {...bright, in: undefined, histin: undefined, curve: undefined, out: {...bright.out, peak: '@G'}});
      n = 800;
      far.kodi(`seen ${n}`);
      far.kodi('engine 24');
      check(await page.run(`document.querySelector('.screen').getBoundingClientRect().bottom < -60`), 'analyser: with the picture out of sight');
      // (its number, by what is read and by what is seen: to be the same they have to be of the same picture)
      const held = `(() => { const c = document.querySelector('.screen canvas'), v = c.getContext('2d').getImageData(200, 100, 1, 1).data[0];
        return [parseInt((${figure(0)}).replace(',', '')) % 8, Math.round((v - 20) / 30)]; })()`;
      // (what the player was told goes its own way: the page has one of these pictures before it stops at one)
      for (let times = 0; times < 20 && !lives(await later(far, 200)).some(o => o.has >= 800); ++times);
      await press(page, 'meter.freeze');
      check(await reads(page, '.screen .tag.a', T['screen.frozen']), 'analyser: it is said that it is held');
      await later(far, 700);
      check(await page.until(`parseInt((${figure(0)}).replace(',', '')) >= 800 && !(${figure(0)}).includes('→')`), `analyser: its figures too: ${await page.run(figure(0))}`);
      one = await page.run(held);
      check(one[0] === one[1], `analyser: what is held is of one picture: ${one}`);
      const [was2, asks] = [await page.run(figure(0)), await asked()];
      check(asks.n === 0 && await page.run(figure(0)) === was2 && same(await page.run(held), one), `analyser: and it stays: ${JSON.stringify(asks)}`);
      for (const view of ['wave', 'chart', 'film', 'light']) {
        await press(page, `meter.${view}`);
        check(await page.until(`document.querySelector('.view.${view}').checkVisibility()`), `analyser: held, the other views are looked at: ${view}`);
        if (view !== 'film' && view !== 'light')
          check(await page.run(`(() => { const c = document.querySelector('.view.${view} canvas'), d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data; let n = 0;
            for (let i = 3; i < d.length; i += 4) n += d[i] > 60; return n > 400; })()`), `analyser: held, and they have what that picture has: ${view}`);
      }
      check((await asked()).n === 0, 'analyser: held, the other views ask for nothing');
      await press(page, 'meter.go');
      await page.run('scrollTo(0, 0)');
      check(await page.until(`(${figure(0)}) !== ${JSON.stringify(was2)}`), 'analyser: and it goes on');
      return [page];
    },
    /** On a phone the page is no app over http: an icon, told as what it is, and the screen without the bars of the browser */
    async wholescreen(far, browser) {
      const page = await enters(far, await browser.page(), 4), about = async () => {
        await press(page, '.sys:last-child, .rail .end:last-child');
        await page.until(`document.querySelector('.veil [role=switch]')`);
      };
      film(far);
      const full = () => page.run('!!document.fullscreenElement'), on = () => page.run(`document.querySelector('.veil [role=switch]').ariaChecked`);
      check(!await page.run('isSecureContext'), 'whole: a page as a phone gets it');
      await about();
      check(await reads(page, '.veil b', T.icon) && await reads(page, '.veil b', T['screen.whole']), 'whole: what there is');
      check(!await page.run(`document.querySelector('.veil').innerText.includes(${JSON.stringify(T.install)})`), 'whole: nothing about installing');
      await page.shot(join(pictures, '390-whole-about.png'));
      check(await on() === 'false' && !await full(), 'whole: only for who asks');
      await page.click('.veil [role=switch]');
      check(await page.until('document.fullscreenElement === document.documentElement'), 'whole: at once');
      check(await on() === 'true', 'whole: and said');
      await page.run(`history.back()`);
      await page.until(`!document.querySelector('.veil')`);
      // (in the dark it was so already: it stays so after it)
      await press(page, 'Remote');
      await press(page, 'In the dark');
      await page.until(`document.querySelector('.dark')`);
      await page.run(`document.querySelector('.dark .x').click()`);
      await page.until(`!document.querySelector('.dark')`);
      await sleep(300);
      check(await full(), 'whole: and after the dark too');
      const url = await page.run('location.href');
      await page.go('about:blank');
      await page.go(url);
      await page.until(`document.querySelector('.sys:last-child, .rail .end:last-child')`);
      check(!await full(), 'whole: a page that opens waits for a touch');
      await page.click('.sys:last-child, .rail .end:last-child');
      check(await page.until('!!document.fullscreenElement'), 'whole: and with it, it is whole again');
      // (the first touch is the one that goes to the dark: the browser is still taking its bars away)
      await page.go('about:blank');
      await page.go(url);
      await page.until(`document.querySelector('.sys:last-child, .rail .end:last-child')`);
      await page.run(`[...document.querySelectorAll('nav button, nav a, .rail button')].find(b => b.innerText.includes('Remote'))?.click()`);
      await touch(page, 'In the dark');
      await page.until(`document.querySelector('.dark') && document.fullscreenElement`);
      await page.run(`document.querySelector('.dark .x').click()`);
      await page.until(`!document.querySelector('.dark')`);
      await sleep(300);
      check(await full(), 'whole: after the dark at the first touch too');
      await about();
      await page.run('document.exitFullscreen()');
      await page.until('!document.fullscreenElement');
      await page.until(`document.querySelector('.veil [role=switch]')`);
      check(await on() === 'true', 'whole: still wanted');
      await page.click('.veil .sheet h2');
      await sleep(300);
      check(!await full(), 'whole: who left it is left alone');
      await page.click('.veil [role=switch]');
      check(await page.until(`document.querySelector('.veil [role=switch]').ariaChecked === 'false'`) && !await full(), 'whole: and no more');
      return [page];
    },
    /** How large the picture is asked for, and the window of its own, on a computer */
    async analyserdesk(far, browser) {
      const page = await enters(far, await browser.page(DESK), 4), sizes = async (ms = 1300) => Math.max(...lives(await later(far, ms)).map(o => o.size));
      film(far);
      await house(far, browser);
      far.kodi('engine 24');
      await section(page, 'picture');
      await press(page, 'meters');
      await later(far, 700);
      check(await sizes() === 0, 'desk: as small as it is shown');
      const at = await page.at('.stage .large');
      await page.click('.stage .large');
      check(await page.until(`document.fullscreenElement?.matches('.stage')`), `desk: as large as the screen of the computer: ${at}`);
      await sleep(700);
      const shown = await page.run(`(() => { const r = document.querySelector('.stage .screen').getBoundingClientRect(); return [r.width / innerWidth, r.width / r.height]; })()`);
      check(shown[0] > .99 && Math.abs(shown[1] - 480 / 201) < .02, `desk: all of it, in its own shape: ${shown}`);
      await later(far, 100);
      check(await sizes() === 2, 'desk: and in as many dots as it is shown in');
      await page.run('document.exitFullscreen()');
      check(await page.until('!document.fullscreenElement'), 'desk: and back');
      await later(far, 700);
      check(await sizes() === 0, 'desk: small again');
      await section(page, 'tuning', '.st-body');
      await later(far, 700);
      const wide = await page.run(`document.querySelector('.st-left .screen').clientWidth`);
      check(await sizes() === (wide > 552 ? 1 : 0), `desk: in Picture tuning, for the ${wide} dots that it has`);
      // the window of its own: it has the picture, its figures and every view, and it goes with the page
      await page.click('[aria-label="' + T['meter.window'] + '"]');
      await sleep(500);
      const other = await browser.opened(page);
      // (as large as it asks to be: a browser with no screen gives it less, where the figures do not fit)
      await other?.ask('Emulation.setDeviceMetricsOverride', {width: 1180, height: 720, deviceScaleFactor: 1, mobile: false});
      check(!!other && await other.until(`document.querySelectorAll('.apart .stats dd').length >= 3 && document.querySelector('.apart .screen:not([data-empty])')`), 'desk: a window of its own, with the picture and its figures');
      check(same(await other.run(`[...document.querySelectorAll('.seg button')].map(b => b.textContent)`), ['light', 'wave', 'chart', 'film', 'all'].map(k => T[`meter.${k}`])), 'desk: with every view');
      // every view fits in the window that it opens, in a larger one and on a tablet beside it; and nobody has to look for what is under its foot
      for (const [width, height] of [[1180, 720], [1920, 1040], [760, 1000]]) {
        await other.size(width, height, false, 1);
        for (const id of ['light', 'wave', 'chart', 'film', 'all']) {
          await other.run(`document.querySelector('.seg [data-id=${id}]').click()`);
          await sleep(700);
          const bad = await other.run(`(() => { const bad = [], g = [...document.querySelectorAll('.view canvas')].filter(c => c.checkVisibility()), root = document.documentElement;
            if (root.scrollHeight > innerHeight + 1 || root.scrollWidth > innerWidth + 1) bad.push('larger than its window');
            if (g.length < ${id === 'all' ? 4 : 1}) bad.push(g.length + ' drawings');
            for (const c of g) { const r = c.getBoundingClientRect(); if (r.height < ${id === 'all' ? 80 : 240} || r.bottom > innerHeight) bad.push(c.ariaLabel.slice(0, 20) + ': ' + Math.round(r.top) + ' to ' + Math.round(r.bottom)); } return bad; })()`);
          check(!bad.length, `desk: its own window of ${width} x ${height}, ${id}: ${bad}`);
          if (['light', 'all'].includes(id))
            await other.shot(join(pictures, `${width}-apart-${id}.png`));
        }
      }
      await other.size(1920, 1040, false, 1);
      await later(far, 900);
      const last = await later(far, 1300);
      check(Math.max(...lives(last).map(o => o.size)) === 1, 'desk: and in the size of that window');
      check(await other.until(`document.querySelector('.apart-seen .recent canvas')?.getBoundingClientRect().height > 120`) && lives(last).some(o => o.graphs & 16), 'desk: with the last seconds, where there is room for them');
      await other.size(1180, 720, false, 1);
      await later(far, 900);
      check(!lives(await later(far, 1300)).some(o => o.graphs & 16), 'desk: and not asked for where there is none');
      return [page];
    },
    /** What light.js and the drawings count with: against what is known of it */
    async analysernumbers(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      const run = what => page.run(`(async () => { const m = await import('/measured.js'), s = await import('/shape.js'); return (${what})(m, s); })()`);
      const close = (a, b, by = 1e-3) => a.length === b.length && a.every((v, i) => Math.abs(v - b[i]) <= by * Math.max(1, Math.abs(b[i])));
      const lights = await run(`m => { const pq = m.lights({t: 'PQ', scale: [64 / 1023, 940 / 1023, 0, 0]}), hlg = m.lights({t: 'HLG', scale: [0, 1, 0, 0]}), sdr = m.lights({t: 'SDR', scale: [0, 1, 100, 2.4]});
        return [pq.of(64 / 1023), pq.of(940 / 1023), pq.of(pq.at(203)), hlg.of(1), hlg.of(hlg.at(50)), hlg.of(.75), sdr.of(.5), sdr.at(100), m.inNits({t: 'SDR', scale: [0, 1, 100, 2.4], peak: 50}, 'peak'), m.inNits({t: 'PQ', peak: 300}, 'peak')]; }`);
      check(close(lights, [0, 1e4, 203, 1000, 50, 203, 18.946, 1, 18.946, 300], 2e-3), `numbers: the light of each scale, there and back: ${lights}`);
      const col = await run(`(m, s) => { const h = new Uint8Array(256); h[Math.floor(s.pq(100) * 256)] = 200; h[Math.floor(s.pq(1000) * 256)] = 100;
        const c = m.columns(h, {t: 'PQ', scale: [0, 1, 0, 0]}, 200, at => s.nits(at * s.pq(2000))), k = m.smooth(c), at = n => Math.floor(s.pq(n) / s.pq(2000) * 200);
        return [Math.max(...c.slice(at(100) - 2, at(100) + 3)), Math.max(...c.slice(at(1000) - 2, at(1000) + 3)), c.filter(v => v).length, k[at(400)], k.findLastIndex(v => v > 0) - c.findLastIndex(v => v > 0)]; }`);
      check(col[0] === 200 && col[1] === 100 && col[2] <= 6 && col[3] === 0 && col[4] === 0, `numbers: a histogram in the columns of a drawing: ${col}`);
      // (light.txt: numbers_test.cpp holds the TV to the same: "became" what, where, from, and each light of the film with
      // what it became; "step" the light of a scene and how far up the drawings go for it)
      const told = readFileSync(join(import.meta.dirname, 'light.txt'), 'utf8').trim().split('\n').map(l => l.split(' ')), of = what => told.filter(l => l[0] === what);
      const curves = of('became').map(l => l.slice(4).map(Number).reduce((all, n, i, by) => i % 2 ? [...all, [by[i - 1], n]] : all, []));
      const became = await run(`m => ${JSON.stringify([...curves, null])}.map(m.became)`);
      const wants = of('became').map(([, what, where, from]) => what === 'null' ? null : {what, ...where !== '-' && {where}, ...+from && {from: +from}});
      check(wants.length === 17 && same(became, [...wants, null]), `numbers: what became of the light: ${JSON.stringify(became)}`);
      const steps = await run(`m => ${JSON.stringify(of('step').map(l => +l[1]))}.map(peak => new m.Reach().see({out: {t: 'PQ', peak}}, 0))`);
      check(steps.length === 12 && same(steps, of('step').map(l => +l[2])), `numbers: the scale of each scene, as the TV has it: ${steps}`);
      const shares = await run(`m => [{t: 'SDR', scale: [0, 1, 100, 2.4]}, {t: 'SDR', scale: [.1, .9, 100, 2.4]}].map(one => m.share(one, 18.946))`);
      check(close(shares, [50, 50]), `numbers: a light as a share of the white: ${shares}`);
      // (the light of a film: the flash of a second is not lost among many, a short one goes from each to the next, and where nobody looked there is nothing)
      const film = await run(`m => { const all = Array.from({length: 7200}, (_, s) => [s, s === 3605 ? 900 : 100, 5, -1]), [[from, tops], ...more] = m.along(all, 1, 7200, 1000);
        return [from, tops.length, tops.filter(v => v === 900).length, Math.min(...tops), more.length, m.along(all, 3, 7200, 1000).length,
          m.along([[0, 100], [10, 1000], [20, 200], [60, 50], [70, 80]], 1, 100, 20)]; }`);
      check(same(film, [0, 1001, 1, 100, 0, 0, [[0, [100, 550, 1000, 600, 200, 200, 200]], [12, [50, 65, 80, 80, 80]]]]), `numbers: the light of a film along its time: ${JSON.stringify(film)}`);
      const reach = await run(`m => { const r = new m.Reach(), at = (peak, clock, film) => r.see({out: {t: 'PQ', peak}, in: film && {t: 'PQ', peak: film}}, clock);
        const all = [at(4, 0), at(350, 100), at(790, 200, 3900), at(50, 1000), at(150, 2000), at(50, 4100), at(50, 4300), at(50, 7000), at(4, 8400), at(4, 12500), r.see({out: {t: 'SDR', peak: 90}}, 13000)];
        r.fixed = true; return [...all, at(50, 13100)]; }`);
      check(same(reach, [10, 400, 4000, 4000, 4000, 4000, 200, 200, 100, 10, 0, 1e4]), `numbers: the scale goes up at once, and down after a while: ${reach}`);
      const last = await run(`(m, s) => { const code = n => n < 0 ? 65535 : Math.round(s.pq(n) * 65534), piece = (from, ...all) => { const v = new DataView(new ArrayBuffer(all.length * 8));
          all.forEach((p, i) => p.forEach((n, k) => v.setUint16(i * 8 + k * 2, k ? code(n) : n, true))); return [{s: from}, new Uint8Array(v.buffer)]; };
        const l = new m.LastPictures(), out = [];
        l.add(...piece(100, [0, 100, 90, 1000], [42, 200, 150, 1000])); out.push(l.pictures.map(p => p.map(v => +v.toFixed(1))), l.known());
        l.add(...piece(100.042, [0, 300, 250, 1000], [42, -1, 250, -1])); out.push(l.pictures.map(p => p.map(v => +v.toFixed(1))));
        l.add(...piece(50, [0, 1, 1, 1])); out.push(l.pictures.length); l.add(...piece(70, [0, 1, 1, 1])); out.push(l.pictures.length);
        l.add(...piece(70.5, ...Array.from({length: 300}, (_, i) => [i * 42, 5, 5, 5]))); out.push(l.pictures.at(-1)[0] - l.pictures[0][0] <= 12);
        for (let i = 0; i < 60; ++i) l.read(10 + i / 2, 100, undefined); out.push(l.reads.length, l.reads[0].slice(1)); l.clear(); out.push(l.pictures.length + l.reads.length, l.known()); return out; }`);
      check(same(last, [[[100, 100, 90, 1000], [100, 200, 150, 1000]], true, [[100, 100, 90, 1000], [100, 300, 250, 1000], [100.1, -1, 250, -1]], 1, 1, true, 25, [100, -1, -1], 0, false]),
        `numbers: the last pictures, joined: ${JSON.stringify(last)}`);
      return [page];
    },
    async signal(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      const all = await house(far, browser);
      await section(page, 'picture');
      await press(page, 'signal');
      check(await reads(page, '.note', 'Dolby Vision, as your TV expects it') && await page.run(`document.querySelectorAll('.three dd').length > 15`), 'signal: link by link');
      const facts = {...all[142].facts, 'sum.head': 'hdr10', 'sum.code': 'dv_not_native', 'fix.setting': 'videoscreen.hadesdvnative', 'fix.name': 'Native Dolby Vision output'};
      // why it is not Dolby Vision: the screen does not take it, or this output cannot send it (they are not the same)
      for (const [why, whose, not] of [['nodv', 'signal.screen', 'signal.output'], ['frl', 'signal.output', 'signal.screen'], ['settings', 'signal.setting', 'signal.screen']]) {
        gives(far, '142', {...all[142], facts: {...facts, 'dv.reason': why}});
        check(await reads(page, '.note .small', T[whose], 5000) && !await page.run(`document.querySelector('.sheet').innerText.includes(${JSON.stringify(T[not])})`),
          `signal: ${why} is ${whose}`);
      }
      check(await reads(page, '.note', T['f.dv.settings']), 'signal: in the words of the TV');
      await press(page, 'signal.raw');
      check(await page.until(`document.querySelector('.log').textContent.includes('dv.reason: settings') && document.querySelector('.log').textContent.includes('00ffffff')`),
        'signal: as it is told');
      await press(page, 'signal.plain');
      await press(page, 'signal.fix', {name: 'Native Dolby Vision output'});
      check(await page.until(`document.querySelector('.set.found')?.dataset.id === 'videoscreen.hadesdvnative'`), 'signal: and it goes to what changes it');
      return [page];
    },

    async sound(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      const all = await house(far, browser);
      await section(page, 'sound');
      check(await reads(page, '.lead', T['sound.here']), 'sound: what happens to it');
      await does(far, 'sound: lips, five thousandths at a time', [['audiodelay', 5], ['audiodelay', 10], ['audiodelay', 0]], async () => {
        for (const what of ['lips.more', 'lips.more', 'delay.zero']) {
          await press(page, what);
          await sleep(100);
        }
      });
      check(await page.until(`document.querySelectorAll('.pills button').length > 4`), 'sound: the bands of Kodi');
      const curve = [{n: 'FL FR', curve: Array(97).fill(1)}, {n: 'FC', curve: Array(97).fill(0)}];
      gives(far, '146', {lowered: 2, changes: true, speakers: curve});
      const kept = o => o.filter(q => q[0] === 'equalizerin' && q[1] === 'put');
      await does(far, 'sound: a band under a finger', o => kept(o).length === 1 && o.some(q => q[1] === 'look'), async () => {
        const box = await page.run(`(() => { const c = [...document.querySelectorAll('.graph canvas')][0]; c.scrollIntoView({block: 'center'}); const r = c.getBoundingClientRect();
          return [r.left, r.top, r.width, r.height]; })()`), [x, y, w, h] = box;
        // the band of 2100 Hz, that goes up 2 dB: up some more
        const at = [x + Math.log(2100 / 20) / Math.log(1000) * w, y + h / 2 - 2 / 15 * (h / 2 - 10)];
        await page.drag([at], [[at[0] + 20, at[1] - 30]], {ms: 30});
      }, 900);
      check(await page.run(`document.querySelectorAll('.pills')[1].querySelector('[aria-pressed=true]').textContent`) !== '2.1 kHz', 'sound: and it is in another place');
      await does(far, 'sound: off and back', [['equalizeron', 0], ['equalizerundo']], async () => {
        await press(page, 'equalizer');
        await sleep(100);
        await press(page, 'eq.undo');
      });
      const rests = what => page.run(`!!document.querySelector('${what}').closest('.rests')`), curve0 = '.graph canvas';
      check(!await rests(curve0), 'sound: on, its curve is seen whole');
      // an output has one of its own: said by its name, and given up only after a question
      const mine = all[144], other = more => {
        gives(far, '144', {...mine, ...more});
        far.tell('sound', 3, {...told(0).find(p => p[0] === 'sound')[2], v: ++turn});
      };
      let turn = 10;
      check(!await page.run(`[...document.querySelectorAll('main .row')].some(r => r.checkVisibility() && r.innerText.includes(${JSON.stringify(T['eq.back'])}))`),
        'sound: nothing to go back to');
      await does(far, 'sound: one apart for this output', [['equalizerown', 'own', 'LG TV SSCR2']], () => press(page, 'eq.own', {name: 'LG TV SSCR2'}));
      other({own: true, others: true});
      check(await reads(page, 'h2', text('eq.of', {name: 'LG TV SSCR2'})), 'sound: whose equalizer it is');
      check(!await page.run(`[...document.querySelectorAll('main .row')].some(r => r.checkVisibility() && r.innerText.includes('separate equalizer'))`), 'sound: and it has one already');
      await does(far, 'sound: asked before it is given up', [], () => press(page, 'eq.back'));
      await does(far, 'sound: and given up', [['equalizerown', 'general', 'LG TV SSCR2']], () => press(page, 'eq.back.yes'));
      other({own: false, others: true});
      check(await reads(page, 'h2', T['eq.general']), 'sound: the general one, where another output has its own');
      other({own: false, others: false, place: undefined});
      check(await page.until(`![...document.querySelectorAll('main .row')].some(r => r.checkVisibility() && r.innerText.includes('separate equalizer'))`),
        'sound: an output that cannot be told apart is offered none');
      other({on: false});
      check(await page.until(`!!document.querySelector('${curve0}').closest('.rests')`), 'sound: off, its curve rests');
      other({});
      check(await page.until(`!document.querySelector('${curve0}').closest('.rests')`) && await reads(page, 'h2', T.equalizer), 'sound: the only one there is');
      far.tell('sound', 3, {...told(0).find(p => p[0] === 'sound')[2], v: 2, asis: true});
      check(await reads(page, '.lead', T['sound.asis']) && await page.until(`document.querySelectorAll('main [inert]').length === 4`), 'sound: what rests while it goes untouched: the equalizer, the room, the speakers and the rest');
      check(await page.run(`!document.querySelector('.spk').closest('[inert]')`), 'sound: but not the test of the speakers');
      return [page];
    },

    /** Each speaker: a sound in it, how loud, how far and its bass; each change says of which output it is */
    async speakers(far, browser) {
      const page = await enters(far, await browser.page(), 3), spot = n => `.spk[aria-label="${T[`spk.${n}`]}"]`, at = 'LG TV SSCR2';
      const is = more => far.tell('speakers', 3, {...told(0).find(p => p[0] === 'speakers')[2], ...more});
      film(far);
      await house(far, browser);
      await section(page, 'sound');
      check(await reads(page, '.cap', T['spk.over']), 'speakers: over a film they are not heard one by one');
      check(await page.run(`document.querySelector('${spot('fc')} small').textContent`) === '+1.5 dB\n2.9 m', 'speakers: how each one is, where it is not as it comes');
      await does(far, 'speakers: but one is chosen', [], () => press(page, spot('sl')));
      check(await reads(page, 'h3', T['spk.sl']), 'speakers: its values');
      idle(far);
      await sleep(200);
      await does(far, 'speakers: one of them, heard', [['speaker', 2]], () => press(page, spot('fc')));
      is({speaks: 2});
      check(await reads(page, '.cap', text('spk.now', {name: T['spk.fc']})) && await page.run(`document.querySelectorAll('[data-speaks]').length === 1 && document.querySelector('${spot('fc')}').matches('[data-speaks][aria-pressed=true]')`), 'speakers: which one sounds');
      is({});
      const inputs = await page.run(`[...document.querySelectorAll('main .sl')].filter(s => s.checkVisibility() && s.querySelector('label')).map(s => [s.querySelector('label').textContent, s.querySelector('input').id])`);
      const id = name => '#' + inputs.find(i => i[0] === name)?.[1];
      const move = (name, ...values) => page.run(`(async () => { const i = document.querySelector('${id(name)}');
        i.dispatchEvent(new PointerEvent('pointerdown', {bubbles: true}));
        for (const v of ${JSON.stringify(values)}) { i.value = v; i.dispatchEvent(new Event('input', {bubbles: true})); await new Promise(d => setTimeout(d, 120)); }
        i.dispatchEvent(new PointerEvent('pointerup', {bubbles: true})); i.dispatchEvent(new Event('change', {bubbles: true})); })()`);
      await does(far, 'speakers: a level under a finger is one change', [['speakerto', 'fc.db', `2 0 ${at}`], ['speakerto', 'fc.db', `3.5 1 ${at}`], ['speakerto', 'fc.db', `4 1 ${at}`]],
        () => move(T['spk.level'], 2, 3.5, 4));
      await does(far, 'speakers: and the next finger, another', [['speakerto', 'fc.db', `-6 0 ${at}`]], () => move(T['spk.level'], -6));
      await does(far, 'speakers: how far', [['speakerto', 'fc.metres', `3 0 ${at}`]], () => move(T['spk.far'], 27));
      check(await reads(page, '.sl output', '3.0 m, 9.8 ft, 8.7 ms'), 'speakers: as each one measures it');
      // (what the player says is what is seen, also between two of the steps)
      is({at: told(0).find(p => p[0] === 'speakers')[2].at.map(s => s.n === 'FC' ? {...s, db: 1.5, m: 6.3} : s)});
      await sleep(1700);
      is({undo: false, at: told(0).find(p => p[0] === 'speakers')[2].at.map(s => s.n === 'FC' ? {...s, db: -3, m: 6.3} : s)});
      check(await reads(page, '.sl output', '6.3 m') && await reads(page, '.sl output', '-3.0 dB'), 'speakers: what the player says is what is seen');
      check(!await page.run(`[...document.querySelectorAll('main button')].some(b => b.checkVisibility() && b.innerText === ${JSON.stringify(T.undo)})`), 'speakers: nothing to undo');
      is({});
      // the bass
      await does(far, 'speakers: which ones leave their bass to the subwoofer', [['speakerto', 'front.cut', `80 0 ${at}`]], async () => {
        await press(page, 'spk.front');
        check(await page.run(`document.querySelector('.sheet [role=radio][aria-checked=true] b').textContent`) === T['spk.large'], 'speakers: how they are');
        await press(page, 'spk.small', {n: 80});
      });
      await does(far, 'speakers: the channel of the subwoofer', [['speakerto', 'louder', `0 0 ${at}`]], () => press(page, 'spk.ten'));
      is({sub: false, bass: false, at: told(0).find(p => p[0] === 'speakers')[2].at.filter(s => s.n !== 'LFE')});
      check(await reads(page, '.cap', T['spk.nosub']) && await page.run(`[...document.querySelectorAll('main .row b')].every(b => !b.checkVisibility() || b.textContent !== ${JSON.stringify(T['spk.front'])})`),
        'speakers: with no subwoofer nobody can leave it the bass, and it says so');
      is({});
      // all of them
      await does(far, 'speakers: undone', [['speakersdo', 'undo', at]], () => press(page, 'undo'));
      await does(far, 'speakers: off', [['speakersdo', 'off', at]], () => press(page, 'spk.use'));
      is({on: false});
      check(await page.until(`document.querySelector('${spot('fc')} small').matches('.rests')`), 'speakers: off, how each one is rests');
      is({});
      check(await page.until(`!document.querySelector('.spk .rests')`), 'speakers: on, it does not');
      await does(far, 'speakers: back to normal, not with one press', [], () => press(page, 'spk.normal'));
      await does(far, 'speakers: and with the second', [['speakersdo', 'normal', at]], () => press(page, 'spk.normal.yes'));
      await does(far, 'speakers: one after another, by themselves, until somebody stops them', [['speaker', 0], ['speaker', 1], ['speaker', -1]], async () => {
        await press(page, 'spk.all');
        await sleep(2600);
        await press(page, 'spk.stop');
      }, 2300);
      // the sound goes to another output by now
      far.kodi('comes 155 nothing');
      await far.sure();
      await move(T['spk.level'], 1);
      check(await says(page, 'sound.else'), 'speakers: of another output nothing is changed, and it says so');
      far.kodi('comes 155 done');
      is({can: false});
      check(await page.until(`![...document.querySelectorAll('main .sl label')].some(l => l.checkVisibility() && l.textContent === ${JSON.stringify(T['spk.level'])})`), 'speakers: an output that cannot be told apart has nothing to keep');
      return [page];
    },

    /** The correction of the room: what is in use, what comes from here, and what is wrong with it, before it is sent and after */
    async room(far, browser) {
      const page = await enters(far, await browser.page(), 3), place = 'LG TV SSCR2';
      film(far);
      await house(far, browser);
      const is = more => far.tell('room', 3, {...told(0).find(p => p[0] === 'room')[2], ...more});
      await section(page, 'sound');
      check(await reads(page, 'section p', CORRECTION.name) && await page.until(`document.querySelectorAll('main .graph canvas').length === 2`), 'room: the one in use, drawn');
      await does(far, 'room: off', [['roomdo', 'off', place]], () => press(page, 'room.on'));
      const rests = `!!document.querySelectorAll('main .graph canvas')[1].closest('.rests')`;
      check(!await page.run(rests), 'room: until the player says so, it is on');
      is({on: false});
      check(await page.until(rests), 'room: off, its curve rests');
      is({});
      check(await page.until(`!(${rests})`), 'room: on, it is seen whole');
      await press(page, 'room.open');
      check(await reads(page, '.sheet dd', '3.2 dB lower') && await reads(page, '.sheet dd', '170 ms') && await reads(page, '.sheet dd', '44.1 kHz and 48 kHz') && await reads(page, '.sheet dd', 'Subwoofer, Side left'),
        'room: what it does');
      await press(page, 'spk.fc');
      check(await reads(page, '.sheet .cap', '65,536'), 'room: speaker by speaker');
      await does(far, 'room: removed, not with one press', [], () => press(page, 'room.out'));
      await does(far, 'room: and with the second', [['roomdo', 'out', place]], () => press(page, 'room.out.yes'));
      is({v: 2, name: undefined, on: false, undo: true});
      gives(far, '151', {});
      await does(far, 'room: undone', [['roomdo', 'undo', place]], () => press(page, 'undo'));

      // files of here. wav: [name, channels, rate, points, bits]
      const drop = (...files) => page.run(`(() => { const d = new DataTransfer(), text = (v, at, s) => [...s].forEach((c, i) => v.setUint8(at + i, c.charCodeAt(0)));
        for (const [name, ...more] of ${JSON.stringify(files)}) {
          if (typeof more[0] === 'string') { d.items.add(new File([more[0]], name)); continue; }
          const [channels, rate, points] = more, frame = channels * 4, v = new DataView(new ArrayBuffer(44)), long = frame * points;
          text(v, 0, 'RIFF'); v.setUint32(4, 36 + long, true); text(v, 8, 'WAVEfmt '); v.setUint32(16, 16, true); v.setUint16(20, 3, true); v.setUint16(22, channels, true);
          v.setUint32(24, rate, true); v.setUint32(28, rate * frame, true); v.setUint16(32, frame, true); v.setUint16(34, 32, true); text(v, 36, 'data'); v.setUint32(40, long, true);
          d.items.add(new File([v, new Uint8Array(long)], name));
        }
        for (const type of ['dragenter', 'dragover', 'drop']) document.body.dispatchEvent(new DragEvent(type, {bubbles: true, cancelable: true, dataTransfer: d})); })()`);
      const sent = o => o.filter(q => q[0] !== 'upload' && !(q[0] === 'roomlook' && q[1] === ''));
      const seen = (name, more = {}) => ({now: {...CORRECTION, name, ...more}});
      gives(far, '153.', seen('Sala.wav'));
      const bytes = (channels, points) => `${44 + 4 * channels * points} bytes`;
      await does(far, 'room: a file of here, and what it does is asked for', o => same(sent(o), [['roomfile', 'first', 'Sala.wav', bytes(8, 4096)], ['roomlook', 'Sala.wav']]), () => drop(['Sala.wav', 8, 48000, 4096]), 1500);
      check(await reads(page, '.came b', 'Sala.wav') && await page.until(`document.querySelectorAll('.sheet .came canvas').length === 1`), 'room: seen before it is heard');
      await page.shot(join(pictures, '390-room-came.png'), {whole: true});
      await does(far, 'room: used where the page showed', [['roomdo', 'use', place]], () => press(page, 'room.use', {name: place}));
      check(await says(page, 'room.used'), 'room: and it says so');

      // one for each speaker: the names say which, and somebody says the rest; the page writes the text that goes with them
      await does(far, 'room: one for each speaker, asked first', [], () => drop(['Sala L 48.wav', 1, 48000, 1024], ['Sala R 48.wav', 1, 48000, 1024], ['Sala X 48.wav', 1, 48000, 1024]), 500);
      const chosen = () => page.run(`[...document.querySelectorAll('.files select')].map(s => s.value).join()`);
      check(await chosen() === 'FL,FR,' && await page.run(`[...document.querySelectorAll('.came .btn')].find(b => b.innerText === ${JSON.stringify(T['room.see'])}).disabled`), `room: what the names say: ${await chosen()}`);
      check(await page.run(`document.querySelectorAll('.files select')[2].querySelector('[value=FL]').disabled`), 'room: a speaker has one');
      await page.shot(join(pictures, '390-room-files.png'));
      await page.run(`(() => { const s = document.querySelectorAll('.files select')[2]; s.value = 'FC'; s.dispatchEvent(new Event('change', {bubbles: true})); })()`);
      const zeros = '0 0 0 0 0 0 0 0', mono = bytes(1, 1024);
      const writes = `48000 8 8 63F\n${zeros}\n${zeros}\nSala L 48.wav\n0\n0.0\n0.0\nSala R 48.wav\n0\n1.0\n1.0\nSala X 48.wav\n0\n2.0\n2.0\n`;
      await does(far, 'room: with the text that says it', o => same(sent(o), [['roomfile', 'first', 'Sala L 48.wav', mono], ['roomfile', 'next', 'Sala R 48.wav', mono], ['roomfile', 'next', 'Sala X 48.wav', mono],
        ['roomfile', 'next', 'Sala', `${writes.length} bytes`], ['roomlook', 'Sala']]), () => press(page, 'room.see'), 1800);
      const wrote = await page.run(`import('/room.js').then(m => m.convolver(48000, [['L', 'FL'], ['R', 'FR'], ['X', 'FC']].map(([n, to]) => ({name: 'Sala ' + n + ' 48.wav', to})), ['FL', 'FR', 'FC', 'LFE', 'SL', 'SR', 'BL', 'BR']))`);
      check(wrote === writes, `room: the text that it wrote: ${JSON.stringify(wrote)}`);
      const guessed = await page.run(`import('/room.js').then(m => ['Front Left.wav', 'delantero_dcho-R.wav', 'CenterSpeaker.wav', 'Sub 1.wav', 'Left Surround.wav', 'RR.wav', 'SBL_96k.wav', 'Lateral izquierdo.wav', 'Trasero der.wav', 'Kitchen.wav']
        .map(n => m.guess(n, ['FL', 'FR', 'FC', 'LFE', 'SL', 'SR', 'BL', 'BR'])).join() + '|' + m.guess('SL.wav', ['FL', 'FR', 'FC', 'LFE', 'BL', 'BR']))`);
      check(guessed === 'FL,FR,FC,LFE,SL,BR,BL,SL,BR,|BL', `room: what a name says: ${guessed}`);
      await press(page, 'lut.later');

      // a text that asks for files that are not there, and the ones that come later
      const recipe = '48000 2 2 3\r\n0 0\r\n0 0\r\nC:\\REW\\Left.wav\r\n0\r\n0.0\r\n0.0\r\nC:\\REW\\Right.wav\r\n0\r\n1.0\r\n1.0\r\n';
      await does(far, 'room: nothing goes while something is missing', [], () => drop(['Room.cfg', recipe], ['left.WAV', 1, 48000, 1024]), 500);
      check(await reads(page, '.came .note', text('room.missing', {list: 'Right.wav'})), 'room: and it says what');
      await does(far, 'room: with the last one, all of it', o => same(sent(o).map(q => q.slice(0, 3)), [['roomfile', 'first', 'Room.cfg'], ['roomfile', 'next', 'left.WAV'], ['roomfile', 'next', 'Right.wav'], ['roomlook', 'Room.cfg']]),
        () => drop(['Right.wav', 1, 48000, 1024]), 1800);
      await press(page, 'lut.later');
      // several rates: a list of them
      gives(far, '153.', seen('Room', {refused: true, rate: 96000, used: 96000}));
      await does(far, 'room: one for each rate, and the list of them', o => same(sent(o), [['roomfile', 'first', 'Room 44.wav', bytes(2, 1024)], ['roomfile', 'next', 'Room 96.wav', bytes(2, 1024)],
        ['roomfile', 'next', 'Room', `${'Room 44.wav\nRoom 96.wav\n'.length} bytes`], ['roomlook', 'Room']]), () => drop(['Room 44.wav', 2, 44100, 1024], ['Room 96.wav', 2, 96000, 1024]), 1800);
      check(await reads(page, '.came .note', text('room.refused', {rate: '96 kHz'})), 'room: one that is too long says at which rate, and what to do');
      // the player forgot the files: they go once more, and by themselves
      await does(far, 'room: used too late, they go again', o => same(sent(o).map(q => q.slice(0, 2)), [['roomdo', 'use'], ['roomfile', 'first'], ['roomfile', 'next'], ['roomfile', 'next'], ['roomlook', 'Room']]), async () => {
        far.kodi('comes 154 nothing');
        await far.sure();
        await press(page, 'room.use', {name: place});
        await sleep(300);
        far.kodi('comes 154 done');
      }, 1500);
      await press(page, 'lut.later');

      // what is wrong, and is not even sent
      await does(far, 'room: what cannot be is not sent', [], () => drop(['Long.wav', 1, 8000, 24001], ['Broken.wav', 'RIFF1234WAVEjunk'], ['notes.txt', 'Hello']), 500);
      check(await reads(page, '.files small', text('room.why.long', {n: 3})) && await reads(page, '.files small', T['room.why.wave']) && await reads(page, '.files small', T['room.why.other']), 'room: and each one says why');
      await press(page, 'cancel');
      await does(far, 'room: nor what is too large', [], () => page.run(`(() => { const d = new DataTransfer(), b = new Uint8Array(1 << 20); b.set([82, 73, 70, 70]);
        d.items.add(new File(Array(65).fill(b), 'Huge.wav')); document.body.dispatchEvent(new DragEvent('drop', {bubbles: true, cancelable: true, dataTransfer: d})); })()`), 900);
      check(await reads(page, '.files small', text('room.why.large', {most: '64 MB'})), 'room: and how large it may be');
      await press(page, 'cancel');
      await does(far, 'room: two for the same rate', [], () => drop(['A.wav', 2, 48000, 1024], ['B.wav', 2, 48000, 1024]), 500);
      check(await reads(page, '.came .note', text('room.two', {rate: '48 kHz'})), 'room: it says so');
      await does(far, 'room: and without one of them, it goes', o => same(sent(o).at(-1), ['roomlook', 'B.wav']), () => press(page, 'room.leave', {name: 'A.wav'}), 1500);
      await press(page, 'lut.later');
      // what the player says of one
      for (const [came, words] of [[{why: 'line', line: 7}, text('room.why.line', {line: 7})], [{why: 'missing', line: 4, name: 'Left.flac'}, text('room.why.missing', {line: 4, name: 'Left.flac'})],
        [{why: 'silent', line: 0}, T['room.why.silent']]]) {
        gives(far, '153.', came);
        await drop(['Bad.wav', 1, 48000, 64]);
        check(await reads(page, '.came .note', words), `room: ${came.why}`);
      }
      gives(far, '153.', seen('Bad.wav', {fits: false, speakers: [{n: 'FL FR'}]}));
      await drop(['Bad.wav', 1, 48000, 64]);
      check(await reads(page, '.came .note', T['room.not.here']) && !await click(page, text('room.use', {name: place})), 'room: one that is for no speaker of here is not offered');
      await press(page, '.came .acts .btn');
      // left half way, and what comes after it is whole
      const wifi = much => page.ask('Network.emulateNetworkConditions', {offline: false, latency: 0, downloadThroughput: -1, uploadThroughput: much});
      await wifi(1e6);
      await does(far, 'room: left half way', o => !sent(o).length, async () => {
        await drop(['Large.wav', 8, 48000, 80000]);
        check(await page.until(`document.querySelector('.came progress')?.value > 0`), 'room: how much of it is there');
        await press(page, 'cancel');
      }, 700);
      await wifi(-1);
      const goes = await later(far, 2500);
      check(!goes.some(o => o[0] === 'roomfile'), 'room: and the rest of it does not go');
      check(await page.run(`!document.querySelector('.came') || !document.querySelector('.came progress')`), 'room: and it is gone');
      far.tell('sound', 3, {...told(0).find(p => p[0] === 'sound')[2], v: 2, asis: true});
      check(await reads(page, '.sheet .note', T['room.asis']), 'room: while the sound goes untouched, it says that it does nothing to it');
      await page.key('Escape');
      const after = await later(far, 1500);
      check(!after.some(o => o[0].startsWith('room')), `room: closed, nothing is asked for: ${JSON.stringify(after)}`);
      return [page];
    },

    async pc(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      film(far);
      await house(far, browser);
      await section(page, 'pc');
      check(await page.until(`document.querySelector('main h1').textContent === '${T['pc.fine']}'`) && await reads(page, '.odd', T['pc.wifi.weak']), 'pc: it is fine, and what is worth a look');
      check(await reads(page, '.h2r .num', '3 of 6'), 'pc: what it knows of the first steps');
      await does(far, 'pc: a report', [['report']], async () => {
        await press(page, 'report.make');
        await press(page, '.sheet .btn.on');
      });
      far.tell('pc', 4, {report: {state: 'making', since: 1}, update: {state: 'current'}});
      check(await page.until(`document.querySelector('.sheet progress')`), 'pc: it is being made');
      far.file('part', Buffer.alloc(300000, 'PK.. '));
      far.kodi('give 163 data @FAR/part');
      far.tell('pc', 4, {report: {state: 'ready', files: 21, bytes: 1500000, part: 1 << 20, name: 'hades-report.zip'}, update: {state: 'current'}});
      await page.run(`window.kept = []; URL.createObjectURL = b => (kept.push(b.size), 'blob:none'); HTMLAnchorElement.prototype.click = function() { kept.push(this.download); }`);
      await does(far, 'pc: brought in pieces', o => same(o.filter(q => q[0] === 'reportpart'), [['reportpart', 0], ['reportpart', 1]]), () => press(page, 'report.keep'), 1500);
      check(same(await page.run('kept'), [600000, 'hades-report.zip']), `pc: and kept here: ${await page.run('JSON.stringify(kept)')}`);
      await page.key('Escape');
      await press(page, 'log');
      check(await page.until(`document.querySelectorAll('.log mark').length === 4`), 'pc: the log');
      await page.run(`(() => { const i = document.querySelector('.sheet input'); i.value = 'repository'; i.dispatchEvent(new Event('input')); })()`);
      check(await page.until(`document.querySelectorAll('.log mark').length === 1`) && await reads(page, '.sheet .cap', 'Taken out before it left the PC: addresses: 1'), 'pc: a word in it, and what was taken out');
      await page.key('Escape');
      far.kodi('comes 165 question');
      await far.sure();
      await does(far, 'pc: a phone that may do more', [['phonelevel', 'bb22', '4']], async () => {
        await press(page, 'Ana’s phone');
        await press(page, 'level.administer');
      });
      check(await says(page, 'ask.tv'), 'pc: it is asked at the TV');
      await page.key('Escape');
      // (one that can make keys knows those that it made)
      await press(page, 'My phone');
      await press(page, 'phone.out');
      check(await page.until(`document.querySelector('.sheet').textContent.includes(${JSON.stringify(text('phone.out.keys', {names: 'Living room lights'}))})`, 4000),
        'pc: of a phone that may make keys, that those go on');
      await page.key('Escape');
      await does(far, 'pc: a phone out, asked twice', [['phoneout', 'cc33', '']], async () => {
        await press(page, 'iPad, Safari');
        await press(page, 'phone.out');
        await press(page, 'phone.out.yes');
      });
      await page.key('Escape');
      await press(page, 'unseen');
      check(await page.until(`document.querySelector('main.unseen h1')?.textContent === '${T.unseen}'`), 'pc: a TV that shows nothing');
      await section(page, 'pc');
      await does(far, 'pc: Windows, only this once', [['restart', 2]], async () => {
        await press(page, 'power.all');
        await press(page, 'power.windows');
        await press(page, 'power.windows');
      });
      // what a new version changes: the address that its signed manifest gives, and only one that a page may offer
      await press(page, 'update');
      const link = `(() => { const a = document.querySelector('.sheet a'); return a && [a.textContent, a.href, a.rel, a.target]; })()`, NEWS = 'https://example.org/v3.0.1';
      for (const [notes, good] of [[NEWS, true], ['http://example.org/v3.0.1', false], ['javascript:alert(1)', false], [undefined, false]]) {
        far.tell('pc', 4, {update: {state: 'newer', version: '3.0.1', notes}});
        await page.until(`document.querySelector('.sheet h3').textContent.includes('3.0.1')`);
        await sleep(200);
        const is = await page.run(link);
        check(good ? same(is, [text('update.notes', {version: '3.0.1'}), notes, 'noopener noreferrer', '_blank']) : !is, `pc: what changes in a version, from ${notes}: ${is}`);
      }
      far.tell('pc', 4, {update: {state: 'current', notes: NEWS}});
      check(await page.until(`!document.querySelector('.sheet a')`), 'pc: and nothing of it with no new version');
      await page.key('Escape');
      far.kodi('comes 185 question');
      await far.sure();
      const kept = {id: 'k1', name: 'Living room lights', may: ['pause', 'play']};
      await does(far, 'pc: a key for home automation', [['keyadd', '{"name":"Lights","may":["play","pause"]}']], async () => {
        await press(page, 'programs');
        await press(page, 'program.add');
        await page.run(`document.querySelector('.sheet input').value = 'Lights'`);
        await press(page, 'may.play');
        await press(page, 'may.pause');
        await press(page, 'program.make');
      });
      // its line comes by itself, once, to who has just made it; and that of another one is told to nobody
      gives(far, '184', [kept, {id: 'k2', name: 'Lights', secret: '5f'.repeat(32), may: ['play', 'pause']}]);
      check(await page.until(`document.querySelector('.log.short')`, 9000), 'pc: the line of a new key comes by itself');
      const line = await page.text('.log.short');
      check(line.includes('k2 $(date +%s)') && line.includes('hexkey:5f5f') && line.includes('/a'), 'pc: the line of a key');
      await page.key('Escape');
      await press(page, 'programs');
      await press(page, 'Living room lights');
      check(await page.run(`document.querySelector('.sheet').textContent.includes(${JSON.stringify(T['program.kept'])}) && !document.querySelector('.log.short')`),
        'pc: a key that was made before says nothing of its line');
      await page.key('Escape');
      // another Hades of the house: only an address of the house
      for (const [at, good] of [['evil.example.org', false], ['8.8.8.8', false], ['javascript:alert(1)', false], ['192.168.1.30', true]]) {
        await press(page, 'homes');
        await page.run(`document.querySelectorAll('.sheet input')[1].value = ${JSON.stringify(at)}`);
        await press(page, 'homes.add');
        await sleep(150);
        check(await page.run(`(localStorage.getItem('hades-web-homes') || '').includes(${JSON.stringify(at)})`) === good, `pc: ${at} is ${good ? '' : 'not '}one of the house`);
        await page.key('Escape');
      }
      return [page];
    },

    async settings(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      film(far);
      const all = await house(far, browser);
      await section(page, 'pc');
      await press(page, 'settings');
      check(await page.until(`document.querySelectorAll('main .row').length === 9`), 'settings: the parts that Kodi tells');
      await press(page, 'Dolby Vision');
      check(await page.until(`document.querySelectorAll('.set').length === 7 && document.querySelector('main h1').textContent === 'Dolby Vision'`), 'settings: those of one');
      const ID = 'videoscreen.hadesdvhdr10peak', one = () => page.run(`document.querySelector('[data-id="${ID}"]').dataset.changed`);
      check(await one() === 'yes', 'settings: one that is not as it comes');
      await does(far, 'settings: back to how it comes', [['settingnormal', ID, '']], () => press(page, 'set.normal', {value: '1,000 cd/m2'}));
      // one that the TV tries by itself: it is said where to look
      check(await reads(page, '[data-id="videoscreen.hadesdv1080"] .from', T['set.tv']), 'settings: one that the TV asks about');
      await does(far, 'settings: and turned on', [['settingto', 'videoscreen.hadesdv1080', 'true']], () => press(page, '[data-id="videoscreen.hadesdv1080"] .row'));
      check(await says(page, 'set.tv.now'), 'settings: the TV has it now');
      const changed = JSON.parse(JSON.stringify(all['80.system.dolbyvision']));
      changed.groups[1].s[0].v = '1000';
      // (a new one that nobody wrote here: it is Kodi's, and it is there)
      changed.groups[0].s.push({id: 'videoscreen.hadesnew', n: 'Something new', h: '', l: 3, v: 'b', d: 'a', k: 'pick', o: [['a', 'One way'], ['b', 'Another way']]},
        {id: 'videoscreen.hadeshard', n: 'Something hard', h: '', l: 4, v: 'false', d: 'false', k: 'bool'});
      gives(far, '80.system.dolbyvision', changed);
      far.tell('set', 3, {n: 2, back: true, again: true});
      check(await reads(page, '.set b', 'Something new') && await one() === undefined, 'settings: what changed on the TV is here at once, and what is new too');
      check(!await reads(page, '.set b', 'Something hard', 300), 'settings: those of a higher level are not in sight');
      await press(page, 'set.more', {n: 1});
      check(await reads(page, '.set b', 'Something hard'), 'settings: until they are asked for');
      await does(far, 'settings: another value', [['settingto', 'videoscreen.hadesnew', 'a']], async () => {
        await press(page, 'Something new');
        await press(page, 'One way');
      });
      await does(far, 'settings: undone and done again', [['step', -1], ['step', 1]], async () => {
        await press(page, 'undo');
        await sleep(100);
        await press(page, 'redo');
      });
      // one that may leave the screen black: Kodi counts
      far.kodi('comes 81 done');
      await far.sure();
      const until = 14000;
      await does(far, 'settings: one that may leave the screen black', [['settingto', 'videoscreen.hadesdvnative', 'false']], () => press(page, 'Native Dolby Vision output'));
      far.kodi(`tell set 3 {"n":3,"trial":{"id":"videoscreen.hadesdvnative","n":"Native Dolby Vision output","until":@IN${until}}}`);
      check(await page.until(`document.querySelector('.trial')`) && await page.run(`document.querySelector('.trial .num').textContent`) >= '12', 'settings: does it look right?');
      await page.shot(join(pictures, '390-trial.png'));
      await sleep(1200);
      check(+await page.run(`document.querySelector('.trial .num').textContent`) <= 13, 'settings: the seconds that are left');
      await does(far, 'settings: yes', [['settingkeep', 1]], () => press(page, 'trial.keep'));
      far.tell('set', 3, {n: 4});
      check(await page.until(`!document.querySelector('.trial')`), 'settings: and it goes');
      // found as somebody would say it
      await press(page, 'find.setting');
      await page.type('shadows');
      check(await reads(page, '.sheet .row', 'Lift the black'), 'settings: found by what people call it');
      const rows = await page.run(`[...document.querySelectorAll('.sheet .found2 .row b')].map(b => b.textContent)`);
      check(rows[0].startsWith('Lift the black') && rows.includes(T['hand.title.film']), `settings: the plain one before what is for few: ${rows}`);
      await page.key('Enter');
      check(await page.until(`document.querySelector('.set.found')?.dataset.id === 'videoscreen.hadesdvblacklift'`), 'settings: and it goes to it');
      far.kodi('comes 81 not');
      await far.sure();
      await slide(page, '[data-id="videoscreen.hadesdvblacklift"] input', 5);
      check(await says(page, 'set.not'), 'settings: what cannot be is said');
      return [page];
    },

    async tuning(far, browser) {
      const page = await enters(far, await browser.page(DESK), 4);
      film(far);
      await house(far, browser);
      await section(page, 'tuning', '.st-body');
      check(await page.until(`document.querySelector('.screen:not([data-empty]) .cut:not([hidden])') && document.querySelectorAll('.stats dd').length === 3`), 'tuning: everything in sight');
      check(await page.run(`document.documentElement.scrollHeight <= innerHeight && document.documentElement.scrollWidth <= innerWidth`), 'tuning: in one screen');
      // only the keys: every control is reached, and none keeps the focus
      const names = new Set();
      for (let i = 0; i < 70; ++i) {
        await page.key('Tab');
        names.add(await page.run(`(() => { const e = document.activeElement; return e === document.body ? '' : (e.ariaLabel || e.getAttribute('aria-labelledby') || e.innerText || e.id || e.type || '').trim(); })()`));
      }
      for (const what of ['undo', 'look.hold.short', 'projector', 'signal', 'meter.freeze', 'meter.window', 'tuning.b', 'save', 'tuning.colour', 'screen.cut'])
        check([...names].some(n => n.startsWith(T[what] || what)), `tuning: with the keys: ${T[what] || what}`);
      await does(far, 'tuning: the original, with a key', [['original', 1], ['original', 0]], async () => {
        await page.run(`document.querySelector('.hold').focus()`);
        await page.ask('Input.dispatchKeyEvent', {type: 'keyDown', key: ' ', text: ' ', windowsVirtualKeyCode: 32});
        await sleep(150);
        await page.ask('Input.dispatchKeyEvent', {type: 'keyUp', key: ' ', windowsVirtualKeyCode: 32});
      });
      await does(far, 'tuning: the other try', [['tryside', 1]], () => press(page, 'tuning.b'));
      // (its middle, that has the lights of the scale at its left)
      const wide = await page.run(`document.querySelector('.st-film canvas').getBoundingClientRect().width`), at = 7548 * (wide / 2 - 60) / (wide - 72);
      await does(far, 'tuning: a moment of the film', o => o.length === 1 && o[0][0] === 'seekto' && Math.abs(o[0][1] - at) < 20, async () =>
        page.click('.st-film canvas'));
      await page.key('k', {modifiers: 2});
      check(await page.until(`document.activeElement?.matches('.sheet input[type=search]')`), 'tuning: Ctrl and K');
      await page.type('voices');
      check(await reads(page, '.sheet .row', 'Dynamic range compression'), 'tuning: and it finds');
      await page.key('Escape');
      check(await page.until(`!document.querySelector('.sheet')`), 'tuning: Escape');
      await press(page, 'tuning.colour');
      check(await page.until(`document.querySelector('.st-in .set')`), 'tuning: the settings beside it');

      // the profiles: as many as there may be, with names as long as they may be. All are read whole, and the one in use is seen
      const names40 = Array.from({length: 16}, (_, i) => `${['Films at night, with the corridor lit', 'Dark room', 'Schwarzweißfilmwiedergabeeinstellungen'][i % 3]} ${i}`.slice(0, 40));
      await house(far, browser, 0, tells => (tells[137].list = names40.map(n => ({...tells[137].list[0], n})), tells));
      far.tell('pic', 3, pic({v: 5, profile: 15, by: 'hand', name: names40[15]}));
      for (const [width, height] of [[1180, 720], [1280, 800], [1920, 1080]]) {
        await page.size(width, height, false, 1);
        await page.go(URL_);
        await phase(page, 'in');
        await section(page, 'tuning', '.st-body');
        check(await page.until(`document.querySelectorAll('.st-top .pills button').length === 18`), `tuning: ${width}, all the profiles`);
        await sleep(400);
        const out = await page.run(LAYOUT);
        check(out.length === 0, `tuning: ${width}, with long names: ${out.join('; ')}`);
        check(await page.run(`(() => { const b = document.querySelector('.st-top [aria-pressed=true]'), r = b.getBoundingClientRect(), a = b.parentElement.getBoundingClientRect();
          return b.dataset.id === '15' && r.top >= a.top - 1 && r.bottom <= a.bottom + 1; })()`), `tuning: ${width}, the profile in use is in sight`);
        check(await page.run(`(() => { const r = document.querySelector('.st-mid .save').getBoundingClientRect(), a = document.querySelector('.st-mid').getBoundingClientRect(); return r.height > 40 && r.bottom <= a.bottom; })()`),
          `tuning: ${width}, and what is tried can be kept at any moment`);
        check(await page.run(`document.documentElement.scrollHeight <= innerHeight`), `tuning: ${width}, and it is one screen`);
        const room = await page.run(`document.querySelector('.st-body').getBoundingClientRect().height`);
        check(room > 300, `tuning: ${width}, and the names leave room for the rest: ${room}`);
        await page.shot(join(pictures, `tuning-names-${width}.png`));
      }
      return [page];
    },

    /** Look on a computer: its two columns end together, whichever of them has more to say */
    async columns(far, browser) {
      const most = await longer(far), page = await enters(far, await browser.page(DESK), 4);
      film(far);
      for (const profiles of [1, 16]) {
        await house(far, browser, 0, tells => (tells[137].list = Array.from({length: profiles}, (_, i) => ({...tells[137].list[0], n: `Films at night ${i}`})), tells));
        for (const [width, height] of [[1180, 720], [1280, 800], [1440, 900], [1920, 1080]]) {
          await page.size(width, height, false, 1);
          for (const code of ['en_gb', 'qa_zz']) {
            await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
            await page.go(URL_);
            await phase(page, 'in');
            await section(page, 'picture', '*');
            await click(page, 'look', code === 'qa_zz' ? most : words(code));
            check(await page.until(`document.querySelectorAll('.look > div').length === 4 && document.querySelectorAll('.look .pills button').length === ${profiles + 2}`), `columns: ${width}, ${code}, ${profiles}: all of it`);
            await sleep(400);
            const out = await page.run(LAYOUT);
            check(out.length === 0, `columns: ${width}, ${code}, with ${profiles} profiles: ${out.join('; ')}`);
            const curve = await page.run(`(() => { const r = document.querySelector('.look .graph canvas').getBoundingClientRect(); return [r.width, r.height]; })()`);
            check(curve[1] >= curve[0] * .55, `columns: ${width}, ${code}, and the curve is never squeezed: ${curve}`);
            const empty = await page.run(`(() => { const s = document.querySelector('.look > div:nth-child(2) > section'), last = [...s.children].filter(e => e.offsetParent).at(-1); return s.getBoundingClientRect().bottom - last.getBoundingClientRect().bottom; })()`);
            check(Math.abs(empty) < 2, `columns: ${width}, ${code}, with ${profiles}: the curve takes what is left: ${empty}`);
            if (code === 'en_gb')
              await page.shot(join(pictures, `columns-${width}-${profiles}.png`), {whole: true});
          }
        }
      }
      return [page];
    },

    /** A phone on its side: the sections beside the page, clear of the camera, and all of the height for what is read */
    async lying(far, browser) {
      const most = await longer(far), page = await enters(far, await browser.page({width: 844, height: 390}), 4);
      film(far);
      await house(far, browser);
      const box = what => page.run(`(() => { const r = document.querySelector('${what}').getBoundingClientRect(); return [r.left, r.top, r.right, r.bottom]; })()`);
      const safe = (left, right, bottom) => page.ask('Emulation.setSafeAreaInsetsOverride', {insets: {left, right, bottom}});
      // (iPhone 15, 14 Pro Max, SE; two of Android; and the camera at one side, at the other, and with nothing at any)
      for (const [width, height, side] of [[844, 390, 47], [932, 430, 59], [667, 375, 0], [740, 360, 0], [915, 412, 40], [568, 320, 0]]) {
        await page.size(width, height, true, 2);
        await safe(side, side, side ? 21 : 0);
        for (const code of ['es_es', 'qa_zz']) {
          await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
          await page.go(URL_);
          await phase(page, 'in');
          for (const [id, part] of [['now'], ['remote'], ['library'], ['picture', 'look'], ['sound'], ['pc']]) {
            const what = `lying: ${width} x ${height}, ${code}, ${id}`;
            await section(page, id, '*');
            if (part)
              await click(page, part, code === 'qa_zz' ? most : words(code));
            await sleep(350);
            const out = await page.run(LAYOUT);
            check(out.length === 0, `${what}: ${out.join('; ')}`);
            const [nav, first] = [await box('.nav'), await box('.tabs button')], rtl = code === 'qa_zz';
            check(rtl ? Math.round(nav[2]) === width && width - first[2] >= side : nav[0] === 0 && first[0] >= side, `${what}: the sections, clear of the camera: ${nav} ${first}`);
            const far_ = await page.run(`Math.${rtl ? 'min' : 'max'}(...[...document.querySelectorAll('main button, .head button')].filter(b => b.offsetParent && !b.closest('.pills, .seg, .shelf')).map(b => b.getBoundingClientRect().${rtl ? 'left' : 'right'}))`);
            check(rtl ? far_ >= side - 1 : far_ <= width - side + 1, `${what}: and what is at the other side: ${far_}`);
            await page.run(`scrollTo(0, 1e5)`);
            await sleep(60);
            const last = await page.run(`Math.max(...[...document.querySelectorAll('main button')].filter(b => b.offsetParent && !b.closest('.save')).map(b => b.getBoundingClientRect().bottom))`);
            check(last <= height - (side ? 21 : 0) + 1, `${what}: and the end of the page is reached: ${last}`);
            check(id === 'remote' || (await box('.head'))[3] <= 0 || await page.run('scrollY < 40'), `${what}: what is at the top goes with it`);
            if (side === 47)
              await page.shot(join(pictures, `lying-${id}-${code}.png`));
          }
        }
      }
      await safe(0, 0, 0);
      await page.run(`localStorage.setItem('hades-web-language', 'en_gb')`);
      await page.size(844, 390, true, 2);
      await page.go(URL_);
      await phase(page, 'in');
      for (const id of ['remote', 'library', 'picture', 'sound', 'now']) {
        await page.tap(`.tabs [data-tab=${id}]`);
        check(await page.until(`document.querySelector('main.${id}, main[data-section=${id}]') || document.querySelector('.tabs [data-tab=${id}]').ariaCurrent === 'page'`), `lying: a finger opens ${id}`);
      }
      // (and stood up again: at the bottom, as always)
      await page.size(390, 844, true, 2);
      await sleep(200);
      const nav = await box('.tabs');
      check(nav[1] > 700 && nav[2] - nav[0] > 300, `lying: stood up, the sections are at the bottom: ${nav}`);
      return [page];
    },

    /** Every section holds what it says: every language and a longer one from the right, on a phone, lying down, a tablet and a computer */
    async fits(far, browser) {
      const most = await longer(far), page = await enters(far, await browser.page(), 4);
      film(far);
      await house(far, browser);
      const PLACES = [['library'], ...['look', 'meters', 'rules', 'tests'].map(w => ['picture', w]), ['sound'], ['pc'], ['settings', 'dolbyvision'], ['tuning']];
      for (const [width, height, touch] of [[360, 640, true], [844, 390, true], [820, 1180, true], [1440, 900, false]]) {
        await page.size(width, height, touch, touch ? 2 : 1);
        for (const code of CODES) {
          await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
          await page.go(URL_);
          await phase(page, 'in');
          const said = code === 'qa_zz' ? most : words(code);
          for (const [id, part] of PLACES) {
            if (id === 'tuning' && width < 1180)
              continue;
            const what = `fits: ${width} x ${height}, ${code}, ${id} ${part || ''}`;
            await section(page, id === 'settings' ? 'pc' : id, id === 'tuning' ? '.st-body' : '*');
            for (const key of id === 'settings' ? ['settings', 'Dolby Vision'] : part ? [part] : [])
              check(await click(page, key, said), `${what}: ${key}`);
            await sleep(450);
            const out = await page.run(LAYOUT);
            check(out.length === 0, `${what}: ${out.join('; ')}`);
            if (code === 'qa_zz' || (code === 'es_es' && width === 844))
              await page.shot(join(pictures, `${width}-fits-${id}${part ? `-${part}` : ''}-${code}.png`), {whole: id !== 'tuning' && width !== 844});
          }
        }
      }
      return [page];
    },

    /** A line that is cut, slow, or just back: an order of a finger arrives once and soon, or not at all, and what it does is seen at once */
    async finger(far, browser) {
      const page = await enters(far, await browser.page(), 3), hides = `(on => { Object.defineProperty(document, 'hidden', {get: () => on, configurable: true}); document.dispatchEvent(new Event('visibilitychange')); })`;
      const act = (what, arg, first = '') => page.run(`(() => { ${first}; const from = Date.now(); return import('/act.js').then(m => m.act(${JSON.stringify(what)}, ${JSON.stringify(arg)})).then(came => [came, Date.now() - from]); })()`);
      film(far);
      await house(far, browser);
      await sleep(300);
      // back from a pocket: the player has forgotten that session, and the first touch is of the next one
      far.kodi('phones');
      far.file('phones', (await far.expect('phones ')).split(' ').slice(2).join(' ').replaceAll('|', '\n'));
      await page.run(`${hides}(true)`);
      far.say('porter off');
      far.kodi('off');
      far.kodi('on @FAR/phones');
      far.say('porter on');
      await sleep(1500);
      far.lines.length = 0;
      let came = await act('up', undefined, `${hides}(false)`);
      check(came[0] === 'done' && came[1] < 1500 && same(await orders(far), [['up']]), `finger: the first touch after coming back: ${came}`);
      film(far);
      await house(far, browser);
      // cut for a moment, it arrives when the connection is back; for longer, nobody wants it any more
      far.say('porter off');
      await sleep(200);
      far.lines.length = 0;
      let asked = act('playpause');
      await sleep(700);
      far.say('porter on');
      came = await asked;
      check(came[0] === 'done' && same(await orders(far), [['pauseto', 1]]), `finger: a pause while it was cut for a moment: ${came}`);
      await sleep(5200);
      far.say('porter off');
      await sleep(200);
      far.lines.length = 0;
      asked = [act('playpause'), act('up')];
      await sleep(6000);
      far.say('porter on');
      came = await Promise.all(asked);
      check(came.every(c => c[0] === 'lost') && came[0][1] < 5000 && came[1][1] < 2500, `finger: cut for six seconds: ${came}`);
      check(await page.until(`document.querySelector('.lost[hidden]')`, 9000), 'finger: it comes back');
      check(same(await orders(far, 1500), []), 'finger: and nothing of before arrives then');
      // the pictures of the library that come from far: they keep no order waiting
      film(far);
      await house(far, browser);
      far.kodi('slow 113 4000');
      await section(page, 'library');
      await page.until(`document.querySelector('.card')`);
      await sleep(600);
      far.lines.length = 0;
      let from = Date.now();
      await act('playpause');
      const paused = Date.now() - from;
      check(paused < 300 && same(await orders(far, 50), [['pauseto', 1]]), `finger: a pause while a picture takes four seconds: ${paused} ms`);
      await does(far, 'finger: five keys, one after another, meanwhile', [['up'], ['down'], ['left'], ['right'], ['ok']], () => page.run(`import('/act.js').then(async m => {
        for (const key of ['up', 'down', 'left', 'right', 'ok']) { m.act(key); await new Promise(done => setTimeout(done, 90)); } })`));
      far.kodi('slow 113 0');
      // what is pressed is seen before the player answers, and goes back if it was not done
      await section(page, 'now');
      const says = () => page.run(`document.querySelector('.trans .big').ariaLabel`);
      await page.until(`document.querySelector('.trans .big')?.ariaLabel === 'Pause'`);
      far.kodi('slow 21 900');
      far.kodi('comes 21 nothing');
      await far.sure();
      await page.run(`document.querySelector('.trans .big').click()`);
      await sleep(120);
      check(await says() === 'Play', `finger: the pause is seen before it is answered: ${await says()}`);
      check(await page.until(`document.querySelector('.trans .big').ariaLabel === 'Pause'`, 2500), 'finger: and it goes back if it was not done');
      far.kodi('slow 21 0');
      far.kodi('comes 21 done');
      // eight presses, faster than they are answered: all of them count
      far.kodi('slow 99 250');
      await press(page, 'track.subs');
      await page.until(`document.querySelector('.sheet .big3')`);
      await does(far, 'finger: eight tenths later, in eight quick presses', o => same(o.at(-1), ['subtitledelay', 800]), async () => {
        for (let i = 0; i < 8; ++i) {
          await click(page, 'subs.more');
          await sleep(40);
        }
      }, 1200);
      far.kodi('slow 99 0');
      await page.key('Escape');
      // the volume goes up a little at a time (CVolumeLimit): what the finger asked for is asked for until it is there
      const vol = level => far.tell('vol', 1, {form: 'level', muted: false, level}), climbs = async most => {
        let level = 40, asks = 0, last = 0;
        for (let l; level < most && (l = await far.expect('order 33 ', 1200)); ++asks)
          vol(level = Math.min(last = +l.split(' ')[2], level + 15));
        return [level, last, asks];
      };
      vol(40);
      await page.until(`document.querySelector('#volume')?.value === '40'`);
      await page.run(`import('/act.js').then(m => m.volumeTo(90))`);
      const up = await climbs(90);
      check(up[0] === 90 && up[2] >= 4, `finger: the volume to 90, that goes up by 15: ${up}`);
      check(same((await orders(far, 700)).filter(o => o[0] === 'volumeto').slice(1), []), 'finger: and once there it is not asked for any more');
      vol(40);
      await sleep(200);
      await page.run(`import('/act.js').then(m => m.volumeTo(90))`);
      await sleep(800);
      vol(30);
      await sleep(400);
      check(!(await orders(far, 10) && (await orders(far, 900)).length), 'finger: another hand on the volume ends it');
      // a phone that slept: what the page counts by itself stood still meanwhile (every browser but those of Windows)
      const time = async () => (await page.text('.times span')).split(':').reduce((n, v) => n * 60 + +v, 0);
      const slept = [await time(), Date.now()];
      await page.run(`(() => { const real = performance.now.bind(performance), at = real(); performance.now = () => real() < at + 4000 ? at : real() - 4000; })()`);
      await sleep(5000);
      const awake = await time() - slept[0] - (Date.now() - slept[1]) / 1000;
      check(Math.abs(awake) < 1.6, `finger: after it slept, the time of the film is what it is: ${awake.toFixed(1)} s from it`);
      return [page];
    },

    /** A film that is opening, the library that stays where it was, what the film that is on is about, and its chapters */
    async opening(far, browser) {
      const page = await enters(far, await browser.page(), 2);
      idle(far);
      const all = await house(far, browser);
      // (what is looked at every twenty seconds is looked at here every 700 ms)
      await page.run(`import('/library.js').then(() => { const real = setTimeout; window.setTimeout = (run, ms, ...more) => real(run, ms === 20000 ? 700 : ms, ...more); })`);
      await section(page, 'library');
      check(await page.until(`document.querySelectorAll('.shelf').length === 2 && document.querySelector('.card img')`), 'opening: the library');
      // (another row changes, and one more comes: what a finger moved stays, and so does the picture that there was)
      await page.run(`(() => { const one = document.querySelectorAll('.shelf')[0]; one.scrollLeft = 160; one.querySelector('.card').dataset.mark = 'same'; })()`);
      await sleep(300);
      const left = await page.run(`document.querySelectorAll('.shelf')[0].scrollLeft`); // (it stops at a card)
      const rows = JSON.parse(JSON.stringify(all[112]));
      rows[1].items.reverse();
      gives(far, '112', [...rows, {n: 'One more', items: rows[0].items.slice(0, 1)}]);
      check(await page.until(`document.querySelectorAll('.shelf').length === 3`, 6000), 'opening: a row that is new');
      const still = await page.run(`(() => { const one = document.querySelectorAll('.shelf')[0]; return [one.scrollLeft, one.querySelector('.card').dataset.mark]; })()`);
      check(left > 100 && same(still, [left, 'same']), `opening: the rows stay where a finger left them: ${still}`);
      // a search that is cut goes on by itself: it never says that there is nothing
      far.kodi('slow 121 1500');
      await page.tap('#find-film');
      await page.type('salt');
      check(await reads(page, '[role=status]', T['lib.finding'], 1500), 'opening: it is looking for it');
      await page.run(`window.none = 0, new MutationObserver(() => none += document.querySelector('main').innerText.includes(${JSON.stringify(T['lib.none'])})).observe(document.querySelector('main'), {subtree: true, childList: true, attributes: true})`);
      far.say('porter off');
      await sleep(400);
      far.kodi('slow 121 0');
      far.say('porter on');
      check(await reads(page, 'h2', 'Found: 4', 9000) && await page.run('none') === 0, 'opening: a search that was cut is finished, and did not say that there is nothing');
      // ... also when it is cut for longer than what is asked for waits
      gives(far, '121', all[121].slice(0, 3));
      far.kodi('slow 121 1500');
      await page.tap('#find-film');
      await page.type(' road');
      await reads(page, '[role=status]', T['lib.finding'], 1500);
      far.say('porter off');
      await sleep(5600);
      far.kodi('slow 121 0');
      far.say('porter on');
      check(await reads(page, 'h2', 'Found: 3', 15000) && await page.run('none') === 0, 'opening: a search that was cut for longer too');
      await page.run(`(() => { const i = document.querySelector('#find-film'); i.value = ''; i.dispatchEvent(new Event('input')); })()`);
      await sleep(500);
      // what was chosen, while it opens: not that nothing plays
      await page.run(`window.nothing = 0; new MutationObserver(() => { const h = document.querySelector('main.now .hero h1'); nothing += h?.textContent === ${JSON.stringify(T['now.none'])}; }).observe(document.body, {subtree: true, childList: true, characterData: true})`);
      await press(page, 'The salt road');
      await press(page, 'lib.go');
      check(await page.until(`document.querySelector('main.now .hero h1')?.textContent === 'The salt road'`, 3000) && await reads(page, '.none p', T['now.opening']), 'opening: what was chosen, and that it is opening');
      check(await page.until(`document.querySelector('.hero .art:not([hidden])')`, 2000), 'opening: with its picture');
      await page.shot(join(pictures, '390-opening.png'));
      far.tell('focus', 2, {window: 'Select a source', text: '', full: false, needs: 2, question: false});
      check(await reads(page, '.none p', 'Select a source'), 'opening: and what the TV has in front meanwhile');
      await sleep(2500);
      check(await page.run('nothing') === 0, 'opening: nobody is told that nothing plays');
      film(far);
      far.tell('now', 1, {...FILM, title: 'The salt road', about: true});
      check(await page.until(`document.querySelector('.trans .big')?.checkVisibility()`), 'opening: and it is there');
      await does(far, 'opening: what it is about', o => o.length === 0, () => press(page, 'now.about'));
      check(await reads(page, '.sheet .plot', 'lighthouse') && await page.run(`!document.querySelector('.sheet .acts')`), 'opening: what the film that is on is about');
      await page.key('Escape');
      await does(far, 'opening: to a chapter by its name', [['seekto', 1210]], async () => {
        await press(page, '.hero .in');
        check(await page.until(`document.querySelectorAll('.sheet [role=radio]').length === 6 && document.querySelector('.sheet [aria-checked=true]')?.textContent.includes('A light far out')`), 'opening: the chapters, and which one it is in');
        await page.shot(join(pictures, '390-chapters.png'));
        await press(page, 'Fog');
      });
      // Back closes what is over the page, also where one took the place of another
      await page.run(`import('/dom.js').then(m => { m.sheet('one', []); m.shut(); m.sheet('two', []); })`);
      await sleep(400);
      check(await page.text('.sheet h2') === 'two', 'opening: a panel in the place of another');
      const stays = async () => await page.run('history.back()') === undefined && await page.until(`!document.querySelector('.sheet')`) && await page.run('location.href') === URL_ && page.until(`document.querySelector('main.now')`);
      check(await stays().catch(() => false), 'opening: Back closes it, and the page stays');
      return [page];
    },

    /** A browser of some years ago, and a panel with something written in it on a computer */
    async older(far, browser) {
      const page = await browser.page({...DESK, languages: 'en-GB'});
      await page.ask('Page.addScriptToEvaluateOnNewDocument', {source: 'delete URL.canParse; delete CanvasRenderingContext2D.prototype.roundRect;'});
      await enters(far, page, 4);
      film(far);
      await house(far, browser);
      check(await page.run(`!URL.canParse && !CanvasRenderingContext2D.prototype.roundRect`), 'older: without what came later');
      await section(page, 'picture');
      await press(page, 'meters');
      await press(page, 'meter.hist');
      const inked = where => page.until(`(() => { const c = [...document.querySelectorAll('${where} canvas')].find(c => c.checkVisibility()); if (!c?.width) return false; const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data;
        let n = 0; for (let i = 3; i < d.length; i += 4) n += d[i] > 200; return n > 400; })()`);
      check(await inked('.view.light'), 'older: the histogram is drawn');
      const figure = await page.run(`document.querySelector('.stats dd').innerText`);
      gives(far, '216', measured(5).told);
      far.kodi('seen 40');
      check(await page.until(`document.querySelector('.stats dd').innerText !== ${JSON.stringify(figure)}`), 'older: and it goes on');
      await section(page, 'pc');
      check(await page.until(`document.querySelector('main.pc h1')?.textContent.length > 3 && document.querySelectorAll('main.pc .row').length > 3`), 'older: the PC');
      far.tell('pc', 4, {update: {state: 'newer', version: '3.0.1', notes: 'https://example.org/notes'}});
      await press(page, 'update');
      check(await page.until(`[...document.querySelectorAll('.sheet button')].some(b => b.textContent === ${JSON.stringify(T['update.install'])}) && document.querySelector('.sheet a.link')`), 'older: the update can be put in');
      await page.key('Escape');
      // what is written in a panel is not lost with a touch beside it, nor with one that began in the text
      far.kodi('front 10000,10103 keyboard');
      far.tell('ask', 2, {id: 5, kind: 'text', head: 'Search', text: 'fi'});
      await page.until(`document.activeElement?.matches('.sheet input')`);
      const [x, y] = await page.at('.sheet input');
      await mouse(page, [[x, y], [20, 20]]);
      await sleep(200);
      check(await page.run(`!!document.querySelector('.sheet input')`), 'older: chosen with the mouse to outside of the panel, the text is still there');
      return [page];
    },

    /** The analyser of a film that goes on, 24 times a second: how many of them arrive, one request at a time, only while somebody looks, and
     *  what a key of the remote control waits meanwhile on a line that is slow */
    async flows(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      film(far);
      await house(far, browser);
      // (a picture of a film has more in it than one that is made here: these are as large as those of the player, 480, 960, 1440 and 240 wide)
      for (const [size, width, height] of [[0, 480, 201], [1, 960, 402], [2, 1440, 603], [3, 240, 100]]) {
        const data = Buffer.from(await page.run(`(() => { const c = document.createElement('canvas'), g = c.getContext('2d'); c.width = ${width}; c.height = ${height};
          const d = g.createImageData(c.width, c.height); for (let y = 0, i = 0; y < c.height; ++y) for (let x = 0; x < c.width; ++x, i += 4) { const v = 90 + 60 * Math.sin(x / 9) * Math.cos(y / 7) + (Math.random() - .5) * 26;
            d.data[i] = v * 1.1; d.data[i + 1] = v; d.data[i + 2] = v * .8; d.data[i + 3] = 255; } g.putImageData(d, 0, 0); return c.toDataURL('image/jpeg', .8).split(',')[1]; })()`), 'base64');
        console.log(`flows: a picture ${width} wide: ${data.length} bytes`);
        far.file(`film${size}.jpg`, data);
        far.kodi(`give 216.look.${size} data @FAR/film${size}.jpg`);
      }
      far.kodi('seen 1000');
      far.kodi('engine 24');
      await section(page, 'picture');
      await press(page, 'meters');
      // what is drawn, and how many requests of these there are at once
      await page.run(`import('/channel.js').then(({Channel}) => { window.flow = {drawn: 0, out: 0, most: 0, long: 0, wide: 0}; const seen = new WeakSet(), order = Channel.prototype.order, draw = CanvasRenderingContext2D.prototype.drawImage;
        Channel.prototype.order = async function(op, ...more) { if (op !== 'live') return order.call(this, op, ...more); flow.most = Math.max(flow.most, ++flow.out); try { return await order.call(this, op, ...more); } finally { --flow.out; } };
        CanvasRenderingContext2D.prototype.drawImage = function(...what) { if (what.length === 3 && this.canvas.closest('.screen') && what[0] instanceof ImageBitmap && !seen.has(what[0])) { seen.add(what[0]); ++flow.drawn; flow.wide = what[0].width; } return draw.apply(this, what); };
        new PerformanceObserver(all => all.getEntries().forEach(e => flow.long += e.duration)).observe({type: 'longtask'}); })`);
      const rate = async (ms = 4000) => {
        await page.run('Object.assign(flow, {drawn: 0, most: 0, long: 0})');
        await sleep(ms);
        const f = await page.run('flow');
        return {a: f.drawn / ms * 1000, most: f.most, busy: Math.round(f.long), wide: f.wide};
      };
      const wait = async (n = 25) => page.run(`import('/act.js').then(async m => { const all = []; for (let i = 0; i < ${n}; ++i) { await new Promise(done => setTimeout(done, 150 + 13 * i % 90)); const from = performance.now(); await m.act('up'); all.push(performance.now() - from); }
        all.sort((a, b) => a - b); return [all[all.length >> 1], all[Math.floor(all.length * .9)], all.at(-1)].map(Math.round); })`);
      const line = async (latency, megabits, slower = 1) => {
        await page.ask('Emulation.setCPUThrottlingRate', {rate: slower});
        await page.ask('Network.emulateNetworkConditions', {offline: false, latency, downloadThroughput: megabits ? megabits * 125000 : -1, uploadThroughput: megabits ? megabits * 125000 : -1});
      };
      await sleep(1000);
      let one = await rate();
      console.log(`flows: this computer: ${one.a.toFixed(1)} pictures a second, ${one.wide} wide, ${one.busy} ms of long tasks in 4 s`);
      check(one.a > 20 && one.most === 1, `flows: as many as the player has, and one request at a time: ${JSON.stringify(one)}`);
      for (const view of ['meter.wave', 'meter.colours', 'meter.chart', 'meter.film']) {
        await press(page, view);
        await sleep(400);
        one = await rate(2500);
        console.log(`flows: with ${view}: ${one.a.toFixed(1)} pictures a second, ${one.busy} ms of long tasks in 2.5 s`);
        check(one.a > 20 && one.most === 1, `flows: ${view}, the same: ${JSON.stringify(one)}`);
      }
      await press(page, 'meter.light');
      await line(0, 0, 6);
      await sleep(1500);
      one = await rate();
      console.log(`flows: a phone six times slower: ${one.a.toFixed(1)} pictures a second, ${one.wide} wide, ${one.busy} ms of long tasks in 4 s`);
      check(one.a > 6 && one.most === 1, `flows: a slow phone has fewer, and never two on their way: ${JSON.stringify(one)}`);
      // a line that is slow: smaller pictures and fewer, and a key does not wait for them
      for (const [name, latency, megabits] of [['this computer', 0, 0], ['a good wifi', 5, 40], ['a wifi with 40 ms and 6 Mbit/s', 40, 6], ['one with 60 ms and 1.5 Mbit/s', 60, 1.5]]) {
        await line(latency, megabits);
        await section(page, 'remote', '');
        await sleep(1200);
        const alone = await wait();
        await section(page, 'picture');
        await press(page, 'meters');
        await sleep(6000);
        one = await rate();
        const with_ = await wait();
        console.log(`flows: ${name}: ${one.a.toFixed(1)} pictures a second, ${one.wide} wide; a key: ${alone} ms without them, ${with_} ms with them (the middle one, nine of ten, the longest)`);
        check(one.a > 1 && one.most === 1 && with_[1] - alone[1] < 100 && (megabits !== 1.5 || one.wide === 240), `flows: ${name}, ${JSON.stringify(one)}: a key waits ${alone} ms, and ${with_} with the analyser`);
      }
      await line(0, 0);
      await sleep(500);
      // nobody looks: nothing is asked for
      await page.run(`Object.defineProperty(document, 'hidden', {get: () => window.away, configurable: true}); window.away = true; document.dispatchEvent(new Event('visibilitychange'))`);
      await later(far, 900);
      check(lives(await later(far, 1200)).length === 0, 'flows: hidden, it asks for nothing');
      await page.run(`window.away = false; document.dispatchEvent(new Event('visibilitychange'))`);
      check(await page.until('flow.drawn = 0, new Promise(done => setTimeout(() => done(flow.drawn > 5), 700))', 6000), 'flows: and it goes on when somebody looks again');
      await page.run(`(() => { const far = document.createElement('div'); far.style.height = '5000px'; document.querySelector('main').append(far); scrollTo(0, 4000); })()`);
      await later(far, 900);
      check(lives(await later(far, 1200)).length === 0, 'flows: out of sight, it asks for nothing');
      await page.run('scrollTo(0, 0)');
      far.kodi('engine 0');
      await later(far, 700);
      const idles = lives(await later(far, 3000)).length;
      check(idles >= 4 && idles <= 7, `flows: with nothing new, it asks twice a second, and the player holds it: ${idles}`);
      return [page];
    },

    /** What a graph says under the mouse and a finger, a closer look at the black, what the screen takes of each kind of HDR, and the log as it is written */
    async closer(far, browser) {
      const page = await enters(far, await browser.page(DESK), 4);
      film(far);
      const all = await house(far, browser);
      await section(page, 'picture');
      const place = where => page.run(`(() => { const c = [...document.querySelectorAll('${where} canvas')].find(c => c.checkVisibility()); c.scrollIntoView({block: 'center'}); const r = c.getBoundingClientRect(); return [r.left, r.top, r.width, r.height]; })()`);
      const over = async (where, x, y = .5) => {
        const r = await place(where), at = [r[0] + (x < 1 ? x * r[2] : x), r[1] + y * r[3]];
        await page.ask('Input.dispatchMouseEvent', {type: 'mouseMoved', x: at[0], y: at[1]});
        await sleep(120);
        return page.run(`(() => { const t = [...document.querySelectorAll('${where} .tips')].find(t => t.checkVisibility()); return t ? t.querySelector('.tip').textContent : null; })()`);
      };
      // the curve: from 48 to its width less 16, the scale of the eye from 0.05 to 1000 nits
      const curve = '.look .graph:not(.bend)', wide = (await place(curve))[2], at = (nits, least = .05, most = 1000) => 48 + (pq(nits) - pq(least)) / (pq(most) - pq(least)) * (wide - 64);
      const one = await over(curve, at(100)), high = await over(curve, at(700));
      check(/^In the film: (99|100|101) · On your screen: (99|100|101) nits$/.test(one), `closer: the light under the mouse: ${one}`);
      check(/^In the film: (69\d|70\d) · On your screen: [4-7]\d\d nits$/.test(high), `closer: and what became of it: ${high}`);
      check(await over(curve, 10) === null, 'closer: beside the drawing there is nothing to say');
      await page.click(`${curve} .near`);
      const dark = await over(curve, at(1, .005, 10));
      check(/^In the film: (0\.9\d*|1(\.0\d*)?) · On your screen: (0\.9\d*|1(\.0\d*)?) nits$/.test(dark), `closer: by the black, one nit is where it is: ${dark}`);
      await page.shot(join(pictures, '1440-closer.png'));
      await page.click(`${curve} .near`);
      await page.ask('Input.dispatchMouseEvent', {type: 'mouseMoved', x: 5, y: 5});
      await press(page, 'meters');
      for (const view of ['light', 'wave']) {
        await press(page, `meter.${view}`);
        await sleep(300);
        const said = await over(`.view.${view}`, .5);
        check(said && /\d/.test(said), `closer: ${view}: ${said}`);
      }
      await press(page, 'meter.film');
      await page.until(`document.querySelector('.past-says')?.textContent`, 5000);
      await over('.view.film', .3);
      check(await page.until(`/^2\\d:\\d\\d · .*nits/.test(document.querySelector('.past-says')?.textContent)`, 3000), `closer: a moment of the film: ${await page.text('.past-says')}`);
      await page.shot(join(pictures, '1440-past.png'));
      // each kind of HDR, and which one goes out
      gives(far, '142', {...all[142], formats: [['dv.std', true, ''], ['dv.ll', true, 'std'], ['hdr10plus', false, ''], ['hdr10', true, ''], ['hlg', true, '']]});
      await press(page, 'look');
      await press(page, 'signal');
      const said = `[...document.querySelectorAll('.formats .row')].map(r => [r.querySelector('b').textContent, r.querySelector('small').textContent, r.querySelector('.i').dataset.icon].join(': '))`;
      check(await page.until(`document.querySelectorAll('.formats .row').length === 5`), 'closer: the kinds of HDR');
      const kinds = await page.run(said);
      check(kinds[0].endsWith(`${T['formats.now']}: tick`) && kinds[1].endsWith(`${T['formats.std']}: tick`) && kinds[2].endsWith(`${T['formats.no']}: x`) && kinds[3].endsWith(`${T['formats.yes']}: tick`),
        `closer: what the screen takes, and which one goes out: ${kinds.join(' | ')}`);
      await page.shot(join(pictures, '1440-formats.png'));
      await page.key('Escape');
      // the log, as it is written: only while its end is in sight, and only when there is something new
      const lines = Array.from({length: 200}, (_, i) => `2026-12-22 08:00:${String(i % 60).padStart(2, '0')}.000 T:1    info <general>: line ${i}`);
      gives(far, '161', `5\n${lines.join('\n')}\n`);
      await section(page, 'pc');
      await press(page, 'log');
      await press(page, 'log.all');
      const last = `document.querySelector('pre.log').textContent.trim().split('\\n').at(-1).slice(-8)`, end = `(p => p.scrollHeight - p.scrollTop - p.clientHeight < 30)(document.querySelector('pre.log'))`;
      check(await page.until(`${last} === 'line 199' && ${end}`), `closer: the end of the log: ${await page.run(last)}`);
      gives(far, '161', `6\n${lines.join('\n')}\n2026-12-22 08:01:00.000 T:1    info <general>: line 200\n`);
      check(await page.until(`${last} === 'line 200' && ${end}`), 'closer: a new line comes by itself, and is in sight');
      far.lines.length = 0;
      const marks = (await later(far, 5000)).filter(o => o[0] === 'log').map(o => o[1]);
      check(marks.length >= 1 && marks.length <= 3 && marks.every(m => m === 13), `closer: it asks for what is newer than what it has: ${marks}`);
      await page.run(`document.querySelector('pre.log').scrollTop = 0`);
      await sleep(2300);
      gives(far, '161', `7\nsomething else\n`);
      far.lines.length = 0;
      check((await later(far, 3000)).every(o => o[0] !== 'log') && await page.run(last) === 'line 200', 'closer: who reads further up is let read it');
      await press(page, 'log.follow');
      check(await page.until(`${last} === 'ing else'`), 'closer: until it is asked for again');
      return [page];
    },

    /** A film in pause: nothing of the page is touched when nothing is new. A phone spends no battery, and a reader does not read again */
    async quiet(far, browser) {
      const pages = [];
      for (const size of [{}, DESK]) {
        const page = await enters(far, await browser.page(size), 4);
        film(far);
        await house(far, browser);
        far.tell('now', 1, {s: 'pause', title: 'First light', more: '2025', kind: 'video', t: 4679760, at: 0, speed: 0, d: 7548000, seek: true, chapters: 6, chapter: 4, cover: 'a1'});
        for (const [id, sub] of [['now'], ['remote'], ['library'], ['picture'], ['picture', 'meters'], ['picture', 'rules'], ['picture', 'tests'], ['sound'], ['pc'], ...size.width ? [['tuning']] : []]) {
          await section(page, id, '*');
          if (sub)
            await press(page, sub);
          await sleep(2500);
          const touched = await page.run(`new Promise(done => {
            const all = new Map(), look = new MutationObserver(some => some.forEach(m => {
              const what = m.type + ' ' + (m.attributeName || '') + ' ' + (m.target.className || m.target.nodeName || m.target.data);
              // (of a film in pause, the hour at which it ends goes on: it is said once a minute)
              if (m.type !== 'childList' || !/ends at/.test(m.target.textContent))
                all.set(what, (all.get(what) || 0) + 1);
            }));
            look.observe(document.documentElement, {subtree: true, childList: true, attributes: true, characterData: true});
            setTimeout(() => { look.disconnect(); done([...all].map(([what, n]) => what + ' x' + n)); }, 5000);
          })`);
          check(touched.length === 0, `quiet: ${size.width || 390} ${id} ${sub || ''}: ${touched.slice(0, 4).join('; ')}`);
        }
        // (and with nothing on, nobody asks for a picture that is not there)
        far.tell('now', 1, {s: 'none'});
        for (const [id, sub] of [['picture', 'look'], ['picture', 'meters'], ...size.width ? [['tuning']] : []]) {
          await section(page, id, '*');
          if (sub)
            await press(page, sub);
          await sleep(1500);
          const asked = await page.run(`import('/channel.js').then(({Channel}) => new Promise(done => {
            const all = [], order = Channel.prototype.order;
            Channel.prototype.order = function(...what) {
              all.push(JSON.stringify(what));
              return order.apply(this, what);
            };
            setTimeout(() => { Channel.prototype.order = order; done(all); }, 3000);
          }))`);
          check(asked.length === 0, `quiet: ${size.width || 390} ${id} ${sub || ''}, nothing on: asked for ${asked.join(' ')}`);
        }
        pages.push(page);
      }
      return pages;
    },

    /** The projector's own controls: what it has, what it does not take, its lens and its power, and what is not there */
    async projector(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      const all = await house(far, browser), beam = all[168], change = more => gives(far, '168', {...beam, ...more});
      const goes = (what, text = '') => ({waits: true, text}), item = (id, v, t) => beam.items.map(i => i.id === id ? {...i, v, t} : i);
      gives(far, '169', goes());
      gives(far, '170', goes());
      await section(page, 'picture');
      await press(page, 'projector');
      check(await reads(page, '.facts dd', '1,284 h') && await reads(page, '.facts dd', '4K, 23.98 Hz, 4:2:2, 12 bits, BT.2020, HDR10') && await reads(page, '.facts dd', T['beam.same']),
        'projector: how it is, and what it receives');
      check(await page.run(`[...document.querySelectorAll('.cards h3')].filter(h => h.checkVisibility()).length`) === 5, 'projector: its cards');
      check(!await page.run(`document.querySelector('.cards').innerText.includes('Low latency')`), 'projector: what is for few is not in sight');
      const by3d = `[...document.querySelectorAll('[data-id="videoscreen.hadesprojectorstereo"]')].some(e => e.checkVisibility())`;
      check(!await page.run(by3d), 'projector: nor what it does with 3D');
      await does(far, 'projector: its light, its laser and a switch', [['projectorset', 'light', '1'], ['projectorset', 'laser', '200'], ['projectorset', 'black', '0']], async () => {
        await touch(page, '.cards .seg button:nth-child(3)');
        await sleep(100);
        await slide(page, '.cards input[type=range]', 200);
        await sleep(100);
        await press(page, 'Deep Black');
      });
      // (what is asked for is in sight at once, and goes back if the projector does not take it, which is said)
      check(await page.run(`document.querySelector('.cards .seg [aria-pressed=true]').textContent`) === 'High', 'projector: what is asked for is in sight');
      change({last: {n: 1, ok: false, text: 'The projector did not take it.', item: 'light'}});
      check(await page.until(`document.querySelector('#say.on')?.textContent === 'The projector did not take it.'`) &&
        await page.until(`document.querySelector('.cards .seg [aria-pressed=true]').textContent === 'Mid'`), 'projector: and what it does not take is said, and is not there');
      await does(far, 'projector: a picture mode', [['projectorset', 'mode', '03']], async () => {
        await press(page, 'Picture mode');
        check(await reads(page, '.opens small', T['beam.refused']), 'projector: a mode that it did not take says so');
        await press(page, 'Natural');
      });
      await press(page, 'advanced');
      await does(far, 'projector: shown in 3D by hand, and by itself no more', [['projectorset', 'stereo', '3'], ['settingto', 'videoscreen.hadesprojectorstereo', 'false']], async () => {
        await press(page, '3D');
        await press(page, 'Side By Side');
        await sleep(100);
        await press(page, 'beam.with.3d');
      });
      change({items: beam.items.filter(i => i.id !== 'stereo')});
      check(await page.until(`!${by3d}`), 'projector: one that has no such order is asked nothing');
      await press(page, 'advanced.less');
      gives(far, '169', {waits: false, text: 'The projector is warming up.'});
      await press(page, 'e-shift (more pixels)');
      check(await page.until(`document.querySelector('#say.on')?.textContent === 'The projector is warming up.'`) &&
        await page.until(`[...document.querySelectorAll('.cards [role=switch]')].find(s => s.textContent.startsWith('e-shift')).ariaChecked === 'true'`), 'projector: what cannot be asked of it now');
      await does(far, 'projector: a memory of its lens', [['projectordo', 'memory', '2']], () => press(page, 'beam.memory', {name: '2.40:1'}));
      check(!await page.run(`document.querySelector('.lens').checkVisibility()`), 'projector: the lens is locked');
      await does(far, 'projector: with a film on, the lens is asked for twice', [['projectordo', 'unlock', '1']], async () => {
        await press(page, 'beam.hand');
        check((await later(far, 200)).every(o => o[0] !== 'projectordo'), 'projector: the lens, not with one press');
        await press(page, 'beam.hand.yes');
      });
      change({lens: 118});
      check(await page.until(`document.querySelector('.lens').checkVisibility()`), 'projector: and then it can be moved');
      await does(far, 'projector: a step of the lens for a touch, and many while it is held', o => o.length > 3 && same(o[0], ['projectordo', 'lens', 'up']) &&
        o.slice(1).every(q => same(q, ['projectordo', 'lens', 'far'])), async () => {
        await page.tap(`[aria-label="${T['beam.up']}"]`);
        await sleep(300);
        const there = await page.at(`[aria-label="${T['beam.far']}"]`);
        await page.touch('touchStart', [there]);
        await sleep(900);
        await page.touch('touchEnd', []);
      });
      await sleep(300);
      check((await later(far, 500)).every(o => o[0] !== 'projectordo'), 'projector: and none once it is let go');
      await does(far, 'projector: what goes with a kind of film', [['projectorkind', 'hdr10.dynamic', '2'], ['projectorkind', 'hdr10.laser', ''],
        ['settingto', 'videoscreen.hadesprojectormodehdr10', '15']], async () => {
        await press(page, 'HDR10');
        const mine = what => page.run(`(() => { const o = [...document.querySelectorAll('.opens .opener > .row, .opens [role=switch]')].filter(r => r.checkVisibility())
          .find(r => r.textContent.startsWith(${JSON.stringify(what)})); o?.click(); return !!o; })()`);
        for (const [what, choice] of [['Dynamic light control', 'High'], ['Laser power', ''], [T['beam.mode'], 'HDR10+']]) {
          check(await mine(what), `projector: HDR10 has ${what}`);
          if (choice)
            check(await page.run(`(() => { const o = [...document.querySelectorAll('.opens .opens [role=radio]')].filter(r => r.checkVisibility())
              .find(r => r.innerText.trim() === '${choice}'); o?.click(); return !!o; })()`), `projector: and can have ${choice}`);
          await sleep(100);
        }
      });
      await does(far, 'projector: with Hades', [['settingto', 'videoscreen.hadesprojectorpoweron', 'true']], () => press(page, 'beam.with.on'));
      await does(far, 'projector: turned off, asked twice', [['projectordo', 'power', '0']], async () => {
        await touch(page, 'beam.off');
        check((await later(far, 200)).every(o => o[0] !== 'projectordo'), 'projector: off, not with one press');
        await press(page, 'beam.off');
      });
      // what is in between changes it; and off, without an answer, and none
      change({out: {...beam.out, r: 6000}});
      check(await reads(page, '.note', T['beam.differs'], 5000) && await reads(page, '.facts dd', '60 Hz'), 'projector: what gets there is not what goes out');
      change({power: 'standby', state: 'Off', items: [], in: {}});
      check(await page.until(`[...document.querySelectorAll('.cards h3')].filter(h => h.checkVisibility()).length === 2`, 5000), 'projector: off, only what it can do');
      await does(far, 'projector: and on again', [['projectordo', 'power', '1']], () => press(page, 'beam.on'));
      change({power: '', state: 'It did not answer', problem: true, items: [], in: {}});
      check(await reads(page, '.note', T['beam.silent'], 5000), 'projector: one that says nothing');
      far.kodi('comes 168 nothing');
      check(await reads(page, '.note', T['beam.none'], 5000), 'projector: and none');
      await page.key('Escape');
      far.tell('projector', 3, {});
      await later(far, 200); // (what was asked for until then)
      check(!await page.run(`[...document.querySelectorAll('main .row')].some(r => r.checkVisibility() && r.textContent.startsWith(${JSON.stringify(T.projector)}))`), 'projector: with none it is not in Picture');
      check((await later(far, 1500)).every(o => o[0] !== 'projector'), 'projector: closed, nothing is asked of it');
      return [page];
    },

    /** The calibration files: one that comes from here, the one of each kind of film, with and without it, and what is wrong */
    async calibration(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      const all = await house(far, browser), kept = all[172];
      const is = more => far.tell('lut', 3, {sdr: kept.sdr, hdr: kept.hdr, on: true, now: {}, half: false, n: 1, ...more});
      const change = more => gives(far, '172', Object.assign(kept, more));
      const radio = (n, name) => page.run(`(() => { const o = [...document.querySelectorAll('.cards section:nth-of-type(${n}) [role=radio]')].find(r => r.querySelector('b').textContent === ${
        JSON.stringify(name)}); o?.click(); return !!o; })()`);
      const chosen = n => page.run(`document.querySelector('.cards section:nth-of-type(${n}) [role=radio][aria-checked=true] b')?.textContent`);
      const names = n => page.run(`[...document.querySelectorAll('.cards section:nth-of-type(${n}) [role=radio] b')].map(b => b.textContent).join()`);
      const numbers = text => page.run(`(() => { const n = document.querySelector('.sheet textarea'); n.value = ${JSON.stringify(text)}; n.dispatchEvent(new Event('input', {bubbles: true})); })()`);
      await section(page, 'picture');
      await press(page, 'tests');
      await press(page, 'test.lut');
      check(await reads(page, '.note', T['lut.now.tvled']), 'calibration: with native Dolby Vision it says why no file acts');
      // (why, which comes with the news of the picture, may be there before the files, which are asked for)
      await reads(page, '.cards [role=radio] b', 'Night.cal');
      check(await names(1) === `${T['lut.none']},C5 Cinema 2.4.cube,Night.cal` && await chosen(1) === 'C5 Cinema 2.4.cube', `calibration: what can be for SDR: ${await names(1)}`);
      check(await names(2) === `${T['lut.none']},C5 HDR.cube,Night.cal` && await chosen(2) === T['lut.none'], `calibration: and for HDR: ${await names(2)}`);
      check(await page.run(`[...document.querySelectorAll('.sheet [role=switch]')].at(-1).disabled`), 'calibration: with and without it, not where it does not act');
      await does(far, 'calibration: a file for each kind of film, and none', [['calibrationuse', 'hdr', 'C5 HDR.cube'], ['calibrationuse', 'sdr', '']], async () => {
        await radio(2, 'C5 HDR.cube');
        await sleep(100);
        await radio(1, T['lut.none']);
      });
      // (as the player says it, not as it was asked for)
      check(await chosen(1) === 'C5 Cinema 2.4.cube', 'calibration: what is in use is what the player says');
      change({sdr: {f: 'Gone.cube'}});
      is({n: 7});
      check(await page.until(`document.querySelector('.cards section:nth-of-type(1) [role=radio][aria-checked=true]')?.textContent.includes(${
        JSON.stringify(T['lut.now.unreadable'].replace('{name}', 'Gone.cube'))})`), 'calibration: one in use that is not there any more is said');
      change({sdr: {f: ''}, hdr: {f: 'C5 HDR.cube'}});
      is({n: 2, now: {k: 'hdr', s: 'applied', f: 'C5 HDR.cube', d: ''}});
      check(await page.until(`document.querySelector('.cards section:nth-of-type(2) [role=radio][aria-checked=true] b').textContent === 'C5 HDR.cube'`) &&
        await reads(page, '.done', 'corrected with C5 HDR.cube'), 'calibration: and what it does to the film');
      await does(far, 'calibration: with and without it, for as long as it is asked for', o => o.length >= 2 && o.every(q => same(q, ['calibrationhalf', 1])), () => press(page, 'lut.half'), 3500);
      await does(far, 'calibration: and it ends', [['calibrationhalf', 0]], () => press(page, 'lut.half'), 3500);
      await does(far, 'calibration: off, without losing which', [['settingto', 'videoscreen.hadeslut3d', 'false']], () => press(page, 'lut.on'));
      // a file of here: whole, with its name, and used only when somebody says so
      const drop = (name, body, times = 1) => page.run(`(() => { const d = new DataTransfer();
        d.items.add(new File([${JSON.stringify(body)}.repeat(${times})], ${JSON.stringify(name)}));
        for (const type of ['dragenter', 'dragover', 'drop']) document.body.dispatchEvent(new DragEvent(type, {bubbles: true, cancelable: true, dataTransfer: d})); })()`);
      const line = '0.123456 0.234567 0.345678\n', times = 35937;
      await does(far, 'calibration: a file of here, whole, and nothing else', o => same(o.at(-1), ['calibrationadd', 'file', 'C5 after 500 h.cube', `${line.length * times} bytes`]) &&
        o.slice(0, -1).every(q => q[0] === 'upload'), () => drop('C5 after 500 h.cube', line, times), 3000);
      check(await reads(page, '.came p', T['lut.came.both']) && await page.run(`!!document.querySelector('.came canvas')`), 'calibration: what came, and what it does');
      await page.shot(join(pictures, '390-calibration-came.png'));
      await does(far, 'calibration: and it is used where it was measured', [['calibrationuse', 'sdr', 'C5 after 500 h.cube']], () => press(page, 'lut.use.sdr'));
      gives(far, '173', {ok: true, file: {f: 'C5.clf', size: 90, kind: '.clf', points: 0, curve: 1024, signal: '', gamut: '', title: 'C5', greys: []}});
      await does(far, 'calibration: also a .clf', o => same(o.at(-1), ['calibrationadd', 'file', 'C5.clf', '14 bytes']), async () => {
        await drop('C5.clf', '<ProcessList/>');
        check(await reads(page, '.came p', T['lut.came.both']), 'calibration: which is a file as the others');
      }, 700);
      // (a browser with nobody in front of it says at once that nothing was chosen, and the button's input goes)
      await page.run(`{ const was = HTMLInputElement.prototype.click; HTMLInputElement.prototype.click = function () { window.offered = this.accept; this.remove(); HTMLInputElement.prototype.click = was; }; }`);
      await press(page, '.drop');
      const offered = await page.run(`window.offered ?? ''`);
      check(['.cube', '.3dl', '.cal', '.3dlut', '.clf'].every(end => offered.split(',').includes(end)), `calibration: and the button offers them: ${offered}`);
      gives(far, '173', {ok: false, why: 'read', d: 'line 4: a Log is not read'});
      await drop('log.clf', '<ProcessList/>');
      check(await reads(page, '.note', T['lut.why.read']) && await reads(page, '.note small', 'line 4: a Log is not read'), 'calibration: and of one that cannot be read, what the player says');
      gives(far, '173', {ok: false, why: 'black', d: 'white goes to 2 %'});
      await drop('dark.cube', 'LUT_3D_SIZE 2\n');
      check(await reads(page, '.note', T['lut.why.black']), 'calibration: one that would leave the screen black is not kept, and it says so');
      await does(far, 'calibration: one that is too large is not even sent', [], async () => {
        await drop('huge.cube', line, 700000);
        check(await reads(page, '.sheet p', '16'), 'calibration: and what can be done');
      }, 600);
      await page.key('Escape');
      // the nine numbers of a matrix
      await press(page, 'test.lut');
      await press(page, 'lut.matrix');
      await numbers('1 0 0 0 1 0 0 0');
      check(await page.run(`[...document.querySelectorAll('.sheet button')].find(b => b.textContent === ${JSON.stringify(T['lut.matrix.make'])}).disabled`), 'calibration: eight numbers are no matrix');
      const nine = '0,98 0,02 0\n0 1 0\n0,01 0 0,95';
      await numbers('1.1 0 0 0 1 0 0 0 1');
      check(await reads(page, '.note', T['lut.matrix.clips']), 'calibration: a matrix that goes over white says so');
      await numbers(nine);
      check(!await page.run(`document.querySelector('.sheet').innerText.includes(${JSON.stringify(T['lut.matrix.clips'])})`), 'calibration: and one that does not, does not');
      await does(far, 'calibration: a matrix, for the signal that was measured', o => same(o.at(-1), ['calibrationadd', 'matrix-pq', T['lut.matrix.short'], `${nine.length} bytes`]), async () => {
        await press(page, 'PQ');
        await press(page, 'lut.matrix.make');
      }, 700);
      // its files
      change({files: kept.files.map(f => f.f === 'Night.cal' ? {...f, used: true} : f)});
      // (with the film still corrected: the two halves are asked for again below)
      is({n: 8, now: {k: 'hdr', s: 'applied', f: 'C5 HDR.cube', d: ''}});
      await sleep(300);
      await does(far, 'calibration: a file is deleted, asked twice', [['calibrationout', 'Night.cal']], async () => {
        await page.run(`[...document.querySelectorAll('.sheet .opener > .row')].find(r => r.textContent.startsWith('Night.cal')).click()`);
        check(await page.until(`!!document.querySelector('.opens canvas')`), 'calibration: what a file does, drawn');
        await press(page, 'lut.out');
        check((await later(far, 200)).every(o => o[0] !== 'calibrationout'), 'calibration: not with one press');
        check(await reads(page, '.opens .note', T['lut.out.used']), 'calibration: one that another screen uses is said to be in use');
        await press(page, 'lut.out');
      });
      // (closed with the two halves on: it ends by itself)
      await press(page, 'lut.half');
      await later(far, 200);
      await page.key('Escape');
      const after = (await later(far, 6500)).filter(o => o[0].startsWith('calibration'));
      check(same(after, [['calibrationhalf', 0]]), `calibration: closed, nothing is asked of it: ${JSON.stringify(after)}`);
      // the test pictures, one by one, with the two halves at hand
      far.tell('pic', 3, pic({pattern: 1}));
      far.tell('marks', 1, [[0, 'Black 0 %'], [3600, 'Grey 50 %'], [7200, 'Skin: light']]);
      await press(page, 'test.all');
      await does(far, 'calibration: a patch of the list', [['seekto', 7201]], () => press(page, 'Skin: light'));
      check(await page.run(`[...document.querySelectorAll('main [role=switch]')].some(s => s.checkVisibility() && s.textContent.startsWith(${JSON.stringify(T['lut.half'])}))`), 'calibration: the two halves beside the patches');
      // a PC that cannot, and one that says that it is another file
      far.kodi('comes 172 nothing');
      await press(page, 'test.lut');
      check(await reads(page, '.note', T['lut.no']), 'calibration: a PC that cannot says so');
      return [page];
    },

    /** The guide of a colour meter: its first screen, each kind of screen as the TV has it, what is given to it, and its files */
    async meter(far, browser) {
      const page = await enters(far, await browser.page(), 3), name = 'i1Display, ColorChecker Display, ColorMunki Display';
      film(far);
      const all = await house(far, browser, 0, a => a, told(0).filter(p => p[0] !== 'meter')), sheet = guided(0);
      const plugged = [name], is = (n, more = {}) => far.tell('meter', 3, {n, plugged, ...more});
      const on = (n, which, more) => is(n, {sheet: {...sheet[which], ...more}}), first = (which, more) => gives(far, '200', {...all[200], sheet: sheet[which], ...more});
      const title = which => page.until(`document.querySelector('.meter h2')?.textContent === ${JSON.stringify(sheet[which].title)}`, 3000);
      const shows = (which, words) => title(which).then(there => there && reads(page, '.meter p', words ?? sheet[which].text.split('\n')[0].slice(0, 60), 3000));
      const row = what => page.run(`[...document.querySelectorAll('main button.row')].find(b => b.checkVisibility() && b.textContent.startsWith(${JSON.stringify(T.meter)}))${what}`);
      const drop = (name, body, times = 1) => page.run(`(() => { const d = new DataTransfer();
        d.items.add(new File([${JSON.stringify(body)}.repeat(${times})], ${JSON.stringify(name)}));
        for (const type of ['dragenter', 'dragover', 'drop']) document.body.dispatchEvent(new DragEvent(type, {bubbles: true, cancelable: true, dataTransfer: d})); })()`);
      await section(page, 'picture');
      await press(page, 'tests');
      check(await row('') === undefined, 'meter: a TV that cannot does not offer it');
      first('none');
      far.tell('meter', 3, {n: 1, plugged: []});
      check(await page.until(`[...document.querySelectorAll('main button.row')].some(b => b.checkVisibility() && b.textContent.startsWith(${JSON.stringify(T.meter)}))`), 'meter: and one that can, does');
      check((await row('?.textContent')).includes(T['meter.short']), 'meter: with what it is');
      // with no meter: what it is, which ones, and nothing to press but to close it here
      await press(page, 'meter');
      check(await shows('none', 'ColorHug2'), 'meter: with none plugged in it says which ones there are');
      await page.shot(join(pictures, '390-meter-none-en_gb.png'));
      await does(far, 'meter: closed on the page alone', [], () => press(page, 'Close'), 400);
      check(await page.until(`!document.querySelector('.veil')`), 'meter: it is closed');
      // one is plugged in while a film plays: it is said, and nothing opens
      first('offer');
      is(2);
      check(await says(page, 'meter.plugged', {name, place: `${T.picture} › ${T.tests}`}), 'meter: one that is plugged in is said');
      check(await page.until(`${`[...document.querySelectorAll('main button.row')]`}.some(b => b.checkVisibility() && b.textContent.includes(${JSON.stringify(name)}))`), 'meter: and its row names it');
      await page.shot(join(pictures, '390-meter-row-en_gb.png'), {whole: true});
      check(!await page.run(`!!document.querySelector('.veil')`), 'meter: and nothing opens by itself where the TV only says so');
      await press(page, 'meter');
      check(await shows('offer', name), 'meter: the same first screen as the TV');
      await does(far, 'meter: what there was before, with nothing on the TV', [['meterdo', '0.undo.0', '']], () => press(page, 'Put back what there was'));
      check(await says(page, 'meter.undone'), 'meter: and it says that it is so');
      await does(far, 'meter: it begins from here', [['meterdo', '0.next.0', '']], () => press(page, 'Start'));
      // each screen of the TV is here, and what is pressed goes with the number of that screen
      on(3, 'film');
      check(await shows('film'), 'meter: a film is asked about before it is stopped');
      await does(far, 'meter: no', [['meterdo', `${sheet.film.n}.back.0`, '']], () => press(page, 'No'));
      on(4, 'codes');
      check(await shows('codes') && await page.until(`document.querySelector('.meter a.far')?.getAttribute('href') === ${JSON.stringify(all[200].codes.from)}`), 'meter: where the file of the codes is, for a PC with no internet');
      check(await page.run(`(a => a.target === '_blank' && /noreferrer/.test(a.rel))(document.querySelector('.meter a.far'))`) && !page.network?.length, 'meter: a link that somebody presses, and nothing else');
      await page.shot(join(pictures, '390-meter-codes-en_gb.png'));
      await does(far, 'meter: that file, whole', o => same(o.at(-1), ['metergive', 'codes', '', '3000000 bytes']) && o.slice(0, -1).every(q => q[0] === 'upload'), async () => {
        await chooses(page, 'meter.codes.give', 'argyll.tar.xz', 3000000);
      }, 3000);
      check(await says(page, 'meter.codes.there'), 'meter: it has its codes');
      gives(far, '202', {ok: false, why: 'bad'});
      await chooses(page, 'meter.codes.give', 'other.tar.xz', 4000);
      check(await says(page, 'meter.codes.not'), 'meter: another file is not that one, and it says so');
      on(5, 'busy');
      check(await shows('busy') && await page.until(`document.querySelector('.meter progress')?.position === -1`), 'meter: where it waits, that is seen');
      on(6, 'aim');
      check(await shows('aim') && await reads(page, '.meter .cap', '24.6 cd/m²'), 'meter: what it reads, as it reads it');
      on(7, 'aim', {note: 'It reads 24.9 cd/m²'});
      check(await reads(page, '.meter .cap', '24.9 cd/m²'), 'meter: and it goes on');
      // (the TV went on, and this one was pressed on what there was: nothing, and it is not an error)
      far.kodi('comes 201 nothing');
      await far.sure();
      await does(far, 'meter: two at once', [['meterdo', `${sheet.aim.n}.next.0`, '']], () => press(page, 'Check the meter'));
      check(!await page.run(`!!document.querySelector('#say.on')`) || !await reads(page, '#say.on', T['no.level'], 200), 'meter: what comes late is no error');
      far.kodi('comes 201 done');
      on(8, 'kind');
      check(await shows('kind') && await page.run(`[...document.querySelectorAll('.meter section .group .row')].filter(r => r.checkVisibility()).length`) === 14, 'meter: the kinds of display, a line each');
      await page.shot(join(pictures, '390-meter-kind-en_gb.png'), {whole: true});
      await does(far, 'meter: one of them', [['meterdo', `${sheet.kind.n}.pick.6`, '']], () => press(page, 'OLED LG'));
      await does(far, 'meter: a file of somebody', [['meterdo', `${sheet.kind.n}.file.0`, 'LG C5.ccss']], () => press(page, 'LG C5.ccss'));
      gives(far, '202', {ok: true, f: 'My TV.ccss'});
      await does(far, 'meter: a correction from here', o => same(o.at(-1), ['metergive', 'correction', 'My TV.ccss', '3000 bytes']), () => chooses(page, 'meter.file', 'My TV.ccss', 3000), 700);
      check(await says(page, 'meter.file.there', {name: 'My TV.ccss'}), 'meter: it is there');
      gives(far, '202', {ok: false, why: 'read'});
      await chooses(page, 'meter.file', 'photo.ccss', 3000);
      check(await says(page, 'meter.file.not'), 'meter: what is no correction is not taken, and it says so');
      on(9, 'signal');
      check(await shows('signal', undefined) !== undefined && await page.run(`[...document.querySelectorAll('.meter .row')].find(r => r.textContent.startsWith('HDR')).disabled`), 'meter: what cannot be now is seen, with why, and is not pressed');
      on(10, 'amount');
      await does(far, 'meter: an advanced value goes to its next one', [['meterdo', `${sheet.amount.n}.colours.240`, '']], async () => {
        await title('amount');
        await press(page, 'Colours that are measured');
      });
      on(11, 'measuring');
      check(await page.until(`document.querySelector('.meter progress')?.value === 36`), 'meter: how much of it is done');
      await does(far, 'meter: a pause', [['meterdo', `${sheet.measuring.n}.back.0`, '']], () => press(page, 'Pause'));
      check(await page.until(`!!document.querySelector('.veil')`), 'meter: and the panel stays with it');
      on(12, 'result');
      check(await title('result') && await reads(page, '.meter .row', '16.8 → 0.6') && await reads(page, '.meter .row', '142 → 129 cd/m²'), 'meter: before and after, in numbers');
      await page.shot(join(pictures, '390-meter-result-en_gb.png'), {whole: true});
      await does(far, 'meter: half and half on the TV', [['meterdo', `${sheet.result.n}.compare.0`, '']], () => press(page, 'See it, half and half'));
      on(13, 'kept');
      await title('kept');
      gives(far, '204', 'LibreELEC Hades: a report\n');
      await page.run(`window.kept = []; window.was = [URL.createObjectURL, HTMLAnchorElement.prototype.click]; URL.createObjectURL = b => (kept.push(b.size), 'blob:none'); HTMLAnchorElement.prototype.click = function() { kept.push(this.download); }`);
      await press(page, 'meter.report.keep');
      check(await page.until(`kept.length === 2`) && same(await page.run('kept'), [26, sheet.kept.report]), `meter: its report, kept here: ${await page.run('JSON.stringify(kept)')}`);
      await page.run(`[URL.createObjectURL, HTMLAnchorElement.prototype.click] = was`);
      await does(far, 'meter: closed from here, on the TV too', [['meterdo', `${sheet.kept.n}.back.0`, '']], () => press(page, 'Close'));
      is(14);
      check(await page.until(`!document.querySelector('.veil')`), 'meter: and here');
      // it opens by itself when the TV opens it, once; closed here, the TV goes on
      on(15, 'welcome');
      check(await shows('welcome', name), 'meter: opened on the TV, it is here by itself');
      await does(far, 'meter: closed with a key, and it goes on there', [], () => page.key('Escape'), 400);
      on(16, 'aim');
      await sleep(400);
      check(!await page.run(`!!document.querySelector('.veil')`), 'meter: and it does not come back by itself');
      check((await row('?.textContent')).includes(T['meter.on']), 'meter: its row says that it is under way');
      is(17);
      // its files, with the guide closed: a report and a correction, each out with two presses
      await press(page, 'meter');
      check(await reads(page, '.meter .opener b', all[200].reports[0]) && await reads(page, '.meter .opener b', 'LG C5.ccss'), 'meter: its files');
      await does(far, 'meter: one is deleted, asked twice', [['meterout', 'LG C5.ccss']], async () => {
        await page.run(`[...document.querySelectorAll('.meter .opener > .row')].find(r => r.textContent.startsWith('LG C5.ccss')).click()`);
        await press(page, 'lut.out');
        check((await later(far, 200)).every(o => o[0] !== 'meterout'), 'meter: not with one press');
        await press(page, 'lut.out');
      });
      await page.key('Escape');
      // a correction that is let go over the page
      gives(far, '202', {ok: true, f: 'My TV.ccmx'});
      await does(far, 'meter: a correction let go here', o => same(o.at(-1), ['metergive', 'correction', 'My TV.ccmx', '4 bytes']), () => drop('My TV.ccmx', 'CCMX'), 900);
      check(await title('offer'), 'meter: and its panel opens');
      await does(far, 'meter: one that is too large is not even sent', [], () => drop('huge.ccss', 'CCSS', 300000), 600);
      return [page];
    },
    /** ... as it is seen: on a phone and on a computer, in the two languages */
    async metertour(far, browser) {
      const pages = [];
      for (const [l, code] of [[0, 'en_gb'], [1, 'es_es']]) {
        const page = await enters(far, await browser.page(), 4, 'Start');
        idle(far);
        await house(far, browser, l);
        await page.run(`localStorage.setItem('hades-web-language', '${code}')`);
        for (const [width, height, touch] of [[390, 844, true], [1440, 900, false]]) {
          await page.size(width, height, touch, touch ? 2 : 1);
          await page.go(URL_);
          await phase(page, 'in');
          let n = 100 + width;
          for (const [name, one] of Object.entries(guided(l)).filter(([name]) => name !== 'none' && name !== 'offer')) {
            far.tell('meter', 3, {n: ++n, plugged: ['i1Display Pro'], sheet: one});
            check(await page.until(`document.querySelector('.meter h2')?.textContent === ${JSON.stringify(one.title)}`, 5000), `${width} ${code}: ${name}`);
            await sleep(450);
            const bad = (await page.run(LAYOUT)).concat(await page.run(`(() => { const s = document.querySelector('.meter .sheet');
              return s.scrollWidth > s.clientWidth + 1 ? ['the panel is ' + s.scrollWidth + ' wide'] : []; })()`));
            check(!bad.length, `${width} ${code}: ${name}: ${bad.slice(0, 3)}`);
            await page.shot(join(pictures, `${width}-meter-${name}-${code}.png`));
          }
          far.tell('meter', 3, {n: ++n, plugged: ['i1Display Pro']});
          await far.sure();
          for (let i = 0; i < 3 && await page.run("!!document.querySelector('.veil')"); ++i) {
            await page.key('Escape');
            await sleep(120);
          }
        }
        pages.push(page);
      }
      return pages;
    },

    /** A file of the page that does not come: it is asked for again; and if it does not either, that is what is said */
    async missing(far, browser) {
      const page = await enters(far, await browser.page(), 3), block = (...urls) => page.ask('Network.setBlockedURLs', {urls});
      film(far);
      await house(far, browser);
      // (what the browser keeps would come without asking: nothing is kept here)
      await page.ask('Network.setCacheDisabled', {cacheDisabled: true});
      const comes = () => page.until(`document.querySelector('#app.in main')`, 9000), again = () => page.until(`sessionStorage.getItem('hades-web-again') === '1'`);
      await block('*/sound.js');
      await section(page, 'sound', '*');
      await sleep(200);
      await block();
      check(await page.until(`document.querySelector('main.sound h1')?.textContent === '${T.sound}' || document.querySelector('main h1')?.textContent === '${T['part.no']}'`, 4000), 'missing: a section');
      await block('*/now.js');
      await page.go(URL_);
      check(await again(), 'missing: a file of the page');
      await block();
      check(await comes(), 'missing: once, and the page comes by itself');
      await block('*/now.js');
      await page.go(URL_);
      check(await page.until(`document.querySelector('#app.failed .old')?.checkVisibility() && document.querySelector('.old').textContent === '${T['load.no']}'`, 9000),
        `missing: twice, and it says what it is: ${await page.text('.old')}`);
      check(!(await page.run(`document.body.innerText`)).includes('newer browser'), 'missing: and not that the browser is old');
      await page.shot(join(pictures, '390-missing.png'));
      await block();
      await click(page, 'retry');
      check(await comes(), 'missing: and it is tried again when one says so');
      page.errors.length = 0;
      return [page];
    },
  };

  // [the scenario, the file, what is there once, what is put, what has to fail]
  const MUTANTS = {
    'bar-at-the-bottom': ['lying', 'page.css', `inset-block:0;inset-inline:0 auto;width:var(--nav);`, `inset-inline:0;`, /the sections are not at the side|something is over it/],
    'under-the-camera': ['lying', 'page.css', `padding-inline-start:calc(var(--side) + 5px);background`, `background`, /clear of the camera/],
    'top-stays': ['lying', 'page.css', `.head{position:absolute;inset-inline-start:var(--nav)`, `.head{inset-inline-start:var(--nav)`, /what is at the top goes with it/],
    'art-at-the-end': ['lying', 'page.css', `top:12px;inset-inline-start:var(--g);height:calc(38svh`, `top:12px;inset-inline-end:var(--g);height:calc(38svh`, /the picture under a button|something is over it/],
    'columns-apart': ['columns', 'page.css', `.look .graph.grows{flex:1 1 auto}`, ``, /the curve takes what is left/],
    'lines-apart': ['columns', 'page.css', `.look>div:nth-child(4)>.group{flex:1;display:flex;flex-direction:column}`, ``, /do not end together/],
    'one-line-of-names': ['tuning', 'page.css', `.st-top .pills{flex:1 0 100%;flex-wrap:wrap;`, `.st-top .pills{flex:1 0 100%;`, /a profile is cut/],
    'names-all-over': ['tuning', 'page.css', `max-height:128px;`, ``, /the names leave room/],
    'name-out-of-sight': ['tuning', 'kit.js', `node.scrollTop += (one.top`, `node.scrollTop += 0 * (one.top`, /the profile in use is in sight/],
    'rail-too-tall': ['tuning', 'page.css', `flex:0 1 72px;min-height:46px;`, `min-height:72px;`, /it is one screen/],
    'save-further-down': ['tuning', 'page.css', `.st-mid .save{bottom:0;z-index:2}`, `.st-mid .save{position:static}`, /kept at any moment/],
    'sorts-under-finger': ['sorts', 'queue.js', `if (held)\n      return; // (nothing changes`, `if (false)\n      return; // (nothing changes`, /nothing changes under a finger|the list changes meanwhile/],
    'sorts-narrow': ['sorts', 'page.css', `.group.moves .row[data-at]>:first-child{display:none}`, ``, /room for the title on a phone/],
    'sorts-by-place': ['sorts', 'queue.js', `const place = after < at ? after + 1 : after;`, `const place = to;`, /the list changes meanwhile|among those that there are/],
    'sorts-loses-keys': ['sorts', 'queue.js', `(here.disabled ? back : here).focus();`, ``, /the keyboard goes with it|turns round/],
    'sorts-for-guests': ['sorts', 'queue.js', `const guest = level() < 2, node`, `const guest = false, node`, /a guest only sees the order/],
    'sorts-believes': ['sorts', 'queue.js', `if (came !== 'done')\n      mine = null;\n    else if (mine)`, `if (mine)`, /the list is what there is/],
    'sorts-for-ever': ['sorts', 'queue.js', `performance.now() > mine.until`, `false`, /not seen in the list, it is as it was/],
    'sorts-half-way': ['sorts', 'queue.js', `state.next !== mine.seen && same(`, `same(`, /there and back/],
    'sorts-unsaid': ['sorts', 'queue.js', 'set(says, {text:', 'set(says, {title:', /for who hears it/],
    'sorts-stops': ['sorts', 'queue.js', `scrollTo(0, scrollY + by / 7);`, ``, /as far as the end of a long list/],
    'keyed-compares': ['keyed', 'link.js', `if (!keyed)\n      change({phase: 'number', digits});`, `change({phase: 'number', digits});`, /there is no number to compare/],
    'keyed-again': ['keyed', 'enter.js', 'if (secret && keyed && isKnown())', 'if (false)', /the same code read again/],
    'keyed-more': ['keyed', 'unseen.js', `(rescue || l >= 4) && !keyed && mine(t('unseen.kodi')`, `(rescue || l >= 4) && mine(t('unseen.kodi')`, /keyed: what can be done/],
    'keyed-log': ['keyed', 'pc.js', "!keyed && button({name: t('report.read')", "button({name: t('report.read')", /keyed: with the report made/],
    'keyed-late': ['keyed', 'link.js', 'entered !== undefined || more.me', 'entered || more.me', /as soon as it is told so/],
    'proposes-all': ['proposes', 'library.js', `const guest = level() < 2;`, `const guest = false;`, /nothing else can be done with it/],
    'next-unsaid': ['proposes', 'library.js', `busy: t(op === 'next' ? 'lib.enough' : 'no.busy')`, `busy: ''`, /proposes: too many/],
    'one-press-off': ['film', 'tracks.js', `const ask = (name, text, yes, op, n) => () => sure(name, text, yes, async () => {`,
      `const ask = (name, text, yes, op, n) => () => (async f => f())(async () => {`, /not with one press/],
    'windows-for-all': ['film', 'tracks.js', `admin && can.windows`, `can.windows`, /what only an administrator may/],
    'lips-by-tenths': ['sound', 'tracks.js', `by = which === 'audio' ? 5 : 100`, `by = 100`, /lips, five thousandths/],
    'original-stays': ['picture', 'look.js', `node.classList.remove('held');\n    order('original', 0);`, `node.classList.remove('held');`,
      /the original while it is held/],
    'curve-kept-each': ['sound', 'sound.js', `setTimeout(keep, done ? 0 : 500)`, `keep()`, /a band under a finger/],
    'curve-unasked': ['sound', 'sound.js', `    paint();\n    draw();`, `    paint();`, /a band under a finger/],
    'tabs-in-rescue': ['unseen', 'page.js', `single() ? SECTIONS.filter(s => s.id === 'unseen')\n  : SECTIONS`, `SECTIONS`, /rescue: (it only starts|a player that closes)/],
    'not-taken-there': ['unseen', 'page.js', `worse ||= state.rescue.state !== 'starting' || !!state.rescue.safe;`, `worse = false;`, /rescue: the player is back/],
    'clean-at-once': ['unseen', 'unseen.js', `() => sure(t('unseen.clean'), t('unseen.clean.what'),\n        t('power.restart'), () => does('startclean', 1, {again: true}))`,
      `() => does('startclean', 1, {again: true})`, /unseen: clean, asked first/],
    'report-for-all': ['unseen', 'unseen.js', `hide(last, level() < 4 && !keyed);`, `hide(last, false);`, /unseen: with level [23]/],
    'never-asks': ['unseen', 'unseen.js', `asks = seen;`, `asks = false;`, /whether it is seen after/],
    'phone-out-at-once': ['pc', 'pc.js', `    sure(t('phone.out'), why.join(' '), t('phone.out.yes'), `,
      `    ((a, b, c, f) => f())(0, 0, 0, `, /there is a button: phone\.out\.yes/],
    'line-always': ['pc', 'homes.js', `const text = one.secret && line(one, one.may[0]);`, `const text = line(one, one.may[0]);`, /pc: a key that was made before/],
    'any-house': ['pc', 'homes.js', `return near ?`, `return host ?`, /(evil\.example\.org|8\.8\.8\.8) is not one of the house/],
    'whose-fault': ['signal', 'signal.js', `whose: whose(reason || (c === 'hdr10plus_not_sent' ? arg : ''))`, `whose: whose(reason && 'nodv')`, /signal: (frl|settings) is/],
    'comes-unsaid': ['settings', 'setting.js', `const changed = !same(told.v, told.d);`, `const changed = false;`, /one that is not as it comes/],
    'trial-by-page': ['settings', 'trial.js', `state.set?.trial || mine).until`, `state.set?.trial || mine).until + 60000`, /the seconds that are left/],
    'trial-stays': ['settings', 'trial.js', `node?.remove();\n    return node = null;`, `return node;`, /settings: and it goes$/],
    'keys-lost': ['tuning', 'page.js', `e.key.toLowerCase() === 'k'`, `e.key.toLowerCase() === 'q'`, /tuning: Ctrl and K/],
    'painted-again': ['quiet', 'dom.js', `if (node.textContent !== value)`, `if (true)`, /quiet: /],
    'asks-for-nothing': ['quiet', 'meters.js', `if (state.now?.s === 'none') {\n      length = 0;`, `if (false) {\n      length = 0;`, /nothing on: asked for/],
    'lens-unasked': ['projector', 'projector.js', `on && plays()`, `on && false`, /the lens, not with one press/],
    'lens-goes-on': ['projector', 'projector.js', `node.addEventListener(end, () => on = false);`, `node.addEventListener(end, () => {});`, /none once it is let go/],
    'beam-off-at-once': ['projector', 'projector.js', `now.power === 'on'\n    ? question(`, `now.power === 'never'\n    ? question(`, /off, not with one press/],
    'beam-refused-stays': ['projector', 'projector.js', `[came.last.item]`, `[]`, /is said, and is not there/],
    'beam-changed-unsaid': ['projector', 'projector.js', `out.push(rate(here));`, ``, /what gets there is not what goes out/],
    'beam-3d-to-all': ['projector', 'projector.js', `!advanced.on() || !others.some(i => i.id === 'stereo')`, `!advanced.on()`, /has no such order/],
    'rule-3d-unsent': ['picture', 'rules.js', `e: +seen.get()}`, `e: p?.v?.e || 0}`, /a line for what is shown in 3D/],
    'rule-3d-in-size': ['picture', 'rules.js', `.filter(word => !/^[23]D$/.test(word))`, ``, /its size, and apart/],
    'beam-all-in-sight': ['projector', 'projector.js', `advanced.on() ? others : []`, `others`, /what is for few/],
    'lut-half-stays': ['calibration', 'halves.js', `if (!half?.isConnected ||`, `if (!half ||`, /closed, nothing is asked of it/],
    'lut-half-once': ['calibration', 'halves.js', `beat = setTimeout(pulse, 3000);`, ``, /for as long as it is asked for/],
    'lut-large-sent': ['calibration', 'calibration.js', `const MOST = 16 << 20;`, `const MOST = 64 << 20;`, /and what can be done/],
    'lut-out-at-once': ['calibration', 'calibration.js', `fill(ask, 'sure', () => note(`, `order('calibrationout', f.f);\n      fill(ask, 'sure', () => note(`,
      /not with one press/],
    'lut-gone-unsaid': ['calibration', 'calibration.js', `const gone = f && !away && `, `const gone = false && `, /is not there any more is said/],
    'lut-used-elsewhere': ['calibration', 'calibration.js', `f.used || `, ``, /that another screen uses/],
    'lut-any-signal': ['calibration', 'calibration.js', `!['sdr', 'hlg'].includes(f.signal)`, `true`, /and for HDR/],
    'lut-clips-unsaid': ['calibration', 'calibration.js', `> 1.0005)`, `> 9)`, /goes over white says so/],
    'off-eq-as-on': ['sound', 'sound.js', `{class: told?.on ? null : 'rests'}`, `{class: null}`, /off, its curve rests/],
    'off-room-as-on': ['room', 'room.js', `{class: r?.on ? null : 'rests'}`, `{class: null}`, /off, its curve rests/],
    'off-speakers-as-on': ['speakers', 'speakers.js', `class: now().on ? null : 'rests'`, `class: null`, /off, how each one is rests/],
    'speaker-each-step': ['speakers', 'speakers.js', `    since = now;\n    return same;`, `    since = now;\n    return false;`, /a level under a finger is one change/],
    'speaker-all-one': ['speakers', 'speakers.js', `    since = -Infinity;\n    held = true;`, `    held = true;`, /and the next finger, another/],
    'speaker-of-no-place': ['speakers', 'speakers.js', '`${value} ${+goes} ${now().place || \'\'}`', '`${value} ${+goes} `', /how far/],
    'speaker-else-unsaid': ['speakers', 'speakers.js', `nothing: () => t('sound.else')`, `nothing: () => ''`, /of another output nothing is changed/],
    'speaker-bass-nowhere': ['speakers', 'speakers.js', `hide(bass, !sub);`, `hide(bass, false);`, /nobody can leave it the bass/],
    'speaker-normal-at-once': ['speakers', 'speakers.js', `run: () => sure(t('spk.normal'), t('spk.normal.sure'), t('spk.normal.yes'),\n    () => all('normal'))`,
      `run: () => all('normal')`, /back to normal, not with one press/],
    'speaker-goes-on': ['speakers', 'speakers.js', `my === turn && node.isConnected`, `node.isConnected`, /until somebody stops them/],
    'room-large-sent': ['room', 'room.js', `const MOST = 64 << 20`, `const MOST = 128 << 20`, /and how large it may be/],
    'room-long-sent': ['room', 'room.js', `points > SECONDS * one.rate ? {why: 'long'} : `, ``, /what cannot be is not sent|each one says why/],
    'room-half-sent': ['room', 'room.js', `    if (missing.length)\n      return {missing};\n`, ``, /nothing goes while something is missing/],
    'room-two-of-one': ['room', 'room.js', `disabled: taken(n)`, `disabled: false`, /a speaker has one/],
    'room-other-speakers': ['room', 'room.js', `SL: 0x200`, `SL: 0x800`, /the text that it wrote/],
    'room-goes-on': ['room', 'room.js', `        if (one !== tray)\n          throw new Error('left');\n`, `        if (one !== tray)\n          return;\n`, /the rest of it does not go/],
    'room-too-late': ['room', 'room.js', `    if (came === 'nothing' && state.room?.place === place && mine === tray)\n      return go(true);\n`, ``, /used too late, they go again/],
    'room-for-nobody': ['room', 'room.js', `c.told.fits && button(`, `button(`, /for no speaker of here is not offered/],
    'room-out-at-once': ['room', 'room.js', `question(sure, t('room.out.sure'), t('room.out.yes'), () => ask('out'))`, `ask('out')`, /removed, not with one press/],
    'meter-any-screen': ['meter', 'meter.js', '`${now.n}.${one.d}`', '`0.${one.d}`', /meter: no|meter: one of them/],
    'meter-late-shouts': ['meter', 'meter.js', `lost: 'lost'};`, `lost: 'lost', nothing: 'no.level'};`, /comes late is no error/],
    'meter-closes-tv': ['meter', 'meter.js', `if (!state.meter?.sheet && one.d === 'back.0')`, `if (false)`, /closed on the page alone/],
    'meter-opens-always': ['meter', 'plugged.js', `now && !open && !covered()`, `now && !covered()`, /does not come back by itself/],
    'meter-out-at-once': ['meter', 'meter.js', `question(ask, t('lut.out.sure'), t('lut.out'), async () => {`, `(async run => run())(async () => {`, /not with one press/],
    'meter-any-size': ['meter', 'meter.js', `const MOST = 1 << 20`, `const MOST = 1 << 30`, /too large is not even sent/],
    'meter-cannot-pressed': ['meter', 'meter.js', `value: c.v, disabled: !c.can,`, `value: c.v,`, /is not pressed/],
    'lut-no-clf': ['calibration', 'calibration.js', `.3dlut,.clf'`, `.3dlut'`, /the button offers them/],
    'lut-clf-nowhere': ['calibration', 'drop.js', `|cal|clf)$/i`, `|cal)$/i`, /also a \.clf/],
    'hand-on-unsaid': ['hand', 'look.js', `Object.keys(PARTS).filter(of => state.lut?.hand?.[of])`, `[]`, /with something of it on/],
    'hand-for-all': ['hand', 'sections.js', `name: 'hand', icon: 'tune', level: 3`, `name: 'hand', icon: 'tune', level: 2`, /not without the permission/],
    'hand-why-empty': ['hand', 'why.js', `s === 'applied' ? null :`, `s ? null :`, /hand: (tv|prime)/],
    'hand-why-new': ['hand', 'why.js', `words[s]?.() || [t('hand.why.bad')]`, `words[s]?.() || []`, /hand: another/],
    'curve-old-line': ['hand', 'bend.js', `there = came?.curve || null;`, `there = mine;`, /goes up on the page/],
    'curve-half-sure': ['hand', 'bend.js', `there = came?.curve || null;`, `there = null;`, /with the light that it had/],
    'whole-app-over-http': ['wholescreen', 'about.js', `apple || isSecureContext || computer()`, `true`, /whole/],
    'whole-lost-in-the-dark': ['wholescreen', 'dark.js', `document.fullscreenElement && !already`, `document.fullscreenElement`, /after the dark too/],
    'whole-dark-first': ['wholescreen', 'whole.js', `!!document.fullscreenElement || entering;`, `!!document.fullscreenElement;`, /at the first touch too/],
    'subs-old-end': ['film', 'tracks.js', ` && (other || s.good)`, ``, /how it ended before/],
    'whole-not-kept': ['wholescreen', 'whole.js', `localStorage.setItem(STORE, on ? '1' : '0');`, ``, /whole again|whole/],
    'whole-again-and-again': ['wholescreen', 'whole.js', `{once: true, capture: true}`, `{capture: true}`, /left alone/],
    'curve-dark-sent': ['hand', 'bend.js', `rises(mine.p) && !dark(mine)`, `rises(mine.p)`, /leaves the film in the dark/],
    'curve-turns-back': ['hand', 'bend.js', `clamp(pq(from), a ? pq(a[0]) + gap : pq(LEAST),`, `clamp(pq(from), pq(LEAST),`, /a point stays between/],
    'curve-point-stays': ['hand', 'bend.js', `gone = out ? i : -1;`, `gone = -1;`, /out of the drawing goes away/],
    'curve-any-name': ['hand', 'bend.js', `name = name.replace(/[;|]/g, ' ').trim();`, ``, /a name that the list can have/],
    'curve-kept-twice': ['hand', 'bend.js', `save(from.id, from.n);`, `save(0, from.n);`, /in the place of the one it was/],
    'curve-three-beside': ['hand', 'bend.js', `[...beside, i].slice(-2)`, `[...beside, i]`, /hand: beside: /],
    'curve-with-nothing-on': ['hand', 'bend.js', `if (can() && rises`, `if (rises`, /goes nowhere until it is kept/],
    'curve-fixed-jumps': ['hand', 'bend.js', `fixed ? line ? nits(along(line, pq(from))) : Math.min(to, reach())`, `fixed ? to`, /with the light that it had/],
    'again-never': ['handlost', 'kit.js', `await run(...mine) === 'lost'`, `await run(...mine) === 'never'`, /on its way, again/],
    'again-always': ['handlost', 'kit.js', `const AGAIN_MS = 20000;`, `const AGAIN_MS = 60000;`, /nothing of long ago/],
    'again-let-go': ['handlost', 'kit.js', `performance.now() > until && !go.waits()`, `performance.now() > until`, /does not go back/],
    'lines-gone': ['handlost', 'bend.js', `if (typeof came === 'string')`, `if (typeof came === 'number')`, /what there is stays/],
    'why-not-known': ['handlost', 'why.js', `|| !state.pic?.route ||`, `||`, /has no picture yet/],
    'curve-under-finger': ['handfinger', 'bend.js', `e.pointerType !== 'mouse'`, `false`, /passes over the line/],
    'chosen-out-of-sight': ['handfinger', 'kit.js', `requestAnimationFrame(() => chosen(node));`, `void 0;`, /the curve that is chosen is in sight/],
    'few-first': ['settings', 'find.js', `? 2.5 : 0`, `? 0 : 0`, /before what is for few|it goes to it/],
    'finger-scrolls': ['handfinger', 'page.css', `pointer-events:auto;touch-action:none;`, `pointer-events:auto;`, /a finger that moves it|under the finger/],
    'plus-unsaid': ['hand', 'setting.js', `(plus ? signed : num)(v, places)`, `num(v, places)`, /with its sign/],
    'wheel-one-of-two': ['hand', 'wheel.js', `=\${strong};\${HUE}\${name}=\${turned}`, `=\${strong}`, /in one order/],
    'spot-unsaid': ['hand', 'hand.js', `one.over ? 'hand.spot.over' : from === null ?`, `one.over ? 'hand.spot.over' : true ?`, /the light of a place/],
    'display-other-unsaid': ['display', 'display.js', `() => [kind !== now.kind &&`, `() => [false &&`, /of the other kind/],
    'fit-scrolls-away': ['fit', 'page.css', `.fits>div:first-child{display:contents}`, ``, /stays in sight/],
    'fit-words-below': ['fit', 'fit.js', `(1050 - part[3])`, `(1000 - now.frame[5])`, /where the menus and the subtitles go/],
    'fit-after': ['fit', 'fit.js', `const values = () => ({...Object.fromEntries(now.values.map(v => [v.k, v.v])), ...held() ? moved : {}});`, `const values = () => Object.fromEntries(now.values.map(v => [v.k, v.v]));`, /goes there at once/],
    'fit-never-the-player': ['fit', 'fit.js', `if (!place || !held() || stays())`, `if (!place || stays())`, /it is where the player says/],
    'fit-stays-unsaid': ['fit', 'fit.js', `|| stays())\n`, `)\n`, /that film does not move/],
    'fit-smooth-unsaid': ['fit', 'fit.js', `, stayssmooth: 'fit.notsmooth'`, ``, /did not play smoothly/],
    'fit-smaller-always': ['fit', 'fit.js', `hide(native, !any);`, ``, /nothing is asked for that does nothing/],
    'fit-smaller-an-edge': ['fit', 'fit.js', `right, small] = now.values, four = [top, bottom, left, right]`, `right, small] = now.values, four = [top, bottom, left, right, small]`, /errors: |fit: /],
    'fit-any-number': ['fit', 'fit.js', `|| v >= now.least && v <= now.values[0].hi`, `|| v`, /what no screen has/],
    'fit-place-always': ['fit', 'fit.js', `hide(where, !v.shape);`, ``, /nothing is asked for that does nothing/],
    'fit-in-the-middle': ['fit', 'fit.js', `at === 1 ? 0 : at === 2 ? out : out / 2`, `out / 2`, /what the TV does/],
    'fit-menus-wide': ['fit', 'fit.js', `put4(menus, inside);`, `put4(menus, part);`, /keep their proportions/],
    'display-at-once': ['display', 'display.js', `sure(t('hand.all.back'), t(kind === 'sdr' ? 'hand.all.sdr' : 'hand.all.hdr'), t('hand.back'), () => put(kind, ''))`, `put(kind, '')`, /it is asked/],
    'grey-again': ['display', 'display.js', `asked = -1;`, ``, /does not go there again/],
    'grey-all-colours': ['display', 'display.js', `hide(high, grey === 2);`, ``, /with those of the dark/],
    'greys-any-file': ['display', 'display.js', `one.curve && !one.points && !one.bad`, `!one.bad`, /only a curve/],
    'colours-any': ['display', 'display.js', `Number.isFinite(v) && v >= 0 && v <= 1`, `true`, /what is no number/],
    'colours-why-unsaid': ['display', 'display.js', `came?.ok === false && note(`, `false && note(`, /are refused, with why/],
    'tuning-forgets': ['tuninghand', 'tuning.js', `keep('tuning.curve', id);`, ``, /it stays so in this browser/],
    'numbers-turns': ['handnumbers', 'shape.js', `rise[i - 1] > 0 && rise[i] > 0 ? (w1 + w2) / (w1 / rise[i - 1] + w2 / rise[i]) : 0`, `(rise[i - 1] + rise[i]) / 2`, /what the player draws/],
    'numbers-end': ['handnumbers', 'shape.js', `fixed ? pq(peak) : 1, py.at(-1)`, `1, py.at(-1)`, /what the player draws/],
    'numbers-dark': ['handnumbers', 'shape.js', `Math.min(5, peak / 20)`, `peak / 20`, /does not take is not sent/],
    'numbers-white': ['handnumbers', 'shape.js', `most <= knee ? most`, `true ? most`, /the light of a place/],
    'numbers-comma': ['handnumbers', 'shape.js', `.replace(/,$/, '').replace(',', '.')`, `.replace(/,$/, '')`, /however it is written/],
    'measured-one-side': ['analyser', 'meters.js', `film?.[id] >= 0 && !now.tvmaps ?`, `film?.[id] >= 1e9 ?`, /in the film, and on the screen/],
    'measured-tv-made-up': ['analyser', 'light.js', `if (now.tvmaps)\n    return t('light.tv');`, ``, /a TV that fits the film itself/],
    'measured-all-asked': ['analyser', 'live.js', `return !!win && at.width > 0 && at.bottom > -60 && at.top < win.innerHeight + 60;`, `return !!win;`, /only what is in sight/],
    // (what a finger asks for, on a line that is cut, slow or just back)
    'only-when-there': ['finger', 'link.js', `    return Promise.resolve('lost');\n  if (!ready)\n    hurry();`, `    return Promise.resolve('lost');\n  if (!ready)\n    return Promise.resolve('lost');`, /the first touch after coming back/],
    'long-after': ['finger', 'link.js', `const HOLD_MS = 4000;`, `const HOLD_MS = 40000;`, /cut for six seconds|nothing of before arrives/],
    'pictures-first': ['finger', 'link.js', `return add(shown, {op, arg, key, there,`, `return add(hand, {op, arg, key, there,`, /while a picture takes four seconds/],
    'pause-waits': ['finger', 'act.js', `return !now || now.s === 'none' ? asked`, `return true ? asked`, /the pause is seen before it is answered/],
    'pause-stays': ['finger', 'link.js', `: back();\n  return came;`, `: 0;\n  return came;`, /it goes back if it was not done/],
    'delay-of-before': ['finger', 'tracks.js', `(performance.now() < until ? mine : get()) + n * by`, `get() + n * by`, /eight tenths later/],
    'volume-once': ['finger', 'act.js', `if (came === 'done' && state.vol?.level !== mine.level`, `if (false`, /the volume to 90/],
    'volume-fights': ['finger', 'act.js', `step && Math.sign(step) !== goal.way`, `false`, /another hand on the volume ends it/],
    'clock-that-sleeps': ['finger', 'link.js', `Date.now() - skew;\n\n`, `performance.timeOrigin + performance.now() - skew;\n\n`, /after it slept/],
    // (a film that opens, the library, and Back)
    'opens-to-nothing': ['opening', 'library.js', `opens(title(one), pictures.get(\`art\${one.id}\`));\n      shell`, `shell`, /what was chosen, and that it is opening/],
    'rows-anew': ['opening', 'library.js', `const one = shelves.get(key) ||`, `const one =`, /the rows stay where a finger left them/],
    'cut-is-none': ['opening', 'library.js', `if (!Array.isArray(came)) {`, `if (false) {`, /a search that was cut/],
    'back-out': ['opening', 'dom.js', `if (top && !history.state?.over)`, `if (false)`, /Back closes it, and the page stays/],
    'left-keeps': ['back', 'link.js', `addEventListener('pagehide', cut);`, '', /a page that was left keeps/],
    'lost-beside': ['older', 'dom.js', `e.target === node && beside && !written && shut()`, `e.target === node && shut()`, /the text is still there/],
    'only-new-corners': ['older', 'kit.js', `x.roundRect ? x.roundRect(left, top, wide, high, corners) : x.rect(left, top, wide, high)`, `x.roundRect(left, top, wide, high, corners)`, /older: /],
    'only-new-links': ['older', 'pc.js', `new URL(link).protocol === 'https:'`, `URL.canParse(link)`, /older: /],
    // (the analyser as it goes)
    'asks-unseen': ['flows', 'live.js', `at.width > 0 && at.bottom > -60 && at.top < win.innerHeight + 60`, `at.width > 0`, /out of sight, it asks for nothing/],
    'asks-hidden': ['flows', 'live.js', `there && !eye.node.ownerDocument.hidden ?`, `there ?`, /hidden, it asks for nothing/],
    'same-size': ['flows', 'live.js', `    change(-1);`, `    fit.count = 0;`, /flows: one with 60 ms/],
    'asks-by-clock': ['flows', 'live.js', `    told.drop();\n    if (told.image`, `    told.drop();\n    await wait(400);\n    if (told.image`, /as many as the player has/],
    // (what is read on the graphs, the kinds of HDR, and the log)
    'light-of-x': ['closer', 'meters.js', `const light = place.nitsX(x);`, `const light = x;`, /the light under the mouse/],
    'near-the-same': ['closer', 'meters.js', `const least = black ? NEAR.least : .05`, `const least = .05`, /by the black, one nit/],
    'format-any': ['closer', 'signal.js', `std: 'formats.std'`, `std: 'formats.off'`, /what the screen takes/],
    'log-anew': ['closer', 'pc.js', `mark * 2 + which`, `2 + which`, /it asks for what is newer/],
    'log-jumps': ['closer', 'pc.js', `() => follows && text !== null`, `() => text !== null`, /who reads further up/],
    'last-always': ['analyser', 'light.js', `inSight(place.node) ? 16 : null`, `16`, /only what is in sight/],
    'limit-always': ['analyser', 'live.js', `(want.limits ? 512 : 0)`, `512`, /only what is in sight/],
    'limit-both': ['analyser', 'meters.js', `(cell(c, l) & 1) === 1`, `cell(c, l) > 0`, /over the brightest and nothing else/],
    'limit-lost-alike': ['analyser', 'meters.js', `if (cell(c, l) === 3)`, `if (false)`, /twice where detail is lost/],
    'limit-bars-unsaid': ['analyser', 'meters.js', `now.pending ? t('limit.bars')`, `false ? t('limit.bars')`, /while the black bars are not known/],
    'freeze-some': ['analyser', 'meters.js', `...still ? {graphs: wants.graphs | 15, limits: true} : {}`, `...{}`, /they have what that picture has/],
    'freeze-goes-on': ['analyser', 'meters.js', `      if (frozen && !still)
        return null;`, ``, /and it stays/],
    'freeze-unseen': ['analyser', 'meters.js', `if ((seen || all) && told.image)`, `if (seen && told.image)`, /it is said that it is held/],
    'size-of-phone': ['analyserdesk', 'live.js', `return enough < 0 ? WIDTHS.length - 1 : enough;`, `return 1;`, /in as many dots/],
    'size-always-large': ['analyserdesk', 'live.js', `return enough < 0 ? WIDTHS.length - 1 : enough;`, `return 3;`, /as small as it is shown/],
    'numbers-hlg': ['analysernumbers', 'measured.js', `HLG: [HLG, HLG_OF, 1000]`, `HLG: [nits, pq, 1000]`, /the light of each scale/],
    'numbers-same': ['analysernumbers', 'measured.js', `const SAME = .005;`, `const SAME = .0005;`, /what became of the light/],
    'numbers-one-way': ['analysernumbers', 'measured.js', `if (Math.min(up, down) > all.length / 10)`, `if (false)`, /what became of the light/],
    'numbers-below-as-some': ['analysernumbers', 'measured.js', `if (below > 0 && few(ways.slice(below)))`, `if (false)`, /what became of the light/],
    'light-line-of-nothing': ['analyser', 'light.js', `v ? goes(places, i / LINES) : null`, `goes(places, i / LINES)`, /and for no other/],
    'light-one-alone': ['analyser', 'light.js', `now.curve?.length && now.curve`, `now.curve?.length > 1 && now.curve`, /one light alone has its line/],
    'rests-hole': ['picture', 'meters.js', `last === film() ? 'last' : url ? 'cover' : null`, `null`, /at rest, what there was last/],
    'rests-mute': ['picture', 'meters.js', `hide(halt, !goes || reason !== 'screen.stop');`, `hide(halt, true);`, /at rest, what there was last/],
    'other-film': ['picture', 'meters.js', `last === film() ? 'last' : url`, `last ? 'last' : url`, /of another film, its cover/],
    'last-rests-too': ['analyser', 'light.js', `const rests = (next.state === 'stop' || next.late) && next.last;`, `const rests = false;`, /with those of before/],
    'last-old-left': ['analyser', 'light.js', `const rests = (next.state === 'stop' || next.late) && next.last;`, `const rests = next.state === 'stop';`, /nothing old is left/],
    'last-one-unseen': ['analyser', 'light.js', `if (run.length > 1)`, `if (true)`, /one that was read alone/],
    'light-parts-turned': ['analyser', 'light.js', `t(NAMES[i])`, `t(NAMES[2 - i])`, /the parts of the light/],
    'light-beyond-any': ['analyser', 'light.js', `now.out.peak > 1.05 * now.limit`, `true`, /within what the TV reaches/],
    'light-beyond-unsaid': ['analyser', 'light.js', `if (is?.what === 'same' && now.limit > 0`, `if (false`, /over what the TV reaches/],
    'light-only-unsaid': ['analyser', 'light.js', `if (!now.in && !isAsItIs(now))\n    return t('light.only');`, ``, /one side alone, and it is said/],
    'numbers-reach': ['analysernumbers', 'measured.js', `clock - this.#since > REST_MS`, `true`, /the scale goes up at once/],
    'numbers-dim-as-any': ['analysernumbers', 'measured.js', `i ? most <= n : most < DIM`, `most <= n`, /the scale of each scene/],
    'numbers-no-dim': ['analysernumbers', 'measured.js', `const LEVELS = [10, 100,`, `const LEVELS = [100, 100,`, /the scale of each scene/],
    'numbers-film-in-steps': ['analysernumbers', 'measured.js', `soft = s * s * (3 - 2 * s)`, `soft = 0`, /the light of a film along its time/],
    'numbers-film-flash': ['analysernumbers', 'measured.js', `most = Math.max(most, part[i][which]);`, ``, /the light of a film along its time/],
    'numbers-film-gap': ['analysernumbers', 'measured.js', `<= usual * 2.5`, `<= 1e9`, /the light of a film along its time/],
    'numbers-pieces': ['analysernumbers', 'measured.js', `all.filter(p => p[0] < first - 1e-4)`, `all`, /the last pictures, joined/],
    'notes-any': ['pc', 'pc.js', `new URL(link).protocol === 'https:'`, `true`, /what changes in a version, from (http|javascript):/],
    'missing-unsaid': ['missing', 'start.js', `if (say) {`, `if (false) {`, /twice, and it says what it is/],
  };
  return {SCENARIOS, MUTANTS, house, section};
}
