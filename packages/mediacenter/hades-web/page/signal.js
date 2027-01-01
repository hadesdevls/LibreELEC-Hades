// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The signal, link by link: what the screen says that it takes, what Hades sends, and how the cable carries it. In plain
// words, with the reasons that the player information of the TV gives, or as it is read, to copy it.
import {el, fill, button, icon, sheet, shut} from './dom.js';
import {currentFilm, pull, state, watch} from './link.js';
import {seg, note, every, copy, keepFile, some, num, ago} from './kit.js';
import {settingsList} from './settings.js';
import {DV_MODES, dvMode, outputDepth, hms} from './now.js';
import {t, has, mode as nice} from './text.js';

/** A code of the player in words: f.<fact>.<code>, the same words that the TV has for it (signal_words.py) */
const code = (fact, value) => value ? [value, 'else'].map(one => `f.${fact}.${one}`).filter(has).map(key => t(key))[0] || value : '';

// Whose doing it is that something is less than the film has: said apart, for one is not mended as the other
const SCREEN = ['display', 'unread', 'nodv', 'edid', 'edidpart', 'invalid', 'legacy', 'lltarget', 'range', 'rate', 'noedid', 'nostatic', 'noeotf',
  'version', 'notdeclared'];
const OUTPUT = ['output', 'lldriver', 'hdmi14bdriver', 'signalconverter', 'converter', 'converterunlisted', 'sink', 'frl', 'link', 'driveredid',
  'refused', 'nomode', 'noratemode', 'capture', 'noprop', 'noblob', 'notqueued', 'driver', 'displayport', 'layout'];
const SETTING = ['settings', 'choice', 'dualhdr', 'lloff', 'converteroff', 'mode', 'refresh', 'view', 'split', 'stereo', 'vaapioff', 'vaapicodec',
  'setting', 'syncdisplay', 'passthroughoff', 'codecoff', 'profile20'];
const FILM = ['failed', 'sdrbase', 'hlgbase', 'software', 'rpu'];
const whose = why => SCREEN.includes(why) ? t('signal.screen') : OUTPUT.includes(why) ? t('signal.output')
  : SETTING.includes(why) ? t('signal.setting') : FILM.includes(why) ? t('signal.player') : '';

/** What the player information says first: how it goes, why, and what can be done */
export function verdict(f) {
  const c = f['sum.code'], arg = f['sum.arg'], why = f['dv.reason'];
  const reason = ['dv_not_native', 'hdr10plus_not_dv'].includes(c) && (!arg || arg === 'nodv' || c === 'dv_not_native') ? why
    : ['hdr_not_sent', 'audio_decoded'].includes(c) ? arg : '';
  const words = reason ? code(c === 'hdr_not_sent' ? 'hdr' : c === 'audio_decoded' ? 'audio' : 'dv', reason) : '';
  const own = c && (has(`f.sum.${c}.${arg}`) ? t(`f.sum.${c}.${arg}`) : has(`f.sum.${c}`) ? t(`f.sum.${c}`, {why: words, n: arg}) : '');
  return {good: !c || c === 'ok', head: code('head', f['sum.head']), text: own || '', whose: whose(reason || (c === 'hdr10plus_not_sent' ? arg : '')),
    todo: code('todo', f['sum.todo'])};
}

function rows(f, plays) {
  const g = (n, unit) => n ? `${n} ${unit}` : '', sum = (...some) => some.filter(Boolean).join(', ');
  const colour = f['out.colour'] ||
    (f['out.colorspace'] === 'Default' ? t('signal.default') : f['out.colorspace']?.replace(/_/g, ' '));
  const variant = f['out.signal'] === 'dv' ? dvMode(f['dv.transport'], f['dv.vsif']) : '';
  const bits = outputDepth(f['out.depth'], f['out.depthkind'], f['out.signal'], variant, f['dv.signal']);
  const deep = f['out.depthkind'] === 'link' && bits ? sum(bits, f['out.linkformat'],
    f['out.depthwhy'] ? code('depth', f['out.depthwhy']) : t('signal.driver.says')) : bits;
  const link = f['out.link'] === 'frl' ? sum('FRL', f['out.frllanes'] && t('signal.lanes', {n: f['out.frllanes'], speed: f['out.frlgbps']}))
    : f['out.link']?.startsWith('tmds') ? sum('TMDS', g(f['out.tmdsmhz'], 'MHz')) : f['out.link'] === 'dp' ? 'DisplayPort' : '';
  const range = f['tv.vrrmin'] && f['tv.vrrmin'] !== 'none' ? sum(`${f['tv.vrrmin']}${f['tv.vrrmax'] ? `-${f['tv.vrrmax']}` : ''} Hz`)
    : f['tv.vrrmin'] && t('signal.none');
  const signal = f['out.signal'] === 'dv' ? DV_MODES[variant] || 'Dolby Vision'
    : ({pq: 'HDR10', hlg: 'HLG', sdr: 'SDR', hdr10plus: 'HDR10+', hdrgamma: 'HDR'})[f['out.signal']] || '';
  const none = value => value === 'none' ? t('signal.none') : nice(value);
  return [
    [t('signal.tv'), t('signal.tv.why'), [
      [t('signal.name'), f['out.display']], ['HDR', none(f['tv.hdr'])],
      ['Dolby Vision', f['tv.dv'] && sum(code('tvdv', f['tv.dv']), f['tv.dvversion'] && `v${f['tv.dvversion']}`)],
      [t('signal.vrr'), range], [t('signal.reach'), f['tv.frl'] === 'frl' ? t('signal.lanes',
        {n: f['tv.frllanes'] || '?', speed: f['tv.frlgbps'] || '?'})
        : sum(f['tv.frl'] && 'TMDS', g(f['tv.tmdsmhz'], 'MHz'))], [t('signal.sound'), none(f['tv.audio'])],
          [t('signal.also'), none(f['tv.features'])],
      [t('signal.way'), f['tv.path'] && (f['tv.path'] === 'through' ? t('signal.through') : t('signal.direct'))]]],
    [t('signal.hades'), plays && t('signal.hades.why'), [
      [t('signal.film'), sum(f['sum.vbadge'], nice(f['video.size']))],
      [t('signal.area'), f['video.areafrom'] && (nice(f['video.area']) || t('past.unseen'))],
      [t('signal.picture'), signal], [t('tv.mode'), nice(f['out.mode'])],
      [t('tv.depth'), deep], [t('signal.colour'), colour],
      [t('signal.bands'), f['video.bands']], [t('signal.edges'), f['video.edges']],
      [t('signal.sharp'), f['video.sharpness']], [t('signal.stretch'), f['video.stretch']],
      [t('signal.mastering'), none(f['out.mastering'])], [t('signal.cll'), none(f['out.cll'])], [t('signal.vrr'), code('vrr', f['out.vrr'])],
      [t('signal.sound'), sum(f['audio.path'] === 'bitstream' ? t('tv.sound.whole') : f['audio.path'] === 'pcm' ? t('tv.sound.decoded') : '',
        f['sum.abadge'])]]],
    [t('signal.link'), t('signal.link.why'), [
      [t('signal.kind'), link || t('signal.driver.not')], [t('signal.pixels'), ({rgb: 'RGB', 444: 'YCbCr 4:4:4', 422: 'YCbCr 4:2:2',
        420: 'YCbCr 4:2:0'})[f['out.pixelformat']] || f['out.linkformat']], [t('signal.connector'), f['out.connector']],
      [t('signal.driver'), f['out.driver']], [t('signal.converter'), f['tv.converter']]]],
  ].map(([title, why, some]) => [title, why, some.filter(r => r[1])]);
}

const FORMATS = {...DV_MODES, hdr10plus: 'HDR10+', hdr10: 'HDR10', hlg: 'HLG'};
/** The one of them that goes out now */
const isOut = (id, f) => id === ({pq: 'hdr10', hlg: 'hlg', hdr10plus: 'hdr10plus',
  dv: dvMode(f['dv.transport'], f['dv.vsif'])})[f['out.signal']];
const WHY = {off: 'formats.off', std: 'formats.std'};
/** Each kind of HDR, whether the screen takes it, and why it does not go out where there is something that decides it */
function formats(told) {
  return el('section', {class: 'formats'}, el('h3', {text: t('formats')}), el('p', {class: 'cap', text: t('formats.why')}),
    el('div', {class: 'group'}, ...told.formats.map(([id, takes, why]) => {
      const out = told.plays && isOut(id, told.facts), text = [out && t('formats.now'),
        why && (WHY[why] ? t(WHY[why]) : code('dv', why))].filter(Boolean).join('. ') || t(takes ? 'formats.yes' : 'formats.no');
      return el('div', {class: 'row'}, el('span', {class: out ? 'ok w' : takes ? 'ok' : 'ok yet'}, icon(takes ? 'tick' : 'x')),
        el('span', {class: 'm'}, el('b', {text: FORMATS[id] || id, dir: 'ltr'}), el('small', {text})));
    })));
}

/** The name of the last film, and how long ago it ended */
export const lastFilm = all => [all.title, ago(Date.now() / 1000 - all.ago)].filter(Boolean).join(', ');
const FEW = 8; // of what happened, at first
/**
 * What is done with the picture now, and what has happened since the film began, or to the last one after its end, each with its
 * reason: said by the TV, in its language. What the film does with its own picture is no fault, and has another colour
 */
function happened(f, all, whole, open) {
  const over = all?.now === false, some = all?.lines || [], shown = whole ? some : some.slice(0, FEW);
  const lines = [!over && f['now.what'] && [t('now'), '', f['now.what'], (!f['now.since'] || f['now.code'] === 'guistep') && f['now.why']],
    ...shown.map(([second, kind, , text, why]) => [hms(second * 1000), kind, text, why])].filter(Boolean);
  return (over || lines.length > 0) && el('section', {class: 'formats happened'},
    el('h3', {text: t(over ? 'signal.last' : 'signal.happened')}),
    el('p', {class: 'cap', dir: 'auto', text: over ? lastFilm(all) : t('signal.happened.why')}),
    lines.length ? el('div', {class: 'group'}, ...lines.map(([when, kind, text, why]) =>
      el('div', {class: kind === 'shape' ? 'row shape' : 'row'}, el('span', {class: 'num', text: when}),
        el('span', {class: 'm', dir: 'auto'}, el('b', {text}), why && el('small', {text: why})))))
      : el('p', {class: 'soft', text: t('f.sum.ok')}),
    shown.length < some.length && el('div', {class: 'acts'},
      button({name: `${t('meter.more')} (${num(some.length - shown.length)})`, class: 'btn', run: open})));
}

function raw(told) {
  const words = Object.entries(told.facts).map(([k, v]) => `${k}: ${v}`).join('\n');
  const hex = (told.edid || '').replace(/(.{32})/g, '$1\n').trim(), text = `${words}${hex ? `\n\nEDID\n${hex}` : ''}\n`;
  return [el('div', {class: 'acts'}, button({name: t('copy'), icon: 'report', class: 'btn', run: () => copy(text)}),
    button({name: t('keep'), icon: 'save', class: 'btn', run: () => keepFile('hades-signal.txt', [text], 'text/plain')})),
  el('pre', {class: 'log', tabindex: 0, dir: 'ltr', text})];
}

// A fresh request can precede the next publication. Let the first one catch that sample once, without blocking playback.
export const signalKey = () => JSON.stringify([currentFilm(), state.out, state.lost, state.phase]);
export async function readSignal(node, first) {
  const key = signalKey();
  const here = () => node.isConnected && !node.ownerDocument.hidden && state.phase === 'in' && !state.lost && key === signalKey();
  if (!here())
    return null;
  let answer = await pull('signal', undefined, here);
  if (first && answer?.pending && here()) {
    await new Promise(done => setTimeout(done, 750));
    if (here())
      answer = await pull('signal', undefined, here);
  }
  if (!here() || !answer?.facts || (answer.playback !== undefined && answer.playback !== (state.now?.playback || '')))
    return null;
  if (answer.plays && !answer.pending && ['starting', 'changing'].includes(state.out?.state))
    return null;
  return answer;
}

export function signal(shell) {
  let plain = true, told = null, all = null, whole = false;
  const inside = el('div', {class: 'signal'}), pick = seg(t('signal'), [['yes', t('signal.plain')], ['no', t('signal.raw')]], id => {
    plain = id === 'yes';
    paint();
  }, 'yes');
  const rest = () => {
    whole = true;
    paint();
  };
  const paint = () => fill(inside, [plain, told, all?.now, all?.title, all?.lines, whole], () => {
    const wait = (!told || told.pending) && el('p', {class: 'soft', text: t('screen.wait')});
    if (!told)
      return wait;
    if (!plain)
      return [wait, ...raw(told)];
    const f = told.facts, v = verdict(f), fix = f['fix.setting'];
    return [v.head && note('', el('b', {text: v.head, dir: 'auto'}), v.text && el('p', {text: v.text}), v.whose && !v.good
      && el('p', {class: 'small', text: v.whose}),
      v.todo && el('p', {text: v.todo}), fix && button({name: t('signal.fix', {name: f['fix.name'] || ''}), class: 'link', run: async () => {
        const all = await settingsList(), one = all?.all.find(s => s[0] === fix);
        shut();
        shell.open('settings', one ? `${all.cats[one[1]][0]}/${fix}` : undefined);
      }})),
    f['out.differs'] && note('', el('p', {text: f['out.differs'], dir: 'auto'})),
    wait || (!told.plays && !told.playback && el('p', {class: 'soft', text: t('signal.nothing')})),
    !told.pending && happened(f, all, whole, rest),
    el('div', {class: 'three'}, ...rows(f, told.plays).filter((_, i) => !told.pending || !i).map(([title, why, some]) =>
      el('section', {}, el('h3', {text: title}), why && el('p', {class: 'cap', text: why}),
      el('dl', {class: 'facts num'}, ...some.map(([name, value]) => el('div', {}, el('dt', {text: name}), el('dd', {text: value, dir: 'auto'}))))))),
    told.formats?.length > 0 && formats(told)];
  });
  let key = signalKey();
  const stop = watch(() => {
    const next = signalKey();
    if (next !== key) {
      key = next;
      told = all = null;
      whole = false;
      paint();
    }
  });
  sheet(t('signal.title'), [pick.node, inside], stop).classList.add('large');
  paint();
  // Renew before the three-second reader expires. Do not request any details while the sheet is hidden.
  every(2000, inside, async () => {
    told = await readSignal(inside, !told);
    all = told && await pull('happened', 0, () => inside.isConnected) || all;
    if (inside.isConnected)
      paint();
  });
}
