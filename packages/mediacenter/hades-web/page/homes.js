// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The other Hades of the house, each with its own key for this phone; and the keys for programs of the house (home
// automation) that may do a few things and no more.
import {el, fill, button, icon, sheet, say} from './dom.js';
import {state, pull, order} from './link.js';
import {row, toggle, note, cap, sure, copy, kept, keep, every, list as listed, some} from './kit.js';
import {address as here, origin, visit} from './app.js';
import {t} from './text.js';

const PORT = 8420;
/** An address of the house, as somebody types it, or null: of a private network or a name of it, and nothing else in it */
export function address(text) {
  const [, host, port = PORT] = /^(?:http:\/\/)?([a-z\d.-]+?)(?::(\d{2,5}))?\/?$/i.exec(text.trim()) || [];
  if (!host || +port > 65535)
    return null;
  const four = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(host)?.slice(1).map(Number);
  const near = four ? four.every(n => n < 256) && (four[0] === 10 || (four[0] === 172 && four[1] > 15 && four[1] < 32)
    || (four[0] === 192 && four[1] === 168) ||
    (four[0] === 169 && four[1] === 254)) : /^[a-z\d](?:[a-z\d-]{0,61}[a-z\d])?(?:\.local)?$/i.test(host) && !/^\d+$/.test(host);
  return near ? `${host.toLowerCase()}:${+port}` : null;
}

export function homes() {
  const all = kept('homes', []).filter(h => address(h.at || '')), put = some => {
    keep('homes', some);
    homes();
  };
  const name = el('input', {type: 'text', maxlength: 40, autocomplete: 'off', 'aria-label': t('homes.name'), placeholder: t('homes.name')});
  const at = el('input', {type: 'text', maxlength: 80, autocomplete: 'off', autocapitalize: 'none', inputmode: 'url', dir: 'ltr',
    'aria-label': t('homes.at'),
    placeholder: `192.168.1.30:${PORT}`});
  const add = e => {
    e.preventDefault();
    const where = address(at.value);
    if (!where)
      return say(t('homes.no')), at.focus();
    put([...all.filter(h => h.at !== where), {name: name.value.trim() || where, at: where}].slice(-12));
  };
  sheet(t('homes'), [el('p', {class: 'soft', text: t('homes.what')}), el('div', {class: 'group'},
    el('div', {class: 'row'}, icon('screen'), el('span', {class: 'm'}, el('b', {text: state.tv?.name || 'Hades', dir: 'auto'}),
      el('small', {text: t('homes.here')}))),
    ...all.filter(h => h.at !== here()).map(h => el('div', {class: 'row'}, el('button', {type: 'button', class: 'in', on: {click: () => {
      visit(h.at);
    }}}, icon('screen'), el('span', {class: 'm'}, el('b', {text: h.name, dir: 'auto'}), el('small', {text: h.at, dir: 'ltr'}))),
    button({name: t('remove.this', {name: h.name}), icon: 'x', bare: true, class: 'round', run: () => put(all.filter(o => o !== h))})))),
  el('form', {class: 'form', on: {submit: add}}, el('h3', {text: t('homes.new')}),
    el('label', {class: 'pick'}, el('span', {text: t('homes.name')}), name),
    el('label', {class: 'pick'}, el('span', {text: t('homes.at')}), at), el('button', {class: 'btn wide', text: t('homes.add')})),
      cap(t('homes.why'))]);
}

// ------------------------------------------------------------------------------------------- programs of the house

const MAY = () => [['play', t('may.play')], ['pause', t('may.pause')], ['toggle', t('may.toggle')], ['stop', t('may.stop')], ['home', t('may.home')],
  ['mute', t('may.mute')], ['louder', t('may.louder')], ['softer', t('may.softer')], ['suspend', t('may.suspend')], ['off', t('may.off')],
  ['screen-off', t('may.screenoff')], ['screen-on', t('may.screenon')],
  ...(state.moments?.all || []).map(m => [`moment-${m.id}`, t('may.moment', {name: m.name})])];
const mayName = id => MAY().find(m => m[0] === id)?.[1] || id;

/** What a program sends: a line with the hour and a word of its own, signed with the key, that never goes itself */
const line = (key, action) => `L="${key.id} $(date +%s) $(openssl rand -hex 8) ${action}"; ` +
  `printf "%s %s" "$L" "$(printf %s "$L" | openssl dgst -sha256 -mac HMAC -macopt hexkey:${key.secret} | sed 's/.* //')" | ` +
  `curl -s --data-binary @- ${origin()}/a`;

/** Those whose line this page has shown already, by itself */
const shown = new Set();

function key(one) {
  // (its secret comes only to who has just made it)
  const text = one.secret && line(one, one.may[0]);
  shown.add(one.id);
  sheet(one.name, [el('p', {text: t('program.may', {what: listed(one.may.map(mayName))})}), note(t(text ? 'program.secret' : 'program.kept')),
    text && el('pre', {class: 'log short', tabindex: 0, dir: 'ltr', text}), el('div', {class: 'acts'},
      text && button({name: t('copy'), icon: 'report', class: 'btn on', run: () => copy(text)}),
      button({name: t('program.out'), class: 'btn', run: () => sure(t('program.out'), one.name, t('program.out.yes'), async () => {
        await order('keyout', [one.id]);
        programs();
      })})), text && cap(t('program.how'))]);
}
function add() {
  const may = new Set(), name = el('input', {type: 'text', maxlength: 40, autocomplete: 'off', placeholder: t('program.such'),
    'aria-label': t('homes.name')});
  sheet(t('program.add'), [el('form', {class: 'form', on: {submit: async e => {
    e.preventDefault();
    if (!name.value.trim())
      return name.focus();
    if (!may.size)
      return say(t('program.none'));
    const came = await order('keyadd', JSON.stringify({name: name.value.trim(), may: [...may]}));
    say(came === 'question' ? t('ask.tv') : came === 'busy' ? t('no.busy') : t('save.no'));
    if (came === 'question')
      programs();
  }}}, el('label', {class: 'pick'}, el('span', {text: t('homes.name')}), name), el('h3', {text: t('program.can')}),
    el('div', {class: 'group'}, ...MAY().map(([id, what]) => {
    const one = toggle({name: what, run: on => {
      one.set({on});
      may[on ? 'add' : 'delete'](id);
    }});
    return one.node;
  })), el('button', {class: 'btn on wide', text: t('program.make')}))]);
}
export function programs() {
  const list = el('div', {class: 'group'});
  sheet(t('programs'), [el('p', {class: 'soft', text: t('programs.what')}), list,
    button({name: t('program.add'), icon: 'plus', class: 'btn wide', run: add}), cap(t('programs.why'))]);
  const look = async () => {
    const all = await pull('keys');
    if (!Array.isArray(all) || !list.isConnected)
      return;
    const made = all.find(one => one.secret && !shown.has(one.id));
    if (made)
      key(made);
    else
      fill(list, all, () => all.length ? all.map(one => row({icon: 'bulb', name: one.name, help: listed(one.may.map(mayName)),
        run: () => key(one)}).node)
        : el('div', {class: 'row'}, el('span', {class: 'm soft', text: t('programs.none')})));
  };
  every(3000, list, look);
}
