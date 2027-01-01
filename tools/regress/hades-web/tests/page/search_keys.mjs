// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// node --experimental-vm-modules search_keys.mjs <Hades page directory>
// Exercise the installed handlers without a TV or a network. The settings arrive after the first results.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {createContext, SourceTextModule, SyntheticModule} from 'node:vm';

const source = name => readFileSync(join(process.argv[2], name), 'utf8');
const scripts = {'./dom.js': source('dom.js'), './find.js': source('find.js')};
const available = {all: [['black', 0, 'Shadows', '', 1, false]], cats: [['video', 'Picture']], level: 3};
const translations = {profile: 'Picture', 'hand.title.film': 'Advanced', 'find.hand': 'shadows',
  'find.words': '', 'find.look': 'detail'};
const t = id => translations[id] ?? id;

async function scenario() {
  const active = {}, listeners = {}, visits = [];
  class Element {
    constructor(tag) {
      this.tag = tag;
      this.attrs = {};
      this.events = {};
      this.children = [];
      this.classList = {add() {}};
      this.value = '';
    }
    setAttribute(k, v) { this.attrs[k] = v; }
    getAttribute(k) { return this.attrs[k]; }
    removeAttribute(k) { delete this.attrs[k]; }
    append(...nodes) {
      for (const n of nodes) {
        n.parent = this;
        this.children.push(n);
      }
    }
    replaceChildren(...nodes) {
      for (const child of [...this.children])
        child.remove();
      this.append(...nodes);
    }
    remove() {
      if (this.contains(active.current))
        active.current = body;
      this.parent.children.splice(this.parent.children.indexOf(this), 1);
      this.parent = null;
    }
    contains(target) { return this === target || this.children.some(n => n.contains(target)); }
    get isConnected() { return body.contains(this); }
    matches(selector) {
      return selector === '[autofocus]' ? 'autofocus' in this.attrs : selector.split(', ').includes(this.tag);
    }
    querySelectorAll(selector) {
      return this.children.flatMap(n => [...n.matches(selector) ? [n] : [], ...n.querySelectorAll(selector)]);
    }
    querySelector(selector) { return this.querySelectorAll(selector)[0] ?? null; }
    focus() {
      if (this.isConnected)
        active.current = this;
    }
    addEventListener(event, fn) { (this.events[event] ??= []).push(fn); }
    emit(type, more = {}) {
      const e = {target: this, currentTarget: this, preventDefault() { this.defaultPrevented = true; }, ...more};
      const path = [];
      for (let p = this; p; p = p.parent)
        path.push(p);
      for (const [fn, capture] of listeners[type] ?? [])
        if (capture)
          fn(e);
      for (const n of path) {
        e.currentTarget = n;
        for (const fn of n.events[type] ?? [])
          fn(e);
      }
      for (const [fn, capture] of listeners[type] ?? [])
        if (!capture)
          fn(e);
      return !!e.defaultPrevented;
    }
    click() { this.emit('click'); }
  }

  const body = new Element('body'), app = new Element('main'), over = new Element('div');
  body.append(app, over);
  app.focus();
  const document = {body, get activeElement() { return active.current; },
    getElementById: id => ({app, over})[id], createElement: tag => new Element(tag),
    createElementNS: (_, tag) => new Element(tag)};
  const context = createContext({document, history: {pushState() {}, back() {}},
    addEventListener(type, fn, capture) { (listeners[type] ??= []).push([fn, capture]); }});
  let send;
  const pending = new Promise(resolve => { send = resolve; });
  const stub = exports => new SyntheticModule(Object.keys(exports), function() {
    for (const [k, v] of Object.entries(exports))
      this.setExport(k, v);
  }, {context});
  const modules = {
    './text.js': stub({t}), './settings.js': stub({settingsList: () => pending}),
    './link.js': stub({level: () => 4, state: {}}),
    './kit.js': stub({row: ({name, run}) => {
      const node = new Element('button');
      node.textContent = name;
      node.addEventListener('click', run);
      return {node};
    }}),
    './dom.js': new SourceTextModule(scripts['./dom.js'], {context}),
  };
  const settings = new SourceTextModule(scripts['./find.js'], {context});
  await settings.link(name => modules[name]);
  await settings.evaluate();
  settings.namespace.find({open(...parts) { visits.push(parts.join('/')); }});
  const input = over.querySelector('input'), found = () => over.querySelectorAll('button').slice(1);
  assert.equal(active.current, input);
  const type = value => { input.value = value; input.emit('input'); };
  const key = (key, options) => active.current.emit('keydown', {key, ...options});
  return {active, input, over, app, visits, key, type, found, ready: async value => { send(value); await pending; }};
}

const failures = [];
async function check(name, test) {
  try {
    await test(await scenario());
    console.log('ok', name);
  } catch (error) {
    failures.push(name);
    console.error('failed', name, error.message.slice(0, 180));
  }
}
for (const [flag, opts] of [['start', {}], ['event', {isComposing: true}], ['229', {keyCode: 229}]]) {
  for (const stroke of ['Enter', 'Escape', 'ArrowDown']) {
    await check(flag + ' ' + stroke, async ({input, active, visits, type, key}) => {
      type('shadows');
      if (flag === 'start')
        input.emit('compositionstart');
      assert.equal(key(stroke, opts), false);
      assert.equal(visits.length, 0);
      assert.ok(active.current === input && input.isConnected);
      if (flag === 'start')
        input.emit('compositionend');
      key('Enter');
      assert.deepEqual(visits, ['hand/film']);
    });
  }
}
await check('arrows after delayed settings', async ({active, input, type, key, found, ready}) => {
  type('shadows');
  key('ArrowDown');
  assert.equal(active.current.textContent, 'Advanced');
  await ready(available);
  assert.deepEqual(found().map(n => n.textContent), ['Shadows', 'Advanced']);
  assert.ok(active.current === found()[1]);
  key('ArrowUp');
  assert.ok(active.current === found()[0]);
  key('ArrowUp');
  assert.ok(active.current === input);
});
await check('result replaced by twelve earlier matches', async ({active, input, type, key, ready, found}) => {
  type('shadows');
  key('ArrowDown');
  await ready({...available, all: Array.from({length: 12}, (_, i) => ['id' + i, 0, 'Shadows ' + i, '', 1, false])});
  assert.equal(found().length, 12);
  assert.ok(active.current === input);
});
await check('close before settings arrive', async ({active, app, over, type, key, ready}) => {
  type('shadows');
  key('ArrowDown');
  key('Escape');
  await ready(available);
  assert.ok(active.current === app && !app.inert && !over.children.length);
});
await check('accent and explicit Enter', async ({type, key, visits, ready}) => {
  await ready(available);
  type('SHÁDOWS');
  key('Enter');
  assert.deepEqual(visits, ['settings/video/black']);
});
await check('unmatched and Escape', async ({active, app, input, type, key, visits}) => {
  type('---');
  key('ArrowDown');
  key('Enter');
  assert.ok(active.current === input && !visits.length);
  assert.equal(key('Escape'), true);
  assert.ok(active.current === app);
});
assert.deepEqual(failures, []);
