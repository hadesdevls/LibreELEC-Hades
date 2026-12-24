// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The projector's own controls: its light, its picture, its lens, what goes with each kind of film, and its power. What
// it has, how each thing is called and what it can be come from the player (WebProjector.cpp), which has it from the
// projector itself and from the manual of its maker: nothing here knows any model.
import {el, set, fill, hide, button, sheet, shut, say, buzz} from './dom.js';
import {order, pull} from './link.js';
import {row, toggle, seg, slider, radios, radio, every, note, cap, num} from './kit.js';
import {putSetting} from './setting.js';
import {only} from './settings.js';
import {follow} from './tracks.js';
import {advanced} from './look.js';
import {plays} from './now.js';
import {t} from './text.js';

const LIGHT = ['light', 'laser', 'dynamic', 'aperture', 'black', 'clearblack'];
// Of the picture, what is worth having in sight; and what only helps to place the lens
const FIRST = ['mode', 'profile', 'gamma', 'temperature', 'hdrlevel', 'eshift'], AIDS = ['lenslock', 'pattern'], LENS = ['mask', 'anamorphic'];
const ID = 'videoscreen.hadesprojector';

const words = came => ({level: t('no.level'), busy: t('no.busy'), nothing: t('beam.none'), not: t('set.not'), late: ''})[came] ?? t('lost');

/** A line that opens to choose one, in the place where it is: values [[value, name, whether it was not taken]] */
function pick(name, put) {
  const inside = el('div', {class: 'opens', hidden: true});
  const line = row({name, 'aria-expanded': 'false', run: () => open(inside.hidden)});
  const open = yes => {
    hide(inside, !yes);
    set(line.node, {'aria-expanded': String(yes)});
  };
  return {node: el('div', {class: 'opener'}, line.node, inside), set(values, now, text = values.find(v => v[0] === now)?.[1] || '') {
    line.set({value: text});
    fill(inside, [values, now], () => radios(name, values.map(([value, label, not]) => radio({name: label, help: not ? t('beam.refused') : '',
      on: value === now, run: () => {
        open(false);
        line.node.focus();
        put(value);
      }}))));
  }};
}
const short = values => values.length < 5 && values.reduce((n, v) => n + v[1].length + 3, 0) < 34;

/** The control that fits something of the projector: {node, set(value, text)} */
function control(item, put) {
  if (item.least !== undefined) {
    const one = slider({name: item.n, min: item.least, max: item.most, run: v => put(String(v))});
    return {node: one.node, set: v => one.set({value: v})};
  }
  if (item.sw) {
    const one = toggle({name: item.n, run: on => put(item.sw[+on])});
    return {node: one.node, set: v => one.set({on: v === item.sw[1]})};
  }
  if (short(item.values)) {
    const one = seg(item.n, item.values, put);
    return {node: el('div', {class: 'named'}, el('p', {class: 'cap', text: item.n}), one.node), set: one.set};
  }
  const one = pick(item.n, put);
  return {node: one.node, set: (v, text) => one.set(item.values, v, text)};
}

/** Before what surprises: asked in its place, as the rest of the panel stays where it is */
function question(place, text, yes, run) {
  const close = () => fill(place, '', () => null);
  fill(place, [text, yes], () => note(text, el('div', {class: 'acts'}, button({name: t('cancel'), class: 'btn', run: close}),
    button({name: yes, class: 'btn on', run: () => {
      close();
      run();
    }}))));
  place.querySelector('button').focus();
}

/** Goes on while a finger is on it, one step after the answer to the one before */
function held(name, drawn, step) {
  let on = false;
  const node = button({name, icon: drawn, bare: true, class: 'round', run: e => e.detail === 0 && step()});
  const go = async () => {
    while (on && node.isConnected && await step())
      await new Promise(done => setTimeout(done, 160));
    on = false;
  };
  node.addEventListener('pointerdown', () => {
    if (on)
      return;
    on = true;
    buzz(8);
    go();
  });
  for (const end of ['pointerup', 'pointerleave', 'pointercancel'])
    node.addEventListener(end, () => on = false);
  node.addEventListener('contextmenu', e => e.preventDefault());
  return node;
}

const size = one => one.w && one.h ? [3840, 4096].includes(one.w) && one.h === 2160 ? '4K' : `${one.w} × ${one.h}` : '';
const rate = one => one.r ? `${num(one.r / 100, one.r % 100 ? 2 : 0)} Hz` : '';
const bits = one => /^\d+$/.test(one.depth || '') ? t('tv.bits', {bits: one.depth}) : '';
const told = one => [size(one), rate(one), one.space, bits(one), one.colorimetry, one.hdr, one.link].filter(Boolean).join(', ');
/** What does not get there as it goes out: only what both of them say */
function changed(there, here) {
  const out = [];
  if (there.w && here.w && (there.w !== here.w || there.h !== here.h))
    out.push(size(here));
  if (there.r && here.r && Math.abs(there.r - here.r) > 3)
    out.push(rate(here));
  if (there.hdr && ['pq', 'hdr10plus', 'hlg', 'sdr'].includes(here.signal)) {
    const is = /HLG/i.test(there.hdr) ? 'hlg' : /HDR10|PQ/i.test(there.hdr) ? 'pq' : 'sdr';
    if (is !== here.signal.replace('hdr10plus', 'pq'))
      out.push({pq: 'HDR10', hdr10plus: 'HDR10+', hlg: 'HLG', sdr: 'SDR'}[here.signal]);
  }
  return out;
}

export function projector(shell) {
  let now = null, last = null, waits = 0, rest = 0;
  const asked = {}, spot = {};
  const soon = () => {
    waits = performance.now() + 15000;
    rest = 0;
  };
  /** Asked of the projector: it answers in a moment, and says then whether it took it (told below, by now.last) */
  const ask = async (op, name, value) => {
    const came = await order(op, [name, value]);
    if (came?.waits)
      soon();
    else if (came !== 'done' && (came?.text || words(came)))
      say(came?.text || words(came));
    return came?.waits === true;
  };
  const put = item => async value => {
    asked[item.id] = value;
    paint();
    if (!await ask('projectorset', item.id, value)) {
      delete asked[item.id];
      paint();
    }
  };

  const facts = el('dl', {class: 'facts num'}), state = el('div'), differs = el('div'), cards = el('div', {class: 'cards'});
  const list = () => ({node: el('div'), shown: []});
  const light = list(), first = list(), deep = list(), lens = list(), aids = list();
  const show = (place, some) => {
    fill(place.node, some.map(i => [i.id, i.n, i.values, i.least, i.most]), () => {
      place.shown = some.map(i => ({id: i.id, one: control(i, put(i))}));
      return place.shown.map(s => s.one.node);
    });
    for (const i of some) {
      const mine = asked[i.id];
      place.shown.find(s => s.id === i.id).one
        .set(mine === undefined ? i.v : i.least === undefined ? mine : +mine, mine === undefined ? i.t : undefined);
    }
    hide(place.node, !some.length);
  };
  const card = (title, ...inside) => el('section', {}, el('h3', {text: title}), ...inside);

  const toIt = () => button({name: t('settings'), class: 'link', run: () => {
    shut();
    shell.open('settings', 'system.projector');
  }});

  // ---- its picture
  const more = button({name: '', class: 'link', run: () => {
    advanced.use(!advanced.on());
    paint();
  }});
  // ---- its lens
  const memories = el('div', {class: 'memo'}), hand = el('div'), askLens = el('div');
  const step = where => async () => ask('projectordo', 'lens', where);
  const pad = el('div', {class: 'lens', dir: 'ltr'}, held(t('beam.wide'), 'minus', step('wide')), held(t('beam.up'), 'up', step('up')),
    held(t('beam.tele'), 'plus', step('tele')), held(t('beam.left'), 'left', step('left')), el('span', {text: t('beam.lens')}),
    held(t('beam.right'), 'right', step('right')), held(t('beam.near'), 'prev', step('near')), held(t('beam.down'), 'down', step('down')),
    held(t('beam.far'), 'next', step('far')));
  const unlock = async on => {
    if (await order('projectordo', ['unlock', `${+on}`]) === 'done')
      soon();
  };
  const free = toggle({name: t('beam.hand'), run: on => on && plays()
    ? question(askLens, t('beam.hand.film'), t('beam.hand.yes'), () => unlock(true)) : unlock(on)});
  const shape = only('system.projector', {[`${ID}lens`]: [t('beam.shape'), t('beam.shape.why')]});
  hand.append(free.node, askLens, pad, aids.node, cap(t('beam.hand.keys')));
  // ---- what goes with each kind of film
  const kinds = el('div');
  const kindOf = kind => {
    // (a number: Hades leaves it alone, or sets it, and then it begins where it is now)
    const amount = (item, put) => {
      const use = toggle({name: item.n, run: on => put(on ? String(now.items.find(i => i.id === item.id)?.v ?? item.most) : '')});
      const at = slider({name: t('beam.power'), min: item.least, max: item.most, run: v => put(String(v))});
      return {node: el('div', {}, use.node, at.node), set(values, v) {
        use.set({on: v !== ''});
        hide(at.node, v === '');
        if (v !== '')
          at.set({value: v});
      }};
    };
    const line = row({name: kind.n, 'aria-expanded': 'false', run: () => {
      spot.kind = spot.kind === kind.id ? '' : kind.id;
      paint();
    }}), inside = el('div', {class: 'opens'});
    let some = [], mode = null;
    return {id: kind.id, node: el('div', {class: 'opener'}, line.node, inside), set(one) {
      const open = spot.kind === kind.id, extras = Object.entries(one.extras);
      line.set({'aria-expanded': String(open), value: [one.mode && one.mode.o.find(o => o[0] === one.mode.v)?.[1], ...extras.map(e => e[1][1])]
        .slice(0, 3).filter(Boolean).join(', ')});
      hide(inside, !open);
      if (!open)
        return;
      const may = now.may.filter(i => advanced.on() || LIGHT.includes(i.id) || i.id in one.extras);
      fill(inside, may.map(i => [i.id, i.values]), () => {
        const set1 = (item, value) => order('projectorkind', [`${kind.id}.${item.id}`, value]).then(came => {
          rest = 0;
          if (came !== 'done')
            say(words(came));
        });
        mode = one.mode && pick(t('beam.mode'), v => putSetting(one.mode.id, v).then(() => rest = 0));
        some = may.map(item => ({item, one: item.least === undefined ? pick(item.n, v => set1(item, v)) : amount(item, v => set1(item, v))}));
        return [mode?.node, ...some.map(s => s.one.node), cap(t('beam.kinds.leave'))];
      });
      mode?.set(one.mode.o.map(o => o.slice(0, 2)), one.mode.v);
      for (const {item, one: here} of some) {
        const value = one.extras[item.id]?.[0] ?? '';
        here.set(item.values ? [['', t('beam.leave')], ...item.values.map(v => v.slice(0, 2))] : null, value);
      }
    }};
  };
  // ---- its power
  const askPower = el('div'), turn = on => ask('projectordo', 'power', `${+on}`);
  const press = button({name: '', icon: 'power', class: 'btn wide', run: () => now.power === 'on'
    ? question(askPower, t('beam.off.sure'), t('beam.off'), () => turn(false)) : turn(true)});
  const own = only('system.projector', {[`${ID}poweron`]: [t('beam.with.on'), ''], [`${ID}poweroff`]: [t('beam.with.off'), t('beam.with.off.why')],
    [`${ID}hours`]: [t('beam.tell'), t('beam.tell.why')], [`${ID}hourslimit`]: [t('beam.limit'), t('beam.limit.why')]});

  const all = {light: card(t('beam.light'), light.node), picture: card(t('beam.picture'), first.node, more, deep.node),
    lens: card(t('beam.lens'), cap(t('beam.memories')), memories, shape.node, lens.node, hand),
    kinds: card(t('beam.kinds'), cap(t('beam.kinds.why')), kinds),
    power: card(t('beam.power.title'), press, askPower, own.node)};
  cards.append(...Object.values(all));
  let shownKinds = [];

  function paint() {
    if (!now)
      return;
    const on = now.power === 'on', of = ids => now.items.filter(i => ids.includes(i.id));
    const at = (name, value) => value && el('div', {}, el('dt', {text: name}), el('dd', {text: value, dir: 'auto'}));
    const off = on && now.in.w ? changed(now.in, now.out) : [];
    fill(facts, [now.state, now.model, now.hours, now.in, off], () => [at(t('beam.is'), now.state), at(t('beam.hours'), now.hours !== undefined
      && t('beam.h', {n: num(now.hours)})), at(t('beam.in'), now.in.why || told(now.in)), at(t('beam.out'), on && now.in.w
        && (off.length ? off.join(', ') : t('beam.same')))]);
    fill(differs, [off.length > 0], () => off.length > 0 && note(t('beam.differs')));
    fill(state, [now.allowed, now.problem, now.power, now.reading && !now.items.length], () => [
      !now.allowed && note(t('beam.address'), ' ', toIt()),
      now.allowed && now.problem && note(t('beam.silent'), ' ', toIt()),
      now.allowed && now.reading && !now.items.length && el('p', {class: 'soft', role: 'status'}, el('span', {class: 'spin'}), t('beam.asking'))]);
    show(light, of(LIGHT));
    show(first, of(FIRST));
    const others = now.items.filter(i => ![...LIGHT, ...FIRST, ...AIDS, ...LENS].includes(i.id));
    show(deep, advanced.on() ? others : []);
    set(more, {'aria-expanded': String(advanced.on())});
    set(more.lastChild, {text: advanced.on() ? t('advanced.less') : t('advanced')});
    hide(more, !others.length);
    show(lens, of(LENS));
    show(aids, now.lens > 0 ? of(AIDS) : []);
    fill(memories, now.memories, () => now.memories.map((name, i) => button({name, class: 'btn', 'aria-label': t('beam.memory', {name}),
      run: () => ask('projectordo', 'memory', String(i + 1))})));
    hide(hand, now.lens < 0);
    free.set({on: now.lens > 0, help: now.lens > 0 ? t('beam.hand.on') : t('beam.hand.off')});
    hide(pad, now.lens <= 0);
    hide(hand.lastChild, now.lens <= 0);
    if (now.lens > 0)
      fill(askLens, '', () => null);
    fill(kinds, now.kinds.map(k => [k.id, k.n]), () => (shownKinds = now.kinds.map(kindOf)).map(k => k.node));
    now.kinds.forEach((k, i) => shownKinds[i].set(k));
    set(press.lastChild, {text: on ? t('beam.off') : t('beam.on')});
    set(press, {disabled: !['on', 'standby'].includes(now.power)});
    hide(press, !now.switch);
    if (!on)
      fill(askPower, '', () => null);
    hide(all.light, !on || light.node.hidden);
    hide(all.picture, !on || first.node.hidden && !others.length);
    hide(all.lens, !on || !now.memories.length);
    hide(all.kinds, !now.allowed);
    hide(all.power, !now.allowed || !now.switch);
  }

  const node = sheet(t('beam.title'), [el('p', {class: 'soft', text: t('beam.what')}), facts, differs, state, cards]);
  node.classList.add('large', 'beam');
  follow(cards, () => {
    own.update();
    shape.update();
  });
  every(400, cards, async () => {
    // (all the time while it waits for something, or there is more to know; otherwise now and then)
    if (rest-- > 0)
      return;
    const came = await pull('projector');
    if (came === 'nothing') {
      now = null;
      fill(state, 'none', () => note(t('beam.none')));
      hide(cards, true);
      return;
    }
    if (!came?.kinds)
      return;
    hide(cards, false);
    now = came;
    const done = came.last?.n || 0;
    if (last !== null && done !== last && came.last) {
      if (!came.last.ok)
        say(came.last.text);
      // (the others that were asked for go on; but of several since the last time, only the last one is told)
      (done === last + 1 ? [came.last.item] : Object.keys(asked)).forEach(id => delete asked[id]);
      if (!Object.keys(asked).length)
        waits = 0;
    }
    if (performance.now() > waits)
      Object.keys(asked).forEach(id => delete asked[id]);
    last = done;
    paint();
    rest = came.reading || performance.now() < waits ? 0 : 6;
  });
}
