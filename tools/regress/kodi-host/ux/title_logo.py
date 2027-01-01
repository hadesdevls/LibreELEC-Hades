#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""title_logo.py <Kodi source>: the logotype of a title, made ready to stand where the title goes.

imagefiles/TitleLogo.h of the source, on logotypes drawn here. Each of the changes listed below must make the same
checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

TESTS = r'''
#include "TitleLogo.h"
#include <cstdio>
using namespace KODI::HADES::LOGO;
int checks = 0, bad = 0;
void is(bool ok, const char* what) { ++checks; if (!ok) { ++bad; std::printf("FAILED %s\n", what); } }
using Colour = std::array<uint8_t, 4>; // blue, green, red, how much
Image Sheet(int w, int h, Colour c = {}) { Image i(w, h); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) std::copy(c.begin(), c.end(), i.At(x, y)); return i; }
void Draw(Image& i, Box b, Colour c) { for (int y = b.y; y < b.y + b.height; ++y) for (int x = b.x; x < b.x + b.width; ++x) std::copy(c.begin(), c.end(), i.At(x, y)); }
std::optional<Image> Done(const Image& i) { return Ready(i.pixels.data(), i.width, i.height, i.width * 4); }
constexpr Colour BLACK{0, 0, 0, 255}, WHITE{255, 255, 255, 255}, NAVY{70, 0, 0, 255}, RED{30, 20, 220, 255};

int main()
{
  {
    Image i = Sheet(800, 400);
    is(!Drawn(i) && !Done(i), "a picture with nothing in it is no logotype");
    Draw(i, {0, 0, 800, 3}, {255, 255, 255, 9});
    is(!Drawn(i), "nor is what nobody can see");
    Draw(i, {100, 150, 400, 60}, WHITE);
    Draw(i, {640, 170, 20, 90}, WHITE);
    is(Drawn(i) == Box{100, 150, 560, 110}, "cut to what is drawn");
    const auto d = Done(i);
    is(d && d->width == 560 && d->height == 110, "never larger than it was drawn");
    is(d && std::equal(d->At(5, 5), d->At(5, 5) + 4, WHITE.begin()) && d->At(450, 5)[3] == 0, "a light one is left as it is");
    std::vector<uint8_t> wide(static_cast<size_t>(400) * 3264, 77);
    for (int y = 0; y < 400; ++y) std::memcpy(wide.data() + y * 3264, i.At(0, y), 3200);
    const auto p = Ready(wide.data(), 800, 400, 3264);
    is(p && d && p->pixels == d->pixels, "with rows longer than the picture");
    is(!Ready(nullptr, 800, 400, 3200) && !Ready(wide.data(), 0, 400, 3200) && !Ready(wide.data(), 800, 400, 3000), "a picture that is not whole");
  }
  {
    Image i = Sheet(5000, 700);
    Draw(i, {10, 10, 4960, 620}, WHITE);
    Draw(i, {3000, 200, 900, 200}, {});
    const auto d = Done(i);
    is(d && d->width == 1240 && d->height == 155, "a wide one by its width");
    Image t = Sheet(1200, 1300);
    Draw(t, {100, 100, 1000, 1024}, WHITE); Draw(t, {400, 400, 200, 200}, {});
    const auto e = Done(t);
    is(e && e->width == 250 && e->height == 256, "a tall one by its height");
  }
  {
    // One pixel of four is white and the others are not there, but have a colour written.
    Image i = Sheet(200, 200, {0, 0, 255, 0});
    for (int y = 0; y < 200; y += 2) for (int x = 0; x < 200; x += 2) std::copy(WHITE.begin(), WHITE.end(), i.At(x, y));
    const Image f = Fitted(i, {0, 0, 200, 200}, 100, 100);
    const uint8_t* p = f.At(50, 50);
    is(f.width == 100 && p[0] == 255 && p[1] == 255 && p[2] == 255 && p[3] == 64, "what is not there has no colour");
    Image g = Sheet(9, 3); Draw(g, {0, 0, 9, 3}, {0, 0, 0, 255}); Draw(g, {0, 0, 5, 3}, WHITE);
    const Image h = Fitted(g, {0, 0, 9, 3}, 2, 3);
    is(h.width == 2 && h.At(0, 0)[0] == 255 && h.At(1, 0)[0] == 28, "each pixel by the part that is of it");
  }
  {
    Image i = Sheet(600, 200);
    Draw(i, {20, 20, 500, 100}, BLACK); Draw(i, {200, 40, 40, 40}, {}); Draw(i, {30, 30, 60, 60}, {60, 60, 60, 255});
    const auto d = Done(i);
    is(d && d->width == 500 && d->height == 100, "a black one keeps its size");
    is(d && d->At(400, 50)[2] == 0xF7 && d->At(400, 50)[0] == 0xF2 && d->At(400, 50)[3] == 255, "and is drawn light");
    is(d && d->At(20, 20)[2] < 0xF7 && d->At(20, 20)[2] > 0xC0, "with its shades"); is(d && d->At(190, 30)[3] == 0, "and what was empty is empty");
    Draw(i, {20, 90, 400, 30}, WHITE);
    const auto e = Done(i);
    is(e && LightOf(e->At(400, 50)) < 10, "one with a good part of light is left alone");
  }
  {
    Image i = Sheet(600, 200);
    Draw(i, {20, 20, 500, 160}, NAVY); Draw(i, {200, 60, 60, 60}, {});
    const auto d = Done(i);
    is(d && d->width == 560 && d->height == 220, "a dark one with colours gets room for its light");
    is(d && d->At(80, 100)[0] == 70 && d->At(80, 100)[2] == 0 && d->At(80, 100)[3] == 255, "and keeps its colours");
    is(d && d->At(22, 100)[3] > 60 && d->At(22, 100)[2] > 0xF0, "the light is around it"); is(d && d->At(0, 0)[3] < 12, "and ends before its edge");
    const auto falls = [&] { for (int x = 1; x < 30; ++x) if (d->At(x, 100)[3] < d->At(x - 1, 100)[3]) return false; return true; };
    is(d && falls(), "always less away from it"); is(d && d->At(279, 219)[3] == d->At(279, 0)[3] && d->At(2, 110)[3] == d->At(557, 110)[3], "the same on every side");
    Image r = Sheet(600, 200); Draw(r, {20, 20, 500, 100}, BLACK); Draw(r, {20, 20, 25, 100}, RED);
    is(ToneOf(r) == Tone::DARK, "one with a mark of colour keeps it");
  }
  {
    Image i = Sheet(300, 100, BLACK); Draw(i, {20, 20, 60, 20}, {40, 40, 40, 255});
    const auto d = Done(i);
    is(d && d->width == 300 && LightOf(d->At(200, 50)) < 1, "a picture that brings its ground is left alone");
  }
  {
    const Image tall = Sheet(60, 300, RED), wide = Sheet(400, 100, WHITE), small = Sheet(20, 10, WHITE);
    is(!Together({}), "no logotypes, no picture of a group");
    const auto one = Together({wide});
    is(one && one->width == 440 && one->height == 240 && Drawn(*one) == Box{20, 70, 400, 100}, "a group of one: its logotype, in the middle");
    const auto two = Together({wide, small});
    is(two && Drawn(*two) == Box{0, 94, 347, 52}, "two in a row, the small one no larger than it is");
    is(two && two->At(337, 119)[3] == 255 && two->At(326, 119)[3] == 0, "each in the middle of its place");
    const auto four = Together({wide, wide, wide, tall});
    is(four && four->At(100, 50)[2] == 255 && four->At(340, 190)[2] == 220 && Drawn(*four)->height == 213, "four in two rows");
    const auto five = Together({wide, wide, wide, wide, wide});
    is(five && five->At(143, 186)[3] == 255 && five->At(30, 186)[3] == 0 && five->At(219, 186)[3] == 0, "the last row in the middle");
    const auto many = Together({wide, wide, wide, wide, wide, tall, tall, tall, tall, tall});
    is(many && many->At(376, 186)[2] == 220 && many->At(219, 186)[3] == 255, "six and no more");
    is(Together({Image{}, wide})->At(330, 119)[3] == 255, "one that could not be read leaves its place");
  }
  std::printf("%d %d\n", bad, checks);
  return bad != 0;
}
'''
CHANGES = (
    ('constexpr uint8_t SEEN = 16;', 'constexpr uint8_t SEEN = 1;'),
    ('while (row[last * 4 + 3] < SEEN)\n      --last;', ''),
    ('top = std::min(top, y);', 'top = 0;'),
    ('std::min({1.0, static_cast<double>(maxWidth)', 'std::min({9.0, static_cast<double>(maxWidth)'),
    ('const float there = part * from[3];', 'const float there = part * 255;'),
    ('(std::min(to, i + 1.0) - std::max(from, static_cast<double>(i))) /\n                                (to - from)', '1.0 / std::max(1.0, std::floor(to) - std::floor(from))'),
    ('static_cast<size_t>(y) * pitch', 'static_cast<size_t>(y) * width * 4'),
    ('pitch < width * 4', 'false'),
    ('empty * 50 < count', 'false'),
    ('light >= 0.15 * all', 'light >= 0.5 * all'),
    ('colour >= 0.03 * all ? Tone::DARK : Tone::PLAIN', 'Tone::PLAIN'),
    ('1 - 0.6 * LightOf(&image.pixels[i]) / 255', '1'),
    ('const int room = 3 * radius;', 'const int room = radius;'),
    ('pass < 3', 'pass < 0'),
    ('sum -= light[first + (i - radius - 1) * step]', 'sum -= light[first + (i - radius) * step]'),
    ('(over ? over[c] * there : 0)', '0'),
    ('  if (count == 0)\n    return std::nullopt;\n', ''),
    ('const int down = count <= 3 ? 1 : 2;', 'const int down = 2;'),
    ('constexpr size_t TOGETHER = 6;', 'constexpr size_t TOGETHER = 9;'),
    ('const int here = std::min(across, count - row * across);', 'const int here = across;'),
    ('+ (width - one.width) / 2', ''),
    ('+ (height - one.height) / 2', ''),
    ('  if (tone == Tone::PLAIN)\n    Lighten(image);\n', ''),
)


def run(tree, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        text = (tree / 'xbmc/imagefiles/TitleLogo.h').read_text()
        if change:
            if text.count(change[0]) != 1:
                raise ValueError(f'expected once: {change[0]!r}')
            text = text.replace(*change)
        (work / 'TitleLogo.h').write_text('#include <array>\n' + text)
        (work / 't.cpp').write_text(TESTS)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        work / 't.cpp', '-o', work / 't'], check=True, cwd=work)
        return subprocess.run([work / 't'], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    if got.returncode:
        print(got.stdout + got.stderr, file=sys.stderr)
    bad, checks = got.stdout.split()[-2:]
    print(f'Title logotype failures: {bad}/{checks}')
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(tree, change).returncode != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('Not caught:', change[0], file=sys.stderr)
    print(f'Changes caught: {sum(caught)}/{len(caught)}')
    sys.exit(bad != '0' or not all(caught))
