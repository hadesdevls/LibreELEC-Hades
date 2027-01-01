// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Finding a setting by what one sees or hears ("dark", "voices"), not only by its name. In every setting that the page
// can change, and in the parts of the page. Its words of everyday are in lang/: find.words, one line for each thing.
import {el, set, fill, icon, sheet, shut, composingKey} from './dom.js';
import {state, level} from './link.js';
import {row} from './kit.js';
import {settingsList} from './settings.js';
import {t} from './text.js';

/** Without accents or capitals, as somebody in a hurry writes */
export const bare = text => text.normalize('NFD').replace(/\p{M}/gu, '').toLowerCase();

/** find.words: "dark, black, shadows: hadesdvblacklift hadesblack; ...": what is said, and what the ids have in them */
const said = () => t('find.words').split(';').map(line => line.split(':')).filter(l => l.length === 2)
  .map(([words, ids]) => ({words: bare(words), ids: ids.trim().split(/\s+/)}));

/** The places of the page: [name, more words, what opens it, the permission, whether it is for few] */
const places = shell => [
  [t('profile'), t('find.look'), () => shell.open('picture', 'look'), 3],
  [t('meters'), t('find.meters'), () => shell.open('picture', 'meters'), 3],
  [t('hand.title.film'), t('find.hand'), () => shell.open('hand', 'film'), 3, true],
  [t('hand.title.screen'), t('find.display'), () => shell.open('hand', 'screen'), 3, true],
  [t('fit.title'), t('find.fit'), () => shell.open('hand', 'fit'), 3],
  [t('rules'), t('find.rules'), () => shell.open('picture', 'rules'), 3],
  [t('tests'), t('find.tests'), () => shell.open('picture', 'tests'), 3],
  [t('signal'), t('find.signal'), shell.signal, 3],
  [t('signal.again'), t('find.signal'), () => shell.open('picture', 'look'), 3],
  [t('projector'), t('find.projector'), shell.projector, 3],
  [t('tv.title'), t('tv.find'), shell.television, 3],
  [t('lut.title'), t('find.calibration'), () => shell.calibration(), 3],
  ...state.meter ? [[t('meter'), t('find.meter'), () => shell.meter(), 3]] : [],
  [t('lips'), t('find.lips'), () => shell.open('sound'), 3],
  [t('equalizer'), t('find.equalizer'), () => shell.open('sound'), 3],
  [t('speakers'), t('find.speakers'), () => shell.open('sound'), 3],
  [t('room'), t('find.room'), () => shell.room(), 3],
  ...state.measure?.can ? [[t('measure'), t('find.measure'), () => shell.measure(), 3]] : [],
  ...state.ears?.can ? [[t('ears'), t('find.ears'), () => shell.ears(), 3]] : [],
  [t('moments'), t('find.moments'), () => shell.moments(), 3],
  ...state.theme ? [[t('theme'), t('find.theme'), () => shell.open('looks'), 3]] : [],
  [t('report'), t('find.report'), () => shell.open('pc', 'report'), 4],
  [t('phones'), t('find.phones'), () => shell.open('pc', 'phones'), 4],
];

/** The settings that somebody means: [{id, cat, name, help, value, at: how well}]; told: settingsList(); wanted: bare words */
export function among(told, wanted) {
  const spoken = said(), hits = [];
  for (const [id, cat, name, help, lvl, changed] of told?.all || []) {
    const title = bare(name), own = `${title} ${bare(told.cats[cat][1])}`;
    const everyday = spoken.filter(s => s.ids.some(part => id.includes(part))).map(s => s.words).join(' ');
    // (in its name first, then in what people call it, and then in its help)
    const at = wanted.every(w => title.includes(w)) ? 1 : wanted.every(w => `${own} ${everyday}`.includes(w)) ? 2
      : wanted.every(w => w.length > 3 && `${own} ${everyday} ${bare(help)}`.includes(w)) ? 3 : 0;
    if (at)
      hits.push({id, cat: told.cats[cat][0], name, help: `${told.cats[cat][1]}${lvl > told.level ? ` (${t('find.expert')})` : ''}`,
        value: changed ? t('find.changed') : '', at});
  }
  return hits.sort((a, b) => a.at - b.at);
}

export function find(shell) {
  const input = el('input', {type: 'search', autocomplete: 'off', enterkeyhint: 'search', autofocus: true, placeholder: t('find.what'),
    'aria-label': t('find.setting')});
  const found = el('div', {class: 'found2'}), count = el('p', {class: 'sr', role: 'status'});
  const choices = new WeakMap();
  let told = null;
  const search = () => {
    const wanted = bare(input.value).split(/\s+/).filter(Boolean), hits = [];
    if (wanted.length) {
      // (what is for few comes after the plain settings that people mean by those words)
      for (const [name, more, run, needs, few] of places(shell))
        if (level() >= needs && wanted.every(w => bare(`${name} ${more}`).includes(w)))
          hits.push({name, help: t('find.place'), run, at: few && !wanted.every(w => bare(name).includes(w)) ? 2.5 : 0});
      for (const s of among(told, wanted))
        hits.push({...s, run: () => shell.open('settings', `${s.cat}/${s.id}`)});
    }
    hits.sort((a, b) => a.at - b.at);
    const some = hits.slice(0, 12);
    // The list from Kodi may arrive while the user is already moving through the local results.
    const selected = choices.get(document.activeElement);
    const changed = fill(found, [wanted, hits.length, told !== null], () => !wanted.length ? el('p', {class: 'soft', text: t('find.try')})
      : !some.length ? told && el('p', {class: 'soft', text: t('find.none')})
        : el('div', {class: 'group'}, ...some.map(h => {
          const {node} = row({name: h.name, help: h.help, value: h.value, run: () => {
            shut();
            h.run();
          }});
          choices.set(node, h);
          return node;
        })));
    if (changed && selected) {
      const same = [...found.querySelectorAll('button')].filter(node => {
        const hit = choices.get(node);
        return hit.id === selected.id && hit.cat === selected.cat && hit.name === selected.name;
      });
      (same.length === 1 ? same[0] : input).focus();
    }
    set(count, {text: wanted.length ? t('find.count', {n: hits.length}) : ''});
  };
  input.addEventListener('input', search);
  input.addEventListener('keydown', e => {
    if (composingKey(e))
      return;
    if (e.key === 'Enter')
      found.querySelector('button')?.click();
    if (e.key === 'ArrowDown') {
      e.preventDefault();
      found.querySelector('button')?.focus();
    }
  });
  found.addEventListener('keydown', e => {
    const step = {ArrowDown: 1, ArrowUp: -1}[e.key], rows = [...found.querySelectorAll('button')];
    if (!step)
      return;
    e.preventDefault();
    const to = rows.indexOf(document.activeElement) + step;
    (to < 0 ? input : rows[Math.min(to, rows.length - 1)]).focus();
  });
  sheet(t('find.setting'), [el('label', {class: 'find'}, icon('search'), input), found, count]).classList.add('high');
  search();
  settingsList().then(came => {
    if (!found.isConnected)
      return;
    told = came;
    search();
  });
}
