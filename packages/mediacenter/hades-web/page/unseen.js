// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// "The TV shows nothing": what the PC knows of it, in sentences; what can be done, from the softest to the strongest, and
// whether it is seen then; and the report. While the player does not answer this is all of the page: who answers in its
// place (state.rescue) knows less and can do less, and what it cannot is not here.
import {el, set, fill, button, icon, say, hide} from './dom.js';
import {state, keyed, level, order, pull} from './link.js';
import {page, part, row, cap, ago, every, list, sure} from './kit.js';
import {outputLabel} from './now.js';
import {t, mode as written} from './text.js';

const answers = {level: () => t('no.level'), question: () => t('ask.tv'), busy: () => t('no.busy'), nothing: () => t('unseen.not'),
  window: () => t('no.busy')};
const since = seconds => ago(Date.now() / 1000 - seconds);
/** An output as it is written beside it: HDMI-A-1 is HDMI 1 */
const socket = out => out.replace(/^HDMI-A-/, 'HDMI ').replace(/^e?DP-/, 'DisplayPort ').replace(/^VGA-/, 'VGA ').replace(/^DVI-\w-/, 'DVI ');
const named = one => one.name ? t('unseen.named', {name: one.name, out: socket(one.out)}) : socket(one.out);

/** [whether it is as it should be, what it says, more]: only what is known. That it is seen, nobody here can know */
function facts(f) {
  const on = f.displays.filter(d => d.on), used = on.find(d => d.used), more = on.filter(d => d !== used), out = [];
  if (!on.length)
    out.push([false, t('unseen.none'), t('unseen.none.why')]);
  else if (used)
    out.push([true, t('unseen.sees', {what: named(used)}), more.length && t('unseen.others', {what: list(more.map(named))})]);
  else
    out.push([false, t('unseen.unused', {what: list(on.map(named))}), '']);
  if (f.refused !== undefined)
    out.push([false, t('unseen.refused', {when: since(f.refused)}), t('unseen.refused.why')]);
  if (f.bad)
    out.push([false, t('unseen.bad'), t('unseen.bad.why')]);
  if (f.sleeps)
    out.push([false, t('unseen.sleeps'), t('unseen.sleeps.why')]);
  else if (used && f.mode) {
    const {label, depth} = outputLabel(f);
    const what = [written(f.mode), label, depth].filter(Boolean).join(', ');
    out.push([true, t('unseen.sends', {what}), [f.since !== undefined && t('unseen.made', {when: since(f.since)}),
      f.saver && t('unseen.saver')].filter(Boolean).join(' ')]);
  }
  return out;
}

const STATES = {starting: n => [t('unseen.starting'), t('unseen.starting.why')], failing: n => [t('unseen.failing'), t('unseen.failing.why', {n})],
  runs: n => [t('unseen'), t('unseen.runs.why')], silent: n => [t('unseen.silent'), t('unseen.silent.why')],
  stopped: n => [t('unseen.stopped'), t('unseen.stopped.why')]};

// What was done last and is not known to be seen: it is asked for also when the player went away and came back
let asks = false, waits = 0;
/** Who answers in the place of the player, and what it knows. A phone that came with a key never talks to the player */
const instead = () => state.rescue || (keyed ? {state: 'runs'} : null);
export default function unseen(shell) {
  const title = el('h1'), lead = el('p', {class: 'lead', role: 'status'}), known = el('div', {class: 'group'}), ask = el('div', {role: 'status'});
  const key = cap('');
  const can = el('div', {class: 'group'}), last = el('section'), more = cap(''), can2 = part(t('unseen.can'), can, more);
  const what = part(t('unseen.happens'), known, cap(t('unseen.sure')));
  const node = page('', title, lead, key, ask, el('div', {class: 'two'}, what, el('div', {}, can2, last)));
  let told = null;

  /** then: what is said of it; again: the player goes away and comes back, or the PC */
  const does = async (op, arg, {then = '', again = false, seen = true} = {}) => {
    const came = await order(op, arg);
    // (who goes away may do it before its answer is here)
    if (came !== 'done' && !(again && came === 'lost'))
      return say(answers[came]?.() || t('lost'));
    asks = seen;
    waits = again ? Date.now() + 90000 : 0;
    if (then)
      say(then);
    look();
    update();
  };
  const mine = (name, help, drawn, run) => row({icon: drawn, name, help, run, go: false}).node;
  const rows = () => {
    const rescue = !!instead(), l = level(), f = told || {}, clean = state.screen?.clean, safe = state.screen?.safe || state.rescue?.safe;
    return [
      l >= 3 && !rescue && f.seen && mine(t('unseen.last'), t('unseen.last.why', {when: ago(f.seen)}), 'undo', () => does('screenlast')),
      (l >= 3 || keyed) && !safe && mine(t('unseen.safe'), t(rescue ? 'unseen.safe.later' : 'unseen.safe.why'), 'screen',
        () => does('safe', 1, {again: rescue})),
      !rescue && mine(t('unseen.link'), t('unseen.link.why'), 'link', () => does('screenlink')),
      // (the TV asks by itself whether the picture is seen there, and trial.js here)
      l >= 3 && !rescue && f.other && mine(t('unseen.other'), t('unseen.other.why'), 'laptop', () => does('screenother', undefined, {seen: false})),
      (rescue || l >= 4) && !keyed && mine(t('unseen.kodi'), t('unseen.kodi.why'), 'restart',
        () => rescue ? does('restartkodi', undefined, {again: true})
          : sure(t('unseen.kodi'), t('power.stops'), t('power.restart'), () => does('restartkodi', undefined, {again: true}))),
      l >= 4 && mine(t('unseen.restart'), t('unseen.restart.why'), 'power', () => sure(t('unseen.restart'), rescue ? '' : t('power.stops'),
        t('power.restart'), () => does('restart', 1, {again: true}))),
      l >= 4 && !clean && mine(t('unseen.clean'), t('unseen.clean.why'), 'shield', () => sure(t('unseen.clean'), t('unseen.clean.what'),
        t('power.restart'), () => does('startclean', 1, {again: true}))),
    ];
  };
  const card = (name, help, ...buttons) => el('div', {class: 'group ask'}, el('b', {text: name}), help && el('p', {text: help}),
    el('div', {class: 'acts'}, ...buttons));
  const answer = seen => {
    asks = false;
    order('screenseen', seen ? 1 : 0);
    if (!seen)
      say(t('unseen.next'));
    update();
  };
  const cards = () => {
    // (a question of fifteen seconds is of trial.js)
    if (instead() || state.set?.trial || waits > Date.now() && state.lost)
      return null;
    if (asks && level() >= 3)
      return card(t('unseen.ask'), '', button({name: t('unseen.ask.no'), class: 'btn', run: () => answer(false)}),
        button({name: t('unseen.ask.yes'), class: 'btn on', run: () => answer(true)}));
    if (state.screen?.safe && level() >= 3)
      return card(t('unseen.safe.is'), t('unseen.safe.is.why'),
        button({name: t('unseen.safe.stays'), class: 'btn', run: () => does('safe', 2, {seen: false})}),
        button({name: t('unseen.safe.back'), class: 'btn on', run: () => does('safe', 0, {seen: false})}));
    if (state.screen?.clean && level() >= 4)
      return card(t('unseen.clean.is'), t('unseen.clean.is.why'), button({name: t('unseen.clean.back'), class: 'btn on',
        run: () => does('startclean', 0, {again: true})}));
    return null;
  };
  const opens = which => import('./pc.js').then(m => m[which](shell), () => say(t('part.no')));

  function update() {
    const rescue = instead(), [name, why] = rescue ? (STATES[rescue.state] || STATES.silent)(rescue.n || 0) : [t('unseen'), t('unseen.lead')];
    fill(title, name, () => document.createTextNode(name));
    const words = rescue?.safe ? t('unseen.safe.waits') : why;
    const lasts = rescue?.key !== undefined ? t('key.left', {n: rescue.key}) : '';
    set(key, {text: keyed ? `${t('key.may')} ${lasts}` : '', hidden: !keyed});
    fill(lead, words, () => document.createTextNode(words));
    const rest = level() >= 2 || keyed, calm = rescue?.state === 'starting';
    fill(ask, [asks, !!state.set?.trial, state.screen, !!rescue, waits > Date.now(), level()], cards);
    hide(what, !rest || !told);
    if (told) {
      const all = facts(told);
      fill(known, all, () => all.map(([good, text, help]) => el('div', {class: 'row'}, el('span', {class: good ? 'ok' : 'ok w'},
        icon(good ? 'tick' : 'info')), el('span', {class: 'm'}, el('b', {text}), help && el('small', {text: help})))));
    }
    hide(can2, rest && calm);
    hide(can, !rest);
    fill(can, [told?.seen, told?.other, state.screen, !!rescue, rescue?.safe, level()], rows);
    fill(more, [rest, level()], () => document.createTextNode(keyed ? t('key.whole')
      : !rest ? t('unseen.guest') : level() < 4 ? t('unseen.more') : ''));
    hide(more, level() >= 4);
    hide(last, level() < 4 && !keyed);
    fill(last, 'report', () => [el('h2', {text: t('report')}), el('div', {class: 'group'},
      row({icon: 'report', name: t('report.make'), help: t('report.short'), run: () => opens('report')}).node,
      !keyed && row({icon: 'options', name: t('log'), help: t('log.short'), run: () => opens('log')}).node)]);
  }
  async function look() {
    if (level() < 2 && !keyed)
      return;
    const came = await pull('screen');
    if (came?.displays) {
      told = came;
      update();
    }
  }
  every(3000, node, look);
  return {node, update};
}
