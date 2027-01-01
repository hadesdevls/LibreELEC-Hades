#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Extract from Kodi what a scan of the video library does with a search that fails, with what it says when it ends, and
with the subtitles beside a video.

usage: scan_results_gen.py <tree> <folder>"""

from pathlib import Path
import sys


def between(text, start, end, more=0):
    if text.count(start) != 1:
        raise ValueError('%d of %r' % (text.count(start), start))
    at = text.index(start)
    return text[at:text.index(end, at) + more] + '\n'


def main(tree, output):
    video = tree / 'xbmc/video'
    scanner = (video / 'VideoInfoScanner.cpp').read_text(encoding='utf-8')
    header = (video / 'VideoInfoScanner.h').read_text(encoding='utf-8')
    downloader = (video / 'VideoInfoDownloader.cpp').read_text(encoding='utf-8')
    scraper = (tree / 'xbmc/addons/Scraper.cpp').read_text(encoding='utf-8')
    error = (tree / 'xbmc/addons/Scraper.h').read_text(encoding='utf-8')

    (output / 'error.inc').write_text(between(error, 'class CScraperError\n', '\n};', 3), encoding='utf-8')
    (output / 'summary.inc').write_text(
        between(header, '    struct ScanSummary\n', '\n    };', 7), encoding='utf-8')
    search = between(scraper, 'std::vector<CScraperUrl> CScraper::FindMovieUncached(', '\n  std::vector<std::string> vcsIn(1);')
    (output / 'scraper.inc').write_text(
        between(scraper, 'template<class T>\nbool PythonFind(', '\n}', 2) + search + '  return vcscurl;\n}\n' +
        between(downloader, 'int CVideoInfoDownloader::InternalFindMovie(', '\n}', 2) +
        between(downloader, 'int CVideoInfoDownloader::FindMovie(', '\n}', 2) +
        between(downloader, 'void CVideoInfoDownloader::ShowErrorDialog(', '\n}', 2), encoding='utf-8')
    (output / 'scanner.inc').write_text(''.join(between(scanner, s, '\n  }', 4) for s in (
        '  int CVideoInfoScanner::FindVideo(',
        '  bool CVideoInfoScanner::IsStopping()\n',
        '  bool CVideoInfoScanner::DownloadFailed(',
        '  void CVideoInfoScanner::NoteListed(',
        '  void CVideoInfoScanner::NotAdded(',
        '  void CVideoInfoScanner::ReportSummary() const\n')), encoding='utf-8')
    # The part of AddVideo() that gives a video its streams and the subtitles beside it
    (output / 'subtitles.inc').write_text(
        between(scanner, '      // The folder the subtitles are looked for in is read from the cache where the scan',
                '\n    }\n\n    CLog::Log(LOGDEBUG, "VideoInfoScanner: Adding new item'), encoding='utf-8')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))
