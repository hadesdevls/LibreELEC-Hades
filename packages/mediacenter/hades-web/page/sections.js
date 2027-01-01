// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The sections of the page, in their order: what each one needs (level: a permission; wide: a screen of a computer) and
// what makes it: make(shell, arg) gives {node, update()}. One that has a file of its own says load: () => import('./file.js')
// in the place of make: it is downloaded when it is opened, so a phone never gets what is only for a wide screen.
// aside: not among the five that a phone has at its foot, but in a corner; quiet: only opened from another one.
import {now} from './now.js';
import {remote} from './remote.js';

export const SECTIONS = [
  {id: 'now', name: 'now', icon: 'now', level: 1, make: now},
  {id: 'remote', name: 'remote', icon: 'remote', level: 2, make: remote},
  {id: 'library', name: 'library', icon: 'library', level: 1, load: () => import('./library.js')},
  {id: 'picture', name: 'picture', icon: 'picture', level: 3, load: () => import('./picture.js')},
  {id: 'sound', name: 'sound', icon: 'sound', level: 3, load: () => import('./sound.js')},
  {id: 'tuning', name: 'tuning', icon: 'tuning', level: 3, wide: true, load: () => import('./tuning.js')},
  {id: 'pc', name: 'pc', icon: 'pc', level: 4, aside: true, load: () => import('./pc.js')},
  {id: 'hand', name: 'hand', icon: 'tune', level: 3, quiet: true, load: () => import('./hand.js')},
  {id: 'looks', name: 'theme', icon: 'palette', level: 3, quiet: true, load: () => import('./looks.js')},
  {id: 'settings', name: 'settings', icon: 'tune', level: 3, quiet: true, load: () => import('./settings.js')},
  {id: 'unseen', name: 'unseen', icon: 'screen', level: 2, quiet: true, load: () => import('./unseen.js')},
];
