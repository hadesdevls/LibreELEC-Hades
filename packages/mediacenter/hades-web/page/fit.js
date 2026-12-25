// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The shape of the screen: for a projector whose screen is wider than the picture that it sends, and for a screen with an
// edge that is not seen. The whole picture that goes out is drawn, with the film in it as it is now, where the menus go
// and where a subtitle is; what falls outside of the screen is striped. A finger moves the drawing at once, and the TV a moment after.
import {el, set, fill, hide, button} from './dom.js';
import {state, order} from './link.js';
import {seg, pills, slider, toggle, part, note, cap, num, drawing, last, INK} from './kit.js';
import {analyser, screen, READ_MS} from './meters.js';
import {failed} from './display.js';
import {help} from './setting.js';
import {t} from './text.js';

const EDGES = ['top', 'bottom', 'left', 'right'], WHOLE = [0, 0, 1000, 1000];

// ------------------------------------------------------------------------------------------- the numbers
// A part of the picture that goes out is [left, top, right, bottom], in thousandths of it; frame: its width and its
// height, and the part of it that Kodi is calibrated to.

/** The part that a screen of that shape shows (xbmc/windowing/ScreenShape.h of Kodi, which says the last word) */
export function seen({shape, at, top, bottom, left, right}, [w, h, ...of]) {
  let [x1, y1, x2, y2] = of.length ? of : WHOLE;
  x1 += left * 10;
  y1 += top * 10;
  x2 -= right * 10;
  y2 -= bottom * 10;
  const wide = (x2 - x1) * w, high = (y2 - y1) * h, ratio = shape / 100;
  if (shape && wide / high < ratio) {
    const out = (high - wide / ratio) / h;
    y1 += at === 1 ? 0 : at === 2 ? out : out / 2;
    y2 = y1 + wide / ratio / h;
  } else if (shape) {
    const out = (wide - high * ratio) / w / 2;
    x1 += out;
    x2 -= out;
  }
  return [x1, y1, x2, y2];
}
/** Something as wide as that by its height, whole and as large as it can be in the middle of a part */
export function within(ratio, [x1, y1, x2, y2], [w, h]) {
  const wide = (x2 - x1) * w, high = (y2 - y1) * h;
  const x = Math.max(0, wide - high * ratio) / w / 2, y = Math.max(0, high - wide / ratio) / h / 2;
  return [x1 + x, y1 + y, x2 - x, y2 - y];
}
/** As the TV writes it, in every language */
export const shown = v => `${(v / 100).toFixed(2)}:1`;

// ------------------------------------------------------------------------------------------- the page

export function fit(shell, node, have) {
  // moved: what a finger did, until the player has had time to do it
  let now = null, moved = {}, until = 0, place = null, frame = [16, 9], sends = [];
  const held = () => performance.now() < until || sends.some(send => send.waits()), became = () => state.lut?.hand?.screen?.s;
  // (a film of native Dolby Vision that does not go inside at its own size)
  const stays = () => became() === 'stays' || became() === 'stayssmooth';
  const values = () => ({...Object.fromEntries(now.values.map(v => [v.k, v.v])), ...held() ? moved : {}});
  const touch = change => {
    moved = {...held() ? moved : {}, ...change};
    until = performance.now() + 1500;
    fill(wrong, true, () => null);
    rest();
    paint();
  };
  const rest = () => {
    clearTimeout(rest.then);
    rest.then = setTimeout(paint, 1550);
  };
  const put = async (name, v) => {
    const came = await order('handput', [`screen.${name}`, v ? String(v) : '']);
    if (came !== 'done')
      until = 0;
    return failed(came);
  };

  // ---- the drawing
  const eyes = analyser(node), view = screen({meters: eyes}), menus = el('div', {class: 'menus'}, el('span', {text: t('fit.menus')}));
  const words = el('div', {class: 'words', 'aria-hidden': 'true', text: t('fit.words')});
  const lines = drawing(t('fit.title'), () => frame[1] / frame[0], (x, w, h) => {
    if (!now)
      return;
    const [x1, y1, x2, y2] = seen(values(), now.frame).map((v, i) => v / 1000 * (i % 2 ? h : w));
    x.save();
    x.beginPath();
    x.rect(0, 0, w, h);
    x.rect(x1, y1, x2 - x1, y2 - y1);
    x.clip('evenodd');
    x.fillStyle = '#000000b0';
    x.fillRect(0, 0, w, h);
    x.beginPath();
    x.strokeStyle = `${INK.light}8c`;
    x.lineWidth = 2;
    for (let i = -h; i < w; i += 11) {
      x.moveTo(i, h);
      x.lineTo(i + h, 0);
    }
    x.stroke();
    x.restore();
    x.strokeStyle = INK.paper;
    x.lineWidth = 2.5;
    x.strokeRect(x1 + 1.25, y1 + 1.25, Math.max(0, x2 - x1 - 2.5), Math.max(0, y2 - y1 - 2.5));
  });
  eyes.add({every: READ_MS, show: one => {
    place = one?.at || null;
    paint();
  }});
  const put4 = (one, [x1, y1, x2, y2]) =>
    Object.assign(one.style, {left: x1 / 10 + '%', top: y1 / 10 + '%', width: (x2 - x1) / 10 + '%', height: (y2 - y1) / 10 + '%'});
  /** Where the film is: as the player has it; and while a finger moves, where it will be */
  const film = part => {
    if (!place || !held() || stays())
      return place?.slice(0, 4) || (stays() ? WHOLE : within(16 / 9, part, now.frame));
    const [x1, y1, x2, y2, ratio] = place, wide = (x2 - x1) * now.frame[0], high = (y2 - y1) * now.frame[1];
    const [l, u, r, d] = within(ratio, part, now.frame);
    // (with the bars that it carries, which stay out of the way)
    const bars = Math.max(0, (d - u) * (high / wide * ratio - 1)) / 2;
    return [l, u - bars, r, d + bars];
  };

  // ---- the shape
  const list = pills('', id => {
    touch({shape: +id});
    put('shape', +id);
  }), wrong = el('div', {role: 'status'}), typed = el('input', {type: 'text', inputmode: 'decimal', autocomplete: 'off', enterkeyhint: 'done',
    class: 'num', placeholder: '2.37'});
  typed.addEventListener('keydown', e => e.key === 'Enter' && typed.blur());
  typed.addEventListener('change', () => {
    const text = typed.value.trim().replace(',', '.').replace(/\s*:\s*1$/, ''), v = Math.round(Number(text) * 100);
    const good = !text || v >= now.least && v <= now.values[0].hi;
    fill(wrong, good, () => !good && note(t('fit.wrong')));
    if (good) {
      touch({shape: text ? v : 0});
      put('shape', text ? v : 0);
    }
  });
  list.node.classList.add('wraps');
  const where = el('div'), edges = el('div', {class: 'group sets'}), says = el('p', {class: 'cap', role: 'status'});
  const none = button({name: t('fit.back'), icon: 'undo', class: 'btn wide', run: () => {
    touch({shape: 0, at: 0, top: 0, bottom: 0, left: 0, right: 0, smaller: 0});
    order('handput', ['screen', '']).then(failed);
  }}), away = el('div'), native = el('div');
  let places = null, sides = {}, smaller = null;
  const make = () => {
    const [shape, at, top, bottom, left, right, small] = now.values, four = [top, bottom, left, right];
    set(list.node, {'aria-label': shape.n});
    fill(where, [at.n, at.h, now.at], () => [el('h4', {text: at.n, dir: 'auto'}), (places = seg(at.n, now.at.map((n, i) => [i, n]), id => {
      touch({at: +id});
      put('at', +id);
    })).node, cap(at.h)]);
    fill(edges, four.map(v => [v.n, v.h, v.hi]), () => four.map((v, i) => {
      const send = sends[i] = last(to => put(v.k, to));
      const one = sides[v.k] = slider({name: v.n, min: 0, max: v.hi, step: .1, words: n => `${num(n, 1)} %`, run: n => {
        n = +n.toFixed(1);
        touch({[v.k]: n});
        send(n).then(rest);
      }});
      return el('div', {class: 'set', 'data-id': v.k}, one.node, i === 0 && help(v.h));
    }));
    fill(native, [small?.n, small?.h], () => small && el('div', {class: 'group'}, el('div', {class: 'set', 'data-id': small.k},
      (smaller = toggle({name: small.n, run: on => {
        touch({smaller: +on});
        put('smaller', +on);
      }})).node, help(small.h))));
  };
  const key = el('ul', {class: 'lines'}, el('li', {}, el('i', {class: 'k-in'}), el('span', {text: t('fit.in')})),
    el('li', {}, el('i', {class: 'k-out'}), el('span', {text: t('fit.out')})),
    el('li', {}, el('i', {class: 'k-menus'}), el('span', {text: t('fit.menus')})));
  const picture = el('div', {class: 'frame', dir: 'ltr'}, view.node, menus, lines.node, words);
  node.append(el('div', {class: 'wide2 fits'}, el('div', {}, picture, key, says, away),
    el('div', {}, part(t('fit.which'), list.node, el('label', {class: 'lit'}, el('span', {text: t('fit.other')}),
      el('span', {class: 'in'}, typed, el('small', {text: ': 1'}))), wrong, cap(t('fit.other.why')), where),
    part(t('fit.edges'), edges), native, el('section', {}, none))));

  function paint() {
    if (!now)
      return;
    const v = values(), part = seen(v, now.frame), [w, h] = frame = now.frame, playing = state.now?.s !== 'none';
    const sold = [...new Set([...now.sold, ...v.shape ? [v.shape] : []])].sort((a, b) => a - b);
    list.set([[0, now.whole], ...sold.map(one => [one, shown(one)])], v.shape);
    if (document.activeElement !== typed)
      typed.value = v.shape && !now.sold.includes(v.shape) ? (v.shape / 100).toFixed(2) : '';
    hide(where, !v.shape);
    places.set(v.at);
    for (const k of EDGES)
      sides[k].set({value: v[k]});
    const own = film(part), any = v.shape || EDGES.some(k => v[k]);
    hide(view.node, !playing);
    // (with a film in it, only where they go, and only when that is not all of the screen)
    const inside = within(w / h, part, now.frame), same = inside.every((one, i) => Math.abs(one - part[i]) < 2);
    menus.classList.toggle('only', playing);
    hide(menus, playing && same);
    hide(key.lastChild, !playing || same);
    hide(words, !playing);
    put4(view.node, own);
    put4(menus, inside);
    // (as high as Kodi has them unless somebody moved them: 5 % of the picture over the edge)
    Object.assign(words.style, {left: part[0] / 10 + '%', width: (part[2] - part[0]) / 10 + '%', bottom: (1050 - part[3]) / 10 + '%'});
    lines.paint();
    const size = [(part[2] - part[0]) * w / 1000, (part[3] - part[1]) * h / 1000].map(n => num(Math.round(n)));
    const text = any ? t('fit.size', {w: size[0], h: size[1], of: `${num(w)} × ${num(h)}`}) : t('fit.none', {of: `${num(w)} × ${num(h)}`});
    set(says, {text});
    lines.tell(text);
    hide(native, !any);
    smaller?.set({on: v.smaller});
    const why = {stays: 'fit.stays', smaller: 'fit.smaller', stayssmooth: 'fit.notsmooth'}[became()];
    fill(away, [why], () => why && note(t(why)));
    hide(none, !any);
  }
  return () => {
    const told = have.now()?.screen;
    if (told && told !== now) {
      now = told;
      make();
    }
    paint();
  };
}
