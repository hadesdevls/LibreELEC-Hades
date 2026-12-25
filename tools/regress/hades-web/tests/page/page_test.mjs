// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The page for a phone, used: a browser of this machine, in front of the porter and of the service of Kodi (far.py), as
// one that lets a phone in, moves the TV, writes, loses the connection and is taken off the list. The page is that of the
// tree of this file. usage: node page_test.mjs <browser> <folder for the pictures> [<scenario>... | mutants] -- <command
// that runs far.py>. The last line is the verdict.
import {createHash} from 'node:crypto';
import {mkdirSync, readFileSync, readdirSync, writeFileSync} from 'node:fs';
import {dirname, join} from 'node:path';
import {fileURLToPath} from 'node:url';
import {Browser, Far, NAME, PORT, sleep} from './browser.mjs';
import {FILM} from './kodi.mjs';
import {sections} from './page_sections.mjs';

const here = dirname(fileURLToPath(import.meta.url)), tree = join(here, '../../../../../packages/mediacenter/hades-web/page');
const cut = process.argv.indexOf('--'), [program, folder, ...wanted] = process.argv.slice(2, cut), command = process.argv.slice(cut + 1);
// (the pictures of a mutant are not taken for those of the page)
const pictures = wanted[0] === 'mutants' ? join(folder, 'mutants') : folder;
mkdirSync(pictures, {recursive: true});
const URL_ = `http://${NAME}:${PORT}/`;
let checks = 0, failed = [], quiet = false;
function check(good, what) {
  ++checks;
  if (!good) {
    failed.push(what);
    if (!quiet)
      console.log(`FAIL: ${what}`);
  }
  return good;
}

// ------------------------------------------------------------------------------- what there is to see on the TV
const MARKS = [[0, 'The harbour'], [1210, 'Fog'], [2605, 'The bell'], [4100, 'A light far out'], [5400, 'Rowing back'], [6900, 'Morning']];
const OUT = {state: 'on', video: 'Dolby Vision, FEL', size: '3840x2160', mode: '3840x2160 @ 23.976 Hz', signal: 'dv', depth: '8',
  audio: 'Dolby TrueHD Atmos', path: 'bitstream', channels: '7.1', rate: '48 kHz'};
const HOME = {window: 'Home', text: 'Films', full: false, needs: 2, question: false};
function film(far, l = 0) {
  far.tell('tv', 1, {name: l ? 'Salón' : 'Living room'});
  far.tell('now', 1, {...FILM, title: l ? 'Primera luz' : FILM.title});
  far.tell('marks', 1, l ? MARKS.map((m, i) => [m[0], ['El puerto', 'Niebla', 'La campana', 'Una luz a lo lejos', 'De vuelta a remo', 'La mañana'][i]]) : MARKS);
  far.tell('out', 1, OUT);
  far.tell('vol', 1, {form: 'level', muted: false, level: 62});
  far.tell('focus', 2, {window: 'Full screen video', text: '', full: true, needs: 2, question: false});
}
function idle(far) {
  far.tell('tv', 1, {name: 'Living room'});
  far.tell('now', 1, {s: 'none'});
  far.tell('marks', 1, []);
  far.tell('out', 1, {state: 'off'});
  far.tell('vol', 1, {form: 'level', muted: false, level: 40});
  far.tell('focus', 2, HOME);
}
let poster = null;
async function cover(browser) {
  if (poster)
    return poster;
  const page = await browser.page({touch: false});
  poster = Buffer.from(await page.run(`(() => {
    const c = document.createElement('canvas'), g = c.getContext('2d'), sky = g.createLinearGradient(0, 0, 0, 720);
    c.width = 480; c.height = 720;
    [[0, '#1b2036'], [.45, '#6a4a5c'], [.62, '#e49a62'], [.66, '#f6cf94'], [.68, '#28303e'], [1, '#0b0e14']].forEach(s => sky.addColorStop(...s));
    g.fillStyle = sky; g.fillRect(0, 0, 480, 720);
    const sun = g.createRadialGradient(330, 440, 4, 330, 440, 170);
    [[0, '#fff3d6'], [.12, '#ffdf9c'], [1, '#ffdf9c00']].forEach(s => sun.addColorStop(...s));
    g.fillStyle = sun; g.fillRect(0, 0, 480, 482);
    g.fillStyle = '#141821'; g.beginPath(); g.moveTo(0, 484); g.lineTo(0, 400); g.lineTo(90, 350); g.lineTo(150, 420); g.lineTo(230, 484); g.fill();
    g.fillRect(78, 290, 22, 80);
    for (let i = 0; i < 40; ++i) { g.fillStyle = 'rgba(246,207,148,' + (.4 - i / 110) + ')'; g.fillRect(330 - 60 + (i * 37 % 60), 492 + i * 5, 30 + (i * 53 % 50), 2); }
    return c.toDataURL('image/jpeg', .86).split(',')[1];
  })()`), 'base64');
  await page.close();
  writeFileSync(join(pictures, 'cover.jpg'), poster);
  return poster;
}

// ------------------------------------------------------------------------------- the steps of the scenarios
const phase = (page, name, ms) => page.until(`document.querySelector('main.${name === 'in' ? 'now, main.remote' : `pair.${name}`}')`, ms);
const button = name => `button[aria-label="${name}"]`;
/** A button by the text in it: gives it a mark to find it by */
async function named(page, text) {
  if (!await page.run(`(() => { document.querySelectorAll('[data-mine]').forEach(b => delete b.dataset.mine);
    const b = [...document.querySelectorAll('button')].reverse().find(b => b.textContent.trim() === ${JSON.stringify(text)} && b.offsetParent);
    if (b) b.dataset.mine = '1'; return !!b; })()`))
    throw new Error(`there is no button that says ${text}`);
  return '[data-mine]';
}
async function press(page, text) {
  // (the page may be drawn again between looking for the button and touching it, with what has just arrived)
  for (let times = 1; ; ++times)
    try {
      return await page.tap(await named(page, text));
    } catch (error) {
      if (times === 5)
        throw error;
      await sleep(100);
    }
}

/** Lets a browser in, with the code of the TV, up to its first page */
async function enters(far, page, level = 2, start = 'Start') {
  far.kodi('window');
  const secret = (await far.expect('secret ')).split(' ')[1];
  await page.go(`${URL_}#${Buffer.from(secret, 'hex').toString('base64url')}`);
  check(await phase(page, 'number'), 'in: the page shows the number');
  const ask = (await far.expect('ask ') || '0 0 0').split(' '), shown = await page.text('.code');
  check(shown?.replace(' ', '') === ask[2], `in: the same number on both: ${shown}, ${ask[2]}`);
  far.kodi(`answer ${ask[1]} ${level}`);
  check(await phase(page, 'welcome'), 'in: it says so');
  await press(page, start);
  check(await phase(page, 'in'), 'in: the page');
  far.phone = ask.slice(4).join(' ');
  return page;
}
/** The last one of the list of phones, as Kodi calls it */
const id = async far => {
  far.kodi('phones');
  const [, pub] = (await far.expect('phones ')).split('|').filter(l => l.startsWith('phone ')).at(-1).split(' ');
  return createHash('sha256').update('hades-web phone').update(Buffer.from(pub, 'hex')).digest('hex').slice(0, 32);
};
const OPS = Object.fromEntries([...readFileSync(join(tree, 'channel.js'), 'utf8').match(/export const OPS = \{(.*?)\n\};/s)[1]
  .matchAll(/(\w+): \[(\d+)(?:, '(\w+)')?/g)].map(([, name, code, kind]) => [code, [name, kind]]));
// (what only asks how things are)
const LOOKS = ['cover', 'more', 'moreof', 'settings', 'settingsfind', 'rows', 'art', 'card', 'cardart', 'live', 'profiles', 'signal', 'past', 'projector',
  'calibration', 'equalizer', 'room', 'pc', 'phones', 'moments', 'keys', 'screen', 'hand', 'handlines', 'meter', 'meterreport'];
/** The orders that came to the player in a while, without those that only look: [['up'], ['seekby', -10], ['try', id, value]] */
async function orders(far, ms = 350, all = false) {
  await sleep(ms);
  return far.lines.splice(0).filter(l => l.startsWith('order ')).map(l => {
    const [, op, number, text, , , name, size] = l.split(' '), [what, kind] = OPS[op], words = Buffer.from(text, 'hex').toString();
    return [what, ...kind === 'number' ? [+number] : kind === 'text' ? [words] : kind === 'named' ? [name, words] : [], ...+size ? [`${size} bytes`] : []];
  }).filter(o => all || !LOOKS.includes(o[0]));
}
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
async function does(far, what, wait, doing, ms) {
  far.lines.length = 0;
  await doing();
  const came = await orders(far, ms);
  check(typeof wait === 'function' ? wait(came) : same(came, wait), `${what}: ${JSON.stringify(came)}`);
}

// What is wrong in the layout of the page that is seen: out of it, cut, one over another, small for a finger
const LAYOUT = `(() => {
    const bad = [], root = document.documentElement, w = root.clientWidth;
    if (root.scrollWidth > w) bad.push('the page is ' + root.scrollWidth + ' wide');
    const s0 = e => getComputedStyle(e).display !== 'inline';
    // (a row that goes on to the side is moved with a finger: what is in it may be further on)
    const moves = e => { for (let b = e.parentElement; b; b = b.parentElement) if (/auto|scroll/.test(getComputedStyle(b).overflowX)) return true; return false; };
    const shown = e => e.offsetParent && getComputedStyle(e).visibility !== 'hidden' && !e.closest('.sr, [hidden]');
    for (const e of document.querySelectorAll('#app button, #app h1, #app h2, #app p, #app b, #app small, #app dd, #app dt, #app span')) {
      if (!shown(e) || !e.textContent.trim()) continue;
      const r = e.getBoundingClientRect(), s = getComputedStyle(e);
      if (r.width && (r.left < -1 || r.right > w + 1) && !moves(e)) bad.push('out: ' + e.className + ' ' + e.textContent.slice(0, 30));
      if (e.scrollWidth > e.clientWidth + 1 && s.overflow !== 'visible' && s.textOverflow !== 'ellipsis' && !s.webkitLineClamp.match(/\\d/) && s.display !== 'inline')
        bad.push('cut: ' + e.className + ' ' + e.textContent.slice(0, 30));
      if (e.scrollWidth > e.clientWidth + 1 && e.clientWidth && s.overflow === 'visible' && s.display !== 'inline')
        bad.push('spills: ' + e.className + ' ' + e.textContent.slice(0, 30));
    }
    for (const box of document.querySelectorAll('.keys, .trans, .tabs')) {
      const kids = [...box.children].filter(shown).map(k => k.getBoundingClientRect());
      kids.forEach((a, i) => kids.slice(i + 1).forEach(b => {
        if (a.left < b.right - 1 && b.left < a.right - 1 && a.top < b.bottom - 1 && b.top < a.bottom - 1) bad.push('one over another in ' + box.className);
      }));
      for (const k of [...box.querySelectorAll('button')].filter(shown)) {
        const s = k.querySelector('span:not(.i)');
        if (s && s.scrollWidth > s.clientWidth + 1 && document.documentElement.dir !== 'rtl') bad.push('its name is cut: ' + s.textContent);
        if (s && (s.getBoundingClientRect().left < k.getBoundingClientRect().left - 1 || s.getBoundingClientRect().right > k.getBoundingClientRect().right + 1))
          bad.push('wider than its key: ' + s.textContent);
      }
    }
    for (const e of [...document.querySelectorAll('#app [dir=auto]')].filter(e => shown(e) && e.textContent && e.clientWidth && !['center', 'end', 'right'].includes(getComputedStyle(e).textAlign))) {
      const range = document.createRange(), r = e.getBoundingClientRect(), rtl = root.dir === 'rtl' && !e.closest('[dir=ltr]');
      range.selectNodeContents(e);
      const t = range.getBoundingClientRect();
      if (e.children.length === 0 && s0(e) && (rtl ? r.right - t.right : t.left - r.left) - parseFloat(getComputedStyle(e).paddingInlineStart) > 3) bad.push('not where the page begins: ' + e.textContent.slice(0, 30));
    }
    for (const k of [...document.querySelectorAll('.trans button')].filter(shown)) {
      const r = k.getBoundingClientRect();
      if (Math.abs(r.width - r.height) > 1) bad.push('not round: ' + k.ariaLabel + ' ' + Math.round(r.width) + ' x ' + Math.round(r.height));
    }
    const art = document.querySelector('.hero .art:not([hidden])'), sys = document.querySelector('.head .sys');
    if (art && sys && shown(sys) && innerWidth > innerHeight) {
      const a = art.getBoundingClientRect(), b = sys.getBoundingClientRect();
      if (a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom) bad.push('the picture under a button');
    }
    // (what is over the page, on a phone on its side: the sections beside it, and the buttons at the top before it is moved)
    const nav = document.querySelector('.nav')?.getBoundingClientRect(), low = innerWidth > innerHeight && innerHeight <= 500;
    if (low && nav?.width) {
      if (nav.width > nav.height || nav.height < innerHeight - 1) bad.push('the sections are not at the side');
      const over = [nav, ...scrollY ? [] : [...document.querySelectorAll('.head button')].filter(shown).map(b => b.getBoundingClientRect())];
      for (const e of [...document.querySelectorAll('main *')].filter(e => shown(e) && !moves(e) && (e.matches('button, input, canvas, .art, .group, .stage') || !e.children.length && e.textContent.trim()))) {
        const range = document.createRange();
        range.selectNodeContents(e);
        const r = (e.matches('button, input, canvas, .art, .group, .stage') ? e : range).getBoundingClientRect();
        if (over.some(o => r.width && r.left < o.right - 1 && o.left < r.right - 1 && r.top < o.bottom - 1 && o.top < r.bottom - 1))
          bad.push('something is over it: ' + e.className + ' ' + (e.ariaLabel || e.textContent).slice(0, 30));
      }
    }
    // (the two columns of Look, where they are beside each other: the last thing in each)
    const cols = [...document.querySelectorAll('.look > div')], ends = i => Math.max(...[...cols[i].querySelectorAll('button, .group')].filter(shown).map(e => e.getBoundingClientRect().bottom));
    if (cols.length === 4 && shown(cols[0]) && cols[1].getBoundingClientRect().top < cols[0].getBoundingClientRect().bottom && Math.abs(ends(1) - ends(3)) > 1)
      bad.push('the columns do not end together: ' + Math.round(ends(1)) + ' ' + Math.round(ends(3)));
    // (the names of the profiles in Picture tuning: whole, though there may be more lines of them than there is room for)
    for (const b of [...document.querySelectorAll('.st-top .pills button')].filter(shown)) {
      const r = b.getBoundingClientRect(), a = b.parentElement.getBoundingClientRect();
      if (r.left < a.left - 1 || r.right > a.right + 1 || b.scrollWidth > b.clientWidth + 1) bad.push('a profile is cut: ' + b.textContent);
    }
    for (const b of [...document.querySelectorAll('#app button')].filter(shown)) {
      const r = b.getBoundingClientRect();
      if (r.width < 40 || r.height < 40) bad.push('small for a finger: ' + (b.ariaLabel || b.textContent) + ' ' + Math.round(r.width) + ' x ' + Math.round(r.height));
    }
    return [...new Set(bad)];
  })()`;

const INDEX = JSON.parse(readFileSync(join(tree, 'lang/index.json'), 'utf8'));
// (what looks at every language takes long: HADES_LANGS="de_de fr_fr" leaves it in those, for several runs at once)
const CODES = process.env.HADES_LANGS?.split(' ') || [...INDEX.map(l => l.code), 'qa_zz'];

/** A language that is written from the right and is longer than any: what a page has to hold */
async function longer(far) {
  const english = JSON.parse(readFileSync(join(tree, 'lang/en_gb.json'), 'utf8'));
  // (each text begins with two letters of its own: two buttons that say the same could not be told apart)
  const letter = n => String.fromCharCode(0x5d0 + n % 22);
  const longer = Object.fromEntries(Object.entries(english).map(([k, text], i) => [k, text.replace(/(^|[\s·])([\p{L}“”]+)/gu,
    (_, a, w) => a + '\u05d0'.repeat(Math.ceil(w.length * 1.4))).replace('\u05d0\u05d0', letter(i) + letter(Math.floor(i / 22)))]));
  far.say('porter off');
  far.file('page/lang/qa_zz.json', JSON.stringify(longer));
  far.file('page/lang/index.json', JSON.stringify([...INDEX, {code: 'qa_zz', name: 'Longer', rtl: true}]));
  far.say('porter on');
  await sleep(300);
  return longer;
}

const more = sections({CODES, LAYOUT, longer, tree, pictures, check, same, enters, phase, film, idle, orders, does, URL_});

// ------------------------------------------------------------------------------- the scenarios
const SCENARIOS = {
  /** From nothing kept to a page that answers: this computer, and a phone six times slower on a good wifi and on a weak one */
  async slow(far, browser) {
    far.say('porter off');
    far.say('pack');
    far.say('porter on');
    await sleep(500);
    const page = await enters(far, await browser.page(), 4);
    film(far);
    await page.ask('Network.enable');
    for (const [name, slower, wait, megabits, most] of [['this computer', 1, 0, 0, 3000], ['a slow phone', 6, 15, 20, 4500], ['a slow phone, a weak wifi', 6, 120, 2, 4500]]) {
      const speed = megabits ? megabits * 125000 : -1, took = [];
      await page.ask('Emulation.setCPUThrottlingRate', {rate: slower});
      await page.ask('Network.emulateNetworkConditions', {offline: false, latency: wait, downloadThroughput: speed, uploadThroughput: speed});
      for (const kept of [false, true]) {
        await page.ask('Network.setCacheDisabled', {cacheDisabled: !kept});
        await page.go('about:blank');
        await page.go(URL_);
        check(await phase(page, 'in', 30000), `slow: ${name}: it opens`);
        took.push(Math.round(await page.run('performance.now()')));
        const [all, bytes] = await page.run(`(r => [r.length, r.reduce((n, e) => n + e.encodedBodySize, 0)])(performance.getEntriesByType('resource'))`);
        console.log(`slow: ${name}${kept ? ', the next time' : ''}: ${took.at(-1)} ms, ${all} files, ${bytes} bytes`);
      }
      const [noble, pressed] = await page.run(`import('/link.js').then(async l => { const a = performance.now(); await l.order('volume', 50);
        return [Math.round(performance.getEntriesByType('resource').find(e => e.name.endsWith('/noble.js'))?.duration || 0), Math.round(performance.now() - a)]; })`);
      console.log(`slow: ${name}: noble.js ${noble} ms, an order and its answer ${pressed} ms`);
      check(took[0] < most, `slow: ${name}: ${took[0]} ms`);
    }
    await page.ask('Emulation.setCPUThrottlingRate', {rate: 1});
    return [page];
  },

  async in(far, browser) {
    const page = await browser.page();
    // who only wrote the address, with nobody at the TV
    await page.go(URL_);
    check(await phase(page, 'closed'), 'in: closed while nobody opens it on the TV');
    await page.shot(join(pictures, 'closed.png'));
    far.kodi('window');
    await far.expect('secret ');
    await press(page, 'It is on the TV now');
    check(await phase(page, 'number'), 'in: by the address too');
    await page.shot(join(pictures, 'number.png'));
    const ask = (await far.expect('ask ')).split(' ');
    check(ask[3] === 'address' && ask.slice(4).join(' ') === 'Android phone, Chrome', `in: what the TV says of it: ${ask.join(' ')}`);
    far.kodi(`answer ${ask[1]} 0`);
    check(await phase(page, 'no'), 'in: a no');
    check(await page.run('localStorage.getItem("hades-web")') === null, 'in: after a no nothing is kept');
    await enters(far, page);
    check(await page.run('location.href') === URL_, 'in: the code is not left in the address');
    check(await page.run(`document.querySelector('[data-tab=remote]').getAttribute('aria-current')`) === 'page', 'in: a remote control begins in the remote');
    // and again: with no question
    await page.go('about:blank');
    await page.go(URL_);
    check(await phase(page, 'in'), 'in: the next time it opens straight away');
    // a code that is not of the window that is open
    const other = await browser.page();
    await other.go(`${URL_}#${Buffer.alloc(16, 7).toString('base64url')}`);
    check(await phase(other, 'closed'), 'in: the code of another day');
    check(other.files.concat(page.files).every(f => f.startsWith(URL_) || f.startsWith('blob:') || f.startsWith('about:')),
      `in: it asks nobody else for anything: ${other.files.concat(page.files).find(f => !f.startsWith(URL_))}`);
    return [page, other];
  },

  async now(far, browser) {
    const page = await enters(far, await browser.page());
    film(far);
    await page.tap('[data-tab=now]');
    check(await page.until(`document.querySelector('.hero h1')?.textContent === 'First light'`), 'now: the film');
    check(await page.text('.hero .soft') === '2025 · Chapter 4, A light far out', `now: its chapter: ${await page.text('.hero .soft')}`);
    check(await page.run(`document.querySelectorAll('.track .bar > *').length`) === 6, 'now: a piece of the bar for each chapter');
    check(await page.until(`document.querySelector('img.art')?.naturalWidth === 480`), 'now: its picture');
    // the original, when the player has it: larger than what goes at once, and the small one is there until it comes
    const large = Buffer.from(await page.run(`(() => { const c = document.createElement('canvas'), g = c.getContext('2d'); c.width = 1080; c.height = 1620;
      const d = g.createImageData(1080, 1620); for (let i = 0; i < d.data.length; ++i) d.data[i] = i % 4 === 3 ? 255 : (i * 2654435761 >>> 24); g.putImageData(d, 0, 0);
      window.gone = 0; new MutationObserver(() => { const art = document.querySelector('img.art'); art && (gone += art.hidden || !art.getAttribute('src')); }).observe(document.querySelector('.hero'), {subtree: true, attributes: true});
      return c.toDataURL('image/jpeg', .8).split(',')[1]; })()`), 'base64');
    far.file('give-64', large);
    far.kodi('give 64 data @FAR/give-64');
    far.tell('now', 1, {...FILM, cover: 'a1+'});
    check(large.length > 200000 && await page.until(`document.querySelector('img.art')?.naturalWidth === 1080`), `now: its picture, from the original: ${large.length}`);
    check(await page.run('gone') === 0, 'now: and there was one all the time');
    const [at, left] = await page.run(`[...document.querySelectorAll('.times span')].map(s => s.textContent)`);
    check(/^1:1(7:59|8:0[0-4])$/.test(at), `now: where it is: ${at}`);
    check(await page.until(`document.querySelector('.times span').textContent !== '${at}'`, 2500), 'now: the time goes on by itself');
    check(/^48 min · ends at \d?\d:\d\d$/.test(left), `now: what is left: ${left}`);
    check(await page.text('.story .say') === 'Your TV is getting Dolby Vision, as it is in the film.', `now: what the TV gets: ${await page.text('.story .say')}`);
    await page.shot(join(pictures, '390-now.png'));
    await does(far, 'now: pause', [['pauseto', 1]], () => page.tap(button('Pause')));
    await does(far, 'now: back and forward', [['seekby', -10], ['seekby', 10]], async () => {
      await page.tap(button('Back 10 seconds'));
      await sleep(80);
      await page.tap(button('Forward 10 seconds'));
    });
    await does(far, 'now: chapters', [['chapter', -1], ['chapter', 1]], async () => {
      await page.tap(button('Previous chapter'));
      await sleep(80);
      await page.tap(button('Next chapter'));
    });
    await does(far, 'now: a finger on the time', o => o.length === 1 && o[0][0] === 'seekto' && Math.abs(o[0][1] - 1887) < 40, async () => {
      const from = await page.at('.track', 0.62), to = await page.at('.track', 0.25);
      await page.drag([from], [to]);
    });
    check(/^3[01]:/.test(await page.text('.times span')), `now: it is there at once: ${await page.text('.times span')}`);
    await does(far, 'now: the volume', o => o.length > 0 && o.every(q => q[0] === 'volumeto') && Math.abs(o.at(-1)[1] - 30) < 4, async () => {
      const from = await page.at('#volume', 0.6), to = await page.at('#volume', 0.3);
      await page.drag([from], [to]);
    });
    far.tell('vol', 1, {form: 'level', muted: false, level: await page.run(`+document.querySelector('#volume').value`)}); // (it is there: it is not asked for any more)
    await sleep(300);
    // the stop: by its name, away from the pause; and where it is beside the pause, with two touches
    const between = await page.run(`(() => { const r = b => b.getBoundingClientRect(); return r([...document.querySelectorAll('.now button')].find(b => b.textContent === 'Stop')).top - r(document.querySelector('.trans .big')).bottom; })()`);
    check(between >= 12, `now: the stop is not against the pause: ${between}`);
    await does(far, 'now: stop', [['stop']], () => press(page, 'Stop'));
    await page.tap('[data-tab=library]');
    check(await page.until(`document.querySelector('.mini')?.checkVisibility() && document.querySelector('main.library h1')`), 'now: what plays, under the other sections');
    await does(far, 'now: one touch beside the pause stops nothing', [], () => page.tap('.mini .halt'));
    check(await page.run(`document.querySelector('.mini .halt').innerText.trim()`) === 'Stop', 'now: it says what it is');
    await does(far, 'now: another one does', [['stop']], () => page.tap('.mini .halt'));
    await page.tap('.mini .halt');
    check(await page.until(`!document.querySelector('.mini .halt.sure')`, 6000), 'now: nor does it wait for ever for the second');
    await does(far, 'now: the pause, there too', [['pauseto', 1]], () => page.tap('.mini [aria-label=Pause]'));
    await page.tap('[data-tab=now]');
    await page.until(`document.querySelector('.hero h1')`);
    // what it is told changes what it shows
    far.tell('out', 1, {...OUT, signal: 'pq'});
    check(await page.until(`document.querySelector('.story .say').textContent === 'This film is in Dolby Vision, and your TV is getting HDR10.'`),
      'now: what the TV gets when it is something else');
    await press(page, 'Show the figures');
    check((await page.text('#facts'))?.includes('3840 × 2160, 23.976 Hz'), 'now: the figures');
    const figures = await page.run(`import('/text.js').then(async m => { await m.choose('es_es');
      const own = ['3840x2160 @ 23.976 Hz', '1920x1080 @ 60.000 Hz', '3840x2160 @ 119.880 Hz'].map(m.mode).join('; ');
      await m.choose('en_gb'); return own; })`);
    check(figures === '3840 × 2160, 23,976 Hz; 1920 × 1080, 60 Hz; 3840 × 2160, 119,88 Hz', `now: the figures of a language: ${figures}`);
    // which one of the list a browser gets, by what it asks for; and what each one is for the reading of screens and for the figures
    const asks = {'en-US': 'en_gb', 'es': 'es_es', 'es-GQ': 'es_es', 'es-AR': 'es_ar', 'es-CO': 'es_mx', 'fr-BE': 'fr_fr', 'fr-CA': 'fr_ca', 'pt': 'pt_br', 'pt-PT': 'pt_pt', 'pt-MZ': 'pt_pt',
      'zh': 'zh_cn', 'zh-Hans-CN': 'zh_cn', 'zh-SG': 'zh_cn', 'zh-Hant': 'zh_tw', 'zh-Hant-HK': 'zh_tw', 'zh-TW': 'zh_tw', 'sr': 'sr_rs', 'sr-RS': 'sr_rs', 'sr-Cyrl-RS': 'sr_rs', 'sr-Latn-RS': 'sr_rs@latin',
      'fa': 'fa_ir', 'fa-AF': 'fa_af', 'nn-NO': 'nb_no', 'iw': 'he_il', 'ar-EG': 'ar_sa', 'eo': 'eo', 'mi-NZ': 'mi', 'xx-YY': 'en_gb'};
    const [gets, named] = await page.run(`import('/text.js').then(async m => { const all = m.languages(), said = {};
      for (const code of ['sr_rs@latin', 'ar_sa', 'fa_ir', 'eo', 'my_mm', 'en_gb']) {
        await m.choose(code);
        said[code] = [document.documentElement.lang, document.documentElement.dir, m.mode('1920x1080 @ 60.000 Hz')].join(' ');
      }
      return [${JSON.stringify(Object.keys(asks))}.map(w => m.best([w], all).code), said]; })`);
    Object.entries(asks).forEach(([w, code], i) => check(gets[i] === code, `now: who asks for ${w} gets ${gets[i]}`));
    check(same(named, {'sr_rs@latin': 'sr-Latn-RS ltr 1920 × 1080, 60 Hz', 'ar_sa': 'ar-SA rtl 1920 × 1080, 60 Hz', 'fa_ir': 'fa-IR rtl 1920 × 1080, 60 Hz', 'eo': 'eo ltr 1920 × 1080, 60 Hz',
      'my_mm': 'my-MM ltr 1920 × 1080, 60 Hz', 'en_gb': 'en-GB ltr 1920 × 1080, 60 Hz'}), `now: a language, its side and its figures: ${JSON.stringify(named)}`);
    far.tell('vol', 1, {form: 'theirs', muted: false});
    check(await page.until(`document.querySelector('.volume .small:not([hidden])')?.textContent.startsWith('The sound leaves untouched')`) &&
      await page.run(`document.querySelector('#volume').offsetParent === null`), 'now: a volume that is not the player\'s');
    far.tell('now', 1, {...FILM, s: 'pause', speed: 0, t: 60000});
    check(await page.until(`document.querySelector('.times span').textContent === '1:00' && document.querySelector('${button('Play')}')`), 'now: paused');
    await sleep(1200);
    check(await page.text('.times span') === '1:00', 'now: paused, the time stands still');
    idle(far);
    check(await page.until(`document.querySelector('.hero h1').textContent === 'Nothing is playing'`), 'now: nothing');
    check(await page.run(`![...document.querySelectorAll('button')].some(b => b.textContent === 'Stop' && b.checkVisibility())`), 'now: nor what to stop');
    await sleep(100);
    await page.shot(join(pictures, '390-now-nothing.png'));
    return [page];
  },

  async remote(far, browser) {
    const page = await enters(far, await browser.page());
    idle(far);
    check(await page.until(`document.querySelector('.focus b')?.textContent === 'Films'`), 'remote: what is chosen on the TV');
    check(await page.text('.focus small') === 'On the TV: Home', 'remote: and where');
    const keys = `[...document.querySelectorAll('.keys button')].filter(b => b.checkVisibility()).map(b => b.textContent + (b.disabled ? ' (off)' : '')).join()`;
    check(await page.run(keys) === 'Back,Home,Options,Info,Keyboard,In the dark', `remote: with nothing on, no key that does nothing: ${await page.run(keys)}`);
    await page.shot(join(pictures, '390-remote.png'));
    await does(far, 'remote: the keys of the disc', [['up'], ['right'], ['down'], ['left'], ['ok']], async () => {
      for (const what of ['.hub .u', '.hub .r', '.hub .d', '.hub .l', '.hub .o']) {
        await page.tap(what);
        await sleep(60);
      }
    });
    await does(far, 'remote: the keys', [['back'], ['home'], ['options'], ['info'], ['mute']], async () => {
      for (const what of ['Back', 'Home', 'Options', 'Info']) {
        await press(page, what);
        await sleep(60);
      }
      await page.tap(button('Mute'));
    });
    // what was pressed lights up on its side; the light of the eclipse is of the mark, and does not move
    const light = `(() => { const d = document.querySelector('.disc'); return [d.dataset.went, getComputedStyle(d.querySelector('.sun')).transform, getComputedStyle(d.querySelector('.r svg')).transform]; })()`;
    await page.run(`(() => { const d = document.querySelector('.disc'); window.lit = []; new MutationObserver(() => lit.push(${light})).observe(d, {attributes: true, attributeFilter: ['data-went']}); })()`);
    const still = (await page.run(light))[1];
    await does(far, 'remote: to the right', [['right']], () => page.tap('.hub .r'));
    const lit = await page.run('lit');
    check(lit.length >= 2 && lit[0][0] === 'right' && !lit.at(-1)[0], `remote: the arrow that was pressed lights up, a moment: ${JSON.stringify(lit)}`);
    check(lit.every(l => l[1] === still), `remote: and nothing else moves: ${JSON.stringify(lit)}`);
    const middle = await page.at('.disc');
    await does(far, 'remote: a finger over the disc', [['right'], ['right']], () =>
      page.drag([middle], [[middle[0] + 90, middle[1] + 6]], {ms: 25}));
    await does(far, 'remote: held', o => o.length >= 3 && o.length <= 12 && o.every(q => q[0] === 'down'), async () => {
      const at = await page.at('.hub .d', 0.5, 0.7);
      await page.touch('touchStart', [at]);
      await sleep(1000);
      await page.touch('touchEnd', []);
    });
    await does(far, 'remote: louder and softer', [['volumeby', 2], ['volumeby', -2]], async () => {
      await page.tap('.volk.b');
      await sleep(80);
      await page.tap('.volk.a');
    });
    await does(far, 'remote: the ring turns the volume', o => o.length > 1 && o.every(q => q[0] === 'volumeto') && o.at(-1)[1] > 60 && o.at(-1)[1] < 80,
      async () => {
        // from 40 (where it begins) a third of the way more round the ring
        const points = [], [x, y] = middle, r = await page.run(`document.querySelector('.disc').offsetWidth * 150 / 320`);
        for (let v = 0.4; v <= 0.7; v += 0.02) {
          const a = (160 + 220 * v) * Math.PI / 180;
          points.push([x + r * Math.cos(a), y + r * Math.sin(a)]);
        }
        await page.touch('touchStart', [points[0]]);
        for (const p of points) {
          await page.touch('touchMove', [p]);
          await sleep(20);
        }
        await page.touch('touchEnd', []);
      });
    far.tell('vol', 1, {form: 'level', muted: false, level: await page.run(`import('/act.js').then(m => m.volumeGoal())`)});
    await sleep(300);
    await does(far, 'remote: under the arc there is nothing to turn', [], async () => {
      const r = await page.run(`document.querySelector('.disc').offsetWidth * 150 / 320`), a = 67 * Math.PI / 180;
      await page.touch('touchStart', [[middle[0] + r * Math.cos(a), middle[1] + r * Math.sin(a)]]);
      await page.touch('touchEnd', []);
    });
    // with something on: the pause and the stop, one at each end
    film(far);
    check(await page.until(`${keys} === 'Back,Home,Options,Info,Pause,Keyboard,In the dark,Stop'`), `remote: with a film: ${await page.run(keys)}`);
    await does(far, 'remote: pause and stop', [['pauseto', 1], ['stop']], async () => {
      await press(page, 'Pause');
      await sleep(60);
      await press(page, 'Stop');
    });
    idle(far);
    // (a window that says of what is chosen no more than its own name)
    far.tell('focus', 2, {...HOME, text: 'Home'});
    check(await page.until(`document.querySelector('.focus b').textContent === 'Home'`) && await page.text('.focus small') === 'On the TV', `remote: nothing is said twice: ${await page.text('.focus small')}`);
    // a window of the settings: it says why, and the way out works
    far.tell('focus', 2, {window: 'Settings', text: 'System', full: false, needs: 4, question: false});
    far.kodi('front 10004');
    check(await page.until(`document.querySelector('.focus b').textContent.startsWith('It needs a phone that may administer')`), 'remote: in the settings');
    await does(far, 'remote: in the settings', [['down']], () => page.tap('.hub .d'));
    check(await page.until(`document.querySelector('#say.on')?.textContent.startsWith('The settings need')`), 'remote: why it does nothing there');
    await page.shot(join(pictures, '390-remote-settings.png'));
    far.tell('vol', 1, {form: 'theirs', muted: false});
    check(await page.until(`document.querySelector('.disc .vols').textContent === 'Volume: on the TV or the sound bar'`) &&
      await page.run(`![...document.querySelectorAll('.volk, .disc .knob, .disc .arc')].some(e => e.checkVisibility())`), 'remote: a volume that is not the player\'s: nothing that would not turn it');
    far.tell('focus', 2, {window: 'Hades', text: '', full: false, needs: 2, question: true});
    check(await page.until(`document.querySelector('.focus b').textContent === 'Only the remote of the TV can answer this'`), 'remote: the question of the TV');
    return [page];
  },

  async write(far, browser) {
    const page = await enters(far, await browser.page());
    idle(far);
    far.kodi('front 10000,10103 keyboard');
    far.tell('ask', 2, {id: 7, kind: 'text', head: 'Search', text: 'fi'});
    check(await page.until(`document.activeElement?.matches('.sheet input') && document.activeElement.value === 'fi'`), 'write: it opens by itself, ready');
    await does(far, 'write: each letter', o => o.length >= 1 && o.every(q => q[0] === 'text') && o.at(-1)[1] === 'first ñ', async () => {
      for (const c of ['r', 's', 't', ' ', 'ñ']) {
        await page.type(c);
        await sleep(70);
      }
    });
    await page.shot(join(pictures, '390-write.png'));
    far.tell('ask', 2, {id: 7, kind: 'text', head: 'Search', text: 'from the TV'});
    check(await page.until(`document.querySelector('.sheet input').value === 'from the TV'`, 3000) ||
      await page.run(`document.querySelector('.sheet input').value === 'first ñ'`), 'write: who writes on the TV');
    await does(far, 'write: done', o => o.at(-1)?.[0] === 'textdone' && o.at(-1)[1].length > 0, () => press(page, 'Done'));
    check(await page.until(`!document.querySelector('.sheet')`), 'write: it goes when it is done');
    far.tell('ask', 2, {id: 8, kind: 'password', head: 'Password', text: ''});
    check(await page.until(`document.querySelector('.sheet input')?.type === 'password'`), 'write: a password is not shown');
    await page.tap('.sheet [role=switch]');
    check(await page.run(`document.querySelector('.sheet input').type`) === 'text', 'write: unless one asks to see it');
    await page.tap(button('Close'));
    check(await page.until(`!document.querySelector('.sheet')`), 'write: closed here');
    await sleep(700);
    check(await page.run(`!document.querySelector('.sheet')`), 'write: closed here, it does not come back');
    await press(page, 'Keyboard');
    check(await page.until(`document.querySelector('.sheet input')`), 'write: until one asks for it');
    far.tell('ask', 2, null);
    check(await page.until(`!document.querySelector('.sheet')`), 'write: and it goes when the TV asks for nothing');
    await sleep(100);
    await press(page, 'Keyboard');
    check(await page.until(`document.querySelector('#say.on')?.textContent.startsWith('The TV is not asking')`), 'write: nothing to write');
    return [page];
  },

  async dark(far, browser) {
    const page = await enters(far, await browser.page());
    film(far);
    await sleep(200);
    await press(page, 'In the dark');
    check(await page.until(`document.querySelector('.dark')`), 'dark: it opens');
    await page.shot(join(pictures, '390-dark.png'));
    const x = 195, y = 420;
    await does(far, 'dark: a tap', [['ok']], async () => {
      await page.touch('touchStart', [[x, y]]);
      await page.touch('touchEnd', []);
    });
    await does(far, 'dark: a swipe', [['down']], () => page.drag([[x, y]], [[x + 4, y + 60]]));
    await does(far, 'dark: a long one', [['left'], ['left'], ['left']], () => page.drag([[x + 100, y]], [[x - 80, y]], {ms: 30}));
    await does(far, 'dark: two fingers', o => o.length > 0 && o.every(q => q[0] === 'volumeby' && q[1] > 0) && o.reduce((n, q) => n + q[1], 0) === 6,
      () => page.drag([[x - 40, y], [x + 40, y]], [[x - 40, y - 90], [x + 40, y - 90]], {ms: 30}));
    check(/^Volume \d+$/.test(await page.text('.dark .big')), `dark: it says the volume: ${await page.text('.dark .big')}`);
    await does(far, 'dark: a tap of two', [['pauseto', 1]], async () => {
      await page.touch('touchStart', [[x - 40, y], [x + 40, y]]);
      await sleep(40);
      await page.touch('touchEnd', []);
    });
    await does(far, 'dark: held', [['options']], async () => {
      await page.touch('touchStart', [[x, y]]);
      await sleep(900);
      await page.touch('touchEnd', []);
    });
    far.tell('focus', 2, HOME);
    check(await page.until(`document.querySelector('.dark .big').textContent === 'Films'`), 'dark: what is chosen now');
    // the TV asks for a text: it is written, and it is dark again
    far.kodi('front 10000,10103 keyboard');
    far.tell('ask', 2, {id: 3, kind: 'text', head: 'Search', text: ''});
    check(await page.until(`document.querySelector('.sheet input') && !document.querySelector('.dark')`), 'dark: the TV asks for a text');
    far.tell('ask', 2, null);
    check(await page.until(`document.querySelector('.dark') && !document.querySelector('.sheet')`), 'dark: and it is dark again after');
    await sleep(300);
    await press(page, 'Leave the dark');
    check(await page.until(`!document.querySelector('.dark') && !document.getElementById('app').inert`), 'dark: out');
    return [page];
  },

  /** Left for another page, and back: a browser keeps what was there, and gives it as it was */
  async back(far, browser) {
    const first = far.next, page = await enters(far, await browser.page()), keeps = () => [...far.open.keys()].filter(n => n > first).length;
    film(far);
    check(await page.until(`document.querySelector('.focus b')?.textContent === 'First light'`), 'back: it is there');
    await page.run('window.same = true');
    await page.go('about:blank');
    // (what brought its files is let go by the TV after four seconds; the one of its orders, after thirty)
    await sleep(7000);
    check(keeps() <= 1, `back: a page that was left keeps ${keeps()} open`);
    await page.run('history.back()');
    check(await page.until(`window.same && document.querySelector('.focus b')`), 'back: it is the page that was there');
    await sleep(300);
    far.tell('now', 1, {...FILM, title: 'Second light'});
    check(await page.until(`document.querySelector('.focus b')?.textContent === 'Second light'`, 3000), 'back: it hears what is new');
    await does(far, 'back: and works', [['up']], () => page.tap('.hub .u'));
    return [page];
  },

  async lost(far, browser) {
    const page = await enters(far, await browser.page());
    film(far);
    await sleep(200);
    far.say('porter off');
    check(await page.until(`document.querySelector('.lost:not([hidden])')?.textContent.startsWith('Looking for Hades')`, 6000), 'lost: it says so');
    await page.shot(join(pictures, '390-lost.png'));
    const before = await page.run(`document.querySelector('.focus b').textContent`);
    check(before === 'First light', 'lost: what there was is still there');
    far.say('porter on');
    check(await page.until(`document.querySelector('.lost[hidden]')`, 9000), 'lost: it comes back by itself');
    await does(far, 'lost: and works', [['up']], () => page.tap('.hub .u'));
    // the same phone in another window: the oldest of three gives way
    const two = await browser.page({context: page.context}), three = await browser.page({context: page.context});
    await two.go(URL_);
    check(await phase(two, 'in'), 'lost: a second window');
    await three.go(URL_);
    check(await phase(three, 'in'), 'lost: a third window');
    check(await phase(page, 'other'), 'lost: the first one gives way');
    // taken off the list on the TV
    far.kodi(`remove ${await id(far)}`);
    check(await phase(three, 'removed') && await phase(two, 'removed'), 'lost: taken off the list');
    check(await three.run('localStorage.getItem("hades-web")') === null, 'lost: and nothing is kept');
    await three.shot(join(pictures, 'removed.png'));
    return [page, two, three];
  },

  async leaves(far, browser) {
    const page = await enters(far, await browser.page());
    idle(far);
    await sleep(100);
    await page.tap('.head button');
    await page.shot(join(pictures, '390-about.png'));
    // (the list is longer than the screen)
    const pick = async name => {
      await page.run(`[...document.querySelectorAll('.sheet .row')].find(b => b.textContent === '${name}')?.scrollIntoView({block: 'center'})`);
      await press(page, name);
    };
    await press(page, 'LanguageEnglish');
    await pick('Español (España)');
    check(await page.until(`document.documentElement.lang === 'es-ES' && document.querySelector('.tabs [data-tab=remote]').textContent === 'Mando'`),
      'leaves: another language at once');
    await page.tap('.head button');
    await press(page, 'IdiomaEspañol (España)');
    await page.shot(join(pictures, '390-languages.png'));
    await pick('English');
    check(await page.until(`document.documentElement.lang === 'en-GB' && document.querySelector('.tabs [data-tab=remote]').textContent === 'Remote'`),
      'leaves: and back');
    await page.tap('.head button');
    await press(page, 'Take this phone off the TV');
    check(await page.run(`!!document.querySelector('.sheet')`), 'leaves: it asks first');
    await press(page, 'Press again to take it off');
    check(await phase(page, 'left'), 'leaves: out');
    far.kodi('phones');
    check(!(await far.expect('phones ')).includes('|phone '), 'leaves: it is not on the list of the TV');
    check(await page.run('localStorage.getItem("hades-web")') === null, 'leaves: nothing is kept');
    return [page];
  },

  async guest(far, browser) {
    const page = await enters(far, await browser.page(), 1);
    film(far);
    check(await page.until(`document.querySelector('main.now .hero h1')?.textContent === 'First light'`), 'guest: what plays');
    check(await page.run(`[...document.querySelectorAll('.tabs [data-tab]')].map(b => b.dataset.tab).join() === 'now,library' && !document.querySelector('${button('Back 10 seconds')}')`), `guest: only what a guest may: ${await page.run(`[...document.querySelectorAll('.tabs [data-tab]')].map(b => b.dataset.tab).join()`)}`);
    // (the hour comes a moment after the page: nothing is said by halves until then)
    await page.until(`document.querySelector('.note span')?.textContent.includes('ends')`);
    check(/^You can pause, change the volume and propose a film\. This permission ends tomorrow at \d?\d:\d\d\.$/.test(await page.text('.note span')),
      `guest: until when: ${await page.text('.note span')}`);
    await page.shot(join(pictures, '390-guest.png'));
    await does(far, 'guest: pause', [['pauseto', 1]], () => page.tap(button('Pause')));
    await does(far, 'guest: the time does not move', [], async () => page.drag([await page.at('.track', 0.6)], [await page.at('.track', 0.2)]));
    check(await page.run(`document.querySelector('.track').getAttribute('aria-disabled')`) === 'true' && /^1:1[78]:/.test(await page.text('.times span')),
      'guest: nor does it look as if it did');
    await page.tap('[data-tab=library]');
    check(await page.until(`document.querySelector('.mini')?.checkVisibility() && document.querySelector('main.library h1')`) &&
      await page.run(`![...document.querySelectorAll('button')].some(b => /Stop/.test(b.ariaLabel + b.textContent))`), 'guest: nor stops the film');
    await page.tap('[data-tab=now]');
    // more permission, from the TV: the page has more at once
    far.kodi(`level ${await id(far)} 2`);
    check(await page.until(`document.querySelector('[data-tab=remote]')`), 'guest: more permission shows at once');
    return [page];
  },

  async keyboard(far, browser) {
    const page = await enters(far, await browser.page({width: 1440, height: 900, touch: false, scale: 1}));
    film(far);
    await sleep(200);
    await page.shot(join(pictures, '1440-remote.png'));
    const type = async (...keys) => {
      for (const k of keys) {
        await page.key(k);
        await sleep(60);
      }
    };
    await does(far, 'keyboard: the arrows, in the remote', [['up'], ['down'], ['left'], ['right'], ['ok'], ['back']], () =>
      type('ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'Enter', 'Backspace'));
    await does(far, 'keyboard: the rest', [['home'], ['options'], ['info'], ['pauseto', 1], ['pauseto', 0], ['seekby', -10], ['seekby', 10], ['volumeby', 2],
      ['volumeby', -2], ['mute']], () => type('h', 'c', 'i', 'k', ' ', 'j', 'l', '+', '-', 'm'), 500);
    await does(far, 'keyboard: a mouse over the disc', [['right']], () => page.click('.hub .o', 48));
    await page.click('.rail [data-tab=now]');
    check(await page.until(`document.querySelector('main.now')`), 'keyboard: the other section');
    check(await page.run(`!!document.querySelector('.dock .disc')`), 'keyboard: the remote stays beside it');
    await sleep(200);
    await page.shot(join(pictures, '1440-now.png'));
    // (each word in one piece: a word of a title is not cut in two, at the size of a computer and at that of a phone)
    const pieces = `(() => {
      const text = document.querySelector('.hero h1').firstChild, one = document.createRange();
      return [...text.data.matchAll(/\\S+/g)].map(m => (one.setStart(text, m.index), one.setEnd(text, m.index + m[0].length), new Set([...one.getClientRects()].map(r => r.top)).size));
    })()`;
    for (const [title, width, height] of [['Interstellar', 1440, 900], ['The Constellations', 1440, 900], ['Transformers', 1024, 768], ['Interstellar', 360, 640]]) {
      await page.size(width, height, false);
      far.tell('now', 1, {...FILM, title});
      check(await page.until(`document.querySelector('.hero h1')?.textContent === ${JSON.stringify(title)}`), `keyboard: another film: ${title}`);
      await sleep(150);
      const cut = await page.run(pieces);
      check(cut.length > 0 && cut.every(n => n === 1), `keyboard: a word of the title is in one piece: ${title}, ${width}: ${cut}`);
    }
    far.tell('now', 1, FILM);
    await page.size(1440, 900, false);
    await sleep(150);
    await does(far, 'keyboard: the arrows are of the page there', [], () => type('ArrowDown'));
    await type('?');
    check(await page.until(`document.querySelector('.sheet .keysl')`), 'keyboard: the list of the keys');
    await page.shot(join(pictures, '1440-about.png'));
    await does(far, 'keyboard: nothing goes through a panel', [], () => type('k', 'h'));
    await type('Escape');
    check(await page.until(`!document.querySelector('.sheet')`), 'keyboard: Escape closes it');
    return [page];
  },

  /** A section only for a wide screen, in a file of its own: a phone neither has it nor downloads it */
  async wide(far, browser) {
    const list = readFileSync(join(tree, 'sections.js'), 'utf8').replace('\n];',
      `\n  {id: 'bench', name: 'tv', icon: 'screen', level: 2, wide: true, load: () => import('./bench.js')},\n];`);
    far.say('porter off');
    far.file('page/sections.js', list);
    far.file('page/bench.js', `import {el} from './dom.js';\nexport default () => ({node: el('div', {class: 'bench', text: 'a wide one'}), update() {}});\n`);
    far.say('porter on');
    await sleep(300);
    const phone = await enters(far, await browser.page());
    check(await phone.run(`!document.querySelector('[data-tab=bench]')`) && !phone.files.some(f => f.includes('bench')), 'wide: a phone does not get it');
    const desk = await enters(far, await browser.page({width: 1440, height: 900, touch: false, scale: 1}));
    check(!desk.files.some(f => f.includes('bench')), 'wide: nor a computer, before it is opened');
    film(far);
    await desk.run(`localStorage.setItem('hades-web-section', 'now')`);
    await desk.go(URL_);
    // (in one as soon as in the other: the next news would put it there too, but a film that is paused brings none)
    check(await desk.run(`new Promise(done => {
      const look = () => {
        const one = document.querySelector('.hero .art:not([hidden])'), other = document.querySelector('.dock .focus img');
        one || other ? done(!!one && !!other) : requestAnimationFrame(look);
      };
      setTimeout(() => done(false), 5000);
      look();
    })`), 'wide: the picture of what plays, in both places at once');
    await desk.click('[data-tab=bench]');
    check(await desk.until(`document.querySelector('.bench')?.textContent === 'a wide one'`), 'wide: opened');
    await desk.size(820, 1180, false);
    check(await desk.until(`!document.querySelector('.bench') && document.querySelector('main.now, main.remote')`), 'wide: made narrow, another takes its place');
    return [phone, desk];
  },

  /** The disc at every size, with the volume at its ends and with those that have no level: nothing touches, and a finger fits */
  async disc(far, browser) {
    const page = await enters(far, await browser.page());
    film(far);
    await page.until(`document.querySelector('.disc')`);
    for (const [width, height] of [[320, 568], [360, 560], [360, 640], [412, 710], [412, 915], [430, 932], [568, 320], [640, 360], [915, 412], [820, 1180], [1024, 600], [1440, 900]]) {
      await page.size(width, height, width < 1200, 1);
      for (const vol of [{form: 'level', level: 0}, {form: 'level', level: 100}, {form: 'steps'}, {form: 'theirs'}]) {
        far.tell('vol', 1, {muted: false, ...vol});
        await page.until(`document.querySelector('.disc').dataset.form === '${vol.form}' && ('${vol.level ?? ''}' === '' || document.querySelector('.volk.c').textContent === '${vol.level}')`);
        await sleep(200);
        const bad = await page.run(`(() => {
          const bad = [], R = e => e.getBoundingClientRect(), disc = document.querySelector('.disc'), all = s => [...disc.querySelectorAll(s)].filter(e => e.checkVisibility() && R(e).width > 1);
          const least = (what, is, wanted) => is >= wanted || bad.push(what + ' ' + Math.round(is * 10) / 10 + ', not ' + wanted);
          // (a round button, or a long one with round ends: the line in its middle, and how far it reaches from it)
          const round = e => { const r = R(e), q = Math.min(r.width, r.height) / 2; return [[r.left + q, r.top + q], [r.right - q, r.bottom - q], q]; };
          const far = ([x, y], [[a, b], [c, d], q]) => { const t = Math.max(0, Math.min(1, ((x - a) * (c - a) + (y - b) * (d - b)) / ((c - a) ** 2 + (d - b) ** 2 || 1))); return Math.hypot(x - a - t * (c - a), y - b - t * (d - b)) - q; };
          const [hub, , r] = round(disc.querySelector('.hub')), keys = all('.volk'), shapes = keys.map(round), arc = disc.querySelector('.arc'), knob = disc.querySelector('.halo');
          all('button').forEach(b => least('for a finger: ' + (b.ariaLabel || b.textContent), Math.min(R(b).width, R(b).height), 44));
          shapes.forEach((s, i) => { least('from the eclipse to ' + keys[i].ariaLabel, far(hub, s) - r, 10); shapes.slice(i + 1).forEach(o => least('between two', Math.min(far(s[0], o), far(s[1], o)) - s[2], 8)); });
          if (!!arc !== ${vol.form === 'level'}) bad.push('an arc where there is no level, or none where there is one');
          if (arc) {
            const m = arc.getScreenCTM(), long = arc.getTotalLength(), points = Array.from({length: 61}, (_, i) => { const p = arc.getPointAtLength(long * i / 60).matrixTransform(m); return [p.x, p.y]; });
            const [middle, , half] = round(knob);
            least('from the eclipse to the arc', Math.min(...points.map(p => far(p, [hub, hub, r]))) - 2.5 * R(disc).width / 320, 30);
            shapes.forEach((s, i) => { least('from the arc to ' + keys[i].ariaLabel, Math.min(...points.map(p => far(p, s))), 16); least('from what is on the arc to ' + keys[i].ariaLabel, far(middle, s) - half, 8); });
          }
          const around = [document.querySelector('.focus'), document.querySelector('.keys')].map(R), mine = [disc.querySelector('.hub'), ...arc ? [arc, knob] : [], ...all('.volk, .vols')].map(R);
          for (const a of around) for (const b of mine) if (a.left < b.right && b.left < a.right) least('from the disc to what is over it or under it', Math.max(a.top - b.bottom, b.top - a.bottom), 6);
          if (document.documentElement.scrollHeight > innerHeight) bad.push('it does not fit: ' + (document.documentElement.scrollHeight - innerHeight));
          return [...new Set(bad)]; })()`);
        check(bad.length === 0, `disc: ${width} x ${height}, ${vol.form} ${vol.level ?? ''}: ${bad.join('; ')}`);
      }
    }
    return [page];
  },

  /** Every page at every size, in every language and in one that is written the other way with long words: all of it fits */
  async sizes(far, browser) {
    await longer(far);
    film(far);
    const page = await enters(far, await browser.page()), long = 'The Extraordinarily Long Voyage of the Lighthouse Keeper and Her Three Unforgettable Dogs';
    for (const [width, height, touch] of [[360, 640, true], [390, 844, true], [844, 390, true], [820, 1180, true], [1440, 900, false]]) {
      await page.size(width, height, touch, touch ? 2 : 1);
      for (const code of CODES)
        for (const [name, tab, more] of [['now', 'now'], ['remote', 'remote'], ['long', 'now', {...FILM, title: long, more: 'A film with a long line under its title, 2025'}]]) {
          if (name === 'long' && code !== 'en_gb' && code !== 'qa_zz')
            continue;
          await page.run(`localStorage.setItem('hades-web-language', '${code}'), localStorage.setItem('hades-web-section', '${tab}')`);
          far.tell('now', 1, more || FILM);
          await page.go(URL_);
          const what = `sizes: ${width} x ${height}, ${code}, ${name}`;
          if (!check(await phase(page, 'in') && await page.until(`document.querySelector('main.${tab}') && document.fonts.status === 'loaded'`), `${what}: it opens`))
            continue;
          await sleep(250);
          check(tab === 'remote' || await page.until(`document.querySelector('.hero .art:not([hidden])')?.complete`), `${what}: its picture`);
          check(await page.run(`document.documentElement.dir`) === (code === 'qa_zz' || INDEX.find(l => l.code === code).rtl ? 'rtl' : 'ltr'), `${what}: its side`);
          const out = await page.run(LAYOUT);
          check(out.length === 0, `${what}: ${out.join('; ')}`);
          if (['en_gb', 'qa_zz', 'es_es'].includes(code))
            await page.shot(join(pictures, `${width}-${name}-${code}.png`));
        }
    }
    return [page];
  },
};

Object.assign(SCENARIOS, more.SCENARIOS);

// ------------------------------------------------------------------------------- the other direction
/** name: [scenario, file, text, in its place, a check that must fail] */
const MUTANTS = {
  'code-stays': ['in', 'enter.js', `history.replaceState(null, '', location.pathname);`, '', /the code is not left/],
  'kept-after-no': ['in', 'link.js', `trying = instead = ready = null;`, `trying = instead = ready = null;\n  keep({own: random(32), kodi: random(32)});`,
    /after a no nothing is kept/],
  'other-number': ['in', 'channel.js', 'commitment', 'Commitment', /./],
  'still-kept': ['lost', 'link.js', `if (bye === 'removed' || bye === 'ended' || bye === 'left')\n      keep(null);`, '', /and nothing is kept/],
  'no-return': ['lost', 'link.js', `await pause(WAITS[tries]);`, `return;`, /it comes back by itself/],
  'no-clock': ['now', 'link.js', 'Date.now() - skew;', '0 * skew;', /the time goes on by itself/],
  'one-bar': ['now', 'now.js', `state.marks?.length > 1 ? state.marks.map`, `false ? state.marks.map`, /a piece of the bar for each chapter/],
  'title-cut': ['keyboard', 'dom.js', `Math.max(.6, .98 / wide)`, `1`, /a word of the title is in one piece/],
  'swipe-taps': ['keyboard', 'remote.js', `if (performance.now() - swiped < 350)`, `if (false)`, /a mouse over the disc/],
  'dark-taps': ['dark', 'dark.js', `} else if (!n && !held && q.type === 'pointerup')`, `} else if (q.type === 'pointerup')`, /dark: a swipe|dark: held/],
  'password-shown': ['write', 'write.js', `type: hidden ? 'password' : 'text'`, `type: 'text'`, /a password is not shown/],
  'guest-moves': ['guest', 'now.js', `const may = () => level() >= 2 && state.now?.seek;`, `const may = () => state.now?.seek;`, /nor does it look as if it did/],
  'cover-gone-meanwhile': ['now', 'link.js', `url: better ? old.url : null`, `url: null`, /and there was one all the time/],
  'through-panel': ['keyboard', 'remote.js', `level() >= least && !covered()`, `level() >= least`, /nothing goes through a panel/],
  'wide-everywhere': ['wide', 'page.js', `(!s.wide || wide.matches)`, `true`, /a phone does not get it/],
  'one-picture': ['wide', 'link.js', `mine.tell.forEach(tell => tell());`, `[...mine.tell].slice(0, 1).forEach(tell => tell());`, /in both places at once/],
  'inline-style': ['now', 'dom.js', `const node = document.createElement(tag);`, `const node = document.createElement(tag);\n  node.setAttribute('style', 'top:0');`, /errors: /],
  'eclipse-wide': ['disc', 'page.css', `.hub{position:absolute;inset:19.7%`, `.hub{position:absolute;inset:15%`, /from the eclipse to the arc/],
  'arc-long': ['disc', 'remote.js', `FROM = 160, TURN = 220`, `FROM = 135, TURN = 270`, /on the arc to Volume/],
  'sound-over': ['disc', 'page.css', `.volk.c{left:50%;bottom:-12px`, `.volk.c{left:50%;bottom:4px`, /from the eclipse to Mute/],
  'arrow-unlit': ['remote', 'remote.js', `node.dataset.went = op;`, ``, /lights up, a moment/],
  'mark-moves': ['remote', 'page.css', `[data-went]{--x:0;--y:0}`, `[data-went]{--x:0;--y:0}[data-went] .sun{transform:none}`, /nothing else moves/],
  'keys-off': ['remote', 'remote.js', `hide(stop, !on);`, `stop.disabled = !on;`, /no key that does nothing/],
  'twice-said': ['remote', 'remote.js', `return text && text !== window ?`, `return text ?`, /nothing is said twice/],
  'under-the-arc': ['remote', 'remote.js', ` || before > TURN + 12 && before < 348`, ``, /nothing to turn/],
  'stop-at-once': ['now', 'page.js', `if (halt.classList.toggle('sure'))`, `if (false)`, /beside the pause stops nothing/],
  'guest-stops': ['guest', 'page.js', `const halt = level() >= 2 && button(`, `const halt = button(`, /guest: nor stops/],
  'not-round': ['sizes', 'page.css', `.trans button{flex:none;width:clamp(44px,13.4vw,58px);aspect-ratio:1;`, `.trans button{width:58px;height:58px;`, /not round: /],
  'no-wrap': ['sizes', 'page.css', `.keys button{min-height:62px;`, `.keys button{min-height:62px;min-width:140px;`, /sizes: /],
  ...more.MUTANTS,
};

const browser = new Browser(program);
async function run(name, change) {
  const seen = failed.length;
  let far;
  for (let times = 1; ; ++times)
    try {
      far = new Far(command);
      await far.listen();
      break;
    } catch (error) {
      // (not of the page: a machine that is busy; it is not counted either way)
      far.close();
      console.log(`again: ${error.message}`);
      if (times === 5)
        throw error;
    }
  try {
    browser.reach(far.port);
    for (const file of readdirSync(tree, {recursive: true, withFileTypes: true}).filter(f => f.isFile())) {
      const path = join(file.parentPath, file.name).slice(tree.length + 1).replaceAll('\\', '/');
      let data = readFileSync(join(tree, path));
      if (change?.[1] === path) {
        const text = data.toString();
        if (text.split(change[2]).length !== 2)
          throw new Error(`the text of the mutant is not there once: ${change[2]}`);
        data = Buffer.from(text.replace(change[2], () => change[3]));
      }
      far.file(`page/${path}`, data);
    }
    far.file('cover.jpg', await cover(browser));
    far.kodi('cover @FAR/cover.jpg');
    far.say('porter on');
    await sleep(300);
    for (const page of await SCENARIOS[name](far, browser))
      check(page.errors.length === 0 || (['lost', 'handlost', 'finger', 'opening'].includes(name) && page.errors.every(e => /ERR_|status of 50\d/.test(e))), `errors: ${name}: ${page.errors.slice(0, 3).join(' | ')}`);
  } catch (error) {
    check(false, `${name}: ${error.message}`);
  }
  far.close();
  return failed.slice(seen);
}

await browser.ready();
if (wanted[0] === 'mutants') {
  quiet = true;
  let bad = 0;
  for (const [name, change] of Object.entries(MUTANTS).filter(m => wanted.length < 2 || wanted.includes(m[0]))) {
    const own = await run(change[0], change), good = own.some(f => change[4].test(f)) && !own.some(f => /the text of the mutant|the far side/.test(f));
    bad += !good;
    console.log(`${good ? 'caught' : 'FAIL: NOT CAUGHT'}: ${name}: ${own.slice(0, 2).join(' / ').slice(0, 260)}`);
  }
  console.log(`${bad ? 'FAILED' : 'PASSED'}: ${bad} mutants not caught of ${wanted.length < 2 ? Object.keys(MUTANTS).length : wanted.length - 1}`);
  failed = Array(bad);
} else {
  // (tour, panels, unseentour and handtour only take pictures: they are asked for by their names)
  for (const name of wanted.length ? wanted : Object.keys(SCENARIOS).filter(n => !['tour', 'panels', 'unseentour', 'handtour'].includes(n))) {
    const before = checks, own = await run(name);
    console.log(`${name}: ${own.length} failed of ${checks - before} checks`);
  }
  console.log(`${failed.length ? 'FAILED' : 'PASSED'}: ${failed.length} failed of ${checks} checks`);
}
await browser.close();
process.exit(failed.length ? 1 : 0);
