// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// An order, and a word where it could not be: what this phone may not do says why, and who can. What an order is going to
// change is seen as soon as it is pressed, where the player only has to say yes.
import {clock, expect, order, position, state, watch} from './link.js';
import {buzz, say} from './dom.js';
import {t} from './text.js';

export function why(came, op) {
  switch (came) {
    case 'level':
      return t('no.level');
    case 'window':
      return t(state.focus?.needs === 3 ? 'no.picture' : 'no.settings');
    case 'question':
      return t('no.question');
    case 'busy':
      return t('no.busy');
    case 'nothing':
      if (op.startsWith('volume') || op === 'mute')
        return t('volume.theirs');
      return op.startsWith('text') ? t('write.none') : state.now?.s === 'none' ? t('now.none') : '';
    case 'lost':
      // (with no connection the page says so by itself)
      return state.lost || state.phase !== 'in' ? '' : t('no.sure');
  }
  return ''; // done
}

/** What the button says: to pause, or to go on. Not the other one of the two, whatever it is now: it may arrive twice */
function pause() {
  const now = state.now, stops = now?.s === 'play', asked = order('pauseto', stops ? 1 : 0);
  return !now || now.s === 'none' ? asked
    : expect('now', {...now, s: stops ? 'pause' : 'play', t: position(), at: clock(), speed: stops ? 0 : 1}, asked);
}
function mute() {
  const asked = order('mute');
  // Only the local mixer has a predictable toggle. Over HDMI, wait for the device's report.
  return state.vol?.form === 'level' ? expect('vol', {...state.vol, muted: !state.vol.muted}, asked) : asked;
}

export async function act(op, arg) {
  buzz(op === 'ok' ? 14 : 8);
  const came = await (op === 'playpause' ? pause() : op === 'mute' ? mute() : order(op, arg)), word = why(came, op);
  if (word)
    say(word);
  return came;
}

// A row stays tied to the list that showed it, even while the seek waits in the queue.
// Older players send only the second and the label. Patterns start one second into a chapter.
export function toChapter(mark, pattern = false) {
  const [at, , row] = mark, seconds = pattern ? Math.ceil(at) + 1 : Math.round(at);
  if (row !== undefined && !state.now?.playback)
    return Promise.resolve('nothing');
  return act('seekto', row === undefined ? seconds : seconds + '/' + row);
}

// ------------------------------------------------------------------------------------------- the volume, to a place

const AGAIN_MS = 250, WHILE_MS = 5000, STILL_MS = 1500; // it is asked again, for so long, or until it has not moved for so long
const LATE_MS = 600; // what the player says so soon after may be of before
let goal = null; // {level, from: what the player said last, way: 1 up, -1 down, since, moved: when, timer}

/** What a finger asked for, while the volume is on its way there; or null */
export const volumeGoal = () => goal && goal.level;
/**
 * Puts the volume where a finger did. The player goes up a little at a time, so that a slip does not startle anybody
 * (CVolumeLimit): it is asked again until it is there. Whatever else moves the volume ends it, and so do five seconds, or a
 * volume that does not move.
 */
export function volumeTo(level) {
  const now = state.vol?.level ?? 0;
  clearTimeout(goal?.timer);
  goal = {level, from: now, way: Math.sign(level - now), since: Date.now(), moved: Date.now()};
  climb(goal);
}
async function climb(mine) {
  const came = await order('volumeto', mine.level), word = why(came, 'volumeto');
  if (goal !== mine)
    return;
  if (came === 'done' && state.vol?.level !== mine.level && Date.now() - mine.since < WHILE_MS &&
      Date.now() - mine.moved < STILL_MS)
    mine.timer = setTimeout(climb, AGAIN_MS, mine);
  else
    volumeLeft();
  if (word)
    say(word);
}
/** ... and leaves it where it is */
export function volumeLeft() {
  clearTimeout(goal?.timer);
  goal = null;
}
watch(() => {
  if (!goal)
    return;
  const {form, level = 0, muted} = state.vol || {}, step = level - goal.from;
  goal.from = level;
  if (step)
    goal.moved = Date.now();
  if (form !== 'level' || level === goal.level ||
      Date.now() - goal.since > LATE_MS && (muted || step && Math.sign(step) !== goal.way || (goal.level - level) * goal.way < 0))
    volumeLeft();
});
