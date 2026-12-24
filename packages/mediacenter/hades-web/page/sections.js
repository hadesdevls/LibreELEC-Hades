// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The sections of the page, in their order: what each one needs (level: a permission; wide: a screen of a computer) and
// what makes it. One that has a file of its own says load: () => import('./file.js') in the place of make: it is
// downloaded when it is opened, so a phone never gets what is only for a wide screen.
import {now} from './now.js';
import {remote} from './remote.js';

export const SECTIONS = [
  {id: 'now', name: 'now', icon: 'now', level: 1, make: now},
  {id: 'remote', name: 'remote', icon: 'remote', level: 2, make: remote},
];
