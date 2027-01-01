// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// A browser for page_test.mjs, by its debugging protocol, and the way from it to the far side (far.py). The browser has
// a profile of its own, that is deleted after, and knows of no name but the TV's: it reaches nothing else.
import {spawn} from 'node:child_process';
import {mkdtempSync, readFileSync, rmSync, existsSync, writeFileSync} from 'node:fs';
import {connect, createServer} from 'node:net';
import {tmpdir} from 'node:os';
import {join} from 'node:path';

export const NAME = 'hades-tv.local', PORT = 8420, KEYED = 8421;
export const sleep = ms => new Promise(done => setTimeout(done, ms));

/** The far side: its command, with its arguments */
export class Far {
  constructor(command) {
    this.lines = [];
    this.open = new Map();
    this.next = 0;
    this.p = spawn(command[0], command.slice(1), {stdio: ['pipe', 'pipe', 'inherit']});
    this.p.stdin.on('error', () => {});
    // (a scenario that waits for it would wait for ever)
    this.gone = new Promise((_, ends) => this.p.on('exit', (code, signal) => ends(new Error(`the far side ended by itself (${code ?? signal})`))));
    this.gone.catch(() => {});
    let got = Buffer.alloc(0);
    this.p.stdout.on('data', data => {
      got = Buffer.concat([got, data]);
      while (got.length >= 8 && got.length >= 8 + got.readUInt32LE(4)) {
        const number = got.readUInt32LE(0), size = got.readUInt32LE(4), body = got.subarray(8, 8 + size);
        got = got.subarray(8 + size);
        if (number === 0)
          this.lines.push(...body.toString().split('\n').filter(l => l && l !== '.'));
        else if (size)
          this.open.get(number)?.write(body);
        else
          this.open.get(number)?.end();
      }
    });
    // (the door of a phone with a key is another one: far.py)
    [this.server, this.other] = [0, 1 << 30].map(of => createServer(s => {
      const number = ++this.next | of;
      this.open.set(number, s);
      s.on('data', data => this.send(number, data));
      s.on('error', () => {});
      s.on('close', () => {
        this.open.delete(number);
        this.send(number, Buffer.alloc(0));
      });
    }));
  }
  send(number, data) {
    const head = Buffer.alloc(8);
    head.writeUInt32LE(number, 0);
    head.writeUInt32LE(data.length, 4);
    this.p.stdin.write(Buffer.concat([head, data]));
  }
  async listen() {
    await new Promise(done => this.server.listen(0, '127.0.0.1', done));
    await new Promise(done => this.other.listen(0, '127.0.0.1', done));
    this.port = [this.server, this.other].map(s => s.address().port);
    if (!await this.expect('ready', 40000))
      throw new Error(`the far side did not begin (${this.p.exitCode ?? 'still running'}): ${this.lines.join(' ')}`);
  }
  say(line) {
    this.send(0, Buffer.from(line));
  }
  kodi(command) {
    this.say(`kodi ${command}`);
  }
  /** Until it has heard what it was told before (the orders of a page come another way) */
  async sure() {
    this.kodi('phones');
    await this.expect('phones ');
  }
  tell(section, least, value) {
    this.kodi(`tell ${section} ${least} ${JSON.stringify(value).replaceAll('"@NOW"', '@NOW')}`);
  }
  file(name, data) {
    this.say(`file ${name} ${Buffer.from(data).toString('base64')}`);
  }
  /** The next line that begins like that, taking off those before it */
  async expect(begins, ms = 20000) {
    for (const end = Date.now() + ms; Date.now() < end; await sleep(10)) {
      const at = this.lines.findIndex(l => l.startsWith(begins));
      if (at >= 0)
        return this.lines.splice(0, at + 1).pop();
    }
    return null;
  }
  close() {
    for (const s of this.open.values())
      s.destroy();
    this.server.close();
    this.other.close();
    this.p.stdin.end();
  }
}

export class Browser {
  constructor(program) {
    this.program = program;
    // (the browser is told once where the TV is: a door here for each of its ports, that gives on the far side of the moment)
    this.doors = [0, 1].map(n => createServer(s => {
      const to = connect(this.to[n], '127.0.0.1');
      s.pipe(to).pipe(s);
      for (const [one, other] of [[s, to], [to, s]]) {
        one.on('error', () => {});
        one.on('close', () => other.destroy());
      }
    }));
  }
  reach(port) {
    this.to = port;
  }
  start(port) {
    const program = this.program;
    this.home = mkdtempSync(join(tmpdir(), 'hades-page-'));
    this.p = spawn(program, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${this.home}`, '--no-first-run',
      '--no-default-browser-check', '--disable-background-networking', '--disable-component-update', '--disable-sync', '--disable-extensions',
      // (on Windows, a window under others draws nothing, and the ones of these tests are under all that is on the desktop)
      '--disable-features=HttpsUpgrades,HttpsFirstBalancedModeAutoEnable,CalculateNativeWinOcclusion', '--disable-backgrounding-occluded-windows',
      '--disable-renderer-backgrounding', '--mute-audio', '--force-color-profile=srgb', '--lang=en-GB',
      `--host-resolver-rules=MAP ${NAME}:${PORT} 127.0.0.1:${port[0]}, MAP ${NAME}:${KEYED} 127.0.0.1:${port[1]}, MAP * ~NOTFOUND, EXCLUDE 127.0.0.1`, 'about:blank'], {stdio: 'ignore'});
  }
  async ready() {
    for (const door of this.doors)
      await new Promise(done => door.listen(0, '127.0.0.1', done));
    this.start(this.doors.map(door => door.address().port));
    const file = join(this.home, 'DevToolsActivePort');
    for (let i = 0; i < 200 && !existsSync(file); ++i)
      await sleep(50);
    await sleep(100);
    const [port, path] = readFileSync(file, 'utf8').split('\n');
    this.ws = new WebSocket(`ws://127.0.0.1:${port}${path}`);
    await new Promise((done, fail) => (this.ws.onopen = done, this.ws.onerror = fail));
    this.waits = new Map();
    this.heard = [];
    this.id = 0;
    this.ws.onmessage = m => {
      const said = JSON.parse(m.data), wait = this.waits.get(said.id);
      if (wait) {
        this.waits.delete(said.id);
        said.error ? wait[1](new Error(JSON.stringify(said.error))) : wait[0](said.result);
      } else
        this.heard.forEach(fn => fn(said));
    };
  }
  ask(method, params = {}, sessionId) {
    const id = ++this.id;
    this.ws.send(JSON.stringify({id, method, params, sessionId}));
    return new Promise((done, fail) => this.waits.set(id, [done, fail]));
  }
  /** A new page, in a window that shares nothing with the others unless it is given the same one */
  async page(options = {}) {
    const context = options.context || (await this.ask('Target.createBrowserContext')).browserContextId;
    const {targetId} = await this.ask('Target.createTarget', {url: 'about:blank', browserContextId: context});
    const {sessionId} = await this.ask('Target.attachToTarget', {targetId, flatten: true});
    const page = new Page(this, sessionId, context, targetId, !options.context);
    await page.begin(options);
    return page;
  }
  /** The window that a page opened */
  async opened(page) {
    const {targetInfos} = await this.ask('Target.getTargets'), one = targetInfos.find(t => t.openerId === page.target);
    if (!one)
      return null;
    const {sessionId} = await this.ask('Target.attachToTarget', {targetId: one.targetId, flatten: true});
    return new Page(this, sessionId, page.context, one.targetId, false);
  }
  async close() {
    this.doors.forEach(door => door.close());
    await this.ask('Browser.close').catch(() => {});
    if (this.p.exitCode === null)
      await new Promise(done => this.p.once('exit', done));
    for (let i = 0; i < 20; ++i)
      try {
        return rmSync(this.home, {recursive: true, force: true});
      } catch {
        await sleep(200);
      }
  }
}

export class Page {
  constructor(browser, session, context, target, alone) {
    Object.assign(this, {browser, session, context, target, alone, errors: [], files: []});
    browser.heard.push(said => {
      if (said.sessionId !== session)
        return;
      const p = said.params;
      if (said.method === 'Runtime.exceptionThrown')
        this.errors.push(p.exceptionDetails.exception?.description || p.exceptionDetails.text);
      if (said.method === 'Log.entryAdded' && p.entry.level === 'error')
        this.errors.push(`${p.entry.source}: ${p.entry.text} ${p.entry.url || ''}`);
      if (said.method === 'Network.requestWillBeSent')
        this.files.push(p.request.url);
    });
  }
  ask(method, params) {
    return this.browser.ask(method, params, this.session);
  }
  async begin({width = 390, height = 844, touch = true, agent, languages = 'en-GB', scale = 2} = {}) {
    for (const what of ['Page', 'Runtime', 'Log', 'Network'])
      await this.ask(`${what}.enable`);
    await this.size(width, height, touch, scale);
    await this.ask('Emulation.setUserAgentOverride', {acceptLanguage: languages, userAgent: agent ||
      (touch ? 'Mozilla/5.0 (Linux; Android 15; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Mobile Safari/537.36'
        : 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36')});
  }
  async size(width, height, touch, scale = 2) {
    this.fingers = touch;
    await this.ask('Emulation.setDeviceMetricsOverride', {width, height, deviceScaleFactor: scale, mobile: touch});
    await this.ask('Emulation.setTouchEmulationEnabled', {enabled: touch, maxTouchPoints: touch ? 5 : 1});
  }
  async go(url) {
    await this.ask('Page.navigate', {url});
  }
  async run(code) {
    const {result, exceptionDetails} = await this.ask('Runtime.evaluate',
      {expression: code, awaitPromise: true, returnByValue: true, userGesture: true});
    if (exceptionDetails)
      throw new Error(exceptionDetails.exception?.description || exceptionDetails.text);
    return result.value;
  }
  /** Until that is true, or not */
  async until(code, ms = 5000) {
    // Coerce the result, never the promise itself. Keep the original
    // deadline even when the last predicate never settles.
    for (const end = Date.now() + ms; Date.now() < end; await sleep(25)) {
      const test = `((value, left) => {
        if (!value || typeof value.then !== 'function')
          return !!value;
        let timer;
        const expired = new Promise(done => { timer = setTimeout(() => done(false), left); });
        return Promise.race([value, expired]).then(Boolean).finally(() => clearTimeout(timer));
      })((${code}), ${Math.max(0, end - Date.now())})`;
      if (await this.run(test).catch(() => false))
        return true;
    }
    return false;
  }
  text(select) {
    return this.run(`(document.querySelector(${JSON.stringify(select)})?.textContent ?? null)`);
  }
  /** Until what moves has come to rest */
  still() {
    return this.run(`Promise.race([new Promise(done => setTimeout(done, 1500)), Promise.all(document.getAnimations()
      .filter(a => a.effect.getComputedTiming().iterations !== Infinity).map(a => a.finished.catch(() => {})))]).then(() => 1)`);
  }
  async at(select, x = 0.5, y = 0.5) {
    await this.still();
    const r = await this.run(`(() => { const e = [...document.querySelectorAll(${JSON.stringify(select)})].find(e => e.offsetParent || e.closest('.dark'));
      if (!e) return null;
      const m = e.closest('main'); if (m) e.scrollIntoView({block: 'center'}); const r = e.getBoundingClientRect(); return [r.left, r.top, r.width, r.height]; })()`);
    if (!r)
      throw new Error(`there is no ${select}`);
    return [r[0] + r[2] * x, r[1] + r[3] * y];
  }
  touch(type, points) {
    return this.ask('Input.dispatchTouchEvent', {type, touchPoints: points.map(([x, y], id) => ({x, y, id}))});
  }
  async tap(select, x, y) {
    const at = await this.at(select, x, y);
    await this.touch('touchStart', [at]);
    await this.touch('touchEnd', []);
  }
  /** Fingers that go from some places to others, in steps, and what they do before they leave */
  async drag(from, to, {steps = 12, ms = 15, before = async () => {}} = {}) {
    await this.touch('touchStart', from);
    for (let i = 1; i <= steps; ++i) {
      await this.touch('touchMove', from.map(([x, y], k) => [x + (to[k][0] - x) * i / steps, y + (to[k][1] - y) * i / steps]));
      await sleep(ms);
    }
    await before();
    await this.touch('touchEnd', []);
  }
  /** A click; to: how far to the right the mouse goes before it is let go */
  async click(select, to = 0) {
    const [x, y] = await this.at(select), mouse = (type, by) => this.ask('Input.dispatchMouseEvent',
      {type, x: x - to / 2 + by, y, button: 'left', buttons: type === 'mouseReleased' ? 0 : 1, clickCount: 1});
    await mouse('mousePressed', 0);
    for (let by = 8; by <= to; by += 8)
      await mouse('mouseMoved', by);
    await mouse('mouseReleased', to);
  }
  async key(key, more = {}) {
    const code = {ArrowUp: 38, ArrowDown: 40, ArrowLeft: 37, ArrowRight: 39, Enter: 13, Escape: 27, Backspace: 8, Tab: 9, ' ': 32}[key] ||
      key.toUpperCase().charCodeAt(0);
    const text = key === 'Enter' ? '\r' : key.length === 1 ? key : undefined;
    await this.ask('Input.dispatchKeyEvent', {type: text ? 'keyDown' : 'rawKeyDown', key, text, windowsVirtualKeyCode: code, ...more});
    await this.ask('Input.dispatchKeyEvent', {type: 'keyUp', key, windowsVirtualKeyCode: code, ...more});
  }
  type(text) {
    return this.ask('Input.insertText', {text});
  }
  /** whole: all of the page, and not only what is in sight of it */
  async shot(file, {whole = false} = {}) {
    const [width, height, all, scale] = await this.run('[innerWidth, innerHeight, document.documentElement.scrollHeight, devicePixelRatio]');
    const tall = whole && all > height;
    if (tall)
      await this.size(width, all, this.fingers, scale);
    await this.still();
    const {data} = await this.ask('Page.captureScreenshot', {format: 'png'});
    if (tall)
      await this.size(width, height, this.fingers, scale);
    writeFileSync(file, Buffer.from(data, 'base64'));
  }
  /** With its window, where it is the only one there: the browser would keep its connections a while */
  async close() {
    await this.browser.ask('Target.closeTarget', {targetId: this.target});
    if (this.alone)
      await this.browser.ask('Target.disposeBrowserContext', {browserContextId: this.context});
  }
}
