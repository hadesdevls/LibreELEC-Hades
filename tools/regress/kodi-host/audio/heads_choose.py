#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Which heads the headphones have, chosen by measuring, and the questions that find the one of each person.

    heads_choose.py FOLDER [--more]

FOLDER is what "heads_bank.py --study" leaves: the measurements of 96 heads (HUTUBS), as the reader of Kodi reads them, and
each ear of each one as the headphones would play with it. It needs numpy, prints why, and ends with HEADS and QUESTIONS for
heads_bank.py. The same numbers come out each time. With --more, also what another number of heads or of questions would do.

What tells one head from another, once they are as loud and have the same colour, is how the levels of each ear change with
the direction of the sound: they say whether it is in front, behind or above. Two ways to count it, and half of the cost each:

  apart   how many dB the levels differ, in bands as wide as those of an ear from 1 to 16 kHz, over the directions that are
          played, without what is the same in all of them, and with the nearest ear counting more (after Middlebrooks, 1999)
  wrong   how often the sound is heard in the wrong half (in front instead of behind) by a person who compares the rising
          edges of what they hear with those that they know from their own ears (after Baumgartner, Majdak and Laback, 2014)

0 is the same person measured twice (22 and 88), and 1 is the head that Hades had alone until now. Nobody is asked with the
head that is their own.
"""
import argparse
import itertools
import pathlib
import struct

import numpy as np

# The order of DIRECTIONS (AEHead.h): degrees to the right, and up
RIGHT = [(0, 0), (30, 0), (90, 0), (110, 0), (150, 0), (15, 0), (45, 0), (60, 0), (75, 0), (105, 0), (120, 0), (135, 0),
         (165, 0), (180, 0), (0, 20), (180, 20), (0, 40), (45, 40), (90, 40), (135, 40), (180, 40), (0, 60), (180, 60), (0, 90)]
LEFT = [(-a, e) for a, e in RIGHT if a not in (0, 180)]
PLAYED = RIGHT + LEFT
RATE = 48000
PEOPLE = [f"pp{i}" for i in range(1, 97)]
TWICE = {"pp1": "pp96", "pp96": "pp1", "pp22": "pp88", "pp88": "pp22"}
NOBODY = {"pp1", "pp96", "pp88"}  # a dummy, twice, and a person who is there already
HEADS = 4  # how many are chosen, beside the one that was here

# The questions: where the sound goes in each one
WAYS = {"front": [(-30, 0), (0, 0), (30, 0)], "around": [(-30, 0), (30, 0), (150, 0), (-150, 0)], "up": [(0, 0), (0, 40)]}
ASKED = 4  # questions at the most


def unit(azimuth, elevation):
    a, e = np.radians(azimuth), np.radians(elevation)
    return np.stack([np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)], -1)


# ---- bands as wide as those of an ear (Glasberg and Moore, 1990), one beside the other

def of_hz(hz):
    return 21.4 * np.log10(1 + 0.00437 * hz)


CENTRES = (10 ** (np.arange(of_hz(700), of_hz(16500), 1.0) / 21.4) - 1) / 0.00437


def bands(responses, rate, size=1024):
    """dB of each band, of responses [..., samples]"""
    hz = np.fft.rfftfreq(size, 1 / rate)
    wide = 1.019 * 24.7 * (4.37 * CENTRES / 1000 + 1)
    shape = (1 + ((hz[None] - CENTRES[:, None]) / wide[:, None]) ** 2) ** -4.0
    shape /= shape.sum(1, keepdims=True)
    power = np.abs(np.fft.rfft(responses, size, axis=-1)) ** 2
    return 10 * np.log10(power @ shape.T + 1e-12)


def between(responses, rate, size=1024, finer=16):
    """Microseconds that the left ear hears after the right one, up to 1.5 kHz, of responses [..., 2, samples]"""
    bins = np.fft.rfft(responses, size, axis=-1)
    hz = np.fft.rfftfreq(size, 1 / rate)
    part = np.clip((hz - 200) / 200, 0, 1) * np.clip((1800 - hz) / 600, 0, 1)
    alike = np.fft.irfft(bins[..., 0, :] * np.conj(bins[..., 1, :]) * part, size * finer, axis=-1)
    most = int(0.0009 * rate * finer)
    alike = np.concatenate([alike[..., -most:], alike[..., :most + 1]], -1)
    return (alike.argmax(-1) - most) / (rate * finer) * 1e6


# ---- what the tool of Kodi's code wrote

def measured(folder, name):
    data = (folder / f"{name}.raw").read_bytes()
    rate, taps, places = struct.unpack_from("<3d", data)
    at = np.frombuffer(data, "<f8", int(places) * 4, 24).reshape(-1, 4)
    return rate, at[:, :2], np.frombuffer(data, "<f4", offset=24 + 32 * int(places)).reshape(int(places), 2, int(taps))


def plays(folder, name):
    data = (folder / f"{name}.fir").read_bytes()
    taps, places = struct.unpack_from("<2I", data)
    return np.frombuffer(data, "<f8", offset=8).reshape(places, taps, 2).transpose(0, 2, 1)


def shares(places, target):
    """The three measurements around a direction, and how much of each"""
    near = np.argsort(-(places @ target), kind="stable")[:24]
    if places[near[0]] @ target > np.cos(np.radians(0.5)):
        return [(near[0], 1.0)]
    for last in range(2, len(near)):
        for two in itertools.combinations(range(last), 2):
            three = near[[*two, last]]
            sides = places[three].T
            if abs(np.linalg.det(sides)) < 1e-5:
                continue
            much = np.linalg.solve(sides, target)
            if much.min() > -1e-6:
                much = np.clip(much, 0, None)
                return list(zip(three, much / much.sum()))
    return [(near[0], 1.0)]


def spread(places, points=4000):
    """How much of all the directions each measurement stands for"""
    i = np.arange(points)
    z = 1 - (2 * i + 1) / points
    flat, turn = np.sqrt(1 - z * z), np.pi * (3 - 5 ** 0.5) * i
    all_of = np.stack([flat * np.cos(turn), flat * np.sin(turn), z], 1)[z > places[:, 2].min() - 0.1]
    much = np.bincount((all_of @ places.T).argmax(1), minlength=len(places)).astype(float)
    return much / much.sum()


# ---- is a measurement a good one?

def quality(folder):
    """The names of those with an ear that is off, and of those with anything else that no other has"""
    said = {"ears": [], "one place": [], "sides": [], "noise": []}
    for name in PEOPLE:
        rate, at, responses = measured(folder, name)
        level, where = bands(responses, rate), unit(at[:, 0], at[:, 1])
        common = 10 * np.log10((10 ** (level / 10)).mean(0))
        said["ears"].append(np.std(common[0] - common[1]) + abs((common[0] - common[1]).mean()))
        # a direction beside what the four around it say, by the ear that is not behind the head (50 degrees down and up)
        own = level - level.mean(0)
        apart = where @ where.T - 9 * np.eye(len(where))
        around = np.argsort(-apart, 1, kind="stable")[:, :4]
        jump = np.sqrt(((own - own[around].mean(1)) ** 2).mean(-1))
        side = np.stack([-where[:, 1], where[:, 1]], 1)
        said["one place"].append(jump[(side > -0.3) & (at[:, 1:] > -51)].max())
        # the time between the ears of a place and of the one on the other side
        time = between(responses, rate)
        other = (where @ (where * [1, -1, 1]).T).argmax(1)
        said["sides"].append(np.percentile(np.abs(time + time[other])[np.abs(where[:, 2]) < 0.95], 95))
        # what there is before the sound
        highest = np.abs(responses).max(-1)
        before = []
        for ear in range(2):
            start = (np.abs(responses[:, ear]) > 0.15 * highest[:, ear, None]).argmax(-1) - int(0.0004 * rate)
            before += [(responses[k, ear, :n] ** 2).mean() / highest[k, ear] ** 2 for k, n in enumerate(start) if n > 8]
        said["noise"].append(10 * np.log10(np.median(before) + 1e-12))
    off, odd = set(), set()
    print("quality of a measurement: middle of the 96, and those more than 3.5 deviations over it")
    for what, values in said.items():
        values = np.array(values)
        middle = np.median(values)
        many = (values - middle) / (1.4826 * np.median(np.abs(values - middle)))
        found = [PEOPLE[i] for i in np.nonzero(many > 3.5)[0]]
        print(f"  {what:10s} {middle:7.2f}   {', '.join(f'{n} {values[PEOPLE.index(n)]:.1f}' for n in found)}")
        (off if what == "ears" else odd).update(found)
    return off, odd


# ---- a person who listens

POLAR = np.arange(-50, 231, 5)  # from below in front, over the head, to below behind
AT = unit(*np.array(PLAYED, float).T)
SIDE = np.degrees(np.arcsin(np.clip(AT[:, 1], -1, 1)))
UP = np.degrees(np.arctan2(AT[:, 2], AT[:, 0]))
UP = np.where(UP < -90, UP + 360, UP)
SIDES = sorted(set(np.round(SIDE, 1)))
SAGITTAL = [d for d in range(len(PLAYED)) if abs(SIDE[d]) <= 61]  # at the very side there is no front and no behind
# So that a person with their own ears goes to the wrong half one time in eight
KNOWS, SURE, MOVES, NEAR_EAR = 0.35, 6.0, 17.0, 13.0


def rising(level):
    return np.maximum(np.diff(level, axis=-1), 0)


class Listeners:
    def __init__(self, folder):
        _, at, _ = measured(folder, PEOPLE[0])
        places = unit(at[:, 0], at[:, 1])
        weights = spread(places)
        pick = np.zeros((len(SIDES), len(POLAR), len(places)))
        for i, side in enumerate(SIDES):
            for k, polar in enumerate(POLAR):
                a, b = np.radians(side), np.radians(polar)
                for place, much in shares(places, np.array([np.cos(a) * np.cos(b), np.sin(a), np.cos(a) * np.sin(b)])):
                    pick[i, k, place] += much
        self.edges = []
        for name in PEOPLE:
            rate, these, responses = measured(folder, name)
            assert np.allclose(these, at, atol=1e-3), name
            level = bands(responses, rate)
            level = level - 10 * np.log10(np.tensordot(weights, 10 ** (level / 10), 1))
            self.edges.append(rising(np.tensordot(pick, level, 1)))
        self.edges = np.array(self.edges)  # person, side, polar, ear, band
        self.apart = np.abs((POLAR[:, None] - POLAR[None] + 180) % 360 - 180)

    def hear(self, level, direction):
        """Where each of them hears a head with these levels [ear, band] play that direction: [person, polar]"""
        side = np.round(SIDE[direction], 1)
        known = self.edges[:, SIDES.index(side)]
        alike = 1 - 1 / (1 + np.exp(-SURE * (np.abs(rising(level) - known).mean(-1) - KNOWS)))
        left = 1 / (1 + np.exp(side / NEAR_EAR))
        alike = alike[..., 0] * left + alike[..., 1] * (1 - left)
        blur = np.exp(-0.5 * (self.apart / (MOVES / np.cos(np.radians(side)))) ** 2)
        alike = alike @ (blur / blur.sum(0)).T
        return alike / alike.sum(1, keepdims=True)

    @staticmethod
    def off(direction):
        return np.abs((POLAR - UP[direction] + 180) % 360 - 180)

    def wrong(self, level):
        """How often in the wrong half, by person"""
        return np.mean([self.hear(level[d], d)[:, self.off(d) >= 90].sum(1) for d in SAGITTAL], 0)


def own_way(level):
    """The levels without what is common to all of the directions, and to all of the bands of each one"""
    level = level - level.mean(-3, keepdims=True)
    level = level[..., CENTRES > 1000]
    return level - level.mean(-1, keepdims=True)


EAR = 1 / (1 + np.exp(-np.stack([-SIDE, SIDE], 1) / NEAR_EAR))
EAR /= EAR.sum()


def apart(one, others):
    return np.sqrt((((own_way(others) - own_way(one)) ** 2).mean(-1) * EAR).sum((-2, -1)))


# ---- the choice

def nearest(cost, chosen):
    return cost[:, chosen].min(1)


def choose(cost, many, start, tries=20):
    """Those `many` columns that, with `start`, leave everybody the nearest to one of them"""
    random = np.random.default_rng(0)
    base, best = cost[:, start], (np.inf, None)
    for _ in range(tries):
        these, moved = list(random.choice(cost.shape[1], many, replace=False)), True
        while moved:
            moved = False
            for i in range(many):
                rest = np.minimum(base, cost[:, these[:i] + these[i + 1:]].min(1, initial=np.inf))
                total = np.minimum(rest[:, None], cost).sum(0)
                if total.min() < total[these[i]] - 1e-9:
                    these[i], moved = int(total.argmin()), True
        total = np.minimum(base, cost[:, these].min(1)).mean()
        if total < best[0] - 1e-12:
            best = (total, sorted(these))
    return best


# ---- the questions

LOOKS, SAME, LAPSE = 2, 8.0, 0.12  # times that each place is heard, degrees that nobody tells apart, answers at random


def answers(listeners, levels, first, second, way):
    """What each person says: the first one is where the light is, the second one is, or they are the same"""
    sums = []
    for level in (levels[first], levels[second]):
        total = np.ones((len(PEOPLE), 1))
        for place in WAYS[way]:
            direction = PLAYED.index(place)
            heard, steps = listeners.hear(level[direction], direction), np.round(listeners.off(direction) / 5).astype(int)
            one = np.stack([np.bincount(steps, h, minlength=37) for h in heard])
            for _ in range(LOOKS):
                total = np.stack([np.convolve(a, b) for a, b in zip(total, one)])
        sums.append(total)
    least = round(SAME * len(WAYS[way]) * LOOKS / 5)
    size = sums[0].shape[1]
    until = np.concatenate([np.zeros((len(PEOPLE), 1)), sums[0].cumsum(1)], 1)
    i = np.arange(size)
    better = (sums[1] * until[:, np.clip(i - least, 0, size)]).sum(1)
    worse = (sums[1] * (1 - until[:, np.clip(i + least + 1, 0, size)])).sum(1)
    told = np.stack([better, worse, 1 - better - worse], 1)
    return (1 - LAPSE) * told + LAPSE / 3


def ask(weight, said, cost, left, asked=()):
    """The question that leaves the least cost, and what follows each answer; or the head, where no question changes it"""
    now = int((weight @ cost).argmin())
    if left == 0:
        return now
    much = np.einsum("p,pqa->qa", weight, said)
    after = np.einsum("p,pqa,ph->qah", weight, said, cost).min(2).sum(1)
    after[list(asked)] = np.inf
    question = int(after.argmin())
    next_ = [ask(weight * said[:, question, a] / much[question, a], said, cost, left - 1, (*asked, question)) for a in range(3)]
    return now if all(n == now for n in next_) else (question, next_)


def ends(tree, said):
    """The probability of each head at the end, for a person who says so"""
    if not isinstance(tree, tuple):
        return {tree: 1.0}
    total = {}
    for a, branch in enumerate(tree[1]):
        for head, much in ends(branch, said).items():
            total[head] = total.get(head, 0) + much * said[tree[0], a]
    return total


def depth(tree, said):
    return 0 if not isinstance(tree, tuple) else 1 + sum(said[tree[0], a] * depth(b, said) for a, b in enumerate(tree[1]))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=pathlib.Path)
    parser.add_argument("--heads", type=int, default=HEADS)
    parser.add_argument("--more", action="store_true", help="also other numbers of heads and of questions")
    options = parser.parse_args()
    folder = options.folder

    off, odd = quality(folder)
    people = [i for i, n in enumerate(PEOPLE) if n not in NOBODY | off]
    ears = [n + side for n in PEOPLE if n not in ({"pp96", "pp88"} | off | odd) for side in "LR"]
    ours = ["ours100", "ours92", "ours108"]
    names = ours + ears + ["pp22", "pp88"]
    level = np.array([bands(plays(folder, n), RATE) for n in names])
    listeners = Listeners(folder)
    own = np.array([bands(plays(folder, n), RATE) for n in PEOPLE])
    far = np.array([[apart(own[p], level[h]) for h in range(len(names))] for p in range(len(PEOPLE))])
    wrong = np.array([listeners.wrong(level[h]) for h in range(len(names))]).T

    # One person measured twice is the floor, and the head that was here is one
    a, b = PEOPLE.index("pp22"), PEOPLE.index("pp88")
    floor = [(m[a, names.index("pp88")] + m[b, names.index("pp22")]) / 2 for m in (far, wrong)]
    one = [m[people, 0].mean() for m in (far, wrong)]
    itself = np.mean([listeners.wrong(own[p])[p] for p in people])
    print(f"{len(people)} people, {len(ears)} ears to choose from")
    print(f"with their own ears: wrong half {itself:.3f}; measured twice: apart {floor[0]:.2f} dB, wrong {floor[1]:.3f}")
    cost = 0.5 * sum((m - f) / (o - f) for m, f, o in zip((far, wrong), floor, one))
    kept = cost.copy()
    for p, name in enumerate(PEOPLE):
        for h, head in enumerate(names):
            if head.rstrip("LR") in (name, TWICE.get(name)):
                cost[p, h] = np.inf
    cost, far, wrong, kept = cost[people], far[people], wrong[people], kept[people]
    row = np.arange(len(people))

    def says(what, chosen):
        best = np.array(chosen)[cost[:, chosen].argmin(1)]
        print(f"  {what:34s} cost {cost[row, best].mean():.3f}   apart {far[row, best].mean():.2f} dB   wrong half {wrong[row, best].mean():.3f}"
              f"   nearest to {[int((best == c).sum()) for c in chosen]}")

    print("today, and the most that these measurements could give (each person with the nearest of all the others):")
    says("the head that was here", [0])
    says("... in its three sizes", [0, 1, 2])
    pool = list(range(3, 3 + len(ears)))
    says("the nearest of all of them", [0] + pool)
    chosen = None
    random = np.random.default_rng(1)
    halves = [random.permutation(len(people)) for _ in range(8)]
    print("chosen, beside the one that was here; and chosen by half of the people, for the other half:")
    for many in (range(1, 9) if options.more else [options.heads]):
        _, these = choose_from(cost, pool, many)
        other = []
        for order in halves:
            for x, y in ((order[::2], order[1::2]), (order[1::2], order[::2])):
                _, some = choose_from(cost[x], pool, many, 5)
                other.append(nearest(cost[y], [0] + some).mean())
        says(f"{many}: " + " ".join(names[h] for h in these), [0] + these)
        print(f"  {'':34s} cost {np.mean(other):.3f} for the other half")
        if many == options.heads:
            chosen = these

    says("those, with the three sizes too", [0, 1, 2] + chosen)

    # The most useful one first: that is the order in which they are shown
    best = np.array(chosen)[cost[:, chosen].argmin(1)]
    chosen.sort(key=lambda h: (-(best == h).sum(), names[h]))
    counts = [int((best == h).sum()) for h in chosen]
    alone = [np.where(np.isinf(cost[:, h]), np.nan, cost[:, h]) for h in chosen]
    print("the chosen ones, each one alone for everybody:")
    middle = np.median([between(plays(folder, PEOPLE[p]), RATE) for p in people], 0)
    sides = np.abs(AT[:, 1]) > 0.2
    result = []
    for h, count, cost_of in zip(chosen, counts, alone):
        time = between(plays(folder, names[h]), RATE)
        size = (middle[sides] * time[sides]).sum() / (time[sides] ** 2).sum()
        ok = ~np.isnan(cost_of)
        print(f"  {names[h]:6s} nearest to {count:2d}   cost {np.nanmean(cost_of):.3f}   wrong half {wrong[ok, h].mean():.3f}   size {size:.3f}")
        result.append((int(names[h][2:-1]), names[h][-1], round(float(size), 3)))
    print("HEADS", result)

    # The time between the ears of the 91, beside that of the middle one
    times = np.array([between(plays(folder, PEOPLE[p]), RATE) for p in people])[:, sides]
    for what, sizes, of in (("today, 3 sizes", (1, 0.92, 1.08), between(plays(folder, "ours100"), RATE)[sides]),
                            ("the middle person", (1,), middle[sides]), ("... in 3 sizes", (1, 0.95, 1.05), middle[sides])):
        less = np.min([np.abs(times - of * s).mean(1) for s in sizes], 0)
        print(f"  the time between the ears, {what:18s} {less.mean():5.1f} us off")

    # The questions
    filled = np.where(np.isinf(cost), kept, cost)
    pairs = list(itertools.combinations(range(len(chosen)), 2))
    questions = [(a, b, w) for a, b in pairs for w in WAYS]
    levels = level[chosen]
    said = np.stack([answers(listeners, levels, *q)[people] for q in questions], 1)
    # (without the few whose own head is one of the chosen ones: they would find it)
    asks = [p for p in range(len(people)) if np.isfinite(cost[p, chosen]).all()]
    print(f"{len(asks)} people who are asked: the nearest of the chosen ones, cost {cost[asks][:, [0] + chosen].min(1).mean():.3f}")
    for many in (range(0, 7) if options.more else [ASKED]):
        end, bad, asked = [], [], []
        for p in asks:
            weight = np.ones(len(people))
            weight[p] = 0
            tree = ask(weight / weight.sum(), said, filled[:, chosen], many)
            total = ends(tree, said[p])
            end.append(sum(m * cost[p, chosen[h]] for h, m in total.items()))
            bad.append(sum(m * wrong[p, chosen[h]] for h, m in total.items()))
            asked.append(depth(tree, said[p]))
        print(f"with {many} questions at the most ({np.mean(asked):.1f} on average): cost {np.mean(end):.3f}, wrong half {np.mean(bad):.3f}")
    tree = ask(np.ones(len(people)) / len(people), said, filled[:, chosen], ASKED)
    print("QUESTIONS", render(tree, questions))


def choose_from(cost, pool, many, tries=20):
    total, these = choose(np.concatenate([cost[:, pool], cost[:, :1]], 1), many, len(pool), tries)
    return total, [pool[i] for i in these if i < len(pool)]


def render(tree, questions):
    """For each question the two heads, from 1, and the way; and after each answer another question, or minus a head"""
    rows = []

    def add(node):
        if not isinstance(node, tuple):
            return -1 - node
        mine = len(rows)
        rows.append(None)
        first, second, way = questions[node[0]]
        rows[mine] = (first + 1, second + 1, list(WAYS).index(way), *[add(n) for n in node[1]])
        return mine

    add(tree)
    return rows


if __name__ == "__main__":
    main()
