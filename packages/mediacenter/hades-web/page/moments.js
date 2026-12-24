// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Moments: several settings changed at once with a name (day, night, dark room), when somebody says so or at an hour.
// And the buttons of one's own on Now: up to six, of a closed list, that this phone remembers.
import {el, set, fill, button, icon, sheet, shut, say, hide} from './dom.js';
import {state, level, pull, order, send} from './link.js';
import {row, toggle, pills, note, cap, sure, kept, keep, num} from './kit.js';
import {control, words} from './setting.js';
import {settingsList} from './settings.js';
import {among, bare} from './find.js';
import {follow, sleep, subtitleNow} from './tracks.js';
import {act} from './act.js';
import {t} from './text.js';

export async function play(id, name) {
  const came = await order('moment', id);
  say(came === 'done' ? t('moment.is', {name}) : came === 'question' ? t('set.waits') : came === 'nothing' ? t('moment.gone') : t('no.busy'));
}

// Where each one starts: a room with daylight, a house that sleeps, and films as they were made. All of it is seen, and can
// be changed, before it is saved.
const FIRST = () => [
  [t('moment.day'), [['videoscreen.hadeshdr10brightness', '2'], ['videoscreen.hadesguiwhite', '150']]],
  [t('moment.night'), [['audiooutput.hadesdrc', '100'], ['audiooutput.hadescentrelevel', '3'], ['videoscreen.hadesguiwhite', '50']]],
  [t('moment.dark'), [['videoscreen.hadeshdr10brightness', '0'], ['videoscreen.hadesdvblacklift', '0'], ['videoscreen.hadesguiwhite', '50']]],
];
/** What Kodi says of some settings, wherever they are */
async function told(ids) {
  const all = await settingsList(), out = [];
  for (const cat of new Set((all?.all || []).filter(s => ids.includes(s[0])).map(s => all.cats[s[1]][0]))) {
    const came = await pull('settings', [cat]);
    out.push(...(came?.groups || []).flatMap(g => g.s).filter(s => ids.includes(s.id)));
  }
  return ids.map(id => out.find(s => s.id === id)).filter(Boolean);
}
const text = s => Array.isArray(s.v) ? s.v.join(s.sep) : String(s.v);

/** The sheet of a moment; one: as MOMENTS tells it, or {name, told} of a new one */
async function edit(one, again) {
  const profiles = (await pull('profiles'))?.list || [];
  let some = one.told.map(s => ({told: s, value: String(one.values?.find(v => v[0] === s.id)?.[1] ?? text(s))})), profile = one.profile || '';
  const name = el('input', {type: 'text', value: one.name, maxlength: 40, autocomplete: 'off', 'aria-label': t('rule.name')});
  const at = el('input', {type: 'time', value: one.at || '', 'aria-label': t('moment.at')});
  const list = el('div', {class: 'group sets'}), use = pills(t('profile'), n => {
    profile = n;
    use.set(names, n);
  }), names = [['', t('moment.asis')], ...profiles.map(p => [p.n, p.n])];
  use.set(names, profile);
  const paint = () => fill(list, some.map(s => s.told.id), () => some.map(s => {
    const show = v => c.set({...s.told, v: Array.isArray(s.told.v) ? v.split(s.told.sep) : v}), c = control(s.told, v => {
      s.value = v;
      show(v);
    });
    show(s.value);
    return el('div', {class: 'set'}, c.node, button({name: t('remove.this', {name: s.told.n}), icon: 'x', class: 'link', run: () => {
      some = some.filter(o => o !== s);
      paint();
    }}));
  }));
  const input = el('input', {type: 'search', autocomplete: 'off', placeholder: t('find.what'), 'aria-label': t('moment.add')}),
    hits = el('div', {class: 'group'});
  hide(hits, true);
  input.addEventListener('input', async () => {
    const wanted = bare(input.value).split(/\s+/).filter(Boolean), found = wanted.length ? among(await settingsList(), wanted).slice(0, 6) : [];
    hide(hits, !found.length);
    fill(hits, found.map(h => h.id), () => found.map(h => row({name: h.name, help: h.help, icon: 'plus', go: false, run: async () => {
      if (!some.some(s => s.told.id === h.id))
        some.push(...(await told([h.id])).map(s => ({told: s, value: text(s)})));
      input.value = '';
      hide(hits, true);
      paint();
    }}).node));
  });
  const save = async e => {
    e.preventDefault();
    if (!name.value.trim())
      return name.focus();
    if (at.value && some.some(s => s.told.black))
      return say(t('moment.black'));
    if (!some.length && !profile)
      return say(t('moment.empty'));
    const body = {name: name.value.trim(), ...at.value ? {at: at.value} : {}, ...profile ? {profile} : {},
      values: some.map(s => [s.told.id, s.value])};
    const came = await send('momentsave', new TextEncoder().encode(JSON.stringify(body)), [one.id ? String(one.id) : 'new', '']);
    say(came === 'done' ? t('moment.kept') : came === 'busy' ? t('save.full', {most: num(12)}) : t('save.no'));
    if (came === 'done') {
      shut();
      again();
    }
  };
  paint();
  sheet(one.id ? one.name : t('moment.new'), [el('form', {class: 'form', on: {submit: save}},
    el('label', {class: 'pick'}, el('span', {text: t('rule.name')}), name), el('label', {class: 'pick'}, el('span', {text: t('moment.at')}), at),
    cap(t('moment.at.why')), profiles.length > 0 && el('h3', {text: t('profile')}), profiles.length > 0 && use.node,
      el('h3', {text: t('moment.values')}), list,
    el('label', {class: 'find'}, icon('search'), input), hits, el('button', {class: 'btn on wide', text: t('save')})),
  one.id && button({name: t('moment.out'), class: 'btn wide', run: () => sure(t('moment.out'), one.name, t('moment.out.yes'), async () => {
    await order('momentout', one.id);
    again();
  })})]).classList.add('high');
}

export function moments() {
  const list = el('div', {class: 'group'}), start = el('div');
  const node = sheet(t('moments'), [el('p', {class: 'soft', text: t('moments.what')}), list, start,
    button({name: t('moment.new'), icon: 'plus', class: 'btn wide', run: () => edit({name: '', told: []}, moments)})]);
  let of = null;
  follow(node, async () => {
    if (of === state.moments?.v)
      return;
    of = state.moments?.v;
    const all = await pull('moments');
    if (!Array.isArray(all))
      return of = null;
    fill(list, all, () => all.map(one => el('div', {class: 'moment'}, el('div', {class: 'row'},
      el('span', {class: 'm'}, el('b', {text: one.name, dir: 'auto'}),
      el('small', {text: [one.at && t('moment.hour', {hour: one.at}), one.profile, ...one.told.map(s => {
        const v = one.values.find(v => v[0] === s.id)?.[1];
        return `${s.n}: ${words({...s, v: Array.isArray(s.v) ? String(v).split(s.sep) : String(v)})}`;
      })].filter(Boolean).join(' · '), dir: 'auto'}))),
    el('div', {class: 'acts in'}, button({name: t('moment.use'), icon: 'play', class: 'btn on', run: () => play(one.id, one.name)}),
      button({name: t('moment.edit'), 'aria-label': t('moment.change', {name: one.name}), icon: 'tune', class: 'btn',
        run: () => edit(one, moments)})))));
    hide(list, !all.length);
    fill(start, all.length, () => !all.length && [note(t('moments.first')), el('div', {class: 'acts'}, ...FIRST().map(([name, values]) =>
      button({name, class: 'btn', run: async () => edit({name, values, told: await told(values.map(v => v[0]))}, moments)})))]);
  });
}

// ------------------------------------------------------------------------------------------- the buttons of one's own

const MOST = 6;
/** What a button may do: [id, icon, name, the permission, what it does] */
const offers = shell => [
  ['sleep', 'timer', t('sleep'), 2, () => sleep()],
  ['subs', 'subs', t('own.subs'), 2, () => {
    const s = state.tracks?.s, last = kept('subs', 0);
    if (s >= 0)
      keep('subs', s);
    act('subtitle', s >= 0 ? -1 : Math.min(last, (state.tracks?.subs?.length || 1) - 1));
  }, () => !!subtitleNow()],
  ['audio', 'speaker', t('own.audio'), 2, () => state.tracks?.audio?.length > 1 && act('audio', (state.tracks.a + 1) % state.tracks.audio.length)],
  ['back30', 'back10', t('own.back30'), 2, () => act('seekby', -30)],
  ['on90', 'on10', t('own.on90'), 2, () => act('seekby', 90)],
  ['dark', 'moon', t('dark'), 2, () => shell.dark()],
  ['suspend', 'power', t('power.suspend'), 2, () => sure(t('power.suspend'), t('power.stops'), t('power.suspend'), () => act('rest', 1))],
  ['original', 'picture', t('own.plain'), 3, () => order('profile', state.pic?.profile === -2 ? -1 : -2), () => state.pic?.profile === -2],
  ...(state.moments?.all || []).map(m => [`moment-${m.id}`, 'star', m.name, 3, () => play(m.id, m.name), () => state.moments.last === m.id]),
].filter(o => level() >= o[3]);

function chooseOwn(shell, done) {
  let mine = kept('own', []);
  const says = el('p', {class: 'cap', role: 'status'});
  const rows = offers(shell).map(([id, drawn, name]) => {
    const one = toggle({name, icon: drawn, run: on => {
      if (on && mine.length >= MOST)
        return set(says, {text: t('own.most', {n: num(MOST)})});
      mine = on ? [...mine, id] : mine.filter(m => m !== id);
      keep('own', mine);
      one.set({on});
      done();
    }});
    one.set({on: mine.includes(id)});
    return one.node;
  });
  sheet(t('own'), [el('p', {class: 'soft', text: t('own.what', {n: num(MOST)})}), el('div', {class: 'group'}, ...rows), says,
    level() >= 3 && button({name: t('moments'), class: 'link', run: moments})]);
}

export function own(shell) {
  const node = el('div', {class: 'own'});
  let shown = [];
  const update = () => {
    const mine = kept('own', []), some = offers(shell).filter(o => mine.includes(o[0])).sort((a, b) => mine.indexOf(a[0]) - mine.indexOf(b[0]));
    fill(node, some.map(o => o.slice(0, 3)), () => {
      shown = some.map(([id, drawn, name, , run]) => ({id, node: button({name, icon: drawn, class: 'btn', run})}));
      return [...shown.map(s => s.node), button({name: some.length ? t('own.change') : t('own.add'), icon: some.length ? 'tune' : 'plus',
        bare: some.length > 0,
        class: some.length ? 'round' : 'link', run: () => chooseOwn(shell, update)})];
    });
    for (const [id, , , , , is] of some)
      if (is)
        set(shown.find(s => s.id === id).node, {'aria-pressed': String(!!is())});
  };
  return {node, update};
}
