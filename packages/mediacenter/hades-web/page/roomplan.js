// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The room of the speakers (room3d.js), flat and from above: for a browser that cannot draw it in three dimensions, and for
// whoever asked for less movement. The same boxes, in the same places and seen by the same camera, so that everything else
// of the picture (names, what is under a finger, the way to a speaker) is the same in both.
import {solids, outline, KINDS, LISTENER, RIM, ROOM, PAST} from './room3d.js';

const {CLOTH, SPEAKER, SUB, ABOVE, SCREEN, STEM, WOOD, METAL} = KINDS;
const INKS = {[CLOTH]: ['#47474b', '#58585d'], [SPEAKER]: ['#26272b', '#45474e'], [SUB]: ['#26272b', '#45474e'], [ABOVE]: ['#2b2c31', '#4b4d55'],
  [SCREEN]: ['#0d0e11', '#17181d'], [WOOD]: ['#1b1b1d', '#29292c'], [METAL]: ['#1c1d20', '#2b2c30']};
const TURN = 2 * Math.PI;

/** As room3d(): furnish() with what stands there, and draw() each time */
export function roomplan(canvas) {
  const x = canvas.getContext('2d');
  let boxes = [], speakers = [], kinds = [];
  /** A colour with the light of the look (worn()): ours is 1 in each */
  const warm = (own, part) => `rgb(${[255, 216, 166].map((v, i) => Math.min(255, Math.round(v * Math.min(own[i], 1.4) ** .45)))
    .join(' ')}/${part.toFixed(3)})`;
  const draw = ({corners}) => {
    x.beginPath();
    corners.forEach(([a, b], i) => i ? x.lineTo(a, b) : x.moveTo(a, b));
    x.closePath();
  };
  return {
    furnish(list, how) {
      [speakers, kinds] = [list, how];
      boxes = solids(list).filter(one => one[7] !== STEM).sort((a, b) => a[2] + a[6] - b[2] - b[6]);
    },
    film() {},
    draw({heard, view, chosen = -1, near = 1, from = [0, 0], fade = 1, worn = [1, 1, 1], lamp = 0}) {
      const size = [canvas.width, canvas.height], at = p => view.seen(p).map((v, i) => v * size[i]);
      const unit = at([1, 0, 0])[0] - at([0, 0, 0])[0], me = at([...LISTENER, 0]), rim = RIM * unit;
      const pool = (middle, far, ...stops) => {
        const all = x.createRadialGradient(...middle, 0, ...middle, far);
        stops.forEach(([where, color]) => all.addColorStop(where, color));
        x.fillStyle = all;
      };
      x.setTransform(1, 0, 0, 1, 0, 0);
      x.globalAlpha = 1;
      x.clearRect(0, 0, ...size);
      x.globalAlpha = fade;
      x.save();
      // the floor, with the light of the room over the middle of it
      const [left, top] = at([-ROOM[0], ROOM[1], 0]), [right, foot] = at([ROOM[0], -ROOM[1], 0]);
      x.beginPath();
      x.roundRect(left, top, right - left, foot - top, unit * .06);
      const lit = .55 + .45 * lamp;
      pool(me, unit * 1.5, [0, `rgb(${47 * lit} ${47 * lit} ${49 * lit})`], [1, `rgb(${23 * lit} ${23 * lit} ${24 * lit})`]);
      x.fill();
      x.strokeStyle = '#ffffff1c';
      x.lineWidth = unit * .008;
      x.stroke();
      x.clip();
      x.strokeStyle = '#0000003d';
      x.lineWidth = unit * .006;
      // (the joints of its stone, where the other has them)
      for (const [step, of] of [[.56, 0], [.50, 1]])
        for (let k = -1; k <= 1; ++k) {
          const side = of ? [ROOM[0], k * step] : [k * step, ROOM[1]], end = of ? [-ROOM[0], k * step] : [k * step, -ROOM[1]];
          x.beginPath();
          x.moveTo(...at([...side, 0]));
          x.lineTo(...at([...end, 0]));
          x.stroke();
        }
      // the carpet
      x.beginPath();
      x.arc(...me, rim, 0, TURN);
      pool(me, rim, [0, `rgb(${62 * lit} ${61 * lit} ${66 * lit})`], [1, `rgb(${50 * lit} ${49 * lit} ${54 * lit})`]);
      x.fill();
      // what sounds, over the floor
      x.globalCompositeOperation = 'lighter';
      const level = i => kinds[i] ? 0 : heard[i * PAST] / 255;
      speakers.forEach((s, i) => {
        const loud = level(i), way = [LISTENER[0] - s.at[0], LISTENER[1] - s.at[1]], long = Math.hypot(...way) || 1;
        if (loud <= 0)
          return;
        const middle = at([s.at[0] + way[0] / long * .10, s.at[1] + way[1] / long * .10, 0]), far = unit * (.16 + .62 * loud);
        pool(middle, far, [0, warm(worn, .50 * loud)], [.45, warm(worn, .17 * loud)], [1, warm(worn, 0)]);
        x.beginPath();
        x.arc(...middle, far, 0, TURN);
        x.fill();
      });
      // the edge of the carpet, brighter towards where the sound comes from
      const some = Math.min(Math.hypot(...from), 1), towards = Math.atan2(-from[1], from[0]), PARTS = 24;
      x.strokeStyle = warm(worn, .22);
      if (some > .02 && x.createConicGradient) {
        x.strokeStyle = x.createConicGradient(towards, ...me);
        for (let k = 0; k <= PARTS; ++k)
          x.strokeStyle.addColorStop(k / PARTS, warm(worn, .16 + .80 * some * (.5 + .5 * Math.cos(k / PARTS * TURN)) ** 3));
      }
      x.lineWidth = unit * .014;
      x.beginPath();
      x.arc(...me, rim, 0, TURN);
      x.stroke();
      x.globalCompositeOperation = 'source-over';
      const mine = speakers[chosen];
      if (mine) {
        const way = [mine.at[0] - LISTENER[0], mine.at[1] - LISTENER[1]], long = Math.hypot(...way);
        const on = r => at([LISTENER[0] + way[0] / long * r, LISTENER[1] + way[1] / long * r, 0]);
        const [a, b] = [on(RIM + .02), on(Math.max(long - .20, RIM + .021))], all = x.createLinearGradient(...a, ...b);
        all.addColorStop(0, warm(worn, .12 * near));
        all.addColorStop(1, warm(worn, .9 * near));
        x.strokeStyle = all;
        x.lineWidth = unit * .012;
        x.beginPath();
        x.moveTo(...a);
        x.lineTo(...b);
        x.stroke();
      }
      x.restore();
      // what stands in it: each box, and the side of it that looks up
      x.lineJoin = 'round';
      for (const one of boxes) {
        const made = one[7], who = one[10], own = [SPEAKER, SUB, ABOVE].includes(made), kind = own ? kinds[who] : 0, round = one[3] * unit * .8;
        const loud = own ? level(who) : 0, inks = own && who === chosen ? ['#6b5a41', '#ecd0a2'] : INKS[made];
        x.globalAlpha = fade * (kind === 2 ? .42 : 1);
        x.shadowColor = '#000000a0';
        x.shadowBlur = kind ? 0 : unit * .05;
        x.shadowOffsetY = kind ? 0 : unit * .015;
        x.lineWidth = round;
        [x.fillStyle, x.strokeStyle] = [inks[0], inks[0]];
        const slim = one.with(4, one[4] - one[3] * .4).with(5, one[5] - one[3] * .4).with(6, one[6] - one[3] * .4);
        draw(outline(view, size, slim));
        if (kind) {
          // (only the receiver knows what it plays)
          x.lineWidth = unit * .012;
          x.strokeStyle = inks[1];
          x.stroke();
          continue;
        }
        x.fill();
        x.stroke();
        x.shadowColor = '#0000';
        const upper = slim.with(2, one[2] + slim[6] * .98).with(6, slim[6] * .02);
        draw(outline(view, size, made === ABOVE ? slim : upper));
        [x.fillStyle, x.strokeStyle] = [inks[1], inks[1]];
        x.lineWidth = round * .6;
        x.fill();
        x.stroke();
        if (loud > 0) {
          x.fillStyle = warm(worn, .85 * loud);
          x.fill();
        }
      }
      x.shadowColor = '#0000';
      x.globalAlpha = 1;
    },
    end() {}
  };
}
