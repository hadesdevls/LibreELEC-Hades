// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// When each profile is used: the lines of the profiles in their order, of which the first that fits a video is the one
// in use. Adding, changing, moving and removing them, and taking them to a file and back.
import {el, fill, button, icon, sheet, shut, say, hide, set} from './dom.js';
import {state, order, pull, send} from './link.js';
import {row, toggle, pills, cap, sure, pickFile, keepFile, num} from './kit.js';
import {putSetting} from './setting.js';
import {when, activeRule, profileButtons, chooseProfile, folderChoice} from './look.js';
import {steps} from './settings.js';
import {t} from './text.js';

/** A choice of the browser's own, with its name over it: the easiest to use on a phone, whatever its size */
function pick(name, options, now, change = () => {}) {
  const list = el('select', {'aria-label': name, on: {change: () => change(list.value)}},
    ...options.map(([value, text]) => el('option', {value, text, selected: value === now})));
  return {node: el('label', {class: 'pick'}, el('span', {text: name}), list), get: () => list.value};
}
const field = (name, value, more) => el('input', {type: 'text', 'aria-label': name, value, autocomplete: 'off', ...more});

const PEAKS = [[0, 1000], [1000, 0], [1000, 4000], [4000, 0]];
const peakName = ([above, upTo]) => !above ? t('rule.peak.to', {most: num(upTo)}) : !upTo ? t('rule.peak.over', {least: num(above)})
  : t('rule.peak.from', {least: num(above), most: num(upTo)});

// An open editor keeps the revision it started with, even if the list behind it has changed.
function rowAction(told, what, n, text = '') {
  if (told.revision !== undefined) {
    const action = what === 'put' && n === 0 ? 'add' : what;
    return order('profilerow', [`${action}.${n}.${told.revision}`, text]);
  }
  return what === 'put' ? order('profileput', [String(n), text]) : order(what === 'move' ? 'rulemove' : 'ruleout', n);
}

async function put(told, which, p) {
  const came = await rowAction(told, 'put', which, JSON.stringify(p));
  if (came !== 'done')
    say(came === 'busy' ? t('save.full', {most: 16}) : came === 'level' ? t('no.level') : came === 'nothing' ? t('rule.stale') : t('save.no'));
  return came;
}

/** The sheet of a line; i: which one, or null for a new one */
function edit(told, i) {
  const p = i === null ? null : told.list[i], film = told.film || {}, own = p?.p && !PEAKS.some(r => String(r) === String(p.p));
  const name = field(t('rule.name'), p?.n || '', {maxlength: 40, placeholder: t('rule.name.such')});
  const format = pick(t('rule.format'), told.formats, p?.f || (told.formats.some(f => f[0] === film.f) ? film.f : told.formats[0][0]), () => light());
  const least = field(t('rule.from'), p?.p?.[0] ?? '', {inputmode: 'numeric'}), most = field(t('rule.to'), p?.p?.[1] || '', {inputmode: 'numeric'});
  const both = el('div', {class: 'both', hidden: !own}, el('label', {}, el('span', {text: t('rule.from')}), least), el('label', {},
    el('span', {text: t('rule.to')}), most));
  const peak = pick(t('rule.peak'), [['', t('any')], ...PEAKS.map(r => [String(r), peakName(r)]), ['own', t('rule.own')]],
    own ? 'own' : p?.p ? String(p.p) : '', v => both.hidden = v !== 'own');
  // (an SDR film does not say the light that it was mastered at)
  const light = () => {
    const sdr = format.get() === 'sdr';
    hide(peak.node, sdr);
    hide(both, sdr || peak.get() !== 'own');
    return !sdr;
  };
  light();
  const display = pick(t('rule.display'), [['any', t('any')], ...p?.dn ? [['same', p.dn]] : [], ...film.dn && film.dn !== p?.dn ? [['now', film.dn]]
    : []],
    p?.dn ? 'same' : 'any');
  const like = film.w && `${film.w} × ${film.h}${film.r ? `, ${num(film.r / 1000, film.r % 1000 ? 3 : 0)}` : ''}`;
  // (its size and its rate, and apart whether it is shown in 3D: the TV writes them together)
  const size = p?.v && p.vn.replace(/(?:^|, | \u00b7 )[23]D$/, '');
  const video = pick(t('rule.video'), [['any', t('any')], ...size ? [['same', size]] : [], ...like && like !== size
    ? [['now', t('rule.like', {video: like})]] : []],
    size ? 'same' : 'any');
  const seen = pick(t('rule.seen'), [['0', t('any')], ['1', '2D'], ['2', '3D']], String(p?.v?.e || 0));
  // (a line has at least one value: a new one takes those of another, those that are tried now, or says that nothing is changed)
  const tried = Object.entries(state.pic?.try || {}), plain = told.controls.filter(c => c.here
    || !film.w).map(c => [c.id, c.d === 'true' ? 1 : +c.d || 0]);
  const from = !p && pick(t('rule.values'), [...tried.length ? [['try', t('rule.values.try')]] : [],
    ...told.list.map((o, n) => [String(n), t('rule.values.of', {name: o.n})]),
    ['plain', t('rule.values.plain')]]);
  let values = p ? p.s.map(s => [...s]) : [];
  const list = el('div', {class: 'group'});
  const paint = () => fill(list, values, () => values.map(s => el('div', {class: 'row'}, el('span', {class: 'm'}, el('b', {text: s[2], dir: 'auto'}),
    el('small', {text: s[3], dir: 'auto'})), values.length > 1 && button({name: t('remove.this', {name: s[2]}), icon: 'x', bare: true,
      class: 'round', run: () => {
      values = values.filter(v => v !== s);
      paint();
    }}))));
  paint();
  const go = async e => {
    e.preventDefault();
    const range = !light() ? null : peak.get() === 'own' ? [+least.value || 0, +most.value || 0]
      : peak.get() ? peak.get().split(',').map(Number) : null;
    const s = p ? values.map(v => [v[0], v[1]]) : from.get() === 'try' ? tried : from.get() === 'plain' ? plain
      : told.list[+from.get()].s.map(v => [v[0], v[1]]);
    const v = {w: 0, h: 0, r: 0, s: 0, ...video.get() === 'now' ? {w: film.w, h: film.h} : video.get() === 'same' ? p.v : {}, e: +seen.get()};
    if (range && !range[0] && !range[1] || range?.[1] && range[1] <= range[0])
      return say(t('rule.peak.no'));
    const came = await put(told, i === null ? 0 : i + 1, {n: name.value.trim() || told.formats.find(f => f[0] === format.get())[1], f: format.get(),
      ...range ? {p: range} : {}, d: display.get(), v, s: Object.fromEntries(s)});
    if (came === 'done')
      shut();
  };
  const changeRule = async (op, n) => {
    const came = await rowAction(told, op, n);
    if (came === 'done')
      shut();
    else if (came === 'nothing')
      say(t('rule.stale'));
  };
  sheet(p ? t('rule') : t('rule.new'), [el('form', {class: 'form', on: {submit: go}},
    el('label', {class: 'pick'}, el('span', {text: t('rule.name')}), name), format.node, peak.node, both, display.node, video.node, seen.node,
    from && from.node,
    p && el('h3', {text: t('rule.does')}), p && list, p && cap(t('rule.does.why')),
    el('button', {class: 'btn on wide', text: t('save')})),
  p && el('div', {class: 'acts'}, i > 0 && button({name: t('rule.up'), icon: 'up', class: 'btn', run: () => changeRule('move', i + 1)}),
    i < told.list.length - 1 && button({name: t('rule.down'), icon: 'down', class: 'btn', run: () => changeRule('move', -i - 1)}),
    button({name: t('rule.out'), icon: 'x', class: 'btn', run: () => changeRule('out', i + 1)}))]);
}

function exporting(told) {
  return el('div', {class: 'group'},
    row({icon: 'save', name: t('profiles.out'), help: t('profiles.out.why'), run: async () => {
      const came = await pull('profilesout');
      if (typeof came?.text === 'string')
        keepFile('hades-profiles.txt', [came.text], 'text/plain');
    }}).node,
    row({icon: 'send', name: t('profiles.in'), help: t('profiles.in.why'), run: () => pickFile('.txt,text/plain', 65536,
      file => bring(file, told()?.list.length))}).node);
}
/** A file of profiles, from here or dropped on the page */
export function bring(file, there) {
  const go = async () => {
    const came = await send('profilesin', file);
    say(came?.ok ? t('profiles.are', {n: came.count}) : came?.why || t('file.not'));
  };
  if (there)
    sure(t('profiles.in'), t('profiles.in.sure', {n: there}), t('profiles.in.yes'), go);
  else
    go();
}

export function rules(shell, node, told) {
  const list = el('div', {class: 'group rules'}), undo = steps();
  const on = toggle({name: t('profiles.on'), help: t('profiles.on.why'), run: async v => {
    on.set({on: v});
    if (await putSetting('videoscreen.hadesprofiles', String(v)) !== 'done')
      told.again();
  }});
  const film = el('div'), here = pills(t('profile'), chooseProfile),
    add = button({name: t('rule.add'), icon: 'plus', class: 'btn wide', run: () => edit(told.now(), null)});
  add.disabled = true;
  node.append(el('div', {class: 'two t'},
    el('section', {}, el('div', {class: 'tools'}, el('h2', {text: t('rules.first')}), undo.node), list, add, el('div', {class: 'group'}, on.node)),
    el('section', {}, el('h2', {text: t('rules.film')}), film, here.node, cap(t('rules.film.why')),
      el('h2', {class: 'apart', text: t('profiles.file')}), exporting(told.now))));
  return {told: now => {
    const p = state.pic || {}, plays = p.profile !== undefined;
    on.set({on: now.on});
    set(add, {disabled: now.list.length >= now.most});
    const active = activeRule(now, p);
    fill(list, [now.revision, now.playback, now.list, active, now.on], () => !now.list.length ?
      el('div', {class: 'row'}, el('span', {class: 'm soft', text: t('rules.none')}))
      : now.list.map((one, i) => {
        const used = active === i;
        return el('button', {type: 'button', class: used ? 'row rule now' : 'row rule', on: {click: () => edit(now, i)}},
          el('span', {class: 'n num', text: num(i + 1)}),
          el('span', {class: 'm'}, el('b', {text: when(one), dir: 'auto'}), el('small', {text: one.n, dir: 'auto'})),
          used && el('span', {class: 'v', text: t('rule.now')}), el('span', {class: 'go'}, icon('go')));
      }));
    fill(film, [state.now?.title, plays, now.on, p.by, p.profile, p.name], () => el('p', {class: 'lead',
      text: !plays ? t('look.none') : !now.on ? t('look.off')
      : p.by === 'folder' ? folderChoice(p) : state.now?.title || ''}));
    profileButtons(here, now, p);
    hide(here.node, !plays || !now.on);
  }, update() {
    undo.update();
  }};
}
