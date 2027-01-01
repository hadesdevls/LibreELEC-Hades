// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What the page has since 3.1 for whoever watches with a phone in the hand, and for a computer: the buttons for the TV,
// OK that is held, the scenes that are kept, what a control does to the light, the versions, the copies, the log of the
// session before, another system, and the foot of a wide screen. phone(tools): the scenarios and the mutants, for
// page_test.mjs.
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {sleep} from './browser.mjs';
import {COPY, FILM, drawn, told} from './kodi.mjs';

export function phone({LAYOUT, tree, pictures, check, same, enters, film, idle, orders, does, phase, URL_, tools}) {
  const {T, text, house, section, gives, press, click, reads, says, slide, chooses, later} = tools;
  const seen = what => `[...document.querySelectorAll('${what}')].filter(e => e.checkVisibility({visibilityProperty: true}))`;
  const of = (section, more) => ({...told(0).find(p => p[0] === section)[2], ...more});
  const well = async (page, what) => check(same(await page.run(LAYOUT), []), `${what}: ${await page.run(LAYOUT)}`);
  const row = name => `(() => { const r = ${seen('.sheet .row')}.find(r => r.querySelector('.name, b')?.textContent === ${JSON.stringify(name)}); return r && r.innerText.replace(/\\s+/g, ' '); })()`;

  const SCENARIOS = {
    async buttons(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      await house(far, browser);
      const tiles = `${seen('.tiles button')}.map(b => b.textContent + ' ' + b.ariaPressed).join()`;
      const lit = (...on) => `${T.stop} null,` + ['again', 'menu', 'scopes', 'info', 'ears', 'keep'].map(k => `${T[`pc.tv.${k}`]} ${k === 'keep' ? null : on.includes(k)}`).join();
      check(await page.until(`${tiles} === ${JSON.stringify(lit('ears'))}`), `buttons: each one with how it is: ${await page.run(tiles)}`);
      check(await reads(page, '.onscreen .after', 'S1 E5 The night before the morning'), 'buttons: the episode that comes next, by its name');
      await well(page, 'buttons: on a phone');
      await page.shot(join(pictures, '390-buttons.png'));
      for (const [key, ...wait] of [['again', 'again', 20], ['menu', 'tvshow', 2], ['scopes', 'tvshow', 1], ['info', 'tvinfo'], ['ears', 'headphones', 0], ['next', 'nextepisode']])
        await does(far, `buttons: ${key}`, [wait], () => press(page, `pc.tv.${key}`));
      // (what was pressed is seen as done at once, and it is what the player says in the end)
      check(await page.run(tiles) === lit('menu', 'scopes', 'info'), `buttons: seen as done at once: ${await page.run(tiles)}`);
      far.tell('buttons', 2, of('buttons', {scopes: true, ears: false, next: undefined}));
      check(await page.until(`${tiles} === ${JSON.stringify(lit('scopes'))}`, 9000), `buttons: and then as the player says: ${await page.run(tiles)}`);
      check(await page.run(`!${seen('.onscreen .after')}.length`), 'buttons: nothing comes next, and there is no button for it');
      far.tell('buttons', 2, {next: ''});
      check(await page.until(`${tiles} === ${JSON.stringify(`${T.stop} null,${T['pc.tv.keep']} null`)}`), `buttons: what cannot be now has no button: ${await page.run(tiles)}`);
      idle(far);
      check(await page.until(`!${seen('.onscreen')}.length`), 'buttons: nor any with nothing on');
      film(far);
      far.tell('buttons', 2, of('buttons'));
      await section(page, 'remote', '.hub');
      const chips = `${seen('.chips button')}.map(b => b.textContent).join()`, all = ['next', 'again', 'menu', 'scopes', 'info', 'ears', 'keep'];
      check(await page.until(`${chips} === ${JSON.stringify(all.map(k => T[`pc.tv.${k}`] + (k === 'next' ? 'S1 E5 The night before the morning' : '')).join())}`),
        `buttons: under the remote control too: ${await page.run(chips)}`);
      await well(page, 'buttons: under the remote control');
      // who may use the player, and no more: nothing of the picture
      const other = await enters(far, await browser.page({touch: false, width: 390, height: 844}), 2);
      await section(other, 'now');
      const theirs = `${T.stop} null,` + ['again', 'info', 'ears'].map(k => `${T[`pc.tv.${k}`]} ${k === 'ears'}`).join();
      check(await other.until(`${tiles} === ${JSON.stringify(theirs)}`), `buttons: of who only uses the remote control: ${await other.run(tiles)}`);
      await does(far, 'buttons: with the keys of a keyboard', [['again', 20], ['nextepisode'], ['options']], async () => {
        for (const key of ['r', 'n', 'ContextMenu']) {
          await other.key(key);
          await sleep(120);
        }
      });
      const guest = await enters(far, await browser.page(), 1);
      check(await guest.until(`document.querySelector('.hero h1')?.textContent === 'First light'`) && await guest.run(`!document.querySelector('.tiles, .chips')`), 'buttons: a guest has none');
      return [page, other, guest];
    },

    async held(far, browser) {
      const page = await enters(far, await browser.page(), 2);
      film(far);
      await section(page, 'remote', '.hub');
      const at = await page.at('.hub .o');
      await page.run(`window.buzzed = []; Object.defineProperty(navigator, 'vibrate', {configurable: true, value: n => (buzzed.push(n), true)});`);
      const hold = async (ms, by = 0) => {
        await page.touch('touchStart', [at]);
        if (by)
          await page.touch('touchMove', [[at[0] + by, at[1]]]);
        await sleep(ms);
        await page.touch('touchEnd', []);
      };
      await does(far, 'held: OK, a moment', [['ok']], () => hold(90));
      await does(far, 'held: OK for longer is the menu, and nothing else', [['options']], () => hold(800), 700);
      check((await page.run('buzzed')).filter(n => n === 30).length === 1, `held: and the finger knows: ${JSON.stringify(await page.run('buzzed'))}`);
      await does(far, 'held: the next one is OK again', [['ok']], () => hold(90));
      await does(far, 'held: a finger that slides opens no menu', o => !o.some(q => q[0] === 'options'), () => hold(800, 24), 600);
      await page.run(`delete navigator.vibrate; Object.defineProperty(navigator, 'vibrate', {configurable: true, value: () => { throw new Error('not here'); }});`);
      await does(far, 'held: where nothing can vibrate', [['options']], () => hold(800), 600);
      const desk = await enters(far, await browser.page({touch: false, width: 1280, height: 800, scale: 1}), 2);
      await section(desk, 'now');
      check(await desk.until(`document.querySelector('.dock .hub .o')`), 'held: beside the page of a computer');
      const [x, y] = await desk.at('.dock .hub .o');
      await does(far, 'held: the other button of a mouse', [['options']], async () => {
        for (const type of ['mousePressed', 'mouseReleased'])
          await desk.ask('Input.dispatchMouseEvent', {type, x, y, button: 'right', buttons: type === 'mousePressed' ? 2 : 0, clickCount: 1});
      }, 700);
      // the shorter way is said once
      await section(page, 'remote', '.hub');
      await press(page, 'Options');
      check(await says(page, 'pc.ok.held'), 'held: who presses Options knows of the shorter way');
      await sleep(400);
      await page.run(`document.querySelector('#say').textContent = ''`);
      await press(page, 'Options');
      await sleep(500);
      check(await page.run(`document.querySelector('#say').textContent`) !== T['pc.ok.held'], 'held: once');
      return [page, desk];
    },

    async scenes(far, browser) {
      const page = await enters(far, await browser.page(), 3);
      film(far);
      const all = await house(far, browser), list = all[28];
      await does(far, 'scenes: the one that is on', [['scenedo', 'keep', '']], () => press(page, 'pc.tv.keep'));
      check(await says(page, 'scene.kept'), 'scenes: kept, and where it is');
      for (const why of ['full', 'place', 'locked', 'none']) {
        gives(far, '30', {why});
        await far.sure();
        await press(page, 'pc.tv.keep');
        check(await says(page, `scene.${why}`), `scenes: not kept, and why: ${why}`);
      }
      far.kodi('give 30');
      await section(page, 'picture');
      await press(page, 'tests');
      const cards = `${seen('.scenes .scene')}.map(c => c.innerText.trim().replace(/\\s*\\n\\s*/g, ' | '))`;
      check(await page.until(`${cards}.length === 3`) && same(await page.run(cards), ['1:18:00 | First light | 2025',
        `12:34 | The salt road | ${text('scene.ends', {from: 'Northern films'})}`, `1:01 | A house in the wind | ${T['scene.is.gone']}`]),
      `scenes: each with its minute, its title and what is worth knowing: ${JSON.stringify(await page.run(cards))}`);
      check(await page.until(`${seen('.scene img')}.length === 2 && ${seen('.scene img')}.every(i => i.naturalWidth > 0)`), 'scenes: with their pictures');
      check(await reads(page, '.cap', text('scene.private', {n: 24})), 'scenes: where they are, and who sees them');
      await well(page, 'scenes: on a phone');
      await page.shot(join(pictures, '390-scenes.png'), {whole: true});
      await does(far, 'scenes: one opens', [['scenedo', 'open', '2']], () => press(page, text('scene.play', {title: 'The salt road', time: '12:34'})));
      far.tell('scenes', 3, {v: 1, on: 2, opening: true});
      check(await reads(page, '.repeats', T['scene.opens']), 'scenes: it takes a moment, and it is said');
      far.tell('scenes', 3, {v: 1, on: 2});
      check(await reads(page, '.repeats', T['scene.repeats']) && await page.run(`document.querySelectorAll('.scene[data-on]').length === 1 && !${seen('main button')}.some(b => b.textContent === '${T['pc.tv.keep']}')`),
        'scenes: it repeats, it is the one that is lit, and it is not kept again');
      await section(page, 'tuning', '.st-top, .repeats');
      check(await reads(page, '.repeats', T['scene.repeats']), 'scenes: and it is said where it is tuned');
      await does(far, 'scenes: the way out', [['scenedo', 'leave', '']], () => press(page, 'scene.end'));
      far.tell('scenes', 3, {v: 1});
      check(await page.until(`!${seen('.repeats')}.length`), 'scenes: and it is over');
      far.lines.length = 0;
      await section(page, 'picture');
      await press(page, 'tests');
      check(await page.until(`${seen('.scene img')}.length === 2`) && !(await later(far, 600)).some(o => o[0] === 'scenepicture'), 'scenes: a picture is asked for once');
      far.kodi('comes 30 nothing');
      await far.sure();
      await press(page, text('scene.play', {title: 'First light', time: '1:18:00'}));
      check(await says(page, 'scene.gone'), 'scenes: one that is not there any more');
      far.kodi('comes 30 done');
      await far.sure();
      gives(far, '28', list.slice(1));
      await does(far, 'scenes: one out, asked first', [['scenedo', 'out', '3']], async () => {
        await press(page, text('scene.out', {title: 'First light'}));
        check(await reads(page, '.sheet p', text('scene.out.why', {title: 'First light', time: '1:18:00'})), 'scenes: which one');
        await press(page, 'scene.out.yes');
      }, 700);
      check(await page.until(`${cards}.length === 2`), 'scenes: and it is not in the list');
      gives(far, '28', []);
      await does(far, 'scenes: all of them out', [['scenedo', 'all', '']], async () => {
        await press(page, 'scene.out.all');
        await press(page, 'scene.out.yes');
      }, 700);
      check(await reads(page, '.soft', T['scene.none.yet'].slice(0, 40)), 'scenes: none, and what they are for');
      // (another phone kept one: the list is asked for again)
      gives(far, '28', list);
      far.tell('scenes', 3, {v: 2});
      check(await page.until(`${cards}.length === 3`), 'scenes: those of another phone come by themselves');
      const other = await enters(far, await browser.page(), 2);
      check(await other.run(`!document.querySelector('[data-tab=picture]')`) && !(await other.run(`document.body.textContent`)).includes(T['scene.mine']), 'scenes: who may not change the picture does not know of them');
      return [page, other];
    },

    async whatitdoes(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      film(far);
      const all = await house(far, browser), curve = 'videoscreen.hadesdvllcurve';
      await section(page, 'pc');
      await press(page, 'settings');
      await press(page, 'Dolby Vision');
      check(await page.until(`document.querySelector('[data-id="${curve}"]')`), 'what: a control of the light');
      const names = `${seen('.set .see')}.map(b => b.closest('.set').dataset.id.replace('videoscreen.hades', ''))`;
      check(await page.until(`${names}.length > 0`) && (await page.run(names)).every(id => ['dvllcurve'].includes(id)), `what: only a control that moves the light can be seen: ${await page.run(names)}`);
      const n = all['80.system.dolbyvision'].groups.flatMap(g => g.s).find(s => s.id === curve).o.length;
      gives(far, '31', drawn(n, 0));
      far.lines.length = 0;
      await press(page, 'what.see');
      check(await page.until(`document.querySelector('.what canvas')?.checkVisibility()`), 'what: it is drawn');
      const asked = (await later(far, 100)).filter(o => o[0] === 'what');
      check(asked.length === 1 && asked[0][1] === curve && asked[0][2].split(';').length === n, `what: with the lines of the player, asked for together: ${JSON.stringify(asked)}`);
      const at = `+document.querySelector('.what input').value`, parts = `[...document.querySelectorAll('.what dd')].map(d => d.textContent).join()`, first = await page.run(at);
      check(await page.until(`${at} !== ${first} || ${parts} !== '${[1, 2, 3].map(() => T['what.same']).join()}'`), 'what: it moves by itself');
      const sign = await page.run(`document.querySelector('.what .acts svg').innerHTML`);
      check(await page.until(`document.querySelector('.what .acts .btn').textContent === ${JSON.stringify(T['what.again'])}`, 9000) && await page.run(at) === first, 'what: once, and it is as it was');
      check(await page.run(`document.querySelector('.what .acts svg').innerHTML`) !== sign, 'what: the button that stops it does not say play');
      check(await page.run(`!${seen('.what .btn.on')}.length`), 'what: the value of now is not offered');
      const all3 = await page.run(parts);
      await does(far, 'what: a finger only looks', o => !o.some(q => q[0] !== 'what'), () => slide(page, '.what input', n - 1), 500);
      check(await page.run(parts) !== all3 && /[%×]/.test(await page.run(parts)), `what: what it changes, in numbers: ${await page.run(parts)}`);
      await page.shot(join(pictures, '390-what.png'));
      await does(far, 'what: that value, if it is wanted', o => o.length === 1 && ['settingto', 'try'].includes(o[0][0]) && o[0][1] === curve, () => press(page, 'what.use'));
      await page.key('Escape');
      // with nothing on, or where the TV does it, it is said; and a line that no value moves
      far.kodi('comes 31 nothing');
      await far.sure();
      await press(page, 'what.see');
      check(await reads(page, '.what', T['what.notthis']) && await page.run(`!${seen('.what canvas')}.length`), 'what: a film that it does nothing to');
      idle(far);
      check(await reads(page, '.what', T['what.nofilm'], 9000), 'what: with nothing on');
      film(far);
      gives(far, '31', drawn(n, 0, false));
      far.kodi('comes 31 done');
      await far.sure();
      check(await reads(page, '.what', T['what.nothing'], 9000) && await page.run(`!${seen('.what .facts')}.length`), 'what: a scene that it changes nothing of');
      await page.key('Escape');
      // who wants nothing to move sees it still
      const still = await enters(far, await browser.page(), 4);
      await still.ask('Emulation.setEmulatedMedia', {features: [{name: 'prefers-reduced-motion', value: 'reduce'}]});
      gives(far, '31', drawn(n, 0));
      await section(still, 'pc');
      await press(still, 'settings');
      await press(still, 'Dolby Vision');
      await press(still, 'what.see');
      check(await still.until(`document.querySelector('.what canvas')?.checkVisibility()`), 'what: drawn, for who wants nothing to move');
      const before = await still.run(at);
      await sleep(900);
      check(await still.run(at) === before && await still.run(parts) === [1, 2, 3].map(() => T['what.same']).join(), 'what: and nothing moves by itself');
      return [page, still];
    },

    async goback(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      film(far);
      const all = await house(far, browser);
      await section(page, 'pc');
      // the versions
      far.kodi('comes 38 question');
      await far.sure();
      await press(page, 'update');
      await press(page, 'pc.versions.all');
      check(await page.until(row('2.0.1')), 'goback: the versions');
      const rows = `${seen('.versions .row')}.map(r => r.innerText.replace(/\\s+/g, ' ').trim())`;
      check(same(await page.run(rows), [`3.0.1 ${T['pc.versions.newer']} ${T['pc.versions.pick']}`, `3.0 ${T['pc.versions.same']}`,
        `2.0.1 ${T['pc.versions.older']}. ${T['pc.versions.has']} ${T['pc.versions.pick']}`,
        `1.9 ${T['pc.versions.older']}. ${T['pc.versions.here']} ${T['pc.versions.pick']}`, `1.3.2 ${T['pc.versions.older']} ${T['pc.versions.pick']}`]),
      `goback: each with what it is: ${JSON.stringify(await page.run(rows))}`);
      await well(page, 'goback: the versions');
      await page.shot(join(pictures, '390-versions.png'));
      await does(far, 'goback: to a newer one', [['versiongo', '3.0.1']], async () => {
        await press(page, '3.0.1');
        await press(page, 'update.install');
      });
      check(await says(page, 'ask.tv'), 'goback: it is asked at the TV');
      const versions = async () => {
        await page.key('Escape');
        await press(page, 'update');
        await press(page, 'pc.versions.all');
        await page.until(row('2.0.1'));
      };
      for (const [which, wait] of [['pc.versions.keep', '2.0.1'], ['pc.versions.copy', '2.0.1/copy']]) {
        await versions();
        await does(far, `goback: to one with its own settings: ${which}`, [['versiongo', wait]], async () => {
          await press(page, '2.0.1');
          await press(page, which);
        });
      }
      for (const [one, why, what] of [['1.3.2', 'pc.versions.back.why', 'to one that has none'], ['1.9', 'pc.versions.here.why', 'to the one that is kept here']]) {
        await versions();
        await does(far, `goback: ${what}`, [['versiongo', one]], async () => {
          await press(page, one);
          check(await reads(page, '.sheet p', T[why]), `goback: ${what}: what is going to happen is said`);
          await press(page, 'pc.versions.go');
        });
      }
      for (const [state, key] of [[{state: 'waiting', all: []}, 'update.waiting'], [{state: 'locked', all: []}, 'pc.locked'], [{state: 'failed', all: []}, 'pc.versions.none'],
        [{state: 'looking', all: []}, 'update.looking'], [{state: 'failed', why: 'The list has expired', all: []}, 'The list has expired']]) {
        gives(far, '37', state);
        await versions.call();
        check(await reads(page, '.sheet', T[key] || key) && await page.run(`!${seen('.versions .row')}.length`), `goback: ${state.state}, in words: ${key}`);
      }
      gives(far, '37', {...all[37], all: [{v: '3.0.1', k: 'newer', notes: 'http://example.org/a'}, {v: '2.0.1', k: 'older', notes: 'javascript:alert(1)'}]});
      await versions();
      check(await page.run(`!document.querySelector('.versions a')`), 'goback: no link that is not of the web, and safe');
      await page.key('Escape');

      // the copies: that of the phone
      await press(page, 'pc.copies');
      check(await reads(page, '.sheet', T['pc.copies.out']), 'goback: what is never in the copy of the phone is said');
      check(await page.until(`${row(T['pc.copies.keep'])}`) && await page.run(`!${row(T.undo)}?.includes(${JSON.stringify(T['pc.copies.phone.undo'])})`), 'goback: nothing to undo yet');
      await well(page, 'goback: the copies');
      await page.shot(join(pictures, '390-copies.png'));
      await page.run(`window.kept = []; window.blobs = []; URL.createObjectURL = b => (blobs.push(b), 'blob:none'); HTMLAnchorElement.prototype.click = function() { kept.push(this.download); }`);
      await press(page, 'pc.copies.keep');
      check(await says(page, 'pc.copies.kept') && /^hades-settings-\d{4}-\d\d-\d\d\.json$/.test((await page.run('kept'))[0]) && same(JSON.parse(await page.run('blobs[0].text()')), COPY), 'goback: a copy in the phone, as the player gave it');
      far.kodi('comes 42 question');
      await far.sure();
      const bytes = Buffer.from(JSON.stringify(COPY)).length;
      await does(far, 'goback: one that comes back', o => o.length === 1 && o[0][0] === 'settingsin' && o[0].at(-1) === `${bytes} bytes`, () => chooses(page, 'pc.copies.bring', 'copy.json', bytes), 1200);
      check(await says(page, 'ask.tv'), 'goback: and it is asked at the TV');
      far.tell('brought', 3, {n: 1, how: 'put', changed: 12, left: 2, undo: true});
      check(await reads(page, '.sheet .note', `${text('pc.copies.put', {n: 12})} ${text('pc.copies.left', {n: 2})}`), 'goback: what became of it');
      await does(far, 'goback: undone', [['settingsback']], () => press(page, `${T.undo} ${T['pc.copies.phone.undo']}`));
      far.tell('brought', 3, {n: 2, how: 'undone', changed: 12, left: 0, undo: false});
      check(await reads(page, '.sheet .note', T['pc.copies.undone']), 'goback: and it is as it was');
      far.tell('brought', 3, {n: 3, how: 'no', changed: 0, left: 0, undo: false});
      check(await reads(page, '.sheet .note', T['pc.copies.no']), 'goback: the TV said no');
      far.kodi('comes 42 not');
      await far.sure();
      await chooses(page, 'pc.copies.bring', 'photo.json', 900);
      check(await says(page, 'pc.copies.not'), 'goback: a file that is not one');
      await does(far, 'goback: one that is too large does not leave the phone', [], () => chooses(page, 'pc.copies.bring', 'film.json', 512 * 1024 + 1), 900);
      check(await page.until(`document.querySelector('#say.on')?.textContent === ${JSON.stringify(T['file.large'].replace('{most}', '524 kB'))}`, 4000), `goback: one that is too large does not leave the phone, and that is said: ${await page.run(`document.querySelector('#say').textContent`)}`);

      // ... and those of the PC
      far.kodi('comes 40 question');
      await far.sure();
      await does(far, 'goback: one of the PC', [['copydo', 'back', all[39].all[0].id]], async () => {
        await click(page, `.sheet section:last-of-type .group .row`);
        await press(page, 'pc.copies.back.yes');
      });
      check(await says(page, 'ask.tv'), 'goback: asked at the TV too');
      await page.key('Escape');
      await press(page, 'pc.copies');
      await does(far, 'goback: the last one, undone', [['copydo', 'undo', '']], () => press(page, 'pc.copies.undo.here'));
      far.kodi('comes 40 done');
      await far.sure();
      gives(far, '39', {...all[39], state: 'making'});
      await does(far, 'goback: a new one', [['copydo', 'make', '']], async () => {
        await press(page, 'pc.copies.make');
        far.tell('back', 4, {versions: 1, copies: 2});
      });
      check(await page.until(`document.querySelector('.sheet progress')`) && await page.run(`!${seen('.sheet .btn')}.some(b => b.textContent === ${JSON.stringify(T['pc.copies.make'])})`), 'goback: it is being made, and there is no other at once');
      for (const [state, words] of [[{state: 'room', missing: 700, all: []}, T['pc.copies.room'].split('{')[0]], [{state: 'locked', all: []}, T['pc.locked']], [{state: 'waiting', all: []}, T['pc.copies.waiting']],
        [{state: 'clean', all: []}, T['pc.copies.clean']], [{state: 'failed', all: []}, T['pc.copies.failed']]]) {
        gives(far, '39', state);
        far.tell('back', 4, {versions: 1, copies: Math.random()});
        check(await reads(page, '.sheet', words), `goback: ${state.state}, in words`);
      }
      await page.key('Escape');

      // the player closed by itself: when, and what it wrote before
      const when = Math.floor(Date.now() / 1000) - 60;
      gives(far, '160', {...all[160], crash: when, before: {at: when - 5000, crash: true}});
      await page.go(URL_);
      await phase(page, 'in');
      await section(page, 'pc');
      const hour = await page.run(`new Date(${when} * 1000).toLocaleString('en-GB', {hour: 'numeric', minute: '2-digit'})`);
      check(await reads(page, '.odd', text('pc.crash', {when: hour}).slice(0, -1)), `goback: that it closed, and at what time: ${await page.text('.odd')}`);
      check(await page.text('main h1') === T.pc, `goback: and not that everything is fine: ${await page.text('main h1')}`);
      far.lines.length = 0;
      await press(page, text('pc.crash', {when: hour}).slice(0, -1));
      check(await page.until(`${seen('.sheet .row')}.find(r => r.textContent.includes(${JSON.stringify(T['pc.log.before.why'])}))?.click() === undefined && document.querySelector('.log')`),
        'goback: what it wrote before is there');
      check(await reads(page, '.log', 'The last line of the session before'), 'goback: the log of the session before');
      await well(page, 'goback: the log');
      const both = await later(far, 300);
      check(both.some(o => o[0] === 'logbefore') && !both.some(o => o[0] === 'log'), `goback: that one, and not the one of now: ${JSON.stringify(both.map(o => o[0]))}`);
      await press(page, 'pc.log.now');
      check(await reads(page, '.log', 'CurlFile') && await page.run(`!document.querySelector('.log').textContent.includes('session before')`), 'goback: and the one of now');
      far.kodi('comes 36 nothing');
      await far.sure();
      await press(page, 'pc.log.before');
      check(await reads(page, '.sheet .cap', T['pc.log.none']), 'goback: that there is none is said');
      check(await page.run(`!${seen('.sheet .btn')}.some(b => b.textContent === ${JSON.stringify(T.keep)})`), 'goback: and there is nothing to keep');
      await page.key('Escape');

      // another system
      await press(page, 'power.all');
      await press(page, 'pc.into');
      check(same(await page.run(`${seen('.sheet .row')}.map(r => r.innerText.replace(/\\s+/g, ' ').trim())`), [`${T['power.windows']} ${T['power.windows.why']}`, `${text('pc.into.one', {name: 'Fedora Linux'})} ${T['pc.into.first']}`]),
        'goback: the systems of the PC');
      await does(far, 'goback: one that is allowed is asked about here', [['startin', 'Windows']], async () => {
        await press(page, 'power.windows');
        await press(page, 'power.windows');
      });
      far.kodi('comes 35 question');
      await far.sure();
      await press(page, 'power.all');
      await press(page, 'pc.into');
      await does(far, 'goback: one that nobody has allowed is asked about at the TV', [['startin', 'Fedora Linux']], () => press(page, text('pc.into.one', {name: 'Fedora Linux'})));
      check(await says(page, 'ask.tv'), 'goback: and the phone says so');
      // who changes the picture, and no more, has the copy of the phone; and nothing of the PC
      gives(far, '39', all[39]);
      const other = await enters(far, await browser.page(), 3);
      far.lines.length = 0;
      await section(other, 'picture');
      await press(other, 'look');
      await press(other, 'look.all');
      await press(other, 'pc.copies');
      check(await reads(other, '.sheet', T['pc.copies.keep']) && !(await other.run(`document.querySelector('.sheet').textContent`)).includes(T['pc.copies.here']) && !(await later(far, 300)).some(o => o[0] === 'copies'),
        'goback: who changes the picture has the copy of the phone, and not those of the PC');
      return [page, other];
    },

    /** A computer: the sections on the left, what plays at the foot, the remote control on the right; and all of it with the keyboard */
    async desk(far, browser) {
      const page = await enters(far, await browser.page({touch: false, width: 1280, height: 800, scale: 1}), 4);
      film(far);
      await house(far, browser);
      for (const [width, height] of [[1180, 820], [1280, 720], [1280, 900], [1440, 900], [1920, 1080], [2560, 1440]]) {
        await page.size(width, height, false, 1);
        await page.go('about:blank');
        await page.go(URL_);
        await phase(page, 'in');
        for (const id of ['now', 'library', 'picture', 'sound', 'pc']) {
          await section(page, id);
          await sleep(300);
          await page.still();
          await well(page, `desk: ${width} x ${height}, ${id}`);
          const places = await page.run(`(() => { const at = s => { const e = document.querySelector(s); if (!e?.checkVisibility()) return null; const r = e.getBoundingClientRect(); return [r.left, r.top, r.right, r.bottom].map(Math.round); };
            return {rail: at('.rail'), dock: at('.dock'), deck: at('.deck'), wide: document.documentElement.clientWidth}; })()`), {rail, dock, deck, wide} = places;
          check(rail && rail[0] === 0 && rail[3] >= height - 1 && dock && dock[2] === wide && dock[3] >= height - 1, `desk: ${width}, ${id}: the sections on the left and the remote control on the right: ${JSON.stringify(places)}`);
          check(id === 'now' ? !deck : deck && deck[3] === height && deck[0] >= rail[2] - 1 && deck[2] <= dock[0] + 1, `desk: ${width}, ${id}: what plays is at the foot, between them: ${JSON.stringify(places)}`);
          await page.shot(join(pictures, `${width}-${height}-${id}.png`));
        }
      }
      await page.size(1920, 1080, false, 1);
      check(await page.text('.deck b') === 'First light' && await page.run(`document.querySelector('.deck .when').textContent.includes('1:18')`), 'desk: what plays, and where it is');
      await does(far, 'desk: its keys', [['seekby', -10], ['pauseto', 1], ['seekby', 10], ['chapter', 1], ['nextepisode'], ['stop']], async () => {
        for (const what of ['skip.back', 'pause', 'skip.on', 'chapter.on', 'pc.tv.next', 'stop']) {
          await page.run(`${seen('.deck button')}.find(b => (b.ariaLabel || b.textContent) === ${JSON.stringify(T[what])}).click()`);
          await sleep(90);
        }
      });
      idle(far);
      check(await page.until(`!${seen('.deck')}.length`), 'desk: with nothing on there is no foot');
      film(far);
      // the keyboard alone: past the sections, one by one, and back; and each section with its number
      await page.run(`document.activeElement?.blur(); window.scrollTo(0, 0)`);
      await page.key('Tab');
      const on = `(() => { const e = document.activeElement; return [e.tagName, (e.ariaLabel || e.textContent || '').trim(), getComputedStyle(e).outlineStyle !== 'none' && parseFloat(getComputedStyle(e).outlineWidth) > 0, e.getBoundingClientRect().width > 20 && getComputedStyle(e).clipPath === 'none']; })()`;
      check(same(await page.run(on), ['BUTTON', T['desk.skip'], true, true]), `desk: first of all, the way past the sections, and it is seen: ${JSON.stringify(await page.run(on))}`);
      await page.key('Enter');
      check(await page.run(`document.activeElement.tagName`) === 'MAIN', 'desk: and it goes to what the section has');
      for (const [key, id] of [['2', 'remote'], ['3', 'library'], ['4', 'picture'], ['5', 'sound'], ['7', 'pc'], ['1', 'now']]) {
        await page.key(key);
        check(await page.until(`document.querySelector('main.${id}')`) && await page.run(`document.activeElement.tagName === 'MAIN'`), `desk: ${key} is ${id}`);
      }
      await page.key('/');
      check(await page.until(`document.activeElement?.tagName === 'INPUT'`), 'desk: / looks for something');
      await page.key('1');
      check(await page.run(`!!document.querySelector('.sheet, .find') && document.querySelector('main').className`) !== 'library', 'desk: and what is written there is written');
      await page.key('Escape');
      await sleep(300);
      // (every one that the keyboard gets to is in sight, and nothing keeps it: it goes round)
      await section(page, 'picture');
      await page.run(`document.activeElement?.blur()`);
      const been = [];
      for (let i = 0; i < 160; ++i) {
        await page.key('Tab');
        const one = await page.run(`(() => { const e = document.activeElement; if (e === document.body) return null; const r = e.getBoundingClientRect();
          e.dataset.been ||= ++window.beens || (window.beens = 1); return [e.dataset.been, e.closest('.rail') ? 'rail' : e.closest('.dock') ? 'dock' : e.closest('.deck') ? 'deck' : 'main',
            !!(e.ariaLabel || e.textContent.trim() || e.labels?.length || e.getAttribute('aria-labelledby')), r.width > 0 && r.bottom > 0 && r.top < innerHeight]; })()`);
        if (!one || been.some(b => b[0] === one[0]))
          break;
        been.push(one);
      }
      const order = been.map(b => b[1]).filter((w, i, all) => w !== all[i - 1]);
      check(same(order, ['rail', 'main', 'deck', 'dock']), `desk: the keyboard goes through the sections, the section, the foot and the remote control: ${order}`);
      check(been.length > 30 && been.every(b => b[2]) && been.every(b => b[3]), `desk: each with a name, and in sight: ${been.filter(b => !b[2] || !b[3]).length} of ${been.length}`);
      return [page];
    },

    /** The parts of 3.1, at the sizes of phones and of a tablet both ways, with letters as large as a person may want */
    async sizes31(far, browser) {
      const page = await enters(far, await browser.page(), 4);
      film(far);
      await house(far, browser);
      for (const [width, height, letters] of [[320, 640], [360, 740], [390, 844], [430, 932], [844, 390], [820, 1180], [1180, 820], [390, 844, 24]]) {
        await page.size(width, height, true, 1);
        await page.go('about:blank');
        await page.go(URL_);
        await phase(page, 'in');
        if (letters)
          await page.run(`document.documentElement.style.fontSize = '${letters}px'`);
        for (const [id, ...steps] of [['now'], ['remote'], ['picture', 'tests'], ['pc'], ['pc', 'pc.copies'], ['pc', 'update', 'pc.versions.all'], ['pc', 'power.all', 'pc.into']]) {
          await page.run(`(document.querySelector('[data-tab=${id}]:not([hidden])') || {}).click?.()`);
          await page.until(`document.querySelector('main.${id}')`);
          for (const step of steps)
            await press(page, step);
          await sleep(250);
          await page.still();
          await well(page, `sizes31: ${width} x ${height}${letters ? `, letters of ${letters}` : ''}, ${[id, ...steps].join(', ')}`);
          if (steps.length && id === 'pc')
            await page.key('Escape');
          await sleep(120);
        }
      }
      return [page];
    },
  };

  const MUTANTS = {
    'held-late-ok': ['held', 'remote.js', `      if (did)\n        skipTap(node, e.pointerId, 350);`, ``, /held: OK for longer is the menu, and nothing else/],
    'held-anywhere': ['held', 'remote.js', `> STILL && clearTimeout(timer)`, `> 1e9 && clearTimeout(timer)`, /held: a finger that slides opens no menu/],
    'buttons-for-all': ['buttons', 'buttons.js', `.filter(one => level() >= one[4])`, ``, /buttons: of who only uses the remote control/],
    'buttons-always': ['buttons', 'buttons.js', `hide(one.node, one.id !== 'keep' && is[one.id] === undefined);`, ``, /what cannot be now has no button/],
    'ears-only-on': ['buttons', 'buttons.js', `() => state.buttons?.ears ? 0 : 1`, `1`, /buttons: ears/],
    'scene-unasked': ['scenes', 'scenes.js', `    sure(t('scene.out.one'), t('scene.out.why', {title, time: hms(one.at * 1000)}), t('scene.out.yes'), async () => {
      if (await does('out', one.id) === 'done')
        again();
    })`, `    does('out', one.id).then(again)`, /scenes: which one/],
    'scene-pictures-again': ['scenes', 'scenes.js', `  if (!pictures.has(id)) {
    const came`, `  if (true) {
    const came`, /scenes: a picture is asked for once/],
    'scene-gone-unsaid': ['scenes', 'scenes.js', `came === 'nothing' ? t('scene.gone') : `, ``, /scenes: one that is not there any more/],
    'what-puts-it': ['whatitdoes', 'what.js', `    at = +slide.input.value;\n    paint();`, `    at = +slide.input.value;\n    put(String(c.o?.[at]?.[0]));\n    paint();`, /what: a finger only looks/],
    'what-moves-always': ['whatitdoes', 'what.js', `if (first && moves && !still)`, `if (first && moves)`, /what: and nothing moves by itself/],
    'version-no-copy': ['goback', 'copies.js', 'copy ? `${one.v}/copy` : one.v', 'one.v', /goback: to one with its own settings: pc.versions.copy/],
    'version-here-unsaid': ['goback', 'copies.js', `one.here ? 'pc.versions.here.why' : `, ``, /goback: to the one that is kept here/],
    'copy-any-size': ['goback', 'copies.js', `const MOST = 512 * 1024`, `const MOST = 512e6`, /too large does not leave the phone/],
    'copies-for-all': ['goback', 'copies.js', `level() >= 4 && ofPc()`, `ofPc()`, /not those of the PC/],
    'system-unasked': ['goback', 'tracks.js', `run: allowed ? () =>`, `run: true ? () =>`, /asked about at the TV/],
    'log-of-now': ['goback', 'pc.js', `    if (before) {`, `    if (false) {`, /goback: the log of the session before/],
    'deck-over-now': ['desk', 'desk.js', `!['now', 'tuning', 'unseen'].includes(shell.section())`, `true`, /desk: 1280, now: what plays is at the foot/],
    'skip-unseen': ['desk', 'page.css', ` .rail .skip:focus-visible{`, ` .rail .skip:active{`, /desk: first of all/],
  };
  return {SCENARIOS, MUTANTS};
}
