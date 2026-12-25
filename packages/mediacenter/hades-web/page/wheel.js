// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The six colours of the film on a wheel, with those of the scene behind: one is dragged around for its hue, and away
// from the middle for how strong it is. What is grey stays grey: it is the middle, and nothing moves it.
import {el, set} from './dom.js';
import {state, order} from './link.js';
import {clamp, drawing, line, last, signed, INK} from './kit.js';
import {inSight} from './live.js';
import {side, paint} from './shape.js';
import {putSetting} from './setting.js';
import {t} from './text.js';

// (where the player has the middle of each one: degrees of ICtCp)
const COLOURS = [['red', 102, 'wheel.red'], ['yellow', 164, 'wheel.yellow'], ['green', 200, 'wheel.green'], ['cyan', 267, 'wheel.cyan'],
  ['blue', 310, 'wheel.blue'], ['magenta', 47, 'wheel.magenta']];
export const SATURATION = 'videoscreen.hadessat', HUE = 'videoscreen.hadeshue';
const FAR = .3; // of ICtCp: the edge of the wheel
const HALF = .52; // of the way to the edge, where a colour that nobody touched is

/** {node, wants, show(now): for an analyser; set(controls): the values, as the player says them} */
export function wheel() {
  const values = Object.fromEntries(COLOURS.map(([name]) => [name, [0, 0]]));
  let data = null, until = 0, place = null;
  const spots = [];
  const cells = Array.from({length: 4096}, (_, i) => {
    const [T, P] = side((i % 64 + .5) / 64 * .8, ((i >> 6) + .5) / 64 * .9);
    return [Math.atan2(P, T), Math.hypot(T, P), paint(Math.atan2(P, T) * 180 / Math.PI, Math.min(Math.hypot(T, P), .16))];
  });
  const at = (degrees, far) => {
    const a = degrees * Math.PI / 180;
    return [place.x + far * place.r * Math.cos(a), place.y - far * place.r * Math.sin(a)];
  };
  const graph = drawing(t('wheel'), w => w < 520 ? .86 : .62, (x, w, h) => {
    const r = Math.min(w, h) / 2 - 26;
    place = {x: w / 2, y: h / 2, r};
    // (each colour where it is, around)
    for (let i = 0; i < 72; ++i) {
      x.beginPath();
      x.arc(place.x, place.y, r + 9, -(i + 1.1) * 5 * Math.PI / 180, -i * 5 * Math.PI / 180);
      x.strokeStyle = paint(i * 5 + 2.5, .13);
      x.lineWidth = 7;
      x.stroke();
    }
    x.lineWidth = 1;
    for (const part of [HALF, 1]) {
      x.beginPath();
      x.arc(place.x, place.y, r * part, 0, 7);
      x.strokeStyle = INK.grid;
      x.stroke();
    }
    for (let i = 0; data && i < 4096; ++i) {
      const v = i % 2 ? data[i >> 1] & 15 : data[i >> 1] >> 4;
      if (!v)
        continue;
      const [a, far, ink] = cells[i], d = Math.min(far / FAR, 1) * r, size = 1.6 + far * 9;
      x.globalAlpha = .12 + v / 24;
      x.fillStyle = ink;
      x.beginPath();
      x.arc(place.x + d * Math.cos(a), place.y - d * Math.sin(a), size, 0, 7);
      x.fill();
    }
    x.globalAlpha = 1;
    COLOURS.forEach(([name, middle], i) => {
      const [strong, turned] = values[name], from = at(middle, HALF), to = at(middle + turned, HALF * (1 + strong / 100));
      line(x, [[place.x, place.y], to], '#ffffff30', 1);
      if (strong || turned)
        line(x, [from, to], INK.light, 2, [3, 3]);
      const one = spots[i];
      [one.style.left, one.style.top] = to.map(v => v + 'px');
      set(one, {'aria-valuenow': strong, 'aria-valuetext': t('wheel.says', {strong: signed(strong),
        turned: signed(turned)})});
    });
  });
  const send = last(async name => {
    const [strong, turned] = values[name];
    if (state.pic?.can)
      return order('trymany', `${SATURATION}${name}=${strong};${HUE}${name}=${turned}`);
    // (with nothing on, it is for every film, as any other value of the picture)
    if (await putSetting(SATURATION + name, String(strong)) === 'lost')
      return 'lost';
    return putSetting(HUE + name, String(turned));
  });
  const moves = (name, strong, turned) => {
    until = performance.now() + 1500;
    values[name] = [Math.round(clamp(strong, -100, 100)), Math.round(clamp(turned, -30, 30))];
    graph.paint();
    send(name);
  };
  const layer = el('div', {class: 'dots'});
  for (const [name, middle, called] of COLOURS) {
    const one = el('div', {class: 'dot big', role: 'slider', tabindex: 0, 'aria-label': t(called), 'aria-valuemin': -100,
      'aria-valuemax': 100});
    one.style.setProperty('--ink-of', paint(middle, .13));
    one.addEventListener('keydown', e => {
      const step = {ArrowUp: [2, 0], ArrowDown: [-2, 0], ArrowLeft: [0, 1], ArrowRight: [0, -1]}[e.key], [strong, turned] = values[name];
      if (!step && e.key !== 'Delete' && e.key !== 'Backspace')
        return;
      e.preventDefault();
      moves(name, ...step ? [strong + step[0], turned + step[1]] : [0, 0]);
    });
    one.addEventListener('pointerdown', e => {
      if (e.button)
        return;
      one.setPointerCapture(e.pointerId);
      const drag = q => {
        const r = graph.canvas.getBoundingClientRect(), dx = q.clientX - r.left - place.x, dy = place.y - (q.clientY - r.top);
        const turned = ((Math.atan2(dy, dx) * 180 / Math.PI - middle + 540) % 360) - 180, far = Math.hypot(dx, dy) / place.r / HALF;
        // (by the middle there is no side to look at: it only loses its colour)
        moves(name, (far - 1) * 100, far < .12 ? values[name][1] : turned);
      };
      one.addEventListener('pointermove', drag);
      for (const end of ['pointerup', 'pointercancel'])
        one.addEventListener(end, () => one.removeEventListener('pointermove', drag), {once: true});
    });
    one.addEventListener('dblclick', () => moves(name, 0, 0));
    spots.push(one);
  }
  layer.append(...spots);
  graph.node.append(layer);
  graph.node.classList.add('bend', 'wheel');
  return {node: graph.node, wants: () => inSight(graph.node) ? 4 : null, show(now) {
    data = now.state === 'on' && now.chart || null;
    graph.paint();
  }, set(controls) {
    if (performance.now() < until || send.waits())
      return;
    for (const [name] of COLOURS)
      values[name] = [SATURATION, HUE].map(id => +(controls.find(c => c.id === id + name)?.use ?? 0));
    graph.paint();
  }};
}
