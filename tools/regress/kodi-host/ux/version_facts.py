#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""version_facts.py <kodi>: what tells the versions of a film apart in their list (video/VersionFacts.h): which facts are the
same in all of them, the languages, the length and the HDR. Each change listed below has to be seen."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

KODI = Path(sys.argv[1]) / 'xbmc'
CODE = r'''
#include "video/VersionFacts.h"
#include <iostream>
using namespace KODI::VIDEO::VERSIONS;
int wrong = 0;
template<class T> void Is(const char* what, const T& said, const T& wanted)
{
  if (!(said == wanted))
    std::cout << "  " << what << '\n', ++wrong;
}
int main()
{
  Facts remux;
  remux[HDR] = "Dolby Vision 7.6 FEL";
  remux[PICTURE] = "4K";
  remux[SOUND] = "TrueHD Atmos 7.1";
  remux[SIZE] = "68.40 GB";
  Facts copy = remux;
  copy[HDR] = "HDR10+";
  copy[SIZE] = "";
  const Facts two[] = {remux, copy};
  std::array<bool, FACTS> same;
  same.fill(true);
  same[HDR] = same[SIZE] = false;
  Is("two versions: what is not the same, and what one of them does not say", Same(two), same);
  const Facts three[] = {remux, remux, copy};
  Is("three, of which the last is another", Same(three), same);
  const Facts middle[] = {remux, copy, remux};
  Is("three, of which the second is another", Same(middle), same);
  same.fill(true);
  Is("one version", Same(std::span(two, 1)), same);
  Is("none", Same({}), same);
  for (size_t fact = 0; fact < FACTS; ++fact)
    Is("a fact without a name", NAMES[fact].empty(), false);

  using S = std::string;
  Is("2 h 46 min", Length(9960), S("2 h 46 min"));
  Is("2 h 06 min", Length(2 * 3600 + 6 * 60 + 59), S("2 h 06 min"));
  Is("1 h 00 min", Length(3600), S("1 h 00 min"));
  Is("59 min", Length(3599), S("59 min"));
  Is("less than a minute", Length(59), S());
  const S tracks[] = {"English", "", "Spanish", "English", "French"};
  Is("languages", Languages(tracks), S("English, Spanish, French"));
  Is("no language", Languages(std::span(tracks + 1, 1)), S());

  Is("Dolby Vision with its profile", Hdr("dolbyvision", "7.6 FEL", ""), S("Dolby Vision 7.6 FEL"));
  Is("Dolby Vision without it", Hdr("dolbyvision", "", ""), S("Dolby Vision"));
  Is("Dolby Vision and HDR10+", Hdr("dolbyvision", "8.1", "hdr10plus"), S("Dolby Vision 8.1    HDR10+"));
  Is("Dolby Vision over HDR10", Hdr("dolbyvision", "8.1", "hdr10"), S("Dolby Vision 8.1"));
  Is("Dolby Vision over HLG", Hdr("dolbyvision", "8.4", "hlg"), S("Dolby Vision 8.4    HLG"));
  Is("HDR10", Hdr("hdr10", "", ""), S("HDR10"));
  Is("HDR10 twice", Hdr("hdr10", "", "hdr10"), S("HDR10"));
  Is("SDR", Hdr("", "", ""), S());
  return wrong;
}
'''
CHANGES = [
    ('same[fact] && version[fact] == versions.front()[fact]', 'version[fact] == versions.front()[fact]'), ('version[fact] == versions.front()[fact]', 'version[fact].empty() == versions.front()[fact].empty()'),
    ('rest.size() < 2 ? " h 0" : " h "', '" h "'), ('  if (minutes < 1)\n    return {};\n', ''), ('minutes < 60', 'minutes <= 60'),
    ('bool said = tracks[i].empty();', 'bool said = false;'), ('said = said || tracks[before] == tracks[i];', ';'),
    (' && !(first == "dolbyvision" && second == "hdr10")', ''), ('second != first && ', ''), ('!profile.empty()', 'false')]


def run(change, folder):
    text = (KODI / 'video/VersionFacts.h').read_text(encoding='utf-8')
    if change:
        assert text.count(change[0]) == 1, change
        text = text.replace(*change)
    (folder / 'video').mkdir(parents=True)
    (folder / 'video/VersionFacts.h').write_text(text, encoding='utf-8')
    subprocess.run(['g++', '-std=c++20', '-O0', '-w' if change else '-Wall', '-I', folder, '-x', 'c++', '-', '-o', folder / 't'], input=CODE,
                   text=True, check=True)
    done = subprocess.run([folder / 't'], text=True, capture_output=True, timeout=20)
    return done.returncode, done.stdout


with tempfile.TemporaryDirectory() as work, ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
    (wrong, said), *changed = pool.map(lambda job: run(job[1], Path(work) / str(job[0])), enumerate([None, *CHANGES]))
    print(said, end='')
    missed = [one for one, (found, _) in zip(CHANGES, changed) if not found]
    for one in missed:
        print('  not seen:', one)
    print(f'Facts of a version said wrong: {wrong}')
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(bool(wrong or missed))
