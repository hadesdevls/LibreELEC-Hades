# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Compile the property methods, request lifetime and publication gates from
# the Kodi tree under test. Only the observations of the video are supplied.
from pathlib import Path
import sys


def between(text, start, end):
    if text.count(start) != 1:
        raise ValueError('expected one ' + start)
    i = text.index(start)
    return text[i:text.index(end, i)]


def method(text, signature, indent=''):
    end = '\n' + indent + '}\n'
    return between(text, signature, end) + end


def fixture(root):
    gui = (root / 'guilib/GUIWindow.cpp').read_text()
    proxy = (root / 'interfaces/legacy/Window.cpp').read_text()
    gbm = (root / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text()
    prefix = 'void CWinSystemGbmGLESContext::'
    details = method(gbm, prefix + 'PublishPlayerInfo(')
    output = method(gbm, prefix + 'PublishDVInfo(')
    summary = method(gbm, prefix + 'PublishPlaybackSummary(')
    init = between(gui, '  CGUIWindow::SetID(id);\n', '  SetProperty("xmlfile", xmlFile);')
    attach = between(proxy, '      iWindowId = _window->get()->GetID();', '      if (!existingWindow)')
    yield 'CGUIWindow::CGUIWindow(int id)\n{\n' + init + '}\n'
    yield 'Window::Window(CGUIWindow* target) : window(target)\n{\n  auto* _window = this;\n' + attach + '}\n'
    for signature in ('void CGUIWindow::SetProperty(', 'CVariant CGUIWindow::GetProperty(',
                      'void CGUIWindow::ClearProperties('):
        yield method(gui, signature)
    yield between(gui, 'std::shared_ptr<const KODI::UTILS::PLAYERINFO::ScopedRequest> '
                  'CGUIWindow::PlayerInfoLifetime()', 'std::vector<std::string> CGUIWindow::GetPropertyNames()')
    for signature in ('void Window::setProperty(', 'String Window::getProperty(',
                      'void Window::clearProperty(', 'void Window::clearProperties('):
        yield method(proxy, signature, '    ')
    for cls in ('GUIDialogPlayerProcessInfo', 'GUIDialogHadesPlayerInfo'):
        yield method((root / ('dialogs/' + cls + '.cpp')).read_text(), 'bool C' + cls + '::OnAction(')
    yield method(gbm, prefix + 'PublishDisplayDeclares(').replace(prefix, 'void Output::')
    yield method(gbm, 'bool PlayerInfoRequested(')
    yield method(gbm, 'bool PlayerInfoPageVisible(')
    yield 'void Output::Beat(bool force)\n{\n'
    yield between(output, '  const auto now =', '  // Every key is always set')
    yield '''  std::map<String, String> info{{"hades.src.hdrtype", "pq"}, {"hades.dv.l1", level}};
'''
    yield between(output, '  const bool page = force ?', '  // Hades: the kind of signal, for')
    yield '  namespace SUM = KODI::UTILS::PLAYBACK_SUMMARY;\n  auto& facts = film;\n'
    yield '  const int badges = 0; // what they say: viewing/start_badges_test.cpp\n'
    yield between(summary, '  const auto nowMs =', '    if (step.state == SUM::State::READY)')
    yield '  }\n}\n'
    yield ('void Output::PublishPlayerInfo(bool summary, std::optional<bool> visible, bool opens, '
           'std::optional<Clock::time_point> previousOutput)\n{\n')
    gate = between(details, '  auto* gui =', '  // Every key is always set')
    clock = 'std::chrono::steady_clock::now()'
    if gate.count(clock) != 1:
        raise ValueError('expected one observation time for the detail publisher')
    yield gate.replace(clock, clock + ' + detailLag')
    yield '''
  std::map<String, String> info{{"hades.video.scaling", ""}, {"hades.video.tonemap", ""},
                               {"hades.out.mode", ""}, {"hades.sum.vbadge", ""}, {"hades.audio.rate", ""}};
  const auto* player = &track;
'''
    identity = between(details, '  const bool videoPlaying = shown && player && player->IsPlayingVideo();',
                       '  const auto sound = videoPlaying || detailAudio.playing')
    cache = 'CServiceBroker::GetDataCacheCore()'
    if identity.count(cache) != 1:
        raise ValueError('expected one audio source for the sample')
    yield identity.replace(cache, 'track')
    yield '''  (void)opening;
  if (shown)
  {
    ++reads;
    for (auto& [key, value] : info)
      value = std::to_string(film.video) + "/" + film.picture;
    if (publishing.gpuReadings)
      m_gpuSensors->Request();
    if (interrupt)
      ++film.video;
  }
'''
    yield between(details, '  // Hades: the keys of the playback summary', '  // Hades: what changed is lit')
    yield '}\n'


if __name__ == '__main__':
    source = ''.join(fixture(Path(sys.argv[1]) / 'xbmc'))
    clock = 'std::chrono::steady_clock::now()'
    if source.count(clock) != 4:
        raise ValueError('check which timestamps the publishers and readers use')
    (Path(sys.argv[2]) / 'readers.inc').write_text(source.replace(clock, 'inputTime'))
