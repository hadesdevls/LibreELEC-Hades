// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The panels of what plays: its sound track, its subtitles (choosing, looking for others, one of this phone, when they
// appear), when to turn off by itself, and turning off now. They are opened from Now, and from where else they fit.
import {el, set, fill, button, sheet, shut, say, hide} from './dom.js';
import {state, watch, level, order, expect, send, clock} from './link.js';
import {why} from './act.js';
import {radio, radios, row, stepper, sure, cap, num, signed, pickFile, list as listed} from './kit.js';
import {hour, plays} from './now.js';
import {t, locale} from './text.js';

/** The language of a track in the language of this page, or as the player calls it; nothing where the track says none */
function tongue(one) {
  let name = '';
  try {
    if (one.g && one.g !== 'und')
      name = new Intl.DisplayNames([locale()], {type: 'language', fallback: 'none'}).of(one.g) || '';
  } catch { /* (not one that a browser knows) */ }
  name ||= one.g && one.g !== 'und' && one.l || '';
  return name && name[0].toLocaleUpperCase(locale()) + name.slice(1);
}
const FLAGS = () => ({forced: t('track.forced'), deaf: t('track.deaf'), blind: t('track.blind'), original: t('track.original')});
const CHANNELS = {1: '1.0', 2: '2.0', 6: '5.1', 7: '6.1', 8: '7.1'};
/** What it is, without saying twice what its own name says already: "TrueHD Atmos", 7.1, "Commentary", for the deaf */
function about(one) {
  const kind = one.c?.replace('ATMOS', 'Atmos'), wide = one.ch && (CHANNELS[one.ch] || num(one.ch));
  const has = (where, what) => what && what.toLowerCase().split(/[\s/]+/).every(word => (where || '').toLowerCase().includes(word));
  const said = what => has(one.n, what) || (what === wide && has(kind, what));
  return [...said(kind) ? [one.n, !said(wide) && wide] : [kind, !said(wide) && wide, one.n], ...(one.f || []).map(f => FLAGS()[f]), one.ext
    && t('track.file')]
    .filter(Boolean).join(', ');
}

/** What a track is called, and what else there is to say of it: by its language; by its own name where it says none; and
 *  without either by its number among all of them, or by what it is if it is the only one */
export function called(one, all, kind) {
  const spoken = tongue(one), name = spoken || one.n, help = about(spoken ? one : {...one, n: ''});
  return name ? {name, help} : all.length > 1 ? {name: `${t(kind)} ${num(all.indexOf(one) + 1)}`, help}
    : {name: help || t('track.unknown'), help: ''};
}
/** The same, for a row that has its own name: called() is its value */
export const calledNow = (one, kind) => {
  const {name, help} = called(one, state.tracks[kind === 'track.audio' ? 'audio' : 'subs'], kind);
  return {value: name, help};
};

export const audioNow = () => state.tracks?.audio?.[state.tracks.a];
export const subtitleNow = () => state.tracks?.s >= 0 ? state.tracks.subs?.[state.tracks.s] : null;

/** What is new, for as long as the node is on the page */
export function follow(node, run) {
  const stop = watch(() => node.isConnected ? run() : stop());
  run();
}
/** A panel that follows what the player tells while it is open; make(): what is in it, again when key() is another; then
 *  is(): what may change in what is there */
function live(title, key, make, is = () => {}) {
  const inside = el('div');
  sheet(title, [inside]);
  follow(inside, () => {
    fill(inside, key(), make);
    is();
  });
  return inside;
}

const said = came => {
  const word = came === 'nothing' ? t('now.none') : why(came, '');
  if (word)
    say(word);
};
const TRACK_MS = 6000; // a track may take a moment to change: the TV may have to agree on another sound with what plays it
/** It is marked at once, and goes back if the player does not take it */
const track = (op, name, n) => () => expect('tracks', {...state.tracks, [name]: n}, order(op, n), TRACK_MS).then(said);
/** Which one is marked, where they are: to make them again would take the focus from who uses the keyboard, or hears the page */
const marked = (list, n) => list.forEach((one, i) => set(one, {'aria-checked': String(i === n)}));

/** For a receiver that stays silent: its sound closed and opened again, while the film waits */
export const again = () => row({icon: 'restart', name: t('sound.again'), help: t('sound.again.why'), go: false, run: async () =>
  say(await order('soundagain') === 'done' ? t('sound.again.now') : t('no.busy'))}).node;
/** For a screen that stays black, or shows what it should not: the signal goes off and on again */
export const signalAgain = () => row({icon: 'restart', name: t('signal.again'), help: t('signal.again.why'), go: false, run: async () =>
  say(await order('signalagain') === 'done' ? t('done') : t('no.busy'))}).node;

export function audio(shell) {
  let list = [];
  live(t('track.audio'), () => [state.tracks?.audio], () => {
    const {audio: all = [], a} = state.tracks || {};
    list = all.map((one, i) => radio({...called(one, all, 'track.audio'), on: i === a, run: track('audio', 'a', i)}));
    return [radios(t('track.audio'), list), shell?.section() !== 'sound' && el('div', {class: 'group'}, again()),
      level() >= 3 && shell && button({name: t('sound.more'), class: 'link', run: () => {
        shut();
        shell.open('sound');
      }})];
  }, () => marked(list, state.tracks?.a));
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
  const late = delay('subtitle'), when = el('div', {}, el('h3', {class: 'apart', text: t('subs.when')}), late.node);
  let list = [];
  live(t('track.subs'), () => [state.tracks?.subs, level()], () => {
    const {subs: all = [], s = -1} = state.tracks || {};
    list = [radio({name: t('subs.off'), on: s < 0, run: track('subtitle', 's', -1)}),
      ...all.map((one, i) => radio({...called(one, all, 'track.subs'), on: i === s, run: track('subtitle', 's', i)}))];
    return [radios(t('track.subs'), list),
    el('div', {class: 'acts'}, button({name: t('subs.search'), icon: 'search', class: 'btn', run: () => search(shell)}),
      level() >= 3 && button({name: t('subs.own'), icon: 'send', class: 'btn', run: () => pickFile('.srt,.ass,.ssa,.vtt', 2 << 20, addSubtitle)}),
      level() >= 3 && button({name: t('subs.look'), icon: 'tune', class: 'btn', run: () => {
        shut();
        shell.open('settings', 'player.subtitles');
      }})), when];
  }, () => {
    const s = state.tracks?.s ?? -1;
    marked(list, s + 1);
    hide(when, s < 0);
    late.update();
  });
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
      help: [one.l, one.by, one.sync && t('subs.sync'), one.deaf && t('track.deaf')].filter(Boolean).join(', '), run: async () => {
        const comes = taken(s.n, i), came = await order('subtitletake', i);
        if (came !== 'done')
          return comes.stop(), came === 'nothing' ? say(t('subs.not')) : said(came);
        // (it comes from a site in the Internet, and the player says how it ended)
        const good = await comes;
        if (good !== null)
          say(good ? t('subs.added') : t('subs.not'));
        if (good && inside.isConnected)
          shut();
      }}).node)), button({name: t('back'), icon: 'left', class: 'btn', run: () => subtitles(shell)})];
  });
  order('subtitlesearch').then(came => {
    mine = came;
    if (inside.isConnected && came !== 'done')
      fill(inside, came, () => el('p', {class: 'soft', text: came === 'nothing' ? t('now.none') : t('no.busy')}));
  });
}

/** Whether the one that was taken is in the film: null where that is not known: another search began, or another film */
function taken(search, i) {
  let end;
  const came = new Promise(done => {
    // (the same one, taken again after it failed: how that ended is still in the state)
    let went = false, other = state.subs?.took !== i;
    const late = setTimeout(() => end(false), 90000), stop = watch(() => {
      const s = state.subs || {};
      went ||= s.taking === i;
      other ||= went || s.took !== i;
      if (s.n !== search || went && s.taking !== i && s.took !== i)
        end(null);
      else if (s.took === i && s.taking !== i && (other || s.good))
        end(s.good);
    });
    end = good => {
      clearTimeout(late);
      stop();
      done(good);
    };
  });
  came.stop = () => end(null);
  return came;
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

/** Another system of the PC, for this once. One that nobody has allowed yet at the PC is asked about at the TV (WebCopies.cpp) */
const into = ([name, allowed]) => {
  const says = name === 'Windows' ? t('power.windows') : t('pc.into.one', {name}), go = async () => {
    const came = await order('startin', name);
    if (came === 'question')
      shut();
    say(t({done: 'power.done', question: 'ask.tv', level: 'no.level', busy: 'no.busy'}[came] || 'power.no'));
  };
  return row({icon: name === 'Windows' ? 'window' : 'pc', name: says, help: allowed ? t('power.windows.why') : t('pc.into.first'),
    run: allowed ? () => sure(says, t('power.stops'), says, go) : go}).node;
};

export function power() {
  const can = state.can || {}, admin = level() >= 4;
  const ask = (name, text, yes, op, n) => () => sure(name, text, yes, async () => {
    const came = await order(op, n);
    say(came === 'done' ? t('power.done') : came === 'level' ? t('no.level') : t('power.no'));
  });
  const two = can.second, both = shows => async () => {
    const came = await order('screensecond', shows);
    if (came === 'done')
      shut();
    else
      say(came === 'level' ? t('no.level') : t('power.no'));
  };
  // (what the other display does not show now, and off where it shows something)
  const showing = [['second.on', 'second.why', 1], ['second.menus', 'second.menus.why', 2], ['second.off', '', 0]];
  sheet(t('power'), [two && level() >= 3 && el('div', {class: 'group'}, ...showing.filter(s => s[2] !== two.shows).map(([name, why, shows]) =>
    row({icon: 'screen', name: t(name, {name: two.name}), help: why && t(why), run: both(shows)}).node)), el('div', {class: 'group'},
    row({icon: 'screen', name: t(can.dark ? 'power.light' : 'power.dark'), help: t(can.dark ? 'power.light.why' : 'power.dark.why'),
      run: async () => {
        const came = await order('dark', can.dark ? 0 : 1);
        if (came === 'done')
          shut();
        else
          say(came === 'level' ? t('no.level') : t('power.no'));
      }}).node,
    can.suspend && row({icon: 'moon', name: t('power.suspend'), help: t('power.suspend.why'),
      run: ask(t('power.suspend'), t('power.stops'), t('power.suspend'), 'rest', 1)}).node,
    can.off && row({icon: 'power', name: t('power.off'), run: ask(t('power.off'), t('power.stops'), t('power.off'), 'rest', 2)}).node,
    admin && can.restart && row({icon: 'restart', name: t('power.restart'),
      run: ask(t('power.restart'), t('power.stops'), t('power.restart'), 'restart', 1)}).node,
    admin && can.into?.length === 1 && into(can.into[0]),
    admin && can.into?.length > 1 && row({icon: 'window', name: t('pc.into'), help: listed(can.into.map(one => one[0])), run: () =>
      sheet(t('pc.into'), [el('div', {class: 'group'}, ...can.into.map(into)), cap(t('pc.into.why'))])}).node),
  cap(t('power.on'))]);
}
