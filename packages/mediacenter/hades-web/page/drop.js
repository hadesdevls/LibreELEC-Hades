// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// A file that was let go on the page: what it is is looked at here, and said, before anything is sent.
import {el, sheet, shut, say, button} from './dom.js';
import {state} from './link.js';
import {readFile} from './kit.js';
import {addSubtitle} from './tracks.js';
import {bringFilters} from './sound.js';
import {bring} from './rules.js';
import {named} from './room.js';
import {t} from './text.js';

const MOST = 2 << 20;
// (these are much larger, and their own panels look at them and say what they are; a correction of the room has several)
const CALIBRATION = /\.(cube|3dl|3dlut|cal|clf)$/i, ROOM = /\.(wav|cfg)$/i, METER = /\.(ccss|ccmx)$/i, HEAD = /\.sofa$/i;
/** [what it is, what it would do, how] of a file, or null */
export function kindOf(bytes, name) {
  const end = name.split('.').pop().toLowerCase(), text = new TextDecoder().decode(bytes.subarray(0, 65536));
  if (['srt', 'ass', 'ssa', 'vtt'].includes(end))
    return [t('drop.subs'), t('drop.subs.why', {title: state.now?.title || ''}), () => addSubtitle(bytes, name)];
  if (/^\uFEFF?(?:#[^\n]*\n|\s)*v[12](?:;|\s|$)/.test(text))
    return [t('drop.profiles'), t('profiles.in.why'), () => bring(bytes, 1)];
  if (/^\s*(?:Filter\s*\d*\s*:|Preamp\s*:|Channel\s*:)/im.test(text))
    return [t('drop.filters'), t('drop.filters.why'), () => bringFilters(bytes, name)];
  return null;
}

export function take(files, shell) {
  if (files.some(f => ROOM.test(f.name)))
    return shell.room(files);
  const [file] = files;
  if (files.length > 1)
    say(t('drop.one', {name: file.name}));
  if (CALIBRATION.test(file.name))
    return shell.calibration(file);
  if (METER.test(file.name) && state.meter)
    return shell.meter(file);
  if (HEAD.test(file.name) && state.ears?.can)
    return shell.ears([file]);
  readFile(file, MOST, (bytes, name) => {
    const what = kindOf(bytes, name);
    if (!what && named(new TextDecoder().decode(bytes)))
      return shell.room([file]);
    if (!what)
      return say(t('drop.no'));
    sheet(what[0], [el('p', {class: 'soft', text: name, dir: 'auto'}), el('p', {text: what[1]}), button({name: t('drop.use'), class: 'btn on wide',
      autofocus: true, run: () => {
        shut();
        what[2]();
      }})]);
  });
}
