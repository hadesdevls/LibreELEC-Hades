#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""file_origin.py <kodi>: where the file of a video comes from (video/FileOrigin.h): the structure of a disc first, then the
technical part of its name, and nothing where that is not clear. Each change listed below has to be seen."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

KODI = Path(sys.argv[1]) / 'xbmc'
# <path> [| <what is known>] = <what is said>. What is known: file, image, bluray or dvd, and of the video its width, height,
# codec and whether all its sound can be of a DVD
SAID = r'''
/films/Movie.2012.2160p.UHD.BluRay.REMUX.HDR.HEVC.TrueHD.7.1.Atmos-GRP.mkv = UHD Blu-ray Remux
/films/Movie.2012.2160p.BluRay.REMUX.DV.mkv = UHD Blu-ray Remux
/films/Movie (2012) 1080p BluRay Remux AVC DTS-HD MA 5.1.mkv = Blu-ray Remux
/films/Movie (2012) [BDRemux 1080p].mkv = Blu-ray Remux
/films/Movie (2012) [BD Remux 1080p].mkv = Blu-ray Remux
/films/Movie (2012) Blu-ray 1080p x265.mkv = Blu-ray
/films/Movie.2012.Blu Ray.1080p.mkv = Blu-ray
/films/Movie.2012.1080p.UHD.BluRay.x265.mkv = UHD Blu-ray
/films/Movie.2012.720p.BRRip.mp4 = Blu-ray
/films/Movie.2012.2160p.AI.Upscaled.BluRay.mkv = Blu-ray
/films/Movie.2012.UHDRip.mkv = UHD Blu-ray
/films/Movie.2012.2160p.REMUX.mkv = Remux
/films/Movie.2012.1080p.HD-DVD.x264.mkv = HD DVD
/films/Movie (1999) DVD.mkv = DVD
/films/Movie.1999.DVDRip.XviD.avi = DVD
/films/Movie.1999.NTSC.DVD.Remux.mkv = DVD Remux
/films/Movie.2021.2160p.AMZN.WEB-DL.DDP5.1.mkv = WEB-DL
/films/Movie.2021.1080p.WEB.DL.mkv = WEB-DL
/films/Movie.2021.1080p.WEBRip.mkv = WEBRip
/films/Movie.2021.1080p.WEB.h264-GRP.mkv = Web
/films/Movie.2021.2160p.WEB-DL.Remux.mkv = WEB-DL
/films/Concert.2005.1080i.HDTV.ts = HDTV
/films/Movie.1987.VHSRip.avi = VHS
/films/Movie.1987.LaserDisc.480p.mkv = LaserDisc
/films/Movie.2012.3840x2160.BluRay.mkv = UHD Blu-ray
/films/2012.2009.BluRay.1080p.mkv = Blu-ray
/films/1917.Web.of.War.mkv =
/films/Class of 1984 Dvd (2010).mkv =
/films/Movie.2012.BD100.BluRay.mkv = UHD Blu-ray
/films/Blade Runner 2049 2017 1080p BluRay.mkv = Blu-ray
/films/Амели.2001.BluRay.mkv = Blu-ray
C:\films\Movie.2012.1080p.BluRay.mkv = Blu-ray
/tv/Show.S01E02.1080p.WEB.mkv = Web
/tv/Show.S01E02.WEB-DL.1080p.mkv = WEB-DL
/tv/Show.2019.S01E02.Web.of.Lies.1080p.BluRay.mkv = Blu-ray
/tv/Show.S01E02.The.Web.mkv =
/tv/Show.2019.S01E02.The.Web.mkv =
/tv/Show.2019.1x02.Dvd.Night.mkv =
/tv/Show.S01.E02.BluRay.mkv = Blu-ray
/films/Charlotte's Web (2006).mkv =
/films/Charlotte's Web (2006) 1080p.mkv =
/films/Charlotte's Web 1080p.mkv =
/films/Charlotte's Web (2006) 1080p BluRay.mkv = Blu-ray
/films/The Remux.mkv =
/films/Movie BluRay.mkv =
/films/Movie.BluRay.1080p.mkv =
/films/Movie.2021.1080p.BluRay.WEB-DL.mkv =
/films/Movie.2021.1080p.HDTV.WEBRip.REMUX.mkv =
/films/Movie.2021.1080p.x265.mkv =
/films/Movie.2021.1080p.Webster.mkv =
/films/Movie.2021.1080p.web =
/films/Movie.2012.1080p.BluRay.x264-GRP/grp-movie.mkv = Blu-ray
/films/Movie 1080p Remux/Movie (2012) 1080p x265.mkv =
/films/Movie (2012)/movie.mkv =
https://host/dl/A1/Movie.2012.2160p.WEB-DL.mkv = WEB-DL
/films/Movie (2012)/BDMV/index.bdmv = Blu-ray disc
/films/Movie (2012)/BDMV/index.bdmv | file 3840 2160 hevc 0 = UHD Blu-ray disc
/films/Movie (2012)/BDMV/index.bdmv | file 1920 1080 h264 0 = Blu-ray disc
/films/Movie 2012 2160p UHD/BDMV/STREAM/00800.m2ts = UHD Blu-ray disc
/films/Movie 2012 2160p UHD/BDMV/STREAM/00800.m2ts | file 1920 1080 h264 0 = Blu-ray disc
/films/Movie (1999)/VIDEO_TS/VIDEO_TS.IFO = DVD disc
/films/Movie (1999)/VIDEO_TS.IFO = DVD disc
/films/Movie (2006)/HVDVD_TS/FEATURE_1.EVO = HD DVD disc
/films/Movie Remux (2012) 1080p BluRay/BDMV/index.bdmv = Blu-ray disc
/films/BDMV.mkv =
/films/Movie.iso | bluray 3840 2160 hevc 0 = UHD Blu-ray disc
/films/Movie.iso | bluray = Blu-ray disc
/dev/sr0 | dvd = DVD disc
/films/Movie.iso | image =
/films/Movie.iso | image 3840 2160 hevc 0 = UHD Blu-ray disc
/films/Movie.iso | image 1920 1080 h264 0 = Blu-ray disc
/films/Movie.iso | image 720 576 mpeg2video 1 = DVD disc
/films/Movie.iso | image 720 480 mpeg2video 0 =
/films/Movie.iso | image 720 480 h264 1 =
/films/Movie.2012.COMPLETE.UHD.BLURAY.iso | image = UHD Blu-ray disc
/films/Movie.2012.COMPLETE.BLURAY.iso | image 720 480 mpeg2video 1 = DVD disc
/films/Movie.2012.DVD.iso | image 720 480 h264 1 =
/films/Movie.2012.1080p.WEB-DL.iso | image ='''.strip().split('\n')
CODE = r'''
#include "video/FileOrigin.h"
#include <iostream>
#include <sstream>
using namespace KODI::VIDEO::ORIGIN;
int main()
{
  for (std::string line; std::getline(std::cin, line);)
  {
    const size_t bar = line.find(" | ");
    std::istringstream known(bar == std::string::npos ? "" : line.substr(bar + 3));
    std::string kind;
    Video video;
    known >> kind >> video.width >> video.height >> video.codec >> video.soundOfDvd;
    const Structure structure = kind == "image" ? Structure::IMAGE : kind == "bluray" ? Structure::BLURAY : kind == "dvd" ? Structure::DVD : Structure::FILE;
    std::cout << Name(Of(line.substr(0, bar), structure, video)) << '\n';
  }
  std::cout << Name({Medium::BLURAY, false, true}, "Disco {0}") << '\n';
}
'''
CHANGES = [
    ('if (!(afterPicture || (word->plain ? afterYear && !afterEpisode : afterYear || afterEpisode)))', 'if (false)'),
    ('word->plain ? afterYear && !afterEpisode : ', ''), ('afterYear || afterEpisode', 'afterYear'), ('for (size_t i = 1; i < words.size(); ++i)\n  {\n    const int',
    'for (size_t i = 0; i < words.size(); ++i)\n  {\n    const int'), ('      return said; // two of them: nothing is known', '      medium = word->medium;'),
    ('medium == Medium::BLURAY && said.uhd', 'false'), ('said.uhd = said.uhd && !larger;', ''), ('    remux = remux || word->remux;\n', ''),
    ('!file.technical && parts.size() > 1', 'parts.size() > 1'), ('!file.technical && parts.size() > 1', 'false'), ('(name == "bdmv" && !last)', 'name.starts_with("bdmv")'),
    ('video.width > 0 ? video.width > 2048 : ', ''), ('&& video.soundOfDvd', ''), ('video.codec == "mpeg2video"', 'true'),
    ('    if (medium == Medium::UNKNOWN && video.width == 0)\n', '    if (medium == Medium::UNKNOWN)\n'), ('!origin.remux || !ofDisc', '!origin.remux'),
    ('name.substr(0, std::min(name.rfind(\'.\'), name.size()))', 'name'), ('both(Medium::UHD_BLURAY, Medium::BLURAY)', 'false'),
    ('static_cast<unsigned char>(c) >= 0x80', 'false'), ('if (picture == NONE && Year(words[i]))', 'if (year == NONE && Year(words[i]))')]


def run(change, folder):
    text = (KODI / 'video/FileOrigin.h').read_text(encoding='utf-8')
    if change:
        assert text.count(change[0]) == 1, change
        text = text.replace(*change)
    (folder / 'video').mkdir(parents=True)
    (folder / 'video/FileOrigin.h').write_text(text, encoding='utf-8')
    subprocess.run(['g++', '-std=c++20', '-O0', '-w' if change else '-Wall', '-I', folder, '-x', 'c++', '-', '-o', folder / 't'], input=CODE,
                   text=True, check=True)
    asked = [line.rsplit(' =', 1) for line in SAID]
    said = subprocess.run([folder / 't'], input=''.join(ask + '\n' for ask, _ in asked), text=True, capture_output=True, check=True,
                          timeout=20).stdout.split('\n')[:-1]
    wrong = [f'{ask}: "{one}", not "{want.strip()}"' for (ask, want), one in zip(asked, said) if want.strip() != one]
    return wrong + ([] if said[len(asked):] == ['Disco Blu-ray'] else ['the disc in another language'])


with tempfile.TemporaryDirectory() as work, ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
    wrong, *changed = pool.map(lambda job: run(job[1], Path(work) / str(job[0])), enumerate([None, *CHANGES]))
    for line in wrong:
        print('  ' + line)
    missed = [one for one, found in zip(CHANGES, changed) if not found]
    for one in missed:
        print('  not seen:', one)
    print(f'Origins said wrong: {len(wrong)}/{len(SAID) + 1}')
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(bool(wrong or missed))
