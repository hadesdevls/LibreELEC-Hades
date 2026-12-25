// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The page without the bars of the browser, for a phone that cannot have it as an app: browsers install only what comes
// over https, and Hades is an address of the home. A browser lets a page do it only when somebody touches it: with the
// first touch each time that it opens. Who leaves it is left alone until the page opens again.
const STORE = 'hades-web-whole';
/** Whether this browser can: an iPhone cannot, and has it as an app */
export const canBeWhole = () => document.fullscreenEnabled && !matchMedia('(display-mode: standalone)').matches;
export function wanted() {
  try {
    return localStorage.getItem(STORE) === '1';
  } catch {
    return false;
  }
}

let entering = false;
/** Whether it is without them, or about to be: the browser takes a moment */
export const isWhole = () => !!document.fullscreenElement || entering;
const enter = () => {
  if (isWhole())
    return;
  entering = true;
  document.documentElement.requestFullscreen({navigationUI: 'hide'}).catch(() => {}).finally(() => entering = false);
};
export function whole(on) {
  try {
    localStorage.setItem(STORE, on ? '1' : '0');
  } catch { /* (only until it is closed) */ }
  if (on)
    enter();
  else if (document.fullscreenElement)
    document.exitFullscreen().catch(() => {});
}

// (a finger that goes up is what counts as a touch, also where the page keeps the click for itself)
if (wanted() && canBeWhole())
  addEventListener('pointerup', enter, {once: true, capture: true});
