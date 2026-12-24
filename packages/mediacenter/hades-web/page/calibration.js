// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The calibration of the screen: the files that a meter and its program made, the one of each kind of film, what became
// of it in the film that plays, and with and without it on the screen. The player looks at a file before it keeps it, and
// says of each one what it is (WebCalibration.cpp).
import {el, set, fill, hide, button, icon, sheet, shut, say} from './dom.js';
import {state, order, pull, send} from './link.js';
import {row, toggle, seg, radios, radio, note, cap, num, size, drawing, line, INK, pickFile, readFile} from './kit.js';
import {control, putSetting, help} from './setting.js';
import {halves} from './halves.js';
import {advanced} from './look.js';
import {follow} from './tracks.js';
import {t} from './text.js';

// (as Kodi takes one: Orders.h, MOST_LUT)
const MOST = 16 << 20;
const ENDS = '.cube,.3dl,.cal,.3dlut,.clf', INKS = ['#FF8E80', '#8FD6A0', '#86B6FF'];
const SIGNALS = {sdr: 'SDR', pq: 'HDR (PQ)', hlg: 'HLG'}, CURVES = [['matrix-2.4', 'Gamma 2.4'], ['matrix-2.2', 'Gamma 2.2'],
  ['matrix-pq', 'PQ']];
const KIND = {sdr: 'lut.sdr', hdr: 'lut.hdr'}, USE = {sdr: 'lut.use.sdr', hdr: 'lut.use.hdr'};
const words = came => ({level: t('no.level'), busy: t('no.busy'), nothing: t('save.no'), not: t('set.not'), late: ''})[came] ?? t('lost');
const done = came => came === 'done' || say(words(came));

/** What it is, in a line: 33 × 33 × 33, SDR, BT.709 */
const about = f => f.bad ? t('lut.bad') : f.kind === undefined ? size(f.size) : [f.points && `${f.points} × ${f.points} × ${f.points}`,
  f.curve && t('lut.curve', {n: num(f.curve)}), SIGNALS[f.signal], f.gamut].filter(Boolean).join(', ');
const fits = (f, kind) => !f.bad && (kind === 'sdr' ? !['pq', 'hlg'].includes(f.signal) : !['sdr', 'hlg'].includes(f.signal));

// ------------------------------------------------------------------------------------------- what it does

/** The greys, from black to white, and how far each colour of them is moved, in hundredths of the signal */
function moved(greys) {
  const steps = greys.length / 3 - 1, by = (i, c) => greys[i * 3 + c] / 100 - 100 * i / steps;
  const most = Math.max(...greys.map((_, i) => Math.abs(by(Math.floor(i / 3), i % 3))));
  const scale = [1, 2, 5, 10, 20, 50, 100].find(s => s >= most) || 100, says = t('lut.greys.most', {n: num(most, most < 10 ? 1 : 0)});
  const drawn = drawing(`${t('lut.greys')}: ${says}`, .42, (x, w, h) => {
    const [l, r, top, low] = [44, w - 14, 14, h - 28], X = i => l + (r - l) * i / steps, Y = v => (top + low) / 2 - v / scale * (low - top) / 2;
    x.fillStyle = INK.ash;
    x.textBaseline = 'middle';
    x.textAlign = 'right';
    for (const v of [scale, 0, -scale]) {
      line(x, [[l, Y(v)], [r, Y(v)]], v ? INK.grid : INK.quiet, 1);
      x.fillText(v ? `${v > 0 ? '+' : '−'}${num(scale)}` : '0', l - 8, Y(v));
    }
    x.textBaseline = 'alphabetic';
    for (const [i, side] of [[0, 'left'], [steps / 2, 'center'], [steps, 'right']]) {
      x.textAlign = side;
      x.fillText(num(100 * i / steps), X(i), h - 8);
    }
    INKS.forEach((color, c) => line(x, Array.from({length: steps + 1}, (_, i) => [X(i), Y(by(i, c))]), color, 2.2, [[], [7, 4], [2, 4]][c]));
  });
  return el('div', {}, drawn.node, cap(most < .05 ? t('lut.greys.none') : `${t('lut.greys')}. ${says}.`));
}

// ------------------------------------------------------------------------------------------- one that comes

function tooLarge() {
  sheet(t('lut.large'), [el('p', {class: 'soft', text: t('lut.large.why', {most: size(16e6)})}),
    button({name: t('close'), class: 'btn on wide', autofocus: true, run: shut})]);
}
const wrong = {read: () => t('lut.why.read'), black: () => t('lut.why.black'), matrix: () => t('lut.why.matrix'), full: () => t('lut.why.full'),
  many: () => t('lut.why.many'), write: () => t('save.no')};
let coming = null; // {name, part, file, why, detail}: what the panel says of the one that comes, or came last
const follows = new Set();
const tell = now => {
  coming = now;
  follows.forEach(f => f());
};
/** Sends one, and says how it goes in the panel. \param what 'file', or which curve goes with the numbers of a matrix */
async function bring(bytes, name, what = 'file') {
  if (coming && 'part' in coming)
    return say(t('no.busy'));
  tell({name, part: 0});
  const came = await send('calibrationadd', bytes, [what, name], part => tell({name, part}));
  const why = came?.ok ? '' : came?.why ? wrong[came.why]?.() || t('save.no') : words(came);
  tell(why ? {name, why, detail: came?.d} : {name: came.file.f, file: came.file});
  // (somebody closed the panel meanwhile)
  if (!follows.size)
    say(why || t('lut.there', {name: came.file.f}));
}

// ------------------------------------------------------------------------------------------- the panel

/** \param first a File that was let go on the page */
export function calibration(shell, first) {
  let now = null, asked = '', cannot = false;
  const use = async (kind, name) => {
    if (done(await order('calibrationuse', [kind, name])) === true && name)
      say(t('lut.used', {name}));
  };
  const link = (name, to) => button({name, class: 'link', run: () => {
    shut();
    shell.open(...to);
  }});

  const is = el('div'), mine = el('p', {class: 'cap', dir: 'auto'}), came = el('div', {role: 'status'});
  const drop = el('button', {type: 'button', class: 'drop', on: {click: () => pickFile(ENDS, MOST, bring, tooLarge)}}, icon('send'),
    el('b', {text: t('lut.drop')}), el('small', {text: t('lut.drop.what')}));

  // ---- which one, for each kind of film
  const kinds = ['sdr', 'hdr'].map(kind => {
    const place = el('div');
    return {place, node: el('section', {}, el('h3', {text: t(KIND[kind])}), place, kind === 'hdr' && cap(t('lut.hdr.why'))), paint() {
      const {f = '', else: away} = now[kind], some = now.files.filter(one => fits(one, kind) || one.f === f && !away);
      // (somebody took it out of the folder by hand)
      const gone = f && !away && !some.some(one => one.f === f);
      const here = place.contains(document.activeElement);
      const other = fill(place, [some.map(one => [one.f, about(one)]), f, away], () => radios(t(KIND[kind]), [
        radio({name: t('lut.none'), help: t('lut.none.why'), on: !f, run: () => use(kind, '')}),
        (away || gone) && radio({name: f, help: t(gone ? 'lut.now.unreadable' : 'lut.else', {name: f}), on: true, run: () => {}}),
        ...some.map(one => radio({name: one.f, help: about(one), on: !away && one.f === f, run: () => use(kind, one.f)}))]));
      if (other && here)
        place.querySelector('[aria-checked=true]').focus();
    }};
  });

  // ---- to check it
  const whole = toggle({name: t('lut.on'), run: on => putSetting('videoscreen.hadeslut3d', String(on))}), sides = halves();
  const check = el('section', {}, el('h3', {text: t('lut.check')}), whole.node, sides.node,
    row({name: t('lut.patches'), help: t('lut.patches.why'), run: () => {
      shut();
      shell.open('picture', 'tests');
    }}).node, cap(t('lut.measure')));

  // ---- the files
  const files = el('div'), all = el('section', {}, el('h3', {text: t('lut.files')}), files);
  const file = f => {
    const inside = el('div', {class: 'opens', hidden: true}), ask = el('div');
    const head = row({name: f.f, help: about(f), 'aria-expanded': 'false', run: () => {
      // (what it does is drawn when somebody asks for it)
      if (!inside.firstChild)
        inside.append(...what());
      set(head.node, {'aria-expanded': String(inside.hidden)});
      hide(inside, !inside.hidden);
    }});
    // (also by another screen)
    const used = f.used || ['sdr', 'hdr'].some(kind => now[kind].f === f.f && !now[kind].else);
    const out = button({name: t('lut.out'), icon: 'x', class: 'btn wide', run: () => {
      fill(ask, 'sure', () => note(t(used ? 'lut.out.used' : 'lut.out.sure'), el('div', {class: 'acts'},
        button({name: t('cancel'), class: 'btn', run: () => fill(ask, '', () => null)}),
        button({name: t('lut.out'), class: 'btn on', run: async () => done(await order('calibrationout', f.f))}))));
      ask.querySelector('button').focus();
    }});
    const what = () => [f.title && el('p', {class: 'cap', text: f.title, dir: 'auto'}),
      f.bad && el('p', {class: 'cap', lang: 'en', dir: 'ltr', text: f.bad}), f.greys && moved(f.greys), cap(size(f.size)), out, ask].filter(Boolean);
    return el('div', {class: 'opener'}, head.node, inside);
  };

  // ---- the numbers of a matrix
  const numbers = el('textarea', {rows: 3, spellcheck: 'false', autocapitalize: 'off', autocomplete: 'off', dir: 'ltr', class: 'num',
    'aria-label': t('lut.matrix.numbers'), placeholder: '1 0 0\n0 1 0\n0 0 1'});
  let curve = CURVES[0][0];
  const clips = el('div'), title = el('input', {type: 'text', maxlength: 60, autocomplete: 'off', 'aria-label': t('lut.matrix.name'),
    placeholder: t('lut.matrix.name')});
  /** The nine of them, as the player reads them (DisplayLutMatrix.h, ParseMatrix()); it says the last word */
  const nine = () => {
    let text = numbers.value.replace(/#[^\n]*/g, ' ').replace(/[[\](){};]/g, ' ');
    if (!text.includes('.') && [9, 12].includes(text.trim().split(/\s+/).length))
      text = text.replaceAll(',', '.');
    const all = text.split(/[\s,]+/).filter(Boolean).map(Number), wide = all.length / 3;
    return [3, 4].includes(wide) && all.every(Number.isFinite) ? [0, 1, 2].map(r => all.slice(r * wide, r * wide + 3)) : null;
  };
  const make = button({name: t('lut.matrix.make'), class: 'btn wide', disabled: true, run: () =>
    bring(new TextEncoder().encode(numbers.value), title.value.trim() || t('lut.matrix.short'), curve)});
  numbers.addEventListener('input', () => {
    const all = nine(), over = !!all?.some(r => r[0] + r[1] + r[2] > 1.0005);
    set(make, {disabled: !all});
    fill(clips, [over], () => over && note(t('lut.matrix.clips')));
  });
  const ways = el('div', {class: 'opens', hidden: true}, cap(t('lut.matrix.why')), el('div', {class: 'find'}, numbers), clips,
    el('p', {class: 'cap', text: t('lut.matrix.curve')}), seg(t('lut.matrix.curve'), CURVES, id => curve = id, curve).node,
    el('div', {class: 'find'}, title), make);
  const head = row({name: t('lut.matrix'), help: t('lut.matrix.short.why'), 'aria-expanded': 'false', run: () => openWays(ways.hidden)});
  const openWays = yes => {
    hide(ways, !yes);
    set(head.node, {'aria-expanded': String(yes)});
  };

  // ---- what only somebody who knows changes
  const more = button({name: '', class: 'link', run: () => {
    advanced.use(!advanced.on());
    paint();
  }}), deep = el('div');
  let settings = [];
  const other = el('section', {}, el('h3', {text: t('lut.other')}), el('div', {class: 'opener'}, head.node, ways), more, deep);

  const cards = el('div', {class: 'cards', hidden: true}, ...kinds.map(k => k.node), check, all, other);

  /** What became of it in the film that plays: where it cannot act, why, and what can be done about it */
  const reasons = {applied: n => t('lut.now.applied', {name: n.f}), tvled: () => t('lut.now.tvled'), maps: () => t('lut.now.maps'),
    prime: () => t('lut.now.prime'), other: n => t('lut.now.other', {name: n.f}), unreadable: n => t('lut.now.unreadable', {name: n.f}),
    gpu: n => t('lut.now.gpu', {name: n.f}), loading: n => t('lut.now.loading', {name: n.f})};
  const tellNow = () => {
    if (cannot)
      return;
    const n = state.lut?.now || {}, on = state.lut?.on, some = state.lut?.sdr?.f || state.lut?.hdr?.f;
    fill(is, [n, on, some], () => {
      if (!on && some)
        return note(t('lut.now.none'));
      const said = reasons[n.s]?.(n);
      if (n.s === 'applied')
        return el('p', {class: 'done', text: said, dir: 'auto'});
      return said && note(said, ...n.s === 'maps' ? [' ', link(t('lut.now.adapt'), ['settings', 'system.hdr/videoscreen.hadeshdr10adapt'])] : [],
        n.d && advanced.on() && el('small', {lang: 'en', dir: 'ltr', text: n.d}));
    });
  };
  const tellComing = () => {
    const c = coming;
    fill(came, [c?.name, c && 'part' in c, c?.file?.f, c?.why, c?.detail], () => {
      if (!c)
        return null;
      if (c.why)
        return note(c.why, c.detail && el('small', {lang: 'en', dir: 'ltr', text: c.detail}));
      if (!c.file)
        return el('div', {}, el('p', {text: t('lut.sending', {name: c.name}), dir: 'auto'}), el('progress', {max: 1, value: c.part}));
      const f = c.file, may = ['sdr', 'hdr'].filter(kind => fits(f, kind));
      return el('div', {class: 'came'}, el('b', {text: f.f, dir: 'auto'}), el('small', {text: about(f)}), moved(f.greys),
        el('p', {text: may.length > 1 ? t('lut.came.both') : t('lut.came')}),
        el('div', {class: 'acts'}, ...may.map(kind => button({name: t(USE[kind]), class: 'btn on', run: () => {
          tell(null);
          use(kind, f.f);
        }})), button({name: t('lut.later'), class: 'btn', run: () => tell(null)})));
    });
    const bar = came.querySelector('progress');
    if (bar)
      bar.value = c.part;
    if (c?.part === 1)
      bar?.removeAttribute('value');
    set(drop, {disabled: !!c && 'part' in c});
  };

  function paint() {
    if (!now)
      return;
    hide(cards, false);
    set(mine, {text: now.kept && now.display ? t('lut.of', {name: now.display}) : ''});
    hide(mine, !mine.textContent);
    kinds.forEach(k => k.paint());
    whole.set({on: now.on, off: !now.sdr.f && !now.hdr.f});
    sides.update();
    fill(files, [now.files, now.sdr, now.hdr], () => now.files.map(file));
    hide(all, !now.files.length);
    set(more, {'aria-expanded': String(advanced.on())});
    set(more.lastChild, {text: advanced.on() ? t('advanced.less') : t('advanced')});
    hide(deep, !advanced.on());
    fill(deep, now.more.map(s => [s.id, s.o]), () => (settings = now.more.map(s => {
      const one = control(s, v => putSetting(s.id, v));
      return {one, node: el('div', {class: 'set'}, one.node, help(s.h))};
    })).map(s => s.node));
    now.more.forEach((s, i) => settings[i].one.set(s));
  }

  const node = sheet(t('lut.title'), [el('p', {class: 'soft', text: t('lut.what')}), is, drop, came, mine, cards], () => {
    follows.delete(tellComing);
    if (coming && !('part' in coming))
      coming = null;
  });
  node.classList.add('large');
  follows.add(tellComing);
  follow(cards, async () => {
    tellNow();
    sides.update();
    // (asked for again when anything of it is another, from here or from the TV)
    const {n, on, sdr, hdr} = state.lut || {}, key = JSON.stringify([n, on, sdr, hdr, state.set?.n]);
    if (key === asked || state.lost)
      return;
    asked = key;
    const told = await pull('calibration');
    if (told?.files) {
      now = told;
      paint();
    } else if (cannot = told === 'nothing' || told === 'level') {
      hide(drop, true);
      fill(is, told, () => note(told === 'level' ? t('no.level') : t('lut.no')));
    } else
      asked = '';
  });
  tellComing();
  if (first)
    readFile(first, MOST, bring, tooLarge);
}
