# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Compile selection and DVD fallback from the same player as the image.
from pathlib import Path
import sys


def extract(text, signature, end='\n}\n'):
    if text.count(signature) != 1:
        raise ValueError('expected one ' + signature)
    start = text.index(signature)
    return text[start:text.index(end, start) + len(end)]


def main(tree, output):
    v = tree / 'xbmc/cores/VideoPlayer'
    vp = (v / 'VideoPlayer.cpp').read_text()
    demux = (v / 'DVDDemuxers/DVDDemux.h').read_text()
    with (output / 'streams.inc').open('w') as f:
        for enum in ('enum class StreamType\n', 'enum StreamSource\n'):
            f.write(extract(demux, enum, '\n};\n'))
        f.write(extract(demux, '#define STREAM_SOURCE_MASK(', '\n'))
    msg = (v / 'DVDMessage.h').read_text()
    settings = (tree / 'xbmc/cores/VideoSettings.cpp').read_text()
    with (output / 'message.inc').open('w') as f:
        f.write(extract(msg, 'class CDVDMsgPlayerSetSubtitleStream : public CDVDMsg', '\n};\n'))
    vh = (v / 'VideoPlayer.h').read_text()
    with (output / 'playback.inc').open('w') as f:
        f.write(extract(vh, '  uint64_t Playback() const', '\n'))
        f.write(extract(vh, '  uint64_t SubtitleRevision() const', '\n'))
        f.write(extract(vh, '  uint64_t m_playback{', '\n'))
        f.write(extract(vh, '  uint64_t m_subtitleRevision{', '\n'))
    start = '      auto pMsg2 = std::static_pointer_cast<CDVDMsgPlayerSetSubtitleStream>(pMsg);'
    end = '      if(st.source != STREAM_SOURCE_NONE)'
    with (output / 'pending.inc').open('w') as f:
        section = extract(vp, start, end)
        f.write(section[:-len(end)])
    with (output / 'selection.inc').open('w') as f:
        f.write(extract(settings, 'void CVideoSettingsLocked::SetSubtitleStream('))
        f.write(extract(settings, 'void CVideoSettingsLocked::MoveSubtitleStream('))
        for signature in ('int CSelectionStreams::SubtitlePosition(',
                          'void CVideoPlayer::SetSubtitle(int iStream)', 'void CVideoPlayer::AskForSubtitle(int iStream, bool forNow)',
                          'void CVideoPlayer::UpdateContent()',
                          'void CSelectionStreams::Clear(', '\nSelectionStream& CSelectionStreams::Get(',
                          'const SelectionStream& CSelectionStreams::Get(StreamType type, int index) const',
                          'int CSelectionStreams::TypeIndexOf(', 'int CSelectionStreams::CountType(',
                          'void CSelectionStreams::Update(SelectionStream& s)',
                          'void CVideoPlayer::UpdateContentState()'):
            f.write(extract(vp, signature))


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))
