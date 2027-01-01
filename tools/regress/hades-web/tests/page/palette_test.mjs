// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The colours of the page (palette.js): the same as those of the TV, colour by colour and code by code
// (kodi-host/look/cases.tsv, that look_test writes and reads); and what the page has of its own, on dark and on light, is
// read with any accent in any theme. usage: node palette_test.mjs <page folder> <cases.tsv>
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import {resolve} from 'node:path';

const p = await import(pathToFileURL(resolve(process.argv[2], 'palette.js')));
let checks = 0, failed = 0;
const check = (good, what) => {
  ++checks;
  if (!good && ++failed <= 30)
    console.log(`FAIL: ${what}`);
};
const TONES = {primary_background: ['#08080A', 'ground'], dialog_tint: ['#15171C', 'surface'], silver: ['#C6C9D0', 'text'], grey: ['#A3A8B2', 'text'],
  focus: ['#F7F6F2', 'focus'], on_focus: ['#0B0B0D', 'ink'], on_focus_soft: ['#55575D', 'inksoft'], warm: ['#FFDEB3', 'warm'], rest: ['#FFFFFF', 'light']};
let colors = 0, codes = 0;
for (const line of readFileSync(process.argv[3], 'utf8').split('\n').filter(l => l && l[0] !== '#')) {
  const [kind, ...rest] = line.split('\t');
  if (kind === 'color') {
    ++colors;
    const [theme, own, hue, vivid, name, wanted] = rest, look = p.lookOf(p.THEMES[theme], own === '1' ? [+hue, vivid / 100] : null);
    const got = p.hex(p.color(p.bytes(TONES[name][0]), TONES[name][1], look));
    check(got === '#' + wanted.slice(2), `${line}: ${got}`);
  } else {
    ++codes;
    const [code, ...style] = rest;
    check(p.code(style.map(Number)) === code, `${line}: ${p.code(style.map(Number))}`);
    check(String(p.fromCode(code.toLowerCase())) === String(style.map(Number)), `${line}: read as ${p.fromCode(code)}`);
    for (let i = 0; i < code.length; ++i)
      if (code[i] !== '-')
        check(p.fromCode(code.slice(0, i) + (code[i] === '7' ? '8' : '7') + code.slice(i + 1)) === null, `${code}: with a wrong letter at ${i}`);
  }
}
check(colors >= 200 && codes >= 40, `${colors} colours and ${codes} codes`);
check(p.fromCode('') === null && p.fromCode('constructor') === null && p.fromCode('<b>400-02A</b>') === null, 'not a code');

// page.css as it comes: before anything is said, the colours are the ones of the look as it comes, to the bit
const root = readFileSync(resolve(process.argv[2], 'page.css'), 'utf8').match(/:root\{(color-scheme:dark;.*?)\}/s)[1];
const css = Object.fromEntries([...root.matchAll(/--([\w-]+):([^;}]+)/g)].map(([, name, value]) => [name, value.trim()]));
const comes = p.pageColors(p.lookOf(p.THEMES[0], null));
for (const [name, color] of Object.entries(comes)) {
  const whole = css[name]?.toUpperCase().replace(/^#(.)(.)(.)$/, '#$1$1$2$2$3$3'), parts = css[/^g[0-9a-f]{6}$/.test(name) ? name : name + 'c'];
  check(whole || parts, `page.css: ${name} is not there`);
  check(!whole || whole === p.hex(color) || whole === color.join(' '), `page.css: ${name} is ${whole}, and ${p.hex(color)} here`);
  check(!parts || parts === color.join(' '), `page.css: ${name} is ${parts}, and ${color.join(' ')} here`);
}
check(Object.keys(css).filter(name => /^g[0-9a-f]{6}$/.test(name)).every(name => name in comes), 'page.css: a grey that palette.js does not give');

const over = (top, a, below) => top.map((v, i) => Math.round(v * a + below[i] * (1 - a)));
const worst = {};
for (const theme of p.THEMES)
  for (let hue = 0; hue < 360; hue += 3)
    for (const vivid of [null, 0, .05, .3, .62, .8, 1])
      for (const white of [false, true]) {
        const look = p.lookOf(theme, vivid === null ? null : [hue, vivid]), c = p.pageColors(look, white);
        for (const [what, one, other] of [
          ['text on the page', c.paper, c.bg], ['text on a panel', c.paper, c.panel], ['silver on the page', c.silver, c.bg], ['silver on a panel', c.silver, c.panel],
          ['ash on the page', c.ash, c.bg], ['ash on a panel', c.ash, c.panel], ['ash on what rests', c.ash, over(c.up, .09, c.panel)],
          ['what is lit on the page', c.light, c.bg], ['what is lit on a panel', c.light, c.panel], ['what is lit on what rests', c.light, over(c.up, .09, c.panel)],
          ['the ink on what is lit', c.ink, c.light], ['the ink on what is on', c.ink, c.paper]]) {
          const least = p.contrast(one, other), name = `${white ? 'light' : 'dark'}: ${what}`;
          if (!(worst[name]?.[0] < least))
            worst[name] = [least, `${theme.name} ${hue} ${vivid}`];
        }
      }
for (const [name, [least, where]] of Object.entries(worst)) {
  console.log(`  ${name.padEnd(36)} ${least.toFixed(2).padStart(5)}  (${where})`);
  check(least >= p.LEAST, `${name}: ${least} (${where})`);
}
console.log(`${checks} checks, ${failed} failed`);
process.exit(failed ? 1 : 0);
