// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The first of the page: it brings the rest. A file that does not come (the PC had too much to do, the wifi was cut) is
// asked for again once; and if it does not come then either, the page says that, and not something else.
const STORE = 'hades-web-again';
const kept = (fn, otherwise) => {
  try {
    return fn();
  } catch {
    return otherwise;
  }
};

// (the colours that there were the last time, before anything is seen: theme.js, that comes with the rest, keeps them)
kept(() => {
  const last = JSON.parse(localStorage.getItem('hades-web-colors'));
  document.documentElement.dataset.scheme = last.scheme === 'light' ? 'light' : 'dark';
  for (const [name, value] of Object.entries(last.colors))
    document.documentElement.style.setProperty(`--${name}`, value);
});
// (the texts do not wait for the rest of the page: page.js asks for them again if they do not come)
import('./text.js').then(text => text.begin()).catch(() => {});
try {
  await import('./page.js');
  kept(() => sessionStorage.removeItem(STORE));
} catch {
  // (a browser remembers that a module did not come: only a page that is loaded again asks for it again)
  if (kept(() => !sessionStorage.getItem(STORE) && (sessionStorage.setItem(STORE, '1'), true), false))
    setTimeout(() => location.reload(), 700);
  else
    await failed();
}

async function failed() {
  kept(() => sessionStorage.removeItem(STORE));
  let say = null;
  try {
    const text = await import('./text.js');
    await text.begin();
    if (text.has('load.no'))
      say = text.t;
  } catch { /* (in English, as it is written in the page) */ }
  const old = document.querySelector('.old');
  if (!old)
    return;
  if (say) {
    old.textContent = say('load.no');
    old.nextElementSibling.textContent = say('retry');
  }
  document.getElementById('app').classList.add('failed');
  // (a link, that works where not even this file came; here it keeps the code that the address may have)
  old.nextElementSibling.addEventListener('click', event => {
    event.preventDefault();
    location.reload();
  });
}
