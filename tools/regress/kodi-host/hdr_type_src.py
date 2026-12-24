#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""hdr_type_src.py <kodi tree>: in the source, where the HDR type of a video that says none is taken from its pictures
(HdrTypeOfPicture(), hdr_type_test.cpp):

- both decoders give each picture the type by its own transfer, once that is known, and before they read what only a
  picture of HDR10 has (its HDR10+ metadata);
- the demuxer of the add-ons takes it from the parameter sets where they come with the stream, once the codec of the
  stream is known, and where they are split from its first packet.
Prints HDR-TYPE-SRC PASSED, or a line FAIL: for each thing that is not so.
"""
import os
import sys

V = os.path.join(sys.argv[1], 'xbmc/cores/VideoPlayer')
fails = []


def body(rel, signature):
    text = open(os.path.join(V, rel), encoding='utf-8').read()
    i = text.find(signature)
    k = text.find('\n}\n', i)
    if i < 0 or k < 0:
        fails.append('%s not found in %s' % (signature, rel))
        return ''
    return text[i:k]


CALL = '''pVideoPicture->hdrType = KODI::UTILS::HdrTypeOfPicture(
      m_hints.hdrType, m_hints.colorTransferCharacteristic, m_hints.dovi.dv_profile,
      pVideoPicture->color_transfer);'''
for rel, signature in (('DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp', 'bool CDVDVideoCodecFFmpeg::GetPictureCommon('),
                       ('DVDCodecs/Video/DVDVideoCodecDRMPRIME.cpp', 'void CDVDVideoCodecDRMPRIME::SetPictureParams(')):
    b = body(rel, signature)
    transfer, call, plus = (b.find('pVideoPicture->color_transfer ='), b.find(CALL),
                            b.find('AV_FRAME_DATA_DYNAMIC_HDR_PLUS'))
    if not 0 <= transfer < call < plus:
        fails.append(rel + ': a picture does not have the type of its own transfer, before its HDR10+ is read')
props = body('DVDDemuxers/DVDDemuxClient.cpp', 'void CDVDDemuxClient::SetStreamProps(')
if not 0 <= props.find('toStream->codec = stream->codec;') < props.find('TakeHdrOfParameterSets(*video);'):
    fails.append('SetStreamProps() does not take the HDR of the parameter sets, with the codec known')
packet = body('DVDDemuxers/DVDDemuxClient.cpp', 'bool CDVDDemuxClient::ParsePacket(')
if not 0 <= packet.find('st->extraData = std::move(retExtraData);') < packet.find('TakeHdrOfParameterSets(*video);'):
    fails.append('ParsePacket() does not take the HDR of the parameter sets that it splits')

for f in fails:
    print('FAIL: ' + f)
if not fails:
    print('HDR-TYPE-SRC PASSED')
sys.exit(1 if fails else 0)
