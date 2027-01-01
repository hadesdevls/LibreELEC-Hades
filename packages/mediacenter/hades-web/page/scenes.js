// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// My scenes: a few seconds of a film, kept with its picture, its title and its minute, that the TV plays again and again
// while the picture is tuned. They are in the PC (HadesScenes.h); a guest neither sees them nor knows that there are any.
import {el, set, fill, each, hide, button, icon, say} from './dom.js';
import {state, level, pull, order} from './link.js';
import {note, cap, sure} from './kit.js';
import {plays, plain, hms} from './now.js';
import {keepScene} from './buttons.js';
import {why} from './act.js';
import {t} from './text.js';

const MOST = 24; // as many as are kept (HadesScenes.h)
const pictures = new Map(); // id: address
async function picture(id) {
  if (!pictures.has(id)) {
    const came = await pull('scenepicture', id);
    if (!(came instanceof Uint8Array))
      return null;
    if (!pictures.has(id))
      pictures.set(id, URL.createObjectURL(new Blob([came], {type: 'image/jpeg'})));
  }
  return pictures.get(id);
}
/** Those that are not there any more leave nothing of theirs in this phone */
function forget(there) {
  for (const [id, url] of [...pictures])
    if (!there.has(id)) {
      URL.revokeObjectURL(url);
      pictures.delete(id);
    }
}
const does = async (what, id = '') => {
  const came = await order('scenedo', [what, String(id)]);
  if (came !== 'done')
    say(came === 'nothing' ? t('scene.gone') : why(came, 'scenedo'));
  return came;
};

/** That one is being repeated, and its way out: where the picture is tuned */
export function repeating() {
  const node = el('div', {class: 'repeats', role: 'status', hidden: true});
  return {node, update() {
    const is = state.scenes || {};
    hide(node, !is.on);
    const title = is.opening ? '' : plain(state.now?.title);
    fill(node, [is.on, is.opening, title], () => is.on ? [icon('again'), el('span', {class: 'm'},
      el('b', {text: is.opening ? t('scene.opens') : t('scene.repeats')}), el('small', {text: title, dir: 'auto'})),
    button({name: t('scene.end'), class: 'btn', run: () => does('leave')})] : null);
  }};
}

function card(one, again) {
  const pic = el('span', {class: 'still'}, icon('picture')), title = one.n || t('scene');
  if (one.pic)
    picture(one.id).then(url => url && pic.firstChild.replaceWith(el('img', {src: url, alt: '', decoding: 'async'})));
  const time = el('span', {class: 'at num', text: hms(one.at * 1000)});
  pic.append(time);
  const node = el('li', {class: 'scene'}, el('button', {type: 'button', 'aria-label': t('scene.play', {title, time: hms(one.at * 1000)}),
    on: {click: () => does('open', one.id)}}, pic, el('b', {text: title, dir: 'auto'}),
  el('small', {text: one.gone ? t('scene.is.gone') : one.ends ? t('scene.ends', {from: one.from || t('scene.addon')})
    : one.more || one.from || '', dir: 'auto'})),
  button({name: t('scene.out', {title}), icon: 'bin', bare: true, class: 'round', run: () =>
    sure(t('scene.out.one'), t('scene.out.why', {title, time: hms(one.at * 1000)}), t('scene.out.yes'), async () => {
      if (await does('out', one.id) === 'done')
        again();
    })}));
  return node;
}

/** All of them: for Picture > Tests */
export function scenes() {
  const list = el('ul', {class: 'scenes'}), none = el('div'), end = el('div'), bar = repeating();
  const keep = button({name: t('pc.tv.keep'), icon: 'mark', class: 'btn', run: keepScene});
  let seen = null, all = [], going = false;
  const paint = () => {
    forget(new Set(all.map(one => one.id)));
    each(list, all, one => card(one, look));
    hide(list, !all.length);
    fill(none, !all.length, () => !all.length && el('p', {class: 'soft', text: t('scene.none.yet')}));
    fill(end, all.length, () => [cap(t('scene.private', {n: MOST})), all.length > 1 && button({name: t('scene.out.all'), class: 'link',
      run: () => sure(t('scene.out.all'), t('scene.out.all.why', {n: all.length}), t('scene.out.yes'), async () => {
        if (await does('all') === 'done')
          look();
      })})]);
  };
  const look = async () => {
    going = true;
    seen = state.scenes?.v;
    const came = await pull('scenes');
    going = false;
    if (Array.isArray(came)) {
      all = came;
      paint();
    } else
      seen = null;
  };
  const node = el('section', {}, el('div', {class: 'h2r'}, el('h2', {text: t('scene.mine')}), keep), cap(t('scene.what')), bar.node, none, list, end);
  return {node, update() {
    hide(node, level() < 3 || !state.scenes);
    bar.update();
    hide(keep, !plays() || !!state.pic?.pattern || !!state.scenes?.on);
    if (state.scenes && !going && seen !== state.scenes.v)
      look();
    [...list.children].forEach((one, i) => set(one, {'data-on': all[i]?.id === state.scenes?.on ? 'yes' : null}));
  }};
}
