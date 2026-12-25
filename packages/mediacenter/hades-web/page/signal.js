// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The signal, link by link: what the screen says that it takes, what Hades sends, and how the cable carries it. In plain
// words, with the reasons that the player information of the TV gives, or as it is read, to copy it.
import {el, fill, button, icon, sheet, shut} from './dom.js';
import {pull} from './link.js';
import {seg, note, every, copy, keepFile, some} from './kit.js';
import {settingsList} from './settings.js';
import {t, has, mode as nice} from './text.js';

/** A code of the player in words: f.<fact>.<code>, the same words that the TV has for it (signal_words.py) */
const code = (fact, value) => value ? [value, 'else'].map(one => `f.${fact}.${one}`).filter(has).map(key => t(key))[0] || value : '';

// Whose doing it is that something is less than the film has: said apart, for one is not mended as the other
const SCREEN = ['display', 'unread', 'nodv', 'edid', 'edidpart', 'invalid', 'legacy', 'lltarget', 'range', 'rate', 'noedid', 'nostatic', 'noeotf',
  'version'];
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

function rows(f) {
  const g = (n, unit) => n ? `${n} ${unit}` : '', sum = (...some) => some.filter(Boolean).join(', ');
  const colour = f['out.colour'] ||
    (f['out.colorspace'] === 'Default' ? t('signal.default') : f['out.colorspace']?.replace(/_/g, ' '));
  const deep = {dv: () => t('signal.depth.dv'), link: () => sum(t('tv.bits', {bits: f['out.depth']}), f['out.linkformat'],
    f['out.depthwhy'] ? code('depth', f['out.depthwhy']) : t('signal.driver.says')), upto: () => t('signal.depth.upto', {bits: f['out.depth']}),
  driver: () => t('signal.depth.driver')}[f['out.depthkind']]?.() || (f['out.depth'] ? t('tv.bits', {bits: f['out.depth']}) : '');
  const link = f['out.link'] === 'frl' ? sum('FRL', f['out.frllanes'] && t('signal.lanes', {n: f['out.frllanes'], speed: f['out.frlgbps']}))
    : f['out.link']?.startsWith('tmds') ? sum('TMDS', g(f['out.tmdsmhz'], 'MHz')) : f['out.link'] === 'dp' ? 'DisplayPort' : '';
  const range = f['tv.vrrmin'] && f['tv.vrrmin'] !== 'none' ? sum(`${f['tv.vrrmin']}${f['tv.vrrmax'] ? `-${f['tv.vrrmax']}` : ''} Hz`)
    : f['tv.vrrmin'] && t('signal.none');
  const signal = f['out.signal'] === 'dv' ? (f['dv.transport'] === 'lowlatency' ? 'Dolby Vision, Low-Latency' : 'Dolby Vision, Standard')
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
    [t('signal.hades'), t('signal.hades.why'), [
      [t('signal.film'), sum(f['sum.vbadge'], nice(f['video.size']))], [t('signal.picture'), signal], [t('tv.mode'), nice(f['out.mode'])],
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

const FORMATS = {'dv.std': 'Dolby Vision, Standard', 'dv.ll': 'Dolby Vision, Low-Latency', 'dv.old': 'Dolby Vision, HDMI 1.4b',
  hdr10plus: 'HDR10+', hdr10: 'HDR10', hlg: 'HLG'};
/** The one of them that goes out now */
const isOut = (id, f) => id === ({pq: 'hdr10', hlg: 'hlg', hdr10plus: 'hdr10plus',
  dv: f['dv.transport'] === 'lowlatency' ? 'dv.ll' : f['dv.vsif'] === 'hdmi14b' ? 'dv.old' : 'dv.std'})[f['out.signal']];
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

function raw(told) {
  const words = Object.entries(told.facts).map(([k, v]) => `${k}: ${v}`).join('\n');
  const hex = (told.edid || '').replace(/(.{32})/g, '$1\n').trim(), text = `${words}${hex ? `\n\nEDID\n${hex}` : ''}\n`;
  return [el('div', {class: 'acts'}, button({name: t('copy'), icon: 'report', class: 'btn', run: () => copy(text)}),
    button({name: t('keep'), icon: 'save', class: 'btn', run: () => keepFile('hades-signal.txt', [text], 'text/plain')})),
  el('pre', {class: 'log', tabindex: 0, dir: 'ltr', text})];
}

export function signal(shell) {
  let plain = true, told = null;
  const inside = el('div', {class: 'signal'}), pick = seg(t('signal'), [['yes', t('signal.plain')], ['no', t('signal.raw')]], id => {
    plain = id === 'yes';
    paint();
  }, 'yes');
  const paint = () => told && fill(inside, [plain, told], () => {
    if (!plain)
      return raw(told);
    const f = told.facts, v = verdict(f), fix = f['fix.setting'];
    return [v.head && note('', el('b', {text: v.head, dir: 'auto'}), v.text && el('p', {text: v.text}), v.whose && !v.good
      && el('p', {class: 'small', text: v.whose}),
      v.todo && el('p', {text: v.todo}), fix && button({name: t('signal.fix', {name: f['fix.name'] || ''}), class: 'link', run: async () => {
        const all = await settingsList(), one = all?.all.find(s => s[0] === fix);
        shut();
        shell.open('settings', one ? `${all.cats[one[1]][0]}/${fix}` : undefined);
      }})),
    f['out.differs'] && note('', el('p', {text: f['out.differs'], dir: 'auto'})),
    !told.plays && el('p', {class: 'soft', text: t('signal.nothing')}),
    el('div', {class: 'three'}, ...rows(f).map(([title, why, some]) => el('section', {}, el('h3', {text: title}), el('p', {class: 'cap', text: why}),
      el('dl', {class: 'facts num'}, ...some.map(([name, value]) => el('div', {}, el('dt', {text: name}), el('dd', {text: value, dir: 'auto'}))))))),
    told.formats?.length > 0 && formats(told)];
  });
  sheet(t('signal.title'), [pick.node, inside]).classList.add('large');
  every(3000, inside, async () => {
    const came = await pull('signal');
    if (came?.facts) {
      told = came;
      paint();
    }
  });
}
