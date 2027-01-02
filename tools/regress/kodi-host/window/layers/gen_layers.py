#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
# Extract the panel's layer selection, copy state and publication from a reviewed Kodi tree.
import sys
from pathlib import Path


def cut(data, first, after):
    i = data.index(first)
    return data[i:data.index(after, i)]


def method(data, first, cls=''):
    source = cut(data, first, '\n}') + '\n}\n'
    return source.replace(cls + '::', '', 1) if cls else source


def header(data, first):
    return cut(data, first, '\n  }') + '\n  }\n'


def fixture(root):
    renderer = root / 'cores/VideoPlayer/VideoRenderers'
    header_dv = (renderer / 'DVBridgeGLES.h').read_text(encoding='utf-8')
    bridge = (renderer / 'DVBridgeGLES.cpp').read_text(encoding='utf-8')
    gles = (renderer / 'LinuxRendererGLES.cpp').read_text(encoding='utf-8')
    window = root / 'windowing/gbm'
    header_win = (window / 'WinSystemGbmGLESContext.h').read_text(encoding='utf-8')
    screen = (window / 'WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')
    tunnel = (window / 'HDR10Tunnel.h').read_text(encoding='utf-8')
    utilities = (root / 'utils/HadesPlayerInfo.h').read_text(encoding='utf-8')
    publication = method(screen, 'void CWinSystemGbmGLESContext::PublishDVInfo(bool force)')
    converted = method(bridge, 'bool CDVBridgeGLES::PrepareConversion(')
    plain = method(bridge, 'bool CDVBridgeGLES::PreparePlain(')
    native = method(bridge, 'bool CDVBridgeGLES::Prepare(const Layer&')
    copy = method(bridge, 'bool CDVBridgeGLES::CopyConversion(')
    hw = method(bridge, 'bool CDVBridgeGLES::PrepareHardware(')
    discarded = method(screen, 'void CWinSystemGbmGLESContext::DiscardConvertedPicture(',
                       'CWinSystemGbmGLESContext')
    for text, required in (
        (gles, ('m_dvConvertSdr && m_currentField == FIELD_FULL && RenderPlainMapping(index)',
                'window->ClearConversionInfo();', 'window->DiscardConvertedPicture();')),
        (screen, ('CDVBridgeGLES::ContentMappingNewVideo();', 'window->DVConversionNewVideo();',
                  'm_dvConvertShown = std::chrono::steady_clock::now();',
                  'const bool layerWithoutResidual = layered && foresaw && !residual;',
                  'm_dvConvertBridge->ConversionNotShown();')),
        (converted, ('RequestConversion(base.video, ConversionPath::REBUILT);',
                     'm_convertPath = m_convertRequest;', 'm_convertCopied = false;')),
        (plain, ('RequestConversion(base.video, path);', 'm_convertInfo = 0;',
                 'm_convertPath = m_convertRequest;', 'm_convertCopied = false;')),
        (hw, ('if (layerWithoutResidual)\n    enhancement = nullptr;',
              'm_layerWithoutResidual = !enhancement && layerWithoutResidual;',
              'm_layerNotDecoded = m_layerWithoutResidual && layerNotDecoded;')),
    ):
        for part in required:
            if part not in text:
                raise ValueError('Review the changed video path: ' + part)
    yield r'''#include <chrono>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackInfo.h"
#include "cores/VideoPlayer/VideoRenderers/DVConversionWay.h"
namespace KODI::WINDOWING::GBM::HDR10_TUNNEL {
'''
    yield method(tunnel, 'constexpr bool InfoNativeDolbyVision(')
    yield '}\n'
    yield method(utilities, 'inline std::string VideoBadge(')
    yield r'''
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr int DVBRIDGE_HDR10_TARGET_SDR = 1;
struct Setting { bool enabled = true; int target = 0; };
struct Signal {
  bool tunnel = false;
  bool HeldHdr10Tunnel() const { return tunnel; }
};
struct Detail {
  bool valid{}, enhancement{}, layerNotDecoded{}, fel{}, felWithoutLayer{};
};
struct Native {
  Detail d;
  const Detail& GetPresentedDetail() const { return d; }
};
std::atomic<unsigned> g_cm40Video{0};
struct CDVBridgeGLES {
'''
    yield cut(header_dv, '  enum class ConversionPath :', '  void RequestConversion(')
    yield cut(header_dv, '  unsigned int m_convertVideo =', '  //! The last picture that came')
    yield r'''
  unsigned m_convertSerial = 0;
  bool m_convertDrawn = false, m_convertDrawnNow = false;
  const char* m_convertLayers = "";
  unsigned m_convertInfo = 0;
  DVBRIDGE::CConversionWay m_convertWay;
  unsigned m_convertFramebuffer = 0;
  bool m_convertAtOnce = false; // (3.0: drawn into the window itself, with nothing left to copy)
  Setting m_convertMapping;
  static unsigned int ContentMappingVideo() { return g_cm40Video.load(); }
'''
    yield '  static ' + method(bridge, 'void CDVBridgeGLES::ConversionNotShown()', 'CDVBridgeGLES')
    yield method(bridge, 'void CDVBridgeGLES::RequestConversion(', 'CDVBridgeGLES')
    yield header(header_dv, '  void DiscardConvertedPicture()')
    yield header_dv[header_dv.index('  const char* ConversionLayers()'):].splitlines()[0] + '\n'
    yield header(header_dv, '  bool CopiedDVPicture() const')
    yield r'''
  // Simulate the GL import and the renderer's residual flags. Keep the layer
  // and picture path selected by Kodi, including a decoded but unused EL.
  void Rebuild(unsigned video, bool layered, bool unused, bool layerNotDecoded, bool fel,
               bool omitted, bool toSdr) {
    RequestConversion(video, ConversionPath::REBUILT);
    m_convertMapping.target = toSdr ? DVBRIDGE_HDR10_TARGET_SDR : 0;
'''
    yield cut(converted, '    m_convertLayers =', '    // Hades: and what the blocks')
    yield cut(converted, '    const bool sdr =', '    Layer importedLayer')
    yield cut(converted, '  m_convertPath = m_convertRequest;', '  m_convertDrawnNow = ')
    yield '  }\n  bool Map(unsigned video, ConversionPath path, bool repeat = false) {\n    RequestConversion(video, path);\n'
    yield cut(plain, '  m_convertInfo = 0;', '  if (!m_plainMapped')
    yield cut(plain, '  m_convertPath = m_convertRequest;', '  m_convertDrawnNow = ')
    yield '    return true;\n  }\n  bool Copy(bool success, unsigned framebuffer = 0, int shiftX = 0, int shiftY = 0) {\n'
    yield cut(copy, '  if (m_convertPath != m_convertRequest', '  const pl_tex picture')
    yield '  if (!success)\n    return false;\n'
    yield cut(copy, '\n  m_convertCopied = true;', '\n}')
    yield '\n  }\n};\n'
    yield r'''
struct Screen {
  Signal m_outputHandover;
  bool m_dvSignalling = false;
  bool m_tunnelWindow = false;
  bool m_conversionCopied = false;
  std::optional<int> m_dvPlusCopied;
  Setting m_dvConvertMapping;
  Native source;
  Native* m_dvBridge = &source;
  CDVBridgeGLES layer;
  CDVBridgeGLES* m_dvConvertBridge = &layer;
  Clock::time_point m_dvConvertShown{};
  Clock::time_point stamp{100s};
  void NewVideo() {
    ++g_cm40Video;
'''
    new = method(screen, 'void CWinSystemGbmGLESContext::DVConversionNewVideo()')
    yield cut(new, '  m_conversionCopied = false;', '  m_curveFromPlayer = false;')
    yield '  }\n'
    yield discarded
    yield '  void CopyFailed() {\n'
    yield cut(screen, '    m_dvConvertBridge->ConversionNotShown();', '    if (reconstructed)')
    yield '  }\n'
    start = header_win.index('  void ClearConversionInfo()')
    yield header_win[start:header_win.index('  //!', start)]
    yield r'''
  void Rebuild(bool decoded, bool unused, bool skipped, bool residual, bool omitted,
               bool sdr = false, bool copyOK = true, unsigned old = 0) {
    layer.Rebuild(old ? old : g_cm40Video.load(), decoded && !unused, decoded && unused,
                  skipped, decoded && residual, omitted, sdr);
    m_dvConvertMapping = layer.m_convertMapping;
    if (layer.Copy(copyOK)) {
      m_dvConvertShown = stamp;
      m_conversionCopied = true;
    } else {
      CopyFailed();
    }
  }
  void Output(bool enhancement, bool m_layerWithoutResidual, bool m_layerNotDecoded,
              bool fel, bool omitted) {
    m_dvSignalling = true;
    Detail& m_pendingDetail = source.d;
    unsigned m_pendingInfo = 0;
'''
    yield cut(native, '    const bool layered = enhancement || m_layerWithoutResidual;',
              '    m_pendingDetail.composed =')
    yield r'''
    CDVPlaybackInfo::presented.store(m_pendingInfo);
  }
  std::string Publish(std::chrono::milliseconds elapsed = 503ms) const {
    const auto now = stamp + elapsed;
'''
    yield cut(publication, '  // (Hades: HDR over the tunnel', '  // Hades: nothing of the output')
    yield '  std::map<std::string, std::string> info{\n'
    yield cut(publication, '      {"hades.dv.state", native', '      {"hades.dv.reason"')
    yield '      {"hades.dv.layers", ""}};\n'
    yield cut(publication, '  if (native && m_dvBridge && m_dvBridge->GetPresentedDetail().valid)',
              '    info["hades.dv.cm"] =')
    yield '  }\n'
    # End at the assignment itself. The following metadata code can change
    # without affecting layer selection. Reject missing or extra writers.
    layers = '  if (converted)\n  {\n    info["hades.dv.layers"] = m_dvConvertBridge->ConversionLayers();\n'
    if publication.count(layers) != 1 or publication.count('info["hades.dv.layers"] =') != 2:
        raise ValueError('Review the layer assignments in PublishDVInfo')
    start = publication.index(layers)
    yield publication[start:start + len(layers)]
    yield r'''  }
    const std::string& layers = info.at("hades.dv.layers");
    auto badge = VideoBadge("dolbyvision", false, 7, 0, layers);
    return info.at("hades.dv.state") + "/" + layers + "/" + badge.substr(14);
  }
};
#include "layers.h"
'''


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit('Pass the reviewed xbmc source directory.')
    sys.stdout.write(''.join(fixture(Path(sys.argv[1]))))
