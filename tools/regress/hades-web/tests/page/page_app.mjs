// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The page and an app of the phone (app.js, docs/phone-protocol.md): from the code on the TV to the app, and the page inside
// one, that has the key and the connection itself. app(tools): the scenarios and the mutants, for page_test.mjs.
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {sleep} from './browser.mjs';
import {told} from './kodi.mjs';

const AT = '192.168.1.50:8420';
/**
 * What an app puts in its view, written with the channel of the page: it runs before the page does. keys: the ones that
 * the app has. window.asked: everything that the page said to it; window.theirs: what the page itself asked the network for
 */
const APP = (keys, at) => `(() => {
  const keys = ${JSON.stringify(keys)}, at = ${JSON.stringify(at)}, real = window.fetch.bind(window), bytes = t => Uint8Array.from(atob(t), c => c.charCodeAt(0));
  const text = b => btoa(Array.from(b, c => String.fromCharCode(c)).join(''));
  window.asked = [];
  window.theirs = [];
  window.fetch = (what, how) => (window.theirs.push(String(what)), real(what, how));
  const post = (path, body, signal) => real(path, {method: 'POST', body, signal, headers: {'Content-Type': 'application/x-hades-box'}});
  const way = {
    call: async box => new Uint8Array(await (await post('/k', box)).arrayBuffer()),
    async *listen(box) {
      const cut = window.cut = new AbortController(), reader = (await post('/s', box, cut.signal)).body.getReader();
      for (let got = []; ;) {
        const {done, value} = await reader.read();
        if (done) return;
        got.push(...value);
        for (let size; got.length >= 4 && got.length >= 4 + (size = got[0] | got[1] << 8 | got[2] << 16);)
          yield Uint8Array.from(got.splice(0, 4 + size)).slice(4);
      }
    },
  };
  let channel = null, stopped = new Set();
  const says = said => window.hadesApp.onmessage?.({data: JSON.stringify(said)});
  window.says = says;
  window.hadesApp = {onmessage: null, async postMessage(message) {
    const {id, do: what, order} = JSON.parse(message);
    window.asked.push(JSON.parse(message));
    try {
      const {Channel} = await import('/channel.js');
      if (what === 'hello') {
        const next = new Channel(way, bytes(keys.own));
        await next.hello(bytes(keys.kodi));
        channel = next;
        says({id, at});
      } else if (what === 'listen') {
        for await (const told of channel.listen()) {
          if (stopped.has(id)) return;
          says({id, told});
        }
        says({id, lost: true});
      } else if (what === 'stop') {
        stopped.add(id);
        window.cut?.abort();
      } else if (what === 'order')
        says({id, said: text(await channel.ask(5, bytes(order)))});
    } catch (error) {
      const code = {unknown: 1, closed: 2, busy: 3, form: 4, session: 5, full: 6}[error.why];
      says(code ? {id, refused: code} : {id, lost: true});
    }
  }};
})()`;

export function app({tree, pictures, check, same, enters, film, does, press, phase, id, URL_, tools}) {
  const {T, house, section, reads} = tools;
  const letters = secret => Buffer.from(secret, 'hex').toString('base64url');
  const window_ = async far => {
    far.kodi('window');
    return letters((await far.expect('secret ')).split(' ')[1]);
  };
  const open = async (page, url) => {
    await page.go('about:blank');
    await page.go(url);
  };
  const asks = async far => {
    await sleep(300);
    return far.lines.splice(0).filter(l => l.startsWith('ask '));
  };

  const SCENARIOS = {
    /** From the code on the TV: with an app for this phone it is asked where to go on, and only then */
    async toapp(far, browser) {
      const page = await browser.page();
      let secret = await window_(far);
      await page.go(`${URL_}#${secret}.app`);
      check(await phase(page, 'choose'), 'toapp: it asks where to go on');
      check(await page.run('location.href') === URL_, 'toapp: the code is not left in the address');
      check(same(await asks(far), []), 'toapp: the code is not used before somebody chooses');
      const host = new URL(URL_).host, link = await page.run(`document.querySelector('a.btn').getAttribute('href')`);
      const [, to, rest] = /^intent:\/\/([^/]+)\/#Intent;(.*);end$/.exec(link) || [], parts = (rest || '').split(';');
      check(to === host && !link.slice(0, link.indexOf('#')).includes(secret), `toapp: the code is not in the address of the link: ${link}`);
      check(parts.includes('package=io.github.hadesdevls.hades'), 'toapp: it is for that app and for no other');
      check(parts.includes('scheme=hades') && parts.includes(`S.code=${secret}`), 'toapp: with the code');
      check(parts.includes(`S.browser_fallback_url=${encodeURIComponent(`${URL_}#${secret}`)}`), 'toapp: and back here without it');
      check(same(await page.run(`[...document.querySelectorAll('main .btn')].map(b => b.textContent)`), [T['app.open'], T['other.here']]), 'toapp: the two ways');
      await page.shot(join(pictures, '390-toapp.png'));
      await press(page, T['other.here']);
      check(await phase(page, 'number'), 'toapp: on in the browser');
      check((await asks(far))[0]?.split(' ')[3] === 'code', 'toapp: with the same code');
      // with no such app, the browser comes back to the page that it has, with the code and nothing after it
      const second = await browser.page();
      secret = await window_(far);
      await second.go(`${URL_}#${secret}.app`);
      check(await phase(second, 'choose'), 'toapp: another phone');
      await second.go(`${URL_}#${secret}`);
      check(await phase(second, 'number'), 'toapp: without the app it goes on by itself');
      // there is none for a computer or an iPhone, whatever the code says
      for (const agent of ['Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36',
        'Mozilla/5.0 (iPhone; CPU iPhone OS 26_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Mobile/15E148 Safari/604.1']) {
        const other = await browser.page({agent});
        await other.go(`${URL_}#${await window_(far)}.app`);
        check(await phase(other, 'number'), `toapp: nothing to choose there: ${agent.slice(12, 40)}`);
        await other.close();
      }
      await asks(far);
      const wrong = await browser.page();
      await wrong.go(`${URL_}#${await window_(far)}.apk`);
      check(await phase(wrong, 'number'), 'toapp: as if its address was written');
      check((await asks(far))[0]?.split(' ')[3] === 'address', 'toapp: what is not of a code is not taken for one');
      return [page, second, wrong];
    },

    /** The page in an app: it has neither the key nor the connection, and all of it works */
    async inapp(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      const keys = await page.run(`(() => { const k = JSON.parse(localStorage.getItem('hades-web')); localStorage.clear(); return k; })()`);
      await page.ask('Page.addScriptToEvaluateOnNewDocument', {source: APP(keys, AT)});
      await open(page, URL_);
      check(await phase(page, 'in'), 'inapp: it opens');
      film(far);
      check(await page.until(`document.querySelector('main h1')?.textContent.includes('First light')`), 'inapp: what plays');
      check(await page.until(`document.querySelector('main img')?.naturalWidth > 100`, 8000), 'inapp: its picture');
      await house(far, browser);
      check(await page.run(`localStorage.getItem('hades-web')`) === null, 'inapp: the page has no key');
      const said = async what => (await page.run(`window.asked.filter(a => a.do === ${JSON.stringify(what)})`));
      check((await said('hello')).length === 1 && (await said('listen')).length === 1, 'inapp: one session');

      await does(far, 'inapp: an order', [['pauseto', 1]], () => page.run(`document.querySelector('.trans [aria-label="${T.pause}"]').click()`));
      await does(far, 'inapp: with a number', [['volumeto', 40]], () => page.run(`import('/link.js').then(l => l.order('volumeto', 40))`));
      const long = await page.run(`import('/link.js').then(l => l.pull('phones')).then(p => p.map(o => o.name + ' ' + o.app))`);
      check(long.join() === `My phone undefined,Ana’s phone 1.0,iPad, Safari undefined`, `inapp: what it asks for: ${long}`);

      // a section of it alone, and the rest of the app around it
      await page.run(`window.says({open: 'pc', alone: true})`);
      check(await page.until(`document.querySelector('#app.bared main.pc h1')`, 8000), 'inapp: the section that the app opens');
      check(await page.run(`['.nav', '.rail', '.head'].every(n => !document.querySelector(n)?.checkVisibility())`), 'inapp: alone');
      check((await said('section')).at(-1)?.section === 'pc', 'inapp: the app knows which one it is');
      const row = `[...document.querySelectorAll('main .row')].find(r => r.textContent.includes('Ana’s phone'))?.innerText`;
      check(await page.until(`(${row})?.includes('App 1.0')`, 8000), `inapp: which phone has the app: ${await page.run(row)}`);
      check(await page.run(`!document.querySelector('main').innerText.includes('App undefined')`), 'inapp: and nothing of the rest');
      await sleep(300);
      await page.shot(join(pictures, '390-inapp-pc.png'));
      await page.run(`[...document.querySelectorAll('main .link')].find(b => b.textContent === ${JSON.stringify(T['phone.add'])}).click()`);
      check(await reads(page, '.sheet .code2', AT), 'inapp: the address of the player, and not that of the page');
      await page.key('Escape');
      await page.run(`window.says({open: 'nothing of the kind'}); window.says({open: 'now'})`);
      check(await page.until(`document.querySelector('#app:not(.bared) main.now') && document.querySelector('.nav').checkVisibility()`), 'inapp: and the page as it is');

      // a file for the phone, in pieces
      const size = 192 * 1024 * 2 + 5;
      await page.run(`import('/kit.js').then(k => k.keepFile('a settings file.zip', [new Uint8Array(${size}).fill(7)], 'application/zip'))`);
      check(await page.until(`window.asked.filter(a => a.do === 'keep').length === 3`), 'inapp: a file, in pieces');
      const kept = await said('keep'), whole = Buffer.concat(kept.map(k => Buffer.from(k.part, 'base64')));
      check(whole.length === size && whole.every(b => b === 7) && kept.every(k => k.id === kept[0].id && k.size === size && k.name === 'a settings file.zip') &&
        same(kept.map(k => k.from), [0, 196608, 393216]), 'inapp: whole');
      await page.run(`import('/app.js').then(a => a.visit('192.168.1.51:8420'))`);
      check((await said('visit'))[0]?.at === '192.168.1.51:8420' && await page.run('location.href') === URL_, 'inapp: another Hades is for the app to open');

      // what it is told that is not of these does nothing
      await page.run(`['{', '7', 'null', '[]', '{"id":"x"}', '{"id":99999,"told":{"vol":null}}', '{"open":7}'].forEach(data => window.hadesApp.onmessage({data}))`);
      check(await page.run(`document.querySelector('main.now h1')?.textContent.includes('First light')`), 'inapp: what is not of these does nothing');

      // the connection is lost, and the app comes back with another session
      await page.run(`window.cut.abort()`);
      check(await page.until(`window.asked.filter(a => a.do === 'hello').length === 2 && window.asked.filter(a => a.do === 'listen').length === 2`, 8000), 'inapp: it asks for another session');
      far.tell('now', 1, {s: 'none'});
      check(await page.until(`!document.querySelector('main.now h1')?.textContent.includes('First light')`), 'inapp: and it goes on');
      check(same((await page.run('window.theirs')).filter(f => /\/[ks]$/.test(f)), []), 'inapp: the page itself asks the player for nothing');

      // taken off the TV: the app is the one that lets the phone in again
      far.kodi(`remove ${await id(far)}`);
      check(await phase(page, 'removed', 8000), 'inapp: off the list');
      await page.run(`document.querySelector('main .btn').click()`);
      check(await page.until(`window.asked.some(a => a.do === 'pair')`), 'inapp: the app is asked to come in again');
      check(same(await asks(far), []), 'inapp: and not the TV');
      return [page];
    },
  };
  const MUTANTS = {
    'app-code-used': ['toapp', 'enter.js', `if (secret && app)\n    return choose();`, ``, /asks where to go on/],
    'app-any-app': ['toapp', 'app.js', `package=${'$'}{PACKAGE};`, ``, /for no other/],
    'app-code-in-link': ['toapp', 'app.js', `/#Intent;scheme`, `/${'$'}{secret}#Intent;scheme`, /not in the address of the link/],
    'app-round-and-round': ['toapp', 'app.js', `/#${'$'}{secret}\`);`, `/#${'$'}{secret}${'$'}{MARK}\`);`, /back here without it/],
    'app-everywhere': ['toapp', 'app.js', `&& /Android/.test(navigator.userAgent)`, ``, /nothing to choose there/],
    'app-own-session': ['inapp', 'link.js', `inside ? new Through(cut => line = cut) : new Channel(by, own)`, `new Channel(by, own)`, /it opens/],
    'app-own-key': ['inapp', 'link.js', `if (inside)\n    return pair();`, ``, /the app is asked to come in again/],
    'app-address': ['inapp', 'app.js', `at = said.at;`, ``, /the address of the player/],
    'app-frame': ['inapp', 'page.js', `bare = !!alone;`, ``, /the section that the app opens/],
    'app-download': ['inapp', 'kit.js', `if (inside)\n    return give(name, parts, type);`, ``, /a file, in pieces/],
    'app-which': ['inapp', 'pc.js', `one.app && t('phone.app', {version: one.app}), `, ``, /which phone has the app/],
  };
  return {SCENARIOS, MUTANTS};
}
