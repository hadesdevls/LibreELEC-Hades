// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The panels of what plays: its sound track, its subtitles (choosing, looking for others, one of this phone, when they
// appear), when to turn off by itself, and turning off now. They are opened from Now, and from where else they fit.
import {el, fill, button, sheet, shut, say, hide} from './dom.js';
import {state, watch, level, order, send, clock} from './link.js';
import {radio, radios, row, stepper, sure, cap, num, signed, pickFile} from './kit.js';
import {hour, plays} from './now.js';
import {t, locale} from './text.js';

/** The language of a track in the language of this page, or as the player calls it */
export function tongue(one) {
  let name = '';
  try {
    if (one.g && one.g !== 'und')
      name = new Intl.DisplayNames([locale()], {type: 'language', fallback: 'none'}).of(one.g) || '';
  } catch { /* (not one that a browser knows) */ }
  name ||= one.l || t('track.unknown');
  return name[0].toLocaleUpperCase(locale()) + name.slice(1);
}
const FLAGS = () => ({forced: t('track.forced'), deaf: t('track.deaf'), blind: t('track.blind'), original: t('track.original')});
const CHANNELS = {1: '1.0', 2: '2.0', 6: '5.1', 7: '6.1', 8: '7.1'};
/** What it is, without saying twice what its own name says already: "TrueHD Atmos", 7.1, "Commentary", for the deaf */
export function about(one) {
  const kind = one.c?.replace('ATMOS', 'Atmos'), wide = one.ch && (CHANNELS[one.ch] || num(one.ch));
  const has = (where, what) => what && what.toLowerCase().split(/[\s/]+/).every(word => (where || '').toLowerCase().includes(word));
  const said = what => has(one.n, what) || (what === wide && has(kind, what));
  return [...said(kind) ? [one.n, !said(wide) && wide] : [kind, !said(wide) && wide, one.n], ...(one.f || []).map(f => FLAGS()[f]), one.ext
    && t('track.file')]
    .filter(Boolean).join(' · ');
}

export const audioNow = () => state.tracks?.audio?.[state.tracks.a];
export const subtitleNow = () => state.tracks?.s >= 0 ? state.tracks.subs?.[state.tracks.s] : null;

/** What is new, for as long as the node is on the page */
export function follow(node, run) {
  const stop = watch(() => node.isConnected ? run() : stop());
  run();
}
/** A panel that follows what the player tells while it is open; make(): what is in it, again when key() is another */
function live(title, key, make) {
  const inside = el('div');
  sheet(title, [inside]);
  follow(inside, () => fill(inside, key(), make));
  return inside;
}

const said = came => came !== 'done' && say(came === 'level' ? t('no.level') : came === 'busy' ? t('no.busy') : came === 'nothing' ? t('now.none')
  : t('lost'));

export function audio(shell) {
  live(t('track.audio'), () => [state.tracks?.audio, state.tracks?.a], () => {
    const {audio: all = [], a} = state.tracks || {};
    return [radios(t('track.audio'), all.map((one, i) => radio({name: tongue(one), help: about(one), on: i === a,
      run: () => order('audio', i).then(said)}))),
      level() >= 3 && shell && button({name: t('sound.more'), class: 'link', run: () => {
        shut();
        shell.open('sound');
      }})];
  });
}

const seconds = v => t('seconds', {n: signed(v, Math.abs(v * 10 % 1) > .01 ? 2 : 1)});
/** When the subtitles appear: a tenth of a second at a time. What was pressed is there at once, and then as the player says */
export function delay(which) {
  const get = () => Math.round((which === 'audio' ? state.tracks?.ad : state.tracks?.sd) * 1000) || 0, by = which === 'audio' ? 5 : 100;
  let mine = 0, until = 0;
  const one = stepper({less: which === 'audio' ? t('lips.less') : t('subs.less'), more: which === 'audio' ? t('lips.more') : t('subs.more'),
    by: n => {
    mine = Math.max(-60000, Math.min(60000, (performance.now() < until ? mine : get()) + n * by));
    until = performance.now() + 1500;
    order(which === 'audio' ? 'audiodelay' : 'subtitledelay', mine).then(said);
    update();
  }});
  const zero = button({name: t('delay.zero'), class: 'link', run: () => {
    mine = 0;
    until = performance.now() + 1500;
    order(which === 'audio' ? 'audiodelay' : 'subtitledelay', 0).then(said);
    update();
  }});
  const update = () => {
    const v = performance.now() < until ? mine : get();
    one.set(!v ? t('delay.none') : which === 'audio' ? t('ms', {n: signed(v)}) : seconds(v / 1000), which === 'audio'
      ? !v ? t('lips.none') : v > 0 ? t('lips.waits') : t('lips.goes') : !v ? t('subs.when') : v > 0 ? t('subs.later') : t('subs.sooner'));
    hide(zero, !v);
  };
  return {node: el('div', {}, el('div', {class: 'group'}, one.node), zero), update};
}

const KINDS = ['srt', 'ass', 'ssa', 'vtt'];
/** A file of subtitles for what plays, from here or dropped on the page */
export async function addSubtitle(file, name) {
  const kind = name.split('.').pop().toLowerCase();
  if (!KINDS.includes(kind))
    return say(t('subs.kinds'));
  say(t('subs.sending'));
  const came = await send('subtitleadd', file, [kind, name.slice(0, -kind.length - 1).slice(0, 200)]);
  say(came === 'done' ? t('subs.added') : came === 'not' ? t('subs.kinds') : came === 'nothing' ? t('now.none') : t('file.no'));
}

export function subtitles(shell) {
  const late = delay('subtitle');
  const inside = live(t('track.subs'), () => [state.tracks?.subs, state.tracks?.s, level()], () => {
    const {subs: all = [], s = -1} = state.tracks || {};
    return [radios(t('track.subs'), [radio({name: t('subs.off'), on: s < 0, run: () => order('subtitle', -1).then(said)}),
      ...all.map((one, i) => radio({name: tongue(one), help: about(one), on: i === s, run: () => order('subtitle', i).then(said)}))]),
    el('div', {class: 'acts'}, button({name: t('subs.search'), icon: 'search', class: 'btn', run: () => search(shell)}),
      level() >= 3 && button({name: t('subs.own'), icon: 'send', class: 'btn', run: () => pickFile('.srt,.ass,.ssa,.vtt', 2 << 20, addSubtitle)}),
      level() >= 3 && button({name: t('subs.look'), icon: 'tune', class: 'btn', run: () => {
        shut();
        shell.open('settings', 'player.subtitles');
      }})), s >= 0 && el('h3', {class: 'apart', text: t('subs.when')}), s >= 0 && late.node];
  });
  follow(inside, late.update);
}

function search(shell) {
  let mine = null, first = state.subs?.n;
  const inside = live(t('subs.search'), () => [state.subs, mine], () => {
    const s = state.subs || {}, fresh = s.n !== undefined && (s.n !== first || mine === 'done') ? s : {};
    if (mine === 'nothing')
      return el('p', {class: 'soft', text: t('now.none')});
    if (fresh.none)
      return el('p', {class: 'soft', text: t('subs.services')});
    const found = fresh.found || [];
    return [el('p', {class: 'soft', role: 'status', text: fresh.waits > 0 || fresh.n === undefined ? t('subs.waits')
      : found.length ? t('subs.found', {n: found.length}) : t('subs.nothing')}),
    el('div', {class: 'group', hidden: !found.length}, ...found.map((one, i) => row({name: one.n || one.l, value: '', go: false,
      icon: fresh.taking === i ? 'timer' : 'subs',
      help: [one.l, one.by, one.sync && t('subs.sync'), one.deaf && t('track.deaf')].filter(Boolean).join(' · '), run: async () => {
        const came = await order('subtitletake', i);
        say(came === 'done' ? t('subs.added') : t('subs.not'));
        if (came === 'done')
          shut();
      }}).node)), button({name: t('back'), icon: 'left', class: 'btn', run: () => subtitles(shell)})];
  });
  order('subtitlesearch').then(came => {
    mine = came;
    if (inside.isConnected && came !== 'done')
      fill(inside, came, () => el('p', {class: 'soft', text: came === 'nothing' ? t('now.none') : t('no.busy')}));
  });
}

// ------------------------------------------------------------------------------------------- turning off

/** What it is set to, in words */
export function sleepText() {
  const s = state.sleep || {};
  if (!s.at)
    return t('no.it');
  return s.at === 'chapter' ? t('sleep.chapter') : s.at === 'film' ? t('sleep.film') : t('sleep.at', {hour: hour(sleepsAt())});
}
const sleepsAt = () => Date.now() + state.sleep.until - clock();

export function sleep() {
  const go = n => order('sleep', n).then(came => came === 'done' ? shut() : said(came));
  const at = state.sleep?.at;
  sheet(t('sleep'), [el('p', {class: 'soft', text: t('sleep.why')}), radios(t('sleep'), [
    radio({name: t('no.it'), on: !at, run: () => go(0)}),
    plays() && state.now?.chapters > 1 && radio({name: t('sleep.chapter'), on: at === 'chapter', run: () => go(-1)}),
    plays() && radio({name: t('sleep.film'), on: at === 'film', run: () => go(-2)}),
    ...[15, 30, 45, 60, 90].map(n => radio({name: t('sleep.minutes', {n: num(n)}), help: t('sleep.at', {hour: hour(Date.now() + n * 60000)}),
      on: false, run: () => go(n)})),
  ].filter(Boolean))]);
}

export function power() {
  const can = state.can || {}, admin = level() >= 4;
  const ask = (name, text, yes, op, n) => () => sure(name, text, yes, async () => {
    const came = await order(op, n);
    say(came === 'done' ? t('power.done') : came === 'level' ? t('no.level') : t('power.no'));
  });
  sheet(t('power'), [el('div', {class: 'group'},
    can.suspend && row({icon: 'moon', name: t('power.suspend'), help: t('power.suspend.why'),
      run: ask(t('power.suspend'), t('power.stops'), t('power.suspend'), 'rest', 1)}).node,
    can.off && row({icon: 'power', name: t('power.off'), run: ask(t('power.off'), t('power.stops'), t('power.off'), 'rest', 2)}).node,
    admin && can.restart && row({icon: 'restart', name: t('power.restart'),
      run: ask(t('power.restart'), t('power.stops'), t('power.restart'), 'restart', 1)}).node,
    admin && can.windows && row({icon: 'window', name: t('power.windows'), help: t('power.windows.why'),
      run: ask(t('power.windows'), t('power.stops'), t('power.windows'), 'restart', 2)}).node), cap(t('power.on'))]);
}
