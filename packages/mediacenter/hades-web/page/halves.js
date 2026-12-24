// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The picture with the calibration of the screen and without it, half of the screen each: for the panel of the files
// (calibration.js) and for the test pictures (picture.js).
import {state, order} from './link.js';
import {toggle} from './kit.js';
import {t} from './text.js';

let half = null, beat = 0;
/** For as long as one of the panels that show it is there: the player forgets it by itself a few seconds later */
async function pulse() {
  if (!half?.isConnected || !['applied', 'loading'].includes(state.lut?.now?.s)) {
    half = null;
    return order('calibrationhalf', 0);
  }
  await order('calibrationhalf', 1);
  beat = setTimeout(pulse, 3000);
}
export function halves() {
  const one = toggle({name: t('lut.half'), run: on => {
    half = on ? one.node : null;
    clearTimeout(beat);
    one.set({on, help: t('lut.half.why')});
    pulse();
  }});
  return {node: one.node, update() {
    const can = state.lut?.now?.s === 'applied', on = half === one.node || !!state.lut?.half;
    one.set({on: on && can, off: !can, help: can ? t('lut.half.why') : t('lut.half.not')});
  }};
}
