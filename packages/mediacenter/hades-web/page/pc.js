// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The section The PC: how it is, in a sentence and with what is worth a look first; its space, a report when something
// goes wrong, the log, the update, the phones that may come in, and the first steps of a new Hades.
import {el, set, fill, button, icon, sheet, shut, say, hide} from './dom.js';
import {state, keyed, pull, order, clock} from './link.js';
import {page, part, row, radio, radios, seg, note, cap, num, size, ago, every, keepFile, sure, kept, keep, list as listed, INK} from './kit.js';
import {follow, power} from './tracks.js';
import {levelName, levelText, tongues} from './about.js';
import {readSignal, signalKey, verdict, lastFilm} from './signal.js';
import {homes, programs} from './homes.js';
import {versions, copies} from './copies.js';
import {address} from './app.js';
import {t, locale, language, languages} from './text.js';

const answers = {question: () => t('ask.tv'), level: () => t('no.level'), nothing: () => t('pc.not'), busy: () => t('no.busy')};
const said = (came, done) => say(came === 'done' ? done : answers[came]?.() || t('lost'));

// ------------------------------------------------------------------------------------------- the report

const REASONS = {room: () => t('report.room'), memory: () => t('report.memory'), busy: () => t('report.busy')};
const TAKEN = [[/\[(?:lan-ip|ip|mac)-/g, () => t('taken.address')], [/\[ssid-/g, () => t('taken.wifi')],
  [/\[(?:bt-name|name|lan-name|share|volume)/g, () => t('taken.names')],
  [/\[(?:serial|uuid)-/g, () => t('taken.numbers')], [/\[(?:redacted(?:-line|-long)?|ssh-key[^\]]*)\]/g, () => t('taken.keys')],
    [/\[email\]/g, () => t('taken.mail')]];

export function report(shell) {
  const inside = el('div', {class: 'report'});
  let got = 0, all = 0, busy = false;
  const down = async one => {
    busy = true;
    const parts = [];
    all = Math.ceil(one.bytes / one.part);
    for (got = 0; got < all; ++got) {
      paint();
      const piece = await pull('reportpart', got);
      if (!(piece instanceof Uint8Array)) {
        busy = false;
        paint();
        return say(t('report.cut'));
      }
      parts.push(piece);
    }
    busy = false;
    keepFile(one.name, parts, 'application/zip');
    say(t('report.kept'));
    paint();
  };
  const paint = () => {
    const one = state.pc?.report || {state: 'none'}, making = one.state === 'making';
    fill(inside, [one, busy, got, state.pc?.seconds], () => busy ? [el('p',
      {role: 'status', text: t('report.down', {part: num(got + 1), all: num(all)})}), el('progress', {max: all, value: got})]
      : making ? [el('p', {role: 'status', text: t('report.making')}), el('progress'), cap(t('report.goes'))]
        : one.state === 'ready' ? [el('p', {text: t('report.ready', {size: size(one.bytes), n: one.files})}), cap(t('report.out')),
          el('div', {class: 'acts'}, button({name: t('report.keep'), icon: 'save', class: 'btn on', run: () => down(one)}),
            !keyed && button({name: t('report.read'), class: 'btn', run: () => log()}), button({name: t('report.again'), class: 'btn', run: make})),
              cap(t('report.nobody'))]
          : [one.state === 'failed' && note(REASONS[one.why]?.() || t('report.failed')), el('p', {text: t('report.what')}),
            button({name: t('report.make'), class: 'btn on wide', run: make}), cap(t('report.nobody')), cap(t('report.black')),
            shell.section() !== 'unseen' && button({name: t('unseen'), class: 'link', run: () => {
              shut();
              shell.open('unseen');
            }})]);
  };
  const make = async () => {
    const came = await order('report');
    if (came !== 'done')
      said(came);
  };
  sheet(t('report'), [inside]);
  follow(inside, paint);
}

// ------------------------------------------------------------------------------------------- the log

/** before: that of the session before this one, that does not grow any more: what there is of a player that closed by itself */
export function log(before = false) {
  let text = null, all = 0, mark = 1, follows = true, next = 0;
  const lines = el('pre', {class: 'log', tabindex: 0, dir: 'ltr'}), count = el('p', {class: 'cap', role: 'status'}), out = el('p', {class: 'cap'});
  const input = el('input', {type: 'search', autocomplete: 'off', placeholder: t('log.find'), 'aria-label': t('log.find')});
  const paint = () => {
    const words = input.value.trim().toLowerCase(), some = (text || '').split('\n').filter(l => l && (!words || l.toLowerCase().includes(words)));
    // (the last ones, that are what somebody looks for; a page with all of them would not move)
    const shown = some.slice(-1500);
    set(count, {text: text === null ? t('start') : t('log.lines', {n: some.length})});
    fill(lines, [words, mark, text?.length, all], () => shown.map(l => el(/ (?:error|critical|fatal|warning) </.test(l) || !all ? 'mark' : 'span',
      {text: l + '\n'})));
    hide(lines, !shown.length);
    hide(keeps, !text);
    if (follows)
      lines.scrollTop = lines.scrollHeight;
    const taken = TAKEN.map(([what, name]) => [(text || '').match(what)?.length || 0, name()]).filter(one => one[0]);
    set(out, {text: taken.length ? `${t('log.taken')} ${taken.map(([n, name]) => `${name}: ${num(n)}`).join(', ')}.` : ''});
  };
  /** It, if it is not the one that there is here; a line of its own before it says which one it is */
  const ask = async () => {
    if (before) {
      const which = all, came = await pull('logbefore', which);
      if (which !== all || !before || came?.text === undefined)
        return false;
      text = came.text;
      paint();
      return true;
    }
    const which = all, from = performance.now(), came = await pull('log', mark * 2 + which);
    // (the player goes through all of it: a PC that takes long is asked less often)
    next = performance.now() + 4 * (performance.now() - from);
    if (which !== all || before || came?.text === undefined)
      return false;
    const end = came.text.indexOf('\n');
    [mark, text] = [Number(came.text.slice(0, end)), came.text.slice(end + 1)];
    paint();
    return true;
  };
  const get = async () => {
    [text, mark] = [null, 1];
    follow(true);
    hide(goes, before);
    paint();
    if (!await ask() && text === null)
      set(count, {text: before ? t('pc.log.none') : t('log.none')});
  };
  const goes = button({name: t('log.follow'), icon: 'down', class: 'btn', run: () => {
    follow(!follows);
    if (follows)
      lines.scrollTop = lines.scrollHeight;
  }});
  /** As it is written, while its end is what is in sight: who goes back to read something is let read it */
  function follow(on) {
    follows = on;
    set(goes, {'aria-pressed': String(on), class: on ? 'btn on' : 'btn'});
  }
  const keeps = button({name: t('keep'), icon: 'save', class: 'btn', run: () => text
    && keepFile(before ? 'hades-log-before.txt' : 'hades-log.txt', [text], 'text/plain')});
  lines.addEventListener('scroll', () => {
    const end = lines.scrollHeight - lines.scrollTop - lines.clientHeight < 30;
    if (end !== follows)
      follow(end);
  });
  every(2000, lines, () => !before && follows && text !== null && performance.now() > next && ask());
  const pick = seg(t('log'), [[0, t('log.wrong')], [1, t('log.all')]], id => {
    all = id;
    get();
  }, 0);
  const session = seg(t('pc.log.which'), [[0, t('pc.log.now')], [1, t('pc.log.before')]], id => {
    before = !!id;
    get();
  }, before ? 1 : 0);
  input.addEventListener('input', paint);
  sheet(t('log'), [session.node, pick.node, el('label', {class: 'find'}, icon('search'), input), count, lines, out,
    el('div', {class: 'acts'}, goes, keeps)])
    .classList.add('large');
  get();
}

// ------------------------------------------------------------------------------------------- the update and the seal

const UPDATES = {looking: () => t('update.looking'), current: () => t('update.current'), getting: () => t('update.getting'),
  waiting: () => t('update.waiting'),
  failed: () => t('update.failed')};
/** The page of a version, that the signed manifest of the channel names: only a link of https is one (WebPc.cpp says the same) */
const isSafe = link => {
  try {
    return typeof link === 'string' && new URL(link).protocol === 'https:';
  } catch {
    return false;
  }
};
const updateName = u => u?.state === 'newer' ? t('update.newer', {version: u.version}) : UPDATES[u?.state]?.() || t('update.unknown');
function update() {
  const inside = el('div');
  sheet(t('update'), [inside]);
  follow(inside, () => {
    const u = state.pc?.update || {}, busy = ['looking', 'getting', 'waiting'].includes(u.state);
    fill(inside, u, () => [el('h3', {role: 'status', text: updateName(u)}),
      el('p', {text: u.state === 'newer' ? t('update.newer.why') : t('update.why')}),
      u.state === 'newer' && isSafe(u.notes) && el('p', {}, el('a', {class: 'link', href: u.notes, target: '_blank', rel: 'noopener noreferrer',
        text: t('update.notes', {version: u.version})})),
      !busy && button({name: u.state === 'newer' ? t('update.install') : t('update.look'), class: 'btn on wide',
        run: async () => {
          const came = await order('update', u.state === 'newer' ? 1 : 0);
          if (came !== 'done')
            return said(came);
          // (the settings of the system look for it: they may be turned off, or not there)
          setTimeout(() => inside.isConnected && UPDATES[state.pc?.update?.state] === undefined && state.pc?.update?.state !== 'newer' &&
            say(t('update.failed')), 12000);
        }}), button({name: t('pc.versions.all'), class: 'link', run: () => versions(isSafe)})]);
  });
}

const BOOTS = {on: () => [t('seal.boot.on'), t('seal.boot.on.why')], off: () => [t('seal.boot.off'), t('seal.boot.off.why')],
  bios: () => [t('seal.boot.bios'), t('seal.boot.off.why')], unknown: () => [t('seal.boot.unknown'), '']};
function seal(told) {
  const {boot = 'unknown', seal: is} = told.seal || {}, [name, help] = BOOTS[boot]();
  const one = (good, title, why) => el('div', {class: 'row'}, el('span', {class: good ? 'ok' : 'ok w'}, icon(good ? 'tick' : 'info')),
    el('span', {class: 'm'}, el('b', {text: title}), why && el('small', {text: why})));
  const state = is && (is === 'sealed' ? one(true, t('seal.is'), t('seal.is.why')) : one(false, t('seal.open'), t('seal.open.why')));
  sheet(t('seal'), [el('div', {class: 'group'}, state, one(boot === 'on', name, help)), cap(t('seal.look'))]);
}

// ------------------------------------------------------------------------------------------- the phones

function phone(one, again) {
  const change = async l => {
    const came = await order('phonelevel', [one.id, String(l)]);
    said(came, t('phone.changed'));
    if (came === 'done') {
      shut();
      again();
    }
  };
  const may = [1, 2, 3, 4].map(l => radio({name: levelName(l), help: levelText(l, one.ends), on: l === one.level, run: () => change(l)}));
  sheet(one.name, [one.me && note(t('phone.this')), radios(t('phone.may'), may), cap(t('phone.admin')),
  button({name: t('phone.out'), class: 'btn wide', run: async () => {
    // (it knows the line of each one that it made)
    const keys = one.level === 4 ? await pull('keys') : [], why = [t('phone.out.why', {name: one.name})];
    if (Array.isArray(keys) && keys.length)
      why.push(t('phone.out.keys', {names: listed(keys.map(k => k.name))}));
    sure(t('phone.out'), why.join(' '), t('phone.out.yes'), async () => {
      said(await order('phoneout', [one.id]), t('phone.gone'));
      again();
    });
  }})]);
}
function phones() {
  const list = el('div', {class: 'group'});
  let last = null;
  const look = async () => {
    const all = await pull('phones');
    if (!Array.isArray(all))
      return;
    last = all;
    fill(list, all.map(p => [p.id, p.name, p.level, p.me, p.ends, p.app, Math.round(p.used / 3600)]),
      () => all.map(one => row({icon: 'phone', name: one.name,
      help: [one.app && t('phone.app', {version: one.app}), one.me ? t('phone.me') : one.used && t('phone.used', {when: ago(one.used)})]
        .filter(Boolean).join(', '), value: levelName(one.level),
        run: () => phone(one, look)}).node));
  };
  every(15000, list, look);
  const node = part('', el('div', {class: 'h2r'}, el('h2', {text: t('phones')}),
    button({name: t('phone.add'), class: 'link', run: () => sheet(t('phone.add'), [
    el('ol', {class: 'steps'}, ...['how.1', 'how.2', 'how.3'].map(k => el('li', {text: t(k)}))), cap(t('phone.add.address')),
    el('p', {class: 'code2', dir: 'ltr', text: address()})])})), list);
  return {node, last: () => last};
}

// ------------------------------------------------------------------------------------------- the first steps

const STEPS = [['clock', () => t('step.clock')], ['picture', () => t('step.picture')], ['speakers', () => t('step.speakers')],
  ['there', () => t('step.there')],
  ['black', () => t('step.black')], ['lips', () => t('step.lips')]];
function step(what) {
  const {node} = row(what);
  node.prepend(el('span', {class: 'ok yet'}));
  return node;
}
/** Those that the PC can tell of itself are told by it; the others need an eye or an ear: this phone remembers them */
function first(shell) {
  const list = el('div', {class: 'group'}), count = el('span', {class: 'soft num'});
  const node = el('section', {}, el('div', {class: 'h2r'}, el('h2', {text: t('steps')}), count), list);
  const go = {picture: shell.signal, speakers: () => shell.open('sound'), there: () => shell.open('library'),
    black: () => shell.open('picture', 'tests'), lips: () => shell.open('sound')};
  return {node, set(told, facts) {
    const done = {...kept('steps', {}), clock: !clocks(told), there: told.there};
    if (facts)
      done.picture = verdict(facts).good && !!facts['sum.head'];
    const n = STEPS.filter(([id]) => done[id]).length;
    set(count, {text: t('steps.count', {n: num(n), all: num(STEPS.length)})});
    hide(node, n === STEPS.length);
    fill(list, done, () => STEPS.map(([id, name]) => done[id] ? el('div', {class: 'row'}, el('span', {class: 'ok'}, icon('tick')),
      el('span', {class: 'm done', text: name()}))
      : step({name: name(), help: id === 'clock' ? t('pc.clock.why') : ['there', 'picture'].includes(id) ? '' : t('steps.short'),
        value: go[id] && t('steps.do'), run: go[id] && (() => {
        if (!['there', 'picture'].includes(id))
          keep('steps', {...kept('steps', {}), [id]: true});
        go[id]();
      })})));
  }};
}

// ------------------------------------------------------------------------------------------- how it is

/** What the clock of the PC says and what the one of this phone does, if they are not the same to a couple of minutes */
function clocks(told) {
  if (!told.time)
    return null;
  const now = Date.now(), here = -new Date(now).getTimezoneOffset(), hour = (at, zone) => new Date(at + zone * 60000)
    .toLocaleString(locale(), {weekday: 'short', hour: 'numeric', minute: '2-digit', timeZone: 'UTC'});
  if (Math.abs(told.time * 1000 - now) < 150000 && told.zone === here)
    return null;
  return {there: hour(told.time * 1000, told.zone), here: hour(now, here)};
}

/** Of today, its time; of another day, that too */
function moment(when) {
  const at = new Date(when * 1000), today = at.toDateString() === new Date().toDateString();
  return at.toLocaleString(locale(), {...today ? {} : {weekday: 'long', day: 'numeric', month: 'long'}, hour: 'numeric', minute: '2-digit'});
}
/** The player closed by itself: what it said just before, and a report with that and what the system kept of it */
function closed(shell) {
  sheet(t('pc.closed'), [el('p', {class: 'soft', text: t('pc.crash.why')}), el('div', {class: 'group'},
    row({icon: 'report', name: t('report.make'), help: t('report.short'), run: () => report(shell)}).node,
    row({icon: 'options', name: t('log'), help: t('pc.log.before.why'), run: () => log(true)}).node)]);
}

const LOW = 2e9; // free bytes under which covers, updates and downloads begin to fail
function looks(told, shell) {
  const all = [], net = told.net || {}, clock = clocks(told);
  if (clock)
    all.push({icon: 'timer', name: t('pc.clock', clock), help: t('pc.clock.why')});
  if (net.how === 'wifi' && net.signal < 45)
    all.push({icon: 'wifi', name: t('pc.wifi.weak'), help: t('pc.wifi.weak.why')});
  if (net.how === 'cable' && net.mbps < 1000)
    all.push({icon: 'link', name: t('pc.cable.slow', {n: num(net.mbps)}), help: net.mbps < 100 ? t('pc.wifi.weak.why') : t('pc.cable.slow.why')});
  if (told.room?.free < LOW)
    all.push({icon: 'save', name: t('pc.room', {size: size(told.room.free)}), help: t('pc.room.why')});
  if (told.crash)
    all.push({icon: 'restart', name: t('pc.crash', {when: moment(told.crash)}), help: t('pc.closed.why'), run: () => closed(shell)});
  if (told.cpu?.warm >= 92 || told.gpu?.warm >= 88)
    all.push({icon: 'warn', name: t('pc.hot'), help: t('pc.hot.why')});
  return all;
}

export default function pc(shell, arg) {
  const title = el('h1', {text: t('pc')}), lead = el('p', {class: 'lead'}), rows = el('div', {class: 'group'}), space = el('section', {hidden: true});
  const others = phones(), steps = first(shell), figures = el('dl', {class: 'facts num'});
  let told = null, facts = null, last = null, seen = '', key = signalKey();
  const paint = () => {
    if (!told)
      return;
    const odd = looks(told, shell), u = state.pc?.update, sealed = told.seal?.seal, up = Math.round(told.up / 60);
    set(title, {text: t(told.crash ? 'pc' : 'pc.fine')});
    const time = up < 120 ? t('pc.up.minutes', {n: up}) : t('pc.up.hours', {n: num(up / 60)});
    set(lead, {text: `LibreELEC Hades ${told.version || ''}. ${time}`});
    fill(rows, [odd.map(o => [o.name, o.help]), u, told.seal, last], () => [
      ...odd.map(o => { const r = row({...o, go: !!o.run}); r.node.classList.add('odd'); return r.node; }),
      last && row({icon: 'timer', name: t('signal.last'), help: last, run: shell.signal}).node,
      row({icon: 'save', name: t('update'), help: updateName(u), run: update}).node,
      row({icon: 'restart', name: t('pc.copies'), help: t('pc.copies.short'), run: copies}).node,
      row({icon: 'shield', name: sealed === 'sealed' ? t('seal.is') : t('seal'), help: sealed === 'sealed' ? t('seal.is.why') : t('seal.see'),
        run: () => seal(told)}).node]);
    if (told.room) {
      const used = told.room.all - told.room.free;
      fill(space, [size(used), size(told.room.free)], () => {
        const bar = el('i'), free = el('i');
        bar.style.flexGrow = used;
        bar.style.background = INK.paper;
        free.style.flexGrow = told.room.free;
        return [el('h2', {text: t('pc.space')}), el('div', {class: 'disk', 'aria-hidden': 'true'}, bar, free),
          el('p', {class: 'cap num', text: t('pc.space.is', {free: size(told.room.free), all: size(told.room.all)})})];
      });
      hide(space, false);
    }
    const net = told.net || {}, warm = v => v && t('degrees', {n: num(v)});
    const some = [[t('pc.net'), net.how === 'cable' ? [t('pc.cable'), net.mbps && t('pc.mbps', {n: num(net.mbps)})].filter(Boolean).join(', ')
      : net.how === 'wifi' ? t('pc.wifi', {n: num(net.signal)}) : ''], [t('pc.processor'),
        [told.cpu?.name, warm(told.cpu?.warm)].filter(Boolean).join(', ')],
    [t('pc.graphics'), warm(told.gpu?.warm)], [t('pc.memory'), told.memory && t('pc.space.is',
      {free: size(told.memory.free), all: size(told.memory.all)})]]
      .filter(f => f[1]);
    fill(figures, some, () => some.map(f => el('div', {}, el('dt', {text: f[0]}), el('dd', {text: f[1], dir: 'auto'}))));
    steps.set(told, facts);
  };
  const lang = languages().find(l => l.code === language.code)?.name;
  const node = page('', title, lead, el('div', {class: 'two t'},
    el('div', {}, el('section', {}, rows), space, part(t('pc.wrong'), el('div', {class: 'group'},
      row({icon: 'report', name: t('report.make'), help: t('report.short'), run: () => report(shell)}).node,
        row({icon: 'options', name: t('log'), help: t('log.short'), run: () => log()}).node,
      row({icon: 'screen', name: t('unseen'), help: t('unseen.short'), run: () => shell.open('unseen')}).node)), part(t('pc.figures'), figures)),
    el('div', {}, others.node, steps.node, el('section', {class: 'group'},
      row({icon: 'home', name: t('homes'), help: t('homes.short'), run: homes}).node,
        row({icon: 'bulb', name: t('programs'), help: t('programs.short'), run: programs}).node,
      row({icon: 'tune', name: t('settings'), help: t('settings.what'), run: () => shell.open('settings')}).node,
      row({icon: 'power', name: t('power.all'), run: power}).node, row({icon: 'globe', name: t('language'), value: lang,
        run: () => tongues(shell)}).node))));
  every(5000, node, async () => {
    const came = await pull('pc');
    if (came?.net) {
      told = came;
      paint();
    }
    if (!facts) {
      const snapshot = await readSignal(node, true);
      if (snapshot && !snapshot.pending) {
        const film = await pull('happened', 0);
        last = film?.now === false && lastFilm(film);
        facts = snapshot.facts;
        paint();
      }
    }
  });
  if (arg === 'report')
    queueMicrotask(() => report(shell));
  if (arg === 'phones')
    setTimeout(() => others.node.scrollIntoView({block: 'start'}), 400);
  return {node, update() {
    const now = JSON.stringify(state.pc), next = signalKey();
    if (now !== seen || key !== next) {
      if (key !== next)
        facts = null;
      key = next;
      seen = now;
      paint();
    }
  }};
}
