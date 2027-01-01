// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The curve of the light, drawn by hand (WebHand.cpp): for the page of the picture by hand and for Picture tuning. What the
// finger does is drawn here at once, with the numbers of shape.js, and is in the film a moment after; the line of the
// player, of the scene that is on, takes its place as soon as it comes. A curve stays only if somebody saves it.
import {el, set, fill, hide, button, sheet, shut, say, buzz} from './dom.js';
import {state, order, pull} from './link.js';
import {seg, pills, row, note, cap, num, some, clamp, drawing, line, named, copy, last, kept, keep, reads, INK} from './kit.js';
import {plane, behind, both, nearer, NEAR, SAY_MS} from './meters.js';
import {inSight} from './live.js';
import {putSetting} from './setting.js';
import {pq, nits, through, fixedOn, along, where, guess, dark, rises, written, listed, typed, POINTS, LEAST, MOST} from './shape.js';
import {t} from './text.js';

export const CURVE = 'videoscreen.hadescurve';
const MAPPED = ['dvll', 'dvhdr10', 'dvsdr', 'hdr10', 'hdrsdr'], BESIDE = ['#8FD6A0', '#86B6FF'], PEAKS = [0, 1000, 2000, 4000, 10000];
/** Whether Hades fits the light of what plays to the screen: only then there is a curve */
export const maps = () => state.now?.s !== 'none' && MAPPED.includes(state.pic?.route);
/** Whether two draw the same, whatever their names */
const same = (a, b) => JSON.stringify([a?.p, !!a?.fixed, a?.fixed && a.peak]) === JSON.stringify([b?.p, !!b?.fixed, b?.fixed && b.peak]);
/** A light, as somebody types it: also with a comma for its decimals */
const light = text => {
  const v = Number(text.trim().replace(',', '.'));
  return text.trim() && Number.isFinite(v) && v >= 0 && v <= MOST ? v : null;
};

/** What corrects the display, and the curves that there are, as the player has them: asked for when any of it is another */
export function hands() {
  let now = null, asked = null, cannot = '';
  return {now: () => now, cannot: () => cannot, async update() {
    const key = JSON.stringify([state.lut?.h, state.lut?.n, state.pic?.v, state.set?.n]);
    if (key === asked || state.lost)
      return;
    asked = key;
    const came = await pull('hand');
    cannot = typeof came === 'string' ? came : '';
    if (came?.words)
      now = came;
    else if (came !== 'nothing' && came !== 'level')
      asked = null;
  }};
}

/**
 * The curve. have: hands(); eyes: an analyser; told(): the profiles as the player has them; ratio: as in drawing().
 * {graph, parts: {pick, point, more}: what goes under it, mark(told): the light of a spot of the picture, update()}
 */
export function bend(have, eyes, told, ratio) {
  // mine: the one that is drawn, {id, name, fixed, peak, p}, or null, the automatic one; there: the one that the lines have
  let mine = null, there = null, taken = '', until = 0, picked = -1, gone = -1, fresh = true, whole = true, other = 0, beside = [];
  let lines = null, scene = null, spot = null, place = null, near = null, asked = 0, later = 0;
  const held = () => performance.now() < until || send.waits(), touch = () => until = performance.now() + 1500;
  const can = () => !!state.pic?.can, reach = () => lines?.peak || mine?.peak || eyes.now()?.limit || 1000;
  const wholeNow = () => whole && !!lines || !!mine?.fixed;

  // ---- what is drawn
  /** The whole line, in PQ at the greys of the player: its own, or as it will be when what the finger did gets there */
  const now = () => lines && (same(mine, there) ? lines.now : guess(lines.now, lines.auto, there, mine, lines));
  /** The light that something of the film has on the screen */
  const shows = (film, one = now()) => one ? nits(along(one, pq(film))) : mine?.fixed ? nits(fixedOn(mine, pq(reach()))(pq(film))) : null;
  const greys = Array.from({length: 193}, (_, i) => i / 192);
  const graph = drawing(t('curve'), ratio, (x, w, h) => {
    const all = wholeNow(), peak = reach(), far = mine?.p.at(-1)?.[0] || 0;
    const black = near?.on(), least = black ? NEAR.least : .01;
    const most = black ? NEAR.inMost : [1000, 4000, 10000].find(n => n >= Math.max(lines?.most || 0, other, far)) || MOST;
    place = plane(x, w, h, {least, inMost: most, outMost: black ? NEAR.outMost : all ? peak * 1.3 : most, limit: all ? peak : 0,
      histogram: scene, left: all ? '' : t('hand.asif')});
    const {b, X, Y} = place, first = pq(least), last = pq(most), at = greys.map(v => first + (last - first) * v);
    const draw = (f, ink, thick, dash) => line(x, at.map(v => [X(nits(v)), clamp(Y(f(v)), b.t, b.b)]), ink, thick, dash);
    if (all && lines)
      draw(v => nits(along(lines.auto, v)), '#ffffff80', 1.5, [2, 5]);
    if (!all)
      draw(nits, '#ffffff80', 1.5, [2, 5]);
    if (all && lines?.other)
      draw(v => nits(along(lines.other, v)), INK.light, 2, [9, 5]);
    if (all)
      lines?.beside.forEach((one, i) => one.length && draw(v => nits(along(one, v)), BESIDE[i], 2, [[5, 4], [2, 3]][i]));
    const mineLine = now(), f = mine && !empty() ? through(mine) : null;
    draw(all ? v => mineLine ? nits(along(mineLine, v)) : nits(fixedOn(mine, pq(peak))(v)) : v => f ? nits(f(v)) : nits(v), INK.paper, 2.8, []);
    if (spot && film(spot.light) !== null && film(spot.light) <= most) {
      const from = film(spot.light);
      line(x, [[X(from), b.t], [X(from), b.b]], INK.light, 1.5, [4, 4]);
      x.beginPath();
      x.arc(X(from), clamp(Y(all ? spot.light : f ? nits(f(pq(from))) : from), b.t, b.b), 5, 0, 7);
      x.fillStyle = INK.light;
      x.fill();
    }
    dots(all);
  });
  const empty = () => mine && !mine.p.length;
  /** The light of the film that comes out as that of the screen; null: there is nothing to know it from */
  const film = shown => lines ? nits(where(now(), pq(Math.max(shown, 0)))) : null;
  /** What a point has to have for its light to be that one, where the drawing has it */
  const worth = shown => !wholeNow() || mine?.fixed || !lines ? shown : nits(where(guess(lines.now, lines.auto, there, null, lines), pq(shown)));
  const height = ([from, to]) => wholeNow() ? shows(from) ?? to : to;

  // ---- the points, each one a control of its own
  const layer = el('div', {class: 'dots'});
  graph.node.append(layer);
  graph.node.classList.add('bend');
  near = nearer(graph);
  reads(graph, x => {
    if (!place || x < place.b.l || x > place.b.r)
      return null;
    const light = place.nitsX(x), f = !wholeNow() && mine && !empty() ? through(mine) : null;
    // (as if the film had another light: it says so in the drawing)
    const text = wholeNow() ? both(light, shows(light) ?? -1) : `${both(light, -1)} → ${some(f ? nits(f(pq(light))) : light)} nits`;
    return {x, bounds: place.b, text};
  });
  const dots = all => {
    const p = mine?.p || [];
    while (layer.children.length > p.length)
      layer.lastChild.remove();
    while (layer.children.length < p.length)
      layer.append(dot(layer.children.length));
    p.forEach(([from, to], i) => {
      const one = layer.children[i], shown = height([from, to]);
      hide(one, from > NEAR.inMost && near.on()); // (out of what is looked at)
      one.style.left = place.X(from) + 'px';
      one.style.top = clamp(place.Y(shown), place.b.t, place.b.b) + 'px';
      set(one, {class: i === gone ? 'dot out' : i === picked ? 'dot on' : 'dot', 'aria-label': t('hand.point', {n: i + 1, all: p.length}),
        'aria-valuenow': Math.round(pq(shown) * 1000), 'aria-valuetext': t(all ? 'hand.point.shown' : 'hand.point.asif',
          {film: some(from), shown: some(shown)})});
    });
    graph.tell(!mine ? t('hand.curve.auto') : t('hand.curve.points', {n: p.length}));
  };
  const dot = i => {
    const one = el('div', {role: 'slider', tabindex: 0, 'aria-orientation': 'vertical', 'aria-valuemin': 0, 'aria-valuemax': 1000});
    one.addEventListener('pointerdown', e => !e.button && drag(i, e, one));
    one.addEventListener('focus', () => pick(i));
    one.addEventListener('keydown', e => {
      const by = e.shiftKey ? .002 : e.key.startsWith('Page') ? .04 : .01;
      const step = {ArrowUp: [0, by], ArrowDown: [0, -by], ArrowRight: [by, 0], ArrowLeft: [-by, 0], PageUp: [0, by], PageDown: [0, -by]}[e.key];
      const [from, to] = mine.p[i], away = e.key === 'Delete' || e.key === 'Backspace';
      if (!step && !away)
        return;
      e.preventDefault();
      if (away)
        return remove(i);
      moves(i, nits(pq(from) + step[0]), step[0] ? to : worth(nits(clamp(pq(height([from, to])) + step[1], 0, 1))));
    });
    return one;
  };
  const pick = i => {
    picked = i;
    graph.paint();
    tellPoint();
  };
  /** Between its neighbours: a curve never turns back */
  const moves = (i, from, to) => {
    const [a, b] = [mine.p[i - 1], mine.p[i + 1]], gap = .004;
    const x = nits(clamp(pq(from), a ? pq(a[0]) + gap : pq(LEAST), b ? pq(b[0]) - gap : 1));
    mine = {...mine, p: mine.p.map((one, k) => k === i ? [x, clamp(to, a ? a[1] : 0, b ? b[1] : MOST)] : one)};
    changed();
  };
  const remove = i => {
    mine = {...mine, p: mine.p.filter((_, k) => k !== i)};
    fresh = true;
    if (mine.p.length) {
      picked = Math.min(i, mine.p.length - 1);
      changed();
      layer.children[picked]?.focus({preventScroll: true});
    } else
      choose(0);
  };
  /** One more, where there is nothing near; \return its place in the list, or -1 */
  const add = (from, to) => {
    const p = mine?.p || [];
    if (p.length >= POINTS) {
      say(t('hand.points.full', {most: POINTS}));
      return -1;
    }
    if (p.some(one => Math.abs(pq(one[0]) - pq(from)) < .008))
      return -1;
    const next = [...p, [from, to]].sort((a, b) => a[0] - b[0]), i = next.findIndex(one => one[0] === from);
    next[i][1] = clamp(to, next[i - 1]?.[1] ?? 0, next[i + 1]?.[1] ?? MOST);
    mine = {id: mine?.id, name: mine?.name || '', fixed: !!mine?.fixed, peak: mine?.peak || reach(), p: next};
    picked = i;
    fresh = true;
    return i;
  };
  const drag = (i, e, on) => {
    e.preventDefault();
    on.setPointerCapture(e.pointerId);
    on.focus?.({preventScroll: true});
    pick(i);
    fresh = true;
    const from = mine, move = q => {
      const r = graph.canvas.getBoundingClientRect(), [px, py] = [q.clientX - r.left, q.clientY - r.top];
      touch();
      // (far enough out, it is taken away when the finger goes up)
      const out = py < place.b.t - 46 || py > place.b.b + 52;
      if (out !== (gone === i)) {
        gone = out ? i : -1;
        buzz(10);
      }
      if (out)
        return graph.paint();
      moves(i, place.nitsX(px), py > place.b.b - 2 ? 0 : worth(place.nitsY(py)));
    }, end = q => {
      for (const [name, fn] of [['pointermove', move], ['pointerup', end], ['pointercancel', end]])
        on.removeEventListener(name, fn);
      const out = gone === i;
      gone = -1;
      if (out) {
        mine = from;
        remove(i);
      } else if (q.type === 'pointercancel')
        graph.paint();
    };
    for (const [name, fn] of [['pointermove', move], ['pointerup', end], ['pointercancel', end]])
      on.addEventListener(name, fn);
  };
  const onCurve = from => mine && !empty() ? nits(through(mine)(pq(from))) : from;
  graph.canvas.addEventListener('pointerdown', e => {
    if (e.button || e.pointerType !== 'mouse')
      return;
    // (with a mouse, the line itself can be taken anywhere)
    const r = graph.canvas.getBoundingClientRect(), from = place.nitsX(e.clientX - r.left), start = [e.clientX, e.clientY];
    if (Math.abs(place.Y(height([from, onCurve(from)])) - (e.clientY - r.top)) > 12)
      return;
    const go = q => {
      if (Math.hypot(q.clientX - start[0], q.clientY - start[1]) < 4)
        return;
      stop();
      const i = add(from, onCurve(from));
      if (i >= 0)
        drag(i, e, graph.canvas);
    }, stop = () => {
      graph.canvas.removeEventListener('pointermove', go);
      graph.canvas.removeEventListener('pointerup', stop);
    };
    graph.canvas.addEventListener('pointermove', go);
    graph.canvas.addEventListener('pointerup', stop);
  });
  graph.canvas.addEventListener('dblclick', e => {
    const r = graph.canvas.getBoundingClientRect(), i = add(place.nitsX(e.clientX - r.left), worth(place.nitsY(e.clientY - r.top)));
    if (i >= 0)
      changed();
  });

  // ---- what goes to the film
  const send = last(async () => {
    const one = mine, name = fresh ? 'draw' : 'drag';
    if (!one?.p.length)
      return;
    fresh = false;
    const came = await order('handcurve', [name, written(one, one.name || '-')]);
    if (came?.id)
      ask();
    else if (came === 'not')
      say(t('hand.curve.not'));
    else if (came === 'nothing')
      say(t('look.wait'));
    return came;
  });
  function changed() {
    touch();
    graph.paint();
    tellPoint();
    tellPick();
    // (with no film it is only of this page, until it is saved)
    if (can() && rises(mine.p) && !dark(mine))
      send();
  }
  /** One of those that are kept, or 0, the automatic one: in the film that plays; with none, only here */
  async function choose(id) {
    const one = have.now()?.curves.find(c => c.id === id);
    mine = one ? {...one, name: one.n} : null;
    picked = -1;
    fresh = true;
    touch();
    graph.paint();
    tellPoint();
    tellPick();
    if (!can())
      return;
    const came = await order('try', [CURVE, String(id)]);
    if (came === 'done')
      ask();
    else if (came === 'nothing')
      say(t('look.wait'));
  }
  /** As the player has it, but where a finger is at it, or it was drawn here with no film */
  const take = () => {
    const h = have.now();
    if (!h || held())
      return;
    const one = h.draft && h.draft.id === h.now ? h.draft : h.curves.find(c => c.id === h.now), key = JSON.stringify([h.now, one, can()]);
    if (key === taken)
      return;
    taken = key;
    mine = one ? {...one, name: one.n === '-' ? '' : one.n} : null;
    picked = Math.min(picked, (mine?.p.length || 0) - 1);
    graph.paint();
    tellPoint();
    ask();
  };
  /** The lines of the player, of the scene that is on */
  const ask = last(async () => {
    const came = maps() ? await pull('handlines', [other, ...beside].join(';')) : null;
    // (a film that goes to another place has none for a moment: those that there are stay until there are others)
    if (typeof came === 'string')
      return came;
    const was = !!lines;
    lines = came?.now ? {...came, now: came.now.map(pq), auto: came.auto.map(pq), other: came.other?.map(pq),
      beside: came.beside.map(one => one.map(pq))} : null;
    there = came?.curve || null;
    graph.paint();
    if (was !== !!lines) {
      tellPoint();
      tellMore();
    }
  });
  eyes.add({wants: () => inSight(graph.node) ? 1 : null, show(next) {
    scene = behind(next);
    graph.paint();
    // (the lines are worked out by the thread of the player that draws the film: not with each picture)
    // (and the last one of a scene gets its own also where nothing comes after it, as in a pause)
    later ||= setTimeout(() => {
      later = 0;
      asked = performance.now();
      if (graph.node.isConnected)
        ask();
    }, Math.max(0, asked + SAY_MS - performance.now()));
  }});

  // ---- which one
  const list = pills(t('hand.curves'), id => id === 'mine' || choose(+id)), does = el('div', {class: 'acts'}), warns = el('div', {role: 'status'});
  const isKept = () => {
    const one = have.now()?.curves.find(c => c.id === mine?.id);
    return one && same(one, mine) ? one : null;
  };
  const save = async (which, name) => {
    const came = await order('handcurve', [`keep.${which}`, written(mine, name)]);
    say(came?.id ? t(can() ? 'hand.saved' : 'save.done') : came === 'busy' ? t('save.full', {most: have.now()?.most ?? ''}) : t('save.no'));
    if (came?.id && !can())
      mine = {...mine, id: came.id, name};
    until = 0;
  };
  /** A name as the player keeps it: 40 bytes, without what goes between one curve and another */
  const called = (title, before, yes, run) => named(title, '', before, yes, name => {
    name = name.replace(/[;|]/g, ' ').trim();
    while (new TextEncoder().encode(name).length > 40)
      name = [...name].slice(0, -1).join('').trim();
    return name && run(name);
  });
  function saves() {
    const from = have.now()?.curves.find(c => c.n === mine.name), anew = () => called(t('save.name'), '', t('save'), name => save(0, name));
    if (!from)
      return anew();
    sheet(t('hand.save'), [el('div', {class: 'group'},
      row({icon: 'save', name: t('save.in', {name: from.n}), help: from.by.length ? t('hand.used', {names: from.by.join(', ')}) : '', run: () => {
        shut();
        save(from.id, from.n);
      }}).node, row({icon: 'plus', name: t('hand.save.new'), run: () => {
        shut();
        anew();
      }}).node)]);
  }
  const after = came => came === 'done' ? until = 0 : say(t('save.no'));
  function manage(one) {
    sheet(one.n, [one.by.length > 0 && el('p', {class: 'soft', text: t('hand.used', {names: one.by.join(', ')})}), el('div', {class: 'group'},
      row({icon: 'options', name: t('hand.rename'), run: () => {
        shut();
        called(t('hand.rename'), one.n, t('save'), async name => after(await order('handcurve', [`name.${one.id}`, name])));
      }}).node, row({icon: 'plus', name: t('hand.copy'), run: () => {
        shut();
        save(0, one.n);
      }}).node, row({icon: 'x', name: t('hand.delete'), help: t(one.by.length || one.all ? 'hand.delete.used' : 'hand.delete.why'), run: async () => {
        shut();
        after(await order('handcurve', [`out.${one.id}`, '']));
      }}).node)].filter(Boolean));
  }
  function tellPick() {
    const h = have.now(), one = mine && isKept();
    const drawn = mine && !one ? [['mine', mine.name ? t('hand.of', {name: mine.name}) : t('hand.new')]] : [];
    list.set([[0, t('hand.auto')], ...(h?.curves || []).map(c => [c.id, c.n]), ...drawn], !mine ? 0 : one ? one.id : 'mine');
    fill(does, [!!mine, one?.id, one?.n, can(), h?.now, one?.by, picked], () => [
      button({name: t('hand.add'), icon: 'plus', class: 'btn', run: more}),
      mine && !one && button({name: t('hand.save'), icon: 'save', class: 'btn', run: saves}),
      one && button({name: t('hand.manage', {name: one.n}), icon: 'options', class: 'btn', run: () => manage(one)}),
      one && !can() && h.now !== one.id && button({name: t('hand.everywhere'), icon: 'screen', class: 'btn', run: () =>
        putSetting(CURVE, String(one.id))}),
      mine && button({name: t('hand.none'), icon: 'undo', class: 'btn', run: () => choose(0)})]);
    const black = !!mine && dark(mine);
    fill(warns, [black, h?.bad], () => [black && note(t('hand.curve.dark')), h?.bad && note(t('hand.curve.bad'))]);
  }
  /** One more point: where the picture was pointed at, or in the widest place of what is in sight */
  function more() {
    let from = spot && !spot.over ? film(spot.light) : null;
    if (from === null) {
      const at = [pq(1), ...(mine?.p || []).map(one => pq(one[0])), pq(Math.max(400, lines?.most || 0))].sort((a, b) => a - b);
      const wide = at.slice(1).map((v, i) => v - at[i]), i = wide.indexOf(Math.max(...wide));
      from = mine ? nits((at[i] + at[i + 1]) / 2) : 100;
    }
    const i = add(Math.max(from, .01), onCurve(from));
    if (i < 0)
      return;
    changed();
    layer.children[i]?.focus({preventScroll: true});
  }

  // ---- the numbers of the point that is chosen
  const typedIn = (name, run) => {
    const input = el('input', {type: 'text', inputmode: 'decimal', autocomplete: 'off', enterkeyhint: 'done', class: 'num', 'aria-label': name});
    const word = el('span', {text: name});
    input.addEventListener('change', () => {
      const v = light(input.value);
      if (v !== null)
        run(v);
      tellPoint();
    });
    input.addEventListener('keydown', e => e.key === 'Enter' && input.blur());
    return {node: el('label', {class: 'lit'}, word, el('span', {class: 'in'}, input, el('small', {text: t('nits')}))), set(name, v) {
      set(word, {text: name});
      set(input, {'aria-label': name});
      if (document.activeElement !== input)
        input.value = v < 1 ? num(v, 3) : v < 100 ? num(v, 1) : String(Math.round(v));
    }};
  };
  const type = (from, to) => {
    fresh = true;
    moves(picked, from ?? mine.p[picked][0], to ?? mine.p[picked][1]);
  };
  const film1 = typedIn(t('hand.film'), v => type(Math.max(v, LEAST), null)), screen1 = typedIn(t('hand.screen'), v => type(null, worth(v)));
  const says = el('p', {class: 'cap'}), which = el('b'), numbers = el('div', {class: 'point'}, which, film1.node, screen1.node,
    button({name: t('hand.point.out'), icon: 'x', bare: true, class: 'round', run: () => remove(picked)}));
  const point = el('div', {}, numbers, says);
  function tellPoint() {
    const one = mine?.p[picked], all = wholeNow();
    hide(numbers, !one);
    if (one) {
      set(which, {text: t('hand.point', {n: picked + 1, all: mine.p.length})});
      film1.set(t('hand.film'), one[0]);
      screen1.set(t(all ? 'hand.screen' : 'hand.asif'), height(one));
    }
    set(says, {text: t(!lines && !mine?.fixed ? 'hand.curve.alone' : !mine ? 'hand.curve.how' : mine.fixed ? 'hand.fixed.why' : 'hand.over.why')});
  }

  // ---- for who knows about curves
  const view = seg(t('hand.view'), [['whole', t('hand.whole')], ['yours', t('hand.yours')]], id => {
    whole = id === 'whole';
    graph.paint();
    tellPoint();
  }, 'whole');
  const kind = seg(t('hand.kind'), [['over', t('hand.over')], ['fixed', t('hand.fixed')]], id => turn(id === 'fixed'), 'over');
  const made = typedIn(t('hand.made'), v => {
    if (!mine || v < 10)
      return;
    mine = {...mine, peak: v};
    fresh = true;
    changed();
  });
  /** From one kind to the other, and what is on the screen stays as it is, as near as its points can have it */
  function turn(fixed) {
    if (!!mine?.fixed === fixed)
      return;
    const p = mine?.p || [1, 10, 50, 100, 200, 400, 1000, 4000].filter(n => n <= (lines?.most || 400) * 1.01).map(n => [n, n]);
    const line = now(), under = lines && guess(lines.now, lines.auto, there, null, lines);
    const next = p.map(([from, to]) => [from, fixed ? line ? nits(along(line, pq(from))) : Math.min(to, reach())
      : under ? nits(where(under, pq(mine?.fixed ? shows(from) : to))) : to]);
    mine = {id: mine?.id, name: mine?.name || '', fixed, peak: Math.max(10, reach()), p: next.filter((one, i) => !i || one[1] >= next[i - 1][1])};
    fresh = true;
    picked = -1;
    changed();
    tellMore();
  }
  const text = el('textarea', {rows: 5, spellcheck: 'false', autocapitalize: 'off', autocomplete: 'off', dir: 'ltr', class: 'num',
    'aria-label': t('hand.numbers'), placeholder: '1 1\n10 12\n100 120'});
  const use = button({name: t('hand.numbers.use'), class: 'btn', run: () => {
    const p = typed(text.value);
    if (!p)
      return say(t('hand.numbers.not', {most: POINTS}));
    mine = {id: mine?.id, name: mine?.name || '', fixed: !!mine?.fixed, peak: mine?.peak || reach(), p};
    picked = -1;
    fresh = true;
    changed();
  }});
  const peaks = pills(t('hand.other'), n => {
    other = +n;
    ask();
    tellMore();
  });
  const others = el('div', {class: 'pills', role: 'group', 'aria-label': t('hand.beside')}), key = el('ul', {class: 'lines'});
  let open = kept('curve', false);
  const opened = el('div', {class: 'opens'}), head = row({name: t('hand.more'), help: t('hand.more.why'), 'aria-expanded': 'false', run: () => {
    open = !open;
    keep('curve', open);
    tellMore();
  }});
  const compare = el('div', {class: 'weigh'}, el('h4', {text: t('hand.other')}), peaks.node, el('h4', {text: t('hand.beside')}), others,
    cap(t('hand.beside.why')));
  opened.append(kind.node, made.node, view.node, compare, el('h4', {text: t('hand.numbers')}), cap(t('hand.numbers.why')),
    el('div', {class: 'find'}, text),
    el('div', {class: 'acts'}, use, button({name: t('copy'), class: 'btn', run: () => copy(listed(mine?.p || []))})));
  function tellMore() {
    const names = told()?.list || [];
    set(head.node, {'aria-expanded': String(open)});
    hide(opened, !open);
    kind.set(mine?.fixed ? 'fixed' : 'over');
    hide(made.node, !mine?.fixed);
    made.set(t('hand.made'), mine?.peak || 0);
    hide(view.node, !lines || !!mine?.fixed);
    hide(compare, !lines);
    peaks.set(PEAKS.map(n => [n, n ? t('nits.of', {n: num(n)}) : t('hand.other.none')]), other);
    beside = beside.filter(i => i < names.length);
    const turnOn = i => {
      beside = beside.includes(i) ? beside.filter(n => n !== i) : [...beside, i].slice(-2);
      ask();
      tellMore();
    };
    fill(others, names.map(one => one.n), () => names.map((one, i) =>
      el('button', {type: 'button', text: one.n, dir: 'auto', on: {click: () => turnOn(i)}})));
    [...others.children].forEach((one, i) => set(one, {'aria-pressed': String(beside.includes(i))}));
    for (const one of [others, others.previousSibling, others.nextSibling])
      hide(one, !names.length);
    // (what each line is, where there is more than one)
    const is = lines ? [[INK.paper, '', mine ? t('hand.now') : ''], mine && ['#ffffffa0', 'dotted', t('hand.auto')],
      other && ['var(--light)', 'dashed', t('hand.other.is', {n: num(other)})], ...beside.map((i, at) => [BESIDE[at], 'dashed', names[i]?.n])]
      .filter(one => one && one[2]) : [];
    fill(key, is, () => is.map(([ink, how, name]) => {
      const sample = el('i');
      sample.style.borderTop = `3px ${how || 'solid'} ${ink}`;
      return el('li', {dir: 'auto'}, sample, name);
    }));
    hide(key, !is.length);
    if (document.activeElement !== text && !text.dataset.typed)
      text.value = listed(mine?.p || []);
  }
  text.addEventListener('input', () => text.dataset.typed = 'yes');
  use.addEventListener('click', () => delete text.dataset.typed);
  return {graph: graph.node, parts: {pick: el('div', {}, list.node, does, warns), key, point,
    more: el('div', {class: 'opener'}, head.node, opened)}, mark(one) {
    spot = one;
    graph.paint();
    return one && lines ? film(one.light) : null;
  }, update() {
    take();
    tellPick();
    tellMore();
    if (!maps() && lines)
      ask();
  }};
}
