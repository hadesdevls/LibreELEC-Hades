#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""codec_names.py <kodi>: a codec is called in one way everywhere on the screen, and never by what FFmpeg calls it.

Every name that Kodi can have for a codec goes through what says it: those of FFmpeg (codec_desc.c, of REGRESS_LE_BUILD), those
that StreamUtils::GetCodecName() makes of a profile, and those that .nfo files and add-ons use. With the functions of Kodi:
CODEC_NAMES::Name(), the badge of the sound (AudioBadge()) and the line of a track (CDemuxStreamAudio::GetStreamType()). And
the skins: their maps of codecs take the names from Kodi, and none of them shows the label of a codec as it is. Each change
listed below has to be seen."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

# What people read, by what Kodi has
SAID = dict(line.split(' = ') for line in '''\
aac = AAC
aac_lc = AAC-LC
aac_latm = AAC
he_aac_v2 = HE-AACv2
ac3 = Dolby Digital
ac4 = Dolby AC-4
eac3 = Dolby Digital+
eac3_ddp_atmos = DD+ Atmos
truehd = Dolby TrueHD
truehd_atmos = TrueHD Atmos
mlp = MLP
dts = DTS
dca = DTS
dts_es = DTS-ES
dts_96_24 = DTS 96/24
dts_express = DTS Express
dtshd_hra = DTS-HD HRA
dtshd_ma = DTS-HD MA
dtshd_ma_x = DTS:X
dtshd_ma_x_imax = DTS:X IMAX
flac = FLAC
alac = ALAC
opus = Opus
vorbis = Vorbis
mp3 = MP3
mp3float = MP3
wavpack = WavPack
wmav2 = WMA
wmapro = WMA Pro
pcm_bluray = PCM
pcm_s24le = PCM
pcm_dvd = PCM
dsd_lsbf_planar = DSD
adpcm_ima_qt = ADPCM IMA QT
amr_nb = AMR
hevc = H.265
HEVC = H.265
x265 = H.265
dvhe.08.06 = H.265
h264 = H.264
avc1.640028 = H.264
vvc = H.266
av1 = AV1
av01.0.08M.10 = AV1
vp9 = VP9
vc1 = VC-1
wvc1 = VC-1
mpeg2video = MPEG-2
mpeg4 = MPEG-4
xvid = XviD
msmpeg4v3 = DivX 3
prores = ProRes
mjpeg = Motion JPEG
rv40 = RealVideo
hdmv_pgs_subtitle = PGS
dvd_subtitle = VobSub
subrip = SubRip
mov_text = Timed Text
webvtt = WebVTT
dvb_teletext = Teletext
dvb_subtitle = DVB-SUB
ass = ASS
eia_608 = CEA-608
Dolby Digital = Dolby Digital
SomeCodec = SomeCodec
some_New_codec = SOME NEW CODEC'''.splitlines())

# A sound with nothing between its codec and its layout: codec, bed, channels, decoded here (2: with the heights of
# DTS:X), what it says
BADGES = '''\
truehd_atmos||8|0||TrueHD Atmos 7.1 + objects
truehd_atmos|7.1.2|8|0||TrueHD Atmos 7.1.2 + objects
truehd_atmos||8|1||TrueHD 7.1, no Atmos
eac3_ddp_atmos||6|1||DD+ 5.1, no Atmos
dtshd_ma_x||8|0||DTS:X 7.1
dtshd_ma_x||8|1||DTS-HD MA 7.1, no DTS:X
dtshd_ma_x||8|2|7.1|DTS-HD MA 7.1.4
dtshd_ma_x_imax||8|0||DTS:X IMAX 7.1
dtshd_ma_x_imax||6|1||DTS-HD MA 5.1, no DTS:X
dtshd_ma||8|1||DTS-HD MA 7.1
aac_lc||2|1||AAC-LC 2.0
dts_es||7|1|6.1|DTS-ES 6.1
pcm_s24le||3|1|3.0|PCM 3.0
||0|0||'''.splitlines()

# A track of a file: codec, profile, what the add-on tells of it, channels, layout, what it says
TRACKS = '''\
AC3|AV_PROFILE_UNKNOWN||6|0|Dolby Digital 5.1
EAC3|AV_PROFILE_EAC3_DDP_ATMOS||6|0|DD+ Atmos 5.1
TRUEHD|AV_PROFILE_TRUEHD_ATMOS||8|0|TrueHD Atmos 7.1
DTS|AV_PROFILE_DTS_HD_MA_X||8|0|DTS:X 7.1
DTS|AV_PROFILE_DTS_96_24||6|0|DTS 96/24 5.1
AAC|AV_PROFILE_AAC_LOW||2|0|AAC-LC 2.0
AAC|AV_PROFILE_UNKNOWN|mp4a.40.29|2|0|HE-AACv2 2.0
AAC|AV_PROFILE_UNKNOWN||2|0|AAC 2.0
AAC_LATM|AV_PROFILE_UNKNOWN||2|0|AAC 2.0
WMAPRO|AV_PROFILE_UNKNOWN||6|0|WMA Pro 5.1
PCM_S24LE|AV_PROFILE_UNKNOWN||3|7|PCM 3.0
AC4|AV_PROFILE_UNKNOWN||6|0|Dolby AC-4 5.1
MP2|AV_PROFILE_UNKNOWN||0|0|MP2
NONE|AV_PROFILE_UNKNOWN||2|0|Unknown 2.0
S:MOV_TEXT||||0|Timed Text
S:HDMV_PGS_SUBTITLE||||0|PGS
S:NONE||||0|'''.splitlines()

CODE = r'''
#include "utils/HadesPlayerInfo.h"
extern "C" {
#include <libavcodec/codec_id.h>
#include <libavcodec/defs.h>
#include <libavutil/channel_layout.h>
}
#include <array>
#include <bit>
#include <iostream>
#include <sstream>
struct AVCodec { AVCodecID id; };
static const std::map<int, const char*> DESCRIBED{
//DESCRIBED
};
extern "C" const char* avcodec_get_name(AVCodecID id) { const auto at = DESCRIBED.find(id); return at == DESCRIBED.end() ? "unknown_codec" : at->second; }
// (there is no decoder of AC-4 in the FFmpeg of the image)
const AVCodec* avcodec_find_decoder(AVCodecID id)
{
  static AVCodec one;
  one.id = id;
  return id == AV_CODEC_ID_AC4 || !DESCRIBED.contains(id) ? nullptr : &one;
}
struct Strings { std::string Get(int id) const { return id == 13205 ? "Unknown" : id == 10127 ? "channels" : "?"; } };
struct Resources { const Strings& GetLocalizeStrings() const { static Strings one; return one; } };
struct CServiceBroker { static const Resources& GetResourcesComponent() { static Resources one; return one; } };
struct StreamUtils
{
  static std::string GetCodecName(int codecId, int profile);
  static std::string GetDefaultLayout(unsigned int channels);
  static std::string GetLayout(unsigned int channels);
  static std::string GetLayout(unsigned int channels, uint64_t layout);
};
struct CDemuxStream { AVCodecID codec = AV_CODEC_ID_NONE; int profile = 0; std::string codecName; };
struct CDemuxStreamAudio : CDemuxStream { int iChannels = 0; uint64_t iChannelLayout = 0; std::string GetStreamType() const; };
struct CDemuxStreamSubtitle : CDemuxStream { std::string GetStreamType() const; };
//KODI
int main(int, char** v)
{
  const std::string what = v[1];
  for (std::string line; std::getline(std::cin, line);)
  {
    std::vector<std::string> f(1);
    for (const char c : line)
      if (c == '|') f.emplace_back(); else f.back() += c;
    if (what == "names")
      std::cout << KODI::UTILS::CODEC_NAMES::Name(f[0]) << '|' << KODI::UTILS::PLAYERINFO::AudioBadge(f[0], "", 0) << '\n';
    else if (what == "badges")
      std::cout << KODI::UTILS::PLAYERINFO::AudioBadge(f[0], f[1], std::stoi(f[2]), f[3] != "0", f[4], {}, f[3] == "2") << '\n';
  }
  if (what == "words")
    std::cout << KODI::UTILS::PLAYERINFO::AudioBadge("truehd_atmos", "", 8, true, "", {"{0}, sin {1}", "objetos"}) << '|'
              << KODI::UTILS::PLAYERINFO::AudioBadge("truehd_atmos", "", 8, false, "", {"{0}, sin {1}", "objetos"}) << '\n';
  if (what == "tracks")
  {
//TRACKS
  }
  return 0;
}
'''

# What a skin can show of a codec
LABEL = r'(?:(?:VideoPlayer\.(?:Video|Audio|Subtitle)Codec)|MusicPlayer\.Codec|(?:\w+\(\d+\)\.)?ListItem(?:\([-\d]+\))?\.' \
        r'(?:VideoCodec|AudioCodec|FirstAudioCodec|Property\((?:stream\.codec|AudioCodec\.\d+)\)))'


def body(source, start):
    at = source.index(start)
    return source[at:source.index('\n}\n', at) + 3]


def answers(kodi, changed, work, known, described):
    """What the functions of Kodi say, with a part of their source changed"""
    def read(path):
        text = (kodi / path).read_text(encoding='utf-8')
        for file, old, new in changed:
            if file == path:
                assert text.count(old) >= 1, (path, old)
                text = text.replace(old, new)
        return text

    streams, demux = read('xbmc/utils/StreamUtils.cpp'), read('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemux.cpp')
    kodis = ''.join(body(streams, start) for start in (
        'std::string StreamUtils::GetCodecName(int codecId, int profile)', 'std::string StreamUtils::GetDefaultLayout(',
        'std::string StreamUtils::GetLayout(unsigned int channels)\n', 'std::string StreamUtils::GetLayout(unsigned int channels, uint64_t'))
    kodis += demux[demux.index('namespace\n{\n'):demux.index('int CDVDDemux::GetNrOfStreams(')]
    tracks = []
    for line in TRACKS:
        codec, profile, told, channels, layout, _ = line.split('|')
        kind, codec = ('Subtitle', codec[2:]) if codec.startswith('S:') else ('Audio', codec)
        more = '' if kind == 'Subtitle' else f's.profile = {profile}; s.codecName = "{told}"; s.iChannels = {channels}; s.iChannelLayout = {layout}; '
        tracks.append(f'{{ CDemuxStream{kind} s; s.codec = AV_CODEC_ID_{codec}; {more}std::cout << s.GetStreamType() << "\\n"; }}')
    work.mkdir(parents=True)
    (work / 'utils').mkdir()
    for name in ('CodecNames.h', 'HadesPlayerInfo.h'):
        (work / 'utils' / name).write_text(read('xbmc/utils/' + name), encoding='utf-8')
    text = CODE.replace('//DESCRIBED', described).replace('//KODI', kodis).replace('//TRACKS', '\n'.join(tracks))
    ffmpeg = next(Path(os.environ['REGRESS_LE_BUILD']).glob('toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/libavcodec')).parent
    subprocess.run(['g++', '-std=c++20', '-O0', '-w', '-I', work, '-idirafter', ffmpeg, '-x', 'c++', '-', '-o',
                    work / 't'], input=text, text=True, check=True)
    ask = lambda what, lines=(): subprocess.run([work / 't', what], input=''.join(x + '\n' for x in lines), text=True, check=True, timeout=30,
                                                capture_output=True).stdout.split('\n')[:-1]
    return (ask('names', known), ask('badges', [x.rsplit('|', 1)[0] for x in BADGES]), ask('tracks'), ask('words')[0])


def wrong_in(kodi, changed, work, known, described):
    """What is not said as it should be"""
    names, badges, tracks, words = answers(kodi, changed, work, known, described)
    wrong = []
    for raw, line in zip(known, names):
        name, badge = line.split('|')
        if raw in SAID and name != SAID[raw]:
            wrong.append(f'{raw} is called "{name}", not "{SAID[raw]}"')
        if not name or '_' in name or not re.search('[A-Z0-9]', name) or name == raw and raw not in SAID:
            wrong.append(f'{raw} is called "{name}"')
        if badge.removesuffix(' + objects') != name:
            wrong.append(f'{raw} is "{name}" and its badge "{badge}"')
    wrong += [f'the badge of {line} is "{said}"' for line, said in zip(BADGES, badges) if line.rsplit('|', 1)[1] != said]
    wrong += [f'the track {line} is "{said}"' for line, said in zip(TRACKS, tracks) if line.rsplit('|', 1)[1] != said]
    if words != 'TrueHD 7.1, sin Atmos|TrueHD Atmos 7.1 + objetos':
        wrong.append(f'in another language: {words}')
    return wrong


def skins(kodi):
    overlay = Path(__file__).resolve().parents[4] / 'packages/mediacenter/kodi-theme-Hades/overlay/xml'
    return {label: {f.name: f.read_text(encoding='utf-8') for f in sorted(Path(folder).rglob('*.xml'))} for label, folder in (
        ('Estuary', kodi / 'addons/skin.estuary/xml'), ('system/hades', kodi / 'system/hades'), ('Hades', overlay))}


def wrong_in_skin(label, files):
    wrong, maps, asked = [], {}, set()
    for name, text in files.items():
        for shown in re.findall(r'\$(?:ESC)?INFO\[\s*' + LABEL + r'\s*[],]', text):
            wrong.append(f'{label} {name}: {shown} shows a codec as it is')
        asked |= set(re.findall(r'\$(?:ESC)?MAP\[\s*(\w+)\s*,\s*' + LABEL, text))
        if '<map ' in text:
            maps.update((m.get('name'), m) for m in ET.fromstring(text).iter('map'))
    for name in sorted(asked):
        at, seen = maps.get(name), set()
        while at is not None:
            for entry in at.findall('entry'):
                if re.search(r'[_/\u2022]', entry.text or '') or not re.match('PCM ', entry.text or ''):
                    wrong.append(f'{label}: the map {name} calls {entry.get("key")} "{entry.text}"')
            if at.get('names') == 'codecs' or at.get('name') in seen:
                break
            seen.add(at.get('name'))
            at = maps.get(at.get('ref'))
        if at is None or at.get('names') != 'codecs':
            wrong.append(f'{label}: the map {name} does not know every codec')
    if not asked:
        wrong.append(f'{label}: no map of codecs')
    return wrong


CODEC, INFO, DEMUX = 'xbmc/utils/CodecNames.h', 'xbmc/utils/HadesPlayerInfo.h', 'xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemux.cpp'
CHANGES = [
    (CODEC, '    {"dts_es", "DTS-ES"},\n', ''),
    (CODEC, "c = c == '_' ? ' ' : ", 'c = '),
    (CODEC, 'key.starts_with("pcm_") || ', ''),
    (CODEC, "key.find('.')", "key.find('+')"),
    (CODEC, 'std::ranges::transform(key, key.begin(), small);', ''),
    (INFO, '|| codec == "dtshd_ma_x_imax"', ''),
    (INFO, 'const std::string name = CODEC_NAMES::Name(codec);', 'const std::string name = codec;'),
    (INFO, 'badge + " + " + words.objects', 'badge + " + objects"'),
    (INFO, '    if (dtsx && heights)\n      return with(core, ofChannels + ".4");\n', ''),
    (DEMUX, '  if (name == "aac")\n    name = AacOf(codecName);\n', ''),
    (DEMUX, 'GetLayout(iChannels, iChannelLayout)', 'GetLayout(iChannels)'),
    (DEMUX, 'name.empty() ? avcodec_get_name(codec) : name', 'name'),
    (DEMUX, '  if (codec == AV_CODEC_ID_NONE)\n    return {};\n', ''),
]
SKIN_CHANGES = [
    ('Includes_Maps.xml', ' names="codecs"', ''),
    ('Includes_Maps.xml', ' names="codecs" />', ' names="codecs"><entry key="ac3">AC3 / DD</entry></map>'),
    ('Includes_Maps.xml', 'ref="DefaultCodecMap"', 'ref="DefaultHdrMap"'),
    ('Variables.xml', '$MAP[DefaultCodecMap, VideoPlayer.VideoCodec]', '$INFO[VideoPlayer.VideoCodec]'),
]


def main(kodi):
    source, = Path(os.environ['REGRESS_LE_BUILD']).glob('build/ffmpeg-*/libavcodec/codec_desc.c')
    ffmpeg = re.findall(r'\.id\s*= (AV_CODEC_ID_\w+),\s*\.type\s*= AVMEDIA_TYPE_(\w+),\s*\.name\s*= "(\w+)"', source.read_text(encoding='utf-8'))
    described = ''.join(f'{{{number}, "{name}"}},\n' for number, _, name in ffmpeg)
    streams = (kodi / 'xbmc/utils/StreamUtils.cpp').read_text(encoding='utf-8')
    made = set(re.findall(r'(?:codecName = |return )"(\w+)"', body(streams, 'std::string StreamUtils::GetCodecName(int codecId, int profile)')))
    ranked = set(re.findall(r'codec == "(\w+)"', streams))
    known = sorted({name for _, kind, name in ffmpeg if kind in ('AUDIO', 'VIDEO', 'SUBTITLE')} | made | ranked | set(SAID))
    if len(ffmpeg) < 500 or len(made) < 15 or len(ranked) < 30:
        raise SystemExit(f'FAIL: {len(ffmpeg)} codecs of FFmpeg, {len(made)} of Kodi and {len(ranked)} that it ranks')
    files = skins(kodi)
    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        work = Path(folder)
        jobs = [pool.submit(wrong_in, kodi, [one] if one else [], work / str(n), known, described) for n, one in enumerate([None, *CHANGES])]
        wrong, *changed = [job.result() for job in jobs]
    for label, one in files.items():
        wrong += wrong_in_skin(label, one)
    missed = [one for one, found in zip(CHANGES, changed) if not found]
    for name, old, new in SKIN_CHANGES:
        one = dict(files['Estuary'])
        assert old in one[name], old
        one[name] = one[name].replace(old, new, 1)
        if not wrong_in_skin('Estuary', one):
            missed.append((name, old, new))
    for line in wrong[:60]:
        print('  ' + line)
    for one in missed:
        print('  not seen:', one)
    print(f'Codecs called in another way: {len(wrong)}')
    print(f'Changes caught: {len(CHANGES) + len(SKIN_CHANGES) - len(missed)}/{len(CHANGES) + len(SKIN_CHANGES)}')
    return bool(wrong or missed)


if __name__ == '__main__':
    sys.exit(main(Path(sys.argv[1]).resolve()))
