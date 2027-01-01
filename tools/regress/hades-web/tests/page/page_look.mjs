// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The look of the TV on the page (theme.js, looks.js): the page takes its colours, on dark and on light, and changes them
// while the TV shows it. looks(tools): the scenarios and the mutants, for page_test.mjs.
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';

const HADES = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0], AURORA = [4, 0, 0, 0, 0, 0, 0, 0, 0, 0], ROSE = [2, 1, 350, 62, 0, 2, 1, 1, 1, 1];

export async function looks({tree, pictures, check, same, enters, film, orders, does, URL_, sleep}) {
  const p = await import(pathToFileURL(join(tree, 'palette.js')));
  const T = JSON.parse(readFileSync(join(tree, 'lang', 'en_gb.json'), 'utf8'));
  const tells = (far, style, film = null) => far.tell('theme', 1, style && {style, ...film && {film}, code: p.code(style)});
  const token = name => `getComputedStyle(document.documentElement).getPropertyValue('--${name}').trim()`;
  const colors = (style, white = false, film = null) => p.pageColors(p.lookOf(p.THEMES[style[0]], film ? [film[0], film[1] / 100] : style[1] ? [style[2], style[3] / 100] : null), white);
  /** Whether the page has the colours of a look, everywhere that they are taken from */
  const has = async (page, style, white = false, film = null) => {
    const wanted = colors(style, white, film);
    return await page.until(`${token('bg')} === '${p.hex(wanted.bg)}' && ${token('light')} === '${p.hex(wanted.light)}'`, 3000) &&
      await page.run(`getComputedStyle(document.body).backgroundColor`) === `rgb(${wanted.bg.join(', ')})`;
  };
  const open = async page => {
    await page.run(`localStorage.setItem('hades-web-section', 'looks')`);
    await page.go('about:blank');
    await page.go(URL_);
    const there = await page.until(`document.querySelector('main.looks .themes')`, 8000);
    return check(there, `looks: it opens: ${there ? '' : `${await page.run("document.querySelector('main')?.outerHTML.slice(0, 300)")} ${page.errors.join(' | ')}`}`);
  };
  const pressed = (page, where) => page.run(`[...document.querySelectorAll('${where}')].map(b => b.getAttribute('aria-pressed') === 'true' ? 1 : 0).join('')`);
  const said = (page, what) => page.run(`localStorage.getItem('hades-web-${what}')`);

  const SCENARIOS = {
    /** The colours come from the TV, and go back to it */
    async looks(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      tells(far, HADES);
      check(await has(page, HADES), 'looks: as it comes');
      tells(far, AURORA);
      check(await has(page, AURORA), 'looks: another theme on the TV is on the page at once');
      tells(far, ROSE);
      check(await has(page, ROSE), 'looks: and a colour of its own');
      check(await page.run(`document.querySelector('meta[name=theme-color]').content`) === p.hex(colors(ROSE).bg), 'looks: the bars of the browser too');
      tells(far, [0, 0, 0, 0, 1, 0, 0, 0, 0, 0], [145, 70]);
      check(await has(page, HADES, false, [145, 70]), 'looks: that of the film');
      tells(far, ROSE);
      await has(page, ROSE);

      await open(page);
      tells(far, ROSE);
      check(await page.until(`document.querySelector('.look-code').textContent === '${p.code(ROSE)}'`, 3000), 'looks: its code');
      check(await pressed(page, '.themes button') === '00100' && await pressed(page, '.tones button') === '0000000000001', 'looks: which theme and which tone there are');
      check(await page.run(`document.querySelector('.hues input').value`) === '350', 'looks: the hue');
      const grounds = () => page.run(`[...document.querySelectorAll('[role=group][aria-label=Background] [data-id]')].map(b => b.dataset.id).join(' ')`);
      check((await grounds()).startsWith('default glow slope crown horizon'), 'looks: the landscape is that of the theme already, and not said twice');
      // what a finger asks for is on the page before the TV says it, and the TV gets it once
      await does(far, 'looks: a theme', [['theme', 'theme=eclipse']], async () => {
        await page.tap('.themes button:nth-child(4)');
        check(await has(page, [3, ...ROSE.slice(1)]), 'looks: the page does not wait for the TV');
      });
      tells(far, [3, ...ROSE.slice(1)]);
      check((await grounds()).startsWith('default glow slope crown horizon'), 'looks: and of Eclipse OLED too, as of the others');
      await does(far, 'looks: a tone', [['theme', 'accent=205 62']], () => page.tap('.tones button:nth-child(9)'));
      tells(far, [3, 1, 205, 62, ...ROSE.slice(4)]);
      await does(far, 'looks: that of the theme', [['theme', 'own=0']], () => page.tap('.tones button:first-child'));
      tells(far, [3, 0, 0, 0, ...ROSE.slice(4)]);
      await sleep(100);
      const slides = (which, value) => page.run(`(i => { i.value = ${value}; i.dispatchEvent(new Event('input', {bubbles: true})); })(document.querySelectorAll('main .sl input')[${which}])`);
      await does(far, 'looks: a hue where there was no colour', [['theme', 'accent=120 62']], () => slides(0, 120));
      tells(far, [3, 1, 120, 62, ...ROSE.slice(4)]);
      await sleep(1700);
      await does(far, 'looks: less of it', [['theme', 'accent=120 20']], () => slides(1, 20));
      tells(far, [3, 1, 120, 20, ...ROSE.slice(4)]);
      const part = name => `[role=group][aria-label="${name}"] `;
      await does(far, 'looks: the film', [['theme', 'film=1']], () => page.tap('main [role=switch]'));
      await does(far, 'looks: a background', [['theme', 'ground=curtains']], () => page.tap(`${part('Background')}[data-id=curtains]`));
      await does(far, 'looks: the corners', [['theme', 'shape=straight']], () => page.tap(`${part('Corners')}[data-id=straight]`));
      await does(far, 'looks: the posters', [['theme', 'cards=default']], () => page.tap(`${part('Posters')}[data-id=default]`));
      await does(far, 'looks: the text', [['theme', 'text=default']], () => page.tap(`${part('Text')}[data-id=default]`));
      await does(far, 'looks: the movement', [['theme', 'motion=none']], () => page.tap(`${part('Motion')}[data-id=none]`));

      // a code of somebody
      const enter = async code => {
        await page.run(`[...document.querySelectorAll('main .btn')].find(b => b.textContent === 'Enter a code').click()`);
        await page.until(`document.querySelector('.sheet input')`, 2000);
        await page.run(`document.querySelector('.sheet input').value = ${JSON.stringify(code)}`);
        await page.run(`document.querySelector('.sheet form').requestSubmit()`);
      };
      const right = p.code([1, 1, 25, 62, 0, 4, 0, 0, 0, 0]), wrong = right.replace(/^./, c => c === '4' ? '5' : '4');
      await does(far, 'looks: a code with a letter that is wrong', [], () => enter(wrong));
      check(await page.run(`document.querySelector('.sheet [role=alert]')?.hidden`) === false, 'looks: it says that it is not a code');
      await page.key('Escape');
      await page.until(`!document.querySelector('.sheet')`, 2000);
      await does(far, 'looks: markup is no code', [], () => enter('<img src=x onerror=1>'));
      await page.key('Escape');
      await page.until(`!document.querySelector('.sheet')`, 2000);
      await does(far, 'looks: a code as somebody writes it', [['theme', `code=${right}`]], () => enter(` ${right.toLowerCase().replaceAll('-', ' ')}`));
      check(await has(page, [1, 1, 25, 62, 0, 4, 0, 0, 0, 0]), 'looks: its colours at once');
      await page.run(`[...document.querySelectorAll('main .btn')].at(-1).click()`);
      await page.until(`document.querySelector('.sheet')`, 2000);
      check(!(await orders(far)).length, 'looks: going back is asked first');
      await does(far, 'looks: back to how it comes', [['theme', 'reset=all']], () => page.tap('.sheet .btn.on'));

      // another skin has no look to give
      tells(far, null);
      check(await page.until(`!document.querySelector('main .note').hidden && !document.querySelector('.themes').offsetParent`, 4000), 'looks: another skin on the TV, and it is said');
      check(await has(page, HADES) || await has(page, [1, 1, 25, 62, 0, 4, 0, 0, 0, 0]), 'looks: and the page has colours');
      return [page];
    },
    /** Dark, light, and as the phone is: of the page alone; and what there was the last time is there from the first moment */
    async looklight(far, browser) {
      const page = await enters(far, await browser.page(), 1); // (also for who may only look)
      film(far);
      tells(far, ROSE);
      await has(page, ROSE);
      let rows = [];
      const scheme = async id => {
        await page.until(`document.querySelector('.head button:last-child')`, 8000);
        await page.run(`document.querySelector('.head button:last-child').click()`);
        // (of this phone: its own choice, behind the one of how the page is seen)
        await page.until(`document.querySelector('.sheet .row svg')`, 4000);
        rows = await page.run(`[...document.querySelectorAll('.sheet .row b')].map(b => b.textContent)`);
        await page.run(`[...document.querySelectorAll('.sheet .row')].find(r => r.querySelector('b')?.textContent === ${JSON.stringify(T['theme.page'])}).click()`);
        await page.until(`document.querySelector('.sheet [data-id=${id}]')`, 4000);
        await page.tap(`.sheet [data-id=${id}]`);
      };
      await does(far, 'light: nothing of it goes to the TV', [], () => scheme('light'));
      check(rows.includes(T['theme.page']) && !rows.includes(T.theme), `light: who may only look does not change the TV: ${rows.join(', ')}`);
      check(await has(page, ROSE, true), 'light: the page');
      check(await page.run(`getComputedStyle(document.documentElement).colorScheme`) === 'light', 'light: the browser knows');
      await page.key('Escape');
      // before anything of the page runs: the colours of the last time
      await page.go('about:blank');
      far.kodi('quiet');
      await page.go(URL_);
      check(await has(page, ROSE, true), 'light: the next time, from the first moment');
      const early = await page.run(`(async () => { const text = await (await fetch('/start.js')).text(); return text.indexOf('hades-web-colors') < text.indexOf('import('); })()`);
      check(early, 'light: before the rest of the page comes');
      await scheme('auto');
      await page.ask('Emulation.setEmulatedMedia', {features: [{name: 'prefers-color-scheme', value: 'dark'}]});
      check(await has(page, ROSE), 'light: as the phone is, dark');
      await page.ask('Emulation.setEmulatedMedia', {features: [{name: 'prefers-color-scheme', value: 'light'}]});
      check(await has(page, ROSE, true), 'light: as the phone is, light');
      // what somebody put there by hand does no harm
      await page.run(`localStorage.setItem('hades-web-colors', '{"colors":7}'); localStorage.setItem('hades-web-look', '{"style":[99,"x"]}'); localStorage.setItem('hades-web-scheme', '"<b>"')`);
      await page.go('about:blank');
      await page.go(URL_);
      check(await page.until(`document.querySelector('main.now h1')`, 8000), 'light: with something else kept, it opens');
      return [page];
    },
  };
  const MUTANTS = {
    'look-late': ['looks', 'looks.js', `    trying(next);\n    ask(what);`, `    ask(what);`, /does not wait for the TV/],
    'look-any-code': ['looks', 'palette.js', `if (check(bits >> 10n) !== Number(bits & 0x3FFn))\n    return null;`, ``, /a letter that is wrong/],
    'look-grey-hue': ['looks', 'looks.js', `if (!next[1] && at === 0)`, `if (false)`, /where there was no colour/],
    'look-no-film': ['looks', 'theme.js', `film ? [film[0], film[1] / 100] : own`, `own`, /that of the film/],
    'look-twice': ['looks', 'looks.js', `.filter(([id]) => id !== own || id === here)`, ``, /not said twice/],
    'look-guest': ['looklight', 'about.js', `state.theme && level() >= 3 &&`, `state.theme &&`, /does not change the TV/],
    'look-light-dark': ['looklight', 'theme.js', `scheme === 'auto' && bright.matches`, `scheme === 'auto'`, /as the phone is, dark/],
    'look-other-skin': ['looks', 'looks.js', `hide(other, s);`, `hide(other, true);`, /another skin on the TV/],
    'look-reset-at-once': ['looks', 'looks.js', `run: () => sure(t('theme.reset'), t('theme.reset.why'), t('theme.reset.yes'), () => {`, `run: () => ((a, b, c, run) => run())(0, 0, 0, () => {`, /asked first/],
  };
  /** For who looks at them: the page on dark and on light, in several looks */
  SCENARIOS.looktour = async (far, browser) => {
    const page = await enters(far, await browser.page(), 4);
    film(far);
    for (const [name, style] of [['hades', HADES], ['aurora', AURORA], ['rose', ROSE]])
      for (const white of [false, true]) {
        await page.run(`localStorage.setItem('hades-web-scheme', '"${white ? 'light' : 'dark'}"')`);
        for (const section of ['now', 'remote', 'picture', 'sound', 'pc', 'looks', 'settings', ...name === 'hades' ? ['library', 'hand'] : []]) {
          await page.run(`localStorage.setItem('hades-web-section', '${section}')`);
          await page.go('about:blank');
          await page.go(URL_);
          await page.until(`document.querySelector('main.${section} :is(h1, .disc)')`, 8000);
          tells(far, style);
          await has(page, style, white);
          await sleep(400);
          await page.shot(join(pictures, `look-${name}-${white ? 'light' : 'dark'}-${section}.png`));
        }
      }
    return [page];
  };
  return {SCENARIOS, MUTANTS};
}
