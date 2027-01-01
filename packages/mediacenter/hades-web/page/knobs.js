// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The controls of what is on the other end of the cable, a projector or a television, as the player tells them: a thing
// has a number with its ends, two values that are a switch, or a list of values.
import {el, set, fill, hide} from './dom.js';
import {row, toggle, seg, slider, radios, radio} from './kit.js';
import {t} from './text.js';

/** A line that opens to choose one, in the place where it is: values [[value, name, whether it was not taken]] */
export function pick(name, put) {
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

/** The control that fits it: {node, set(value, text)} */
export function control(item, put) {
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
