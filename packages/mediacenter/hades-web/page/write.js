// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// What the TV asks to be written, written on the phone: it opens by itself, each letter is on the TV as it is typed, and
// it goes when the TV has it. A password is not shown here either, unless one asks to see it.
import {el, set, button, sheet, shut, say, isOver} from './dom.js';
import {state, order} from './link.js';
import {act} from './act.js';
import {plain} from './now.js';
import {t} from './text.js';

let open = null, turned = null;

/** Opens it for what the TV asks for; by hand: who pressed the key gets a word if it asks for nothing */
export function write(byHand = false) {
  const ask = state.ask;
  if (!ask)
    return byHand && say(t('write.none'));
  if (open || (!byHand && turned === ask.id))
    return;
  const digits = ask.kind === 'number' || ask.kind === 'code', hidden = ask.kind === 'password' || ask.kind === 'code';
  const input = el('input', {
    type: hidden ? 'password' : 'text', autocomplete: hidden ? 'one-time-code' : 'off', autocapitalize: 'none', spellcheck: 'false',
    autofocus: true, inputmode: digits ? 'numeric' : null, enterkeyhint: 'done', maxlength: digits ? 32 : 1000, dir: 'auto',
    'aria-label': plain(ask.head) || t('write'), placeholder: digits ? '' : t('write.here'),
  });
  input.value = plain(ask.text);
  let wait = 0, mine = 0;
  const live = () => {
    clearTimeout(wait);
    wait = setTimeout(() => order('text', input.value), 120);
    mine = performance.now();
  };
  input.addEventListener('input', e => !e.isComposing && live());
  input.addEventListener('compositionend', live);
  const done = async () => {
    clearTimeout(wait);
    if (await act('textdone', input.value) === 'done')
      shut();
  };
  const see = hidden && el('button', {type: 'button', class: 'row', role: 'switch', 'aria-checked': 'false', on: {click: () => {
    const shown = input.type === 'text';
    input.type = shown ? 'password' : 'text';
    set(see, {'aria-checked': String(!shown)});
  }}}, el('span', {class: 'm'}, el('b', {text: t('write.see')}), el('small', {text: t('write.secret')})), el('span', {class: 'sw'}));
  const form = el('form', {on: {submit: e => {
    e.preventDefault();
    done();
  }}}, el('div', {class: 'find'}, input), see, button({name: t('done'), class: 'btn on wide', type: 'submit', run: () => {}}));
  const node = sheet(plain(ask.head) || t('write'), [form], () => {
    clearTimeout(wait);
    // (closed here and still open there: it does not come back by itself)
    turned = open.id;
    const after = open.after;
    open = null;
    if (after)
      setTimeout(after, 150); // (once the browser has gone back from this)
  });
  open = {id: ask.id, node, after: null, follow(text) {
    // somebody writes on the TV too: what it has now, unless this phone is writing
    if (text !== undefined && performance.now() - mine > 1500 && input.value !== plain(text))
      input.value = plain(text);
  }};
}
/** Once, when it closes */
export const afterwards = fn => open && (open.after = fn);

export function update() {
  if (open && !isOver(open.node))
    open = null;
  if (open && state.ask?.id !== open.id)
    shut();
  if (open)
    open.follow(state.ask.text);
  else if (state.ask)
    write();
}
