#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""song_or_game.py <Kodi source>: what CFileItem::IsGame() says of a file, with an emulator in the repository of add-ons
that takes FLAC and WAV (the sound of a console with discs). Each of the changes below must be seen."""
from pathlib import Path
import subprocess
import sys
import tempfile

RULE = 'if (URIUtils::HasExtension(m_strPath, ".flac|.wav"))\n    return false;'
CHANGES = ((RULE, ''), ('".flac|.wav"', '".flac"'), ('".flac|.wav"', '".flac|.wav|.md"'),
           ('  if (HasGameInfoTag())\n    return true;\n', ''))
TEST = r'''
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

static std::string Extension(const std::string& path)
{
  const std::string file = path.substr(0, path.find('?'));
  const size_t dot = file.rfind('.');
  std::string extension = dot == std::string::npos ? "" : file.substr(dot);
  std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return std::tolower(c); });
  return extension;
}
static bool In(const std::string& extension, std::string_view list)
{
  return !extension.empty() && ("|" + std::string(list) + "|").find("|" + extension + "|") != std::string::npos;
}
struct URIUtils
{
  static bool HasExtension(const std::string& path, std::string_view list) { return In(Extension(path), list); }
};
namespace ADDON { struct IAddon {}; }
struct CGameUtils
{
  // (what BlastEm says of itself in the repository of LibreELEC, in part)
  static bool HasGameExtension(const std::string& path) { return In(Extension(path), ".md|.sms|.cue|.iso|.chd|.vgm|.flac|.wav"); }
  static bool IsStandaloneGame(const std::shared_ptr<ADDON::IAddon>&) { return true; }
};
struct CFileItem
{
  std::string m_strPath;
  bool game = false, video = false, music = false, picture = false, pvr = false;
  std::shared_ptr<const ADDON::IAddon> addon;
  bool HasGameInfoTag() const { return game; }
  bool HasVideoInfoTag() const { return video; }
  bool HasMusicInfoTag() const { return music; }
  bool HasPictureInfoTag() const { return picture; }
  bool IsPVR() const { return pvr; }
  bool HasAddonInfo() const { return addon != nullptr; }
  std::shared_ptr<const ADDON::IAddon> GetAddonInfo() const { return addon; }
  bool IsGame() const;
};
#include "rule.inc"

int main()
{
  int checks = 0, failed = 0;
  const auto check = [&](const CFileItem& item, bool game)
  {
    ++checks;
    if (item.IsGame() != game)
    {
      ++failed;
      std::printf("FAIL: %s is%s a game\n", item.m_strPath.c_str(), game ? " not" : "");
    }
  };
  for (const char* song : {"/music/a.flac", "/music/A.FLAC", "/music/a.wav", "smb://nas/music/a.Wav",
                           "http://10.0.0.2:8080/a.flac?token=1", "/music/a.mp3"})
    check({.m_strPath = song}, false);
  for (const char* game : {"/roms/a.md", "/roms/a.cue", "/roms/a.iso", "smb://nas/roms/a.chd", "/roms/a.vgm"})
  {
    check({.m_strPath = game}, true);
    check({.m_strPath = game, .music = true}, false);
  }
  check({.m_strPath = "/roms/track.flac", .game = true}, true); // chosen as a game: it is one
  check({.m_strPath = "/roms/track.wav", .game = true}, true);
  check({.m_strPath = "game.a", .addon = std::make_shared<ADDON::IAddon>()}, true);
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
'''


def build_and_run(rule, folder):
    folder.mkdir()
    (folder / 'rule.inc').write_text(rule, encoding='utf-8')
    (folder / 't.cpp').write_text(TEST, encoding='utf-8')
    subprocess.run(['g++', '-std=c++20', '-Wall', '-Wextra', '-Wno-missing-field-initializers', '-Werror',
                    '-I', folder, folder / 't.cpp', '-o', folder / 't'], check=True)
    return subprocess.run([folder / 't'], capture_output=True, text=True, timeout=15)


def main():
    text = (Path(sys.argv[1]) / 'xbmc/FileItem.cpp').read_text(encoding='utf-8')
    begin = 'bool CFileItem::IsGame() const\n{\n'
    if text.count(begin) != 1:
        sys.exit('CFileItem::IsGame() is not there once')
    at = text.index(begin)
    rule = text[at:text.index('\n}\n', at) + 3]
    with tempfile.TemporaryDirectory() as tmp:
        good = build_and_run(rule, Path(tmp) / 'good')
        if good.returncode:
            sys.exit(good.stdout)
        for n, (old, new) in enumerate(CHANGES):
            if rule.count(old) != 1:
                sys.exit('a change does not apply: %r' % old)
            if not build_and_run(rule.replace(old, new), Path(tmp) / str(n)).returncode:
                sys.exit('a change goes unseen: %r' % old)
    print('songs and games: %s; %d changes seen' % (good.stdout.strip(), len(CHANGES)))


main()
