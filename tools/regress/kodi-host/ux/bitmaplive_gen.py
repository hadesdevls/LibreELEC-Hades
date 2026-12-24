# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Build the settings and active-area path for picture subtitles. Keep the
# selection of each picture's metadata and the actual detector ownership.
# Stop at the upload of luma. The pixel detector is fed by the placement test.
from pathlib import Path
import sys
import xml.etree.ElementTree as ET


def part(text, start, end):
    if text.count(start) != 1:
        raise ValueError('expected one ' + start)
    first = text.index(start)
    return text[first:text.index(end, first)]


def function(text, signature):
    return part(text, signature, '\n}\n') + '\n}\n'


def require(ok, name):
    if not ok:
        raise ValueError('bitmap subtitle contract: ' + name)


def menu(tree, root, code, manager, getters):
    xml = ET.parse(tree / 'system/settings/settings.xml')
    path = ".//category[@id='subtitles']/group[@id='2']"
    group, = xml.findall(path)
    ids = ['subtitles.' + key for key in ('bitmapposition', 'hadesbitmapwhen', 'hadesbitmapedge')]
    order = [s.get('id') for s in group.findall('setting')]
    index = order.index(ids[0])
    require(order[index:index + 3] == ids, 'control order')
    reset = part((root / 'settings/DisplaySettings.cpp').read_text(),
                 'constexpr std::string_view HADES_RESET[] = {', '};')
    callback = part(getters, 'm_settings->RegisterCallback(', '});')
    for i, name in enumerate(ids):
        setting, = xml.findall(".//setting[@id='" + name + "']")
        require(setting.findtext('level') == '2', name)
        require(reset.count('"' + name + '"') == 1, 'reset ' + name)
        require(callback.count('CSettings::SETTING_' + name.replace('.', '_').upper()) == 1,
                'subscribe ' + name)
        if i == 0:
            require(setting.get('type') == 'boolean' and setting.findtext('default') == 'false' and
                    setting.find('control').get('type') == 'toggle', 'original switch')
            continue
        label = 65820 + (i - 1) * 5
        require(setting.get('type') == 'integer' and setting.findtext('default') == '0' and
                setting.get('label') == str(label) and setting.get('help') == str(label + 1) and
                setting.find('control').attrib == {'type': 'list', 'format': 'string'}, name)
        options = setting.findall('constraints/options/option')
        require([(o.get('label'), o.text) for o in options] ==
                [(str(label + 2 + n), str(n)) for n in range(3)], 'choices ' + name)
        deps = setting.findall('dependencies/dependency')
        require(len(deps) == i and deps[0].attrib ==
                {'type': 'visible', 'setting': ids[0], 'operator': 'is'} and
                deps[0].text == 'true', 'visible ' + name)
        if i == 2:
            require(deps[1].attrib == {'type': 'enable'} and len(deps[1]) == 1 and
                    deps[1][0].tag == 'and' and len(deps[1][0]) == 2 and
                    [(d.get('setting'), d.get('operator'), d.text)
                     for d in deps[1].findall('and/condition')] ==
                    [('subtitles.align', '!is', '0'), ('subtitles.hadesbars', 'is', '0')],
                    'edge availability')
    require('CSettings::SETTING_SUBTITLES_HADESBARS,' in callback, 'refresh on bar changes')
    require('NotifyObservers(ObservableMessageSettingsChanged)' in
            function(getters, 'void CSubtitlesSettings::OnSettingChanged('), 'setting notification')
    require('case ObservableMessageSettingsChanged:' in function(code, 'void CRenderer::Notify(') and
            'm_isSettingsChanged = true;' in function(code, 'void CRenderer::Notify(') and
            'UpdateSubtitleStyle();' in function(code, 'void CRenderer::PrepareOverlays(') and
            'LoadSettings();' in function(code, 'void CRenderer::UpdateSubtitleStyle(') and
            'LoadBitmapOptions(*settings, align);' in function(code, 'void CRenderer::LoadSettings('),
            're-read on changes')
    require('m_overlays.SetStereoMode(m_picture.stereoMode);' in manager and
            'ReadActiveArea(picture, m);' in manager and manager.count('SubtitleBarsToOverlays();') == 2,
            'configure and feed both rendering paths')
    require(code.count('if (r && o.IsBitmapSubtitle() && !o.IsDiscMenu())') == 2,
            'keep menu graphics out of both bitmap paths')


def fixture(tree):
    root = tree / 'xbmc'
    vr = root / 'cores/VideoPlayer/VideoRenderers'
    subs = root / 'settings'
    getters = (subs / 'SubtitlesSettings.cpp').read_text()
    keys = (subs / 'Settings.h').read_text()
    manager = (vr / 'RenderManager.cpp').read_text()
    gl = (vr / 'LinuxRendererGLES.cpp').read_text()
    base = (vr / 'BaseRenderer.h').read_text()
    detector = (vr / 'SubtitleBarsGLES.h').read_text()
    header = (vr / 'OverlayRenderer.h').read_text()
    code = (vr / 'OverlayRenderer.cpp').read_text()
    menu(tree, root, code, manager, getters)

    yield 'namespace KODI::SUBTITLES {\n'
    yield part((subs / 'SubtitlesSettings.h').read_text(),
               'enum class Align\n', 'enum class HorizontalAlign')
    yield '}\nusing namespace KODI;\nusing namespace KODI::SUBTITLES;\n'
    yield 'struct CSettings : UserSettings {\n'
    for name in ('SUBTITLES_ALIGN', 'SUBTITLES_BITMAPPOSITION', 'SUBTITLES_HADESBITMAPWHEN',
                 'SUBTITLES_HADESBITMAPEDGE', 'SUBTITLES_HADESBARS', 'VIDEOPLAYER_HADESACTIVEAREAZOOM'):
        yield part(keys, '  static constexpr auto SETTING_' + name + ' =', '\n') + '\n'
    yield '''};
namespace KODI::SUBTITLES
{
struct CSubtitlesSettings
{
  CSettings* m_settings;
  Align GetAlignment() const;
  bool IsBitmapPositionEnabled() const;
  int GetBitmapWhen() const;
  int GetBitmapEdge() const;
};
}
'''
    for method in ('Align CSubtitlesSettings::GetAlignment(', 'bool CSubtitlesSettings::IsBitmapPositionEnabled(',
                   'int CSubtitlesSettings::GetBitmapWhen(', 'int CSubtitlesSettings::GetBitmapEdge('):
        yield function(getters, method)
    yield '''struct CServiceBroker
{
  CSettings values;
  CSubtitlesSettings subtitles{&values};
  CApplicationPlayer player;
  CGraphicContext screen;
  bool connected{true};
  static CServiceBroker* GetSettingsComponent()
  {
    static CServiceBroker host;
    return &host;
  }
  static CServiceBroker& GetAppComponents() { return *GetSettingsComponent(); }
  static CServiceBroker* GetWinSystem() { return GetSettingsComponent(); }
  CGraphicContext& GetGfxContext() { return screen; }
  CSubtitlesSettings* GetSubtitlesSettings() { return &subtitles; }
  CSettings* GetSettings() { return &values; }
  template<class Client> Client* GetComponent() { return connected ? &player : nullptr; }
  void Toggle()
  {
'''
    action = (root / 'video/PlayerController.cpp').read_text()
    yield part(action, '      case ACTION_SUBTITLE_BITMAP_POSITION:\n      {\n',
               '        const auto& strings').split('{\n', 1)[1]
    yield '''  }
};
struct CRenderer
{
  bool m_bitmapPosition{false};
  int m_bitmapWhen{0}, m_bitmapEdge{0};
  std::string m_stereomode;
  bool m_barsOn{false}, m_barsMenu{false}, m_barsInPicture{false};
  float m_barsTallest{0};
  BARS::Bar m_bars, m_barsTop;
  void SetStereoMode(const std::string&);
'''
    yield part(header, '    void LoadBitmapOptions(', ');') + ');\n'
    yield part(header, '    std::atomic<bool> m_bitmapAreaWanted', '\n') + '\n'
    yield part(header, '    bool BitmapAreaWanted()', '\n') + '\n'
    yield part(header, '    void SetSubtitleBars(', '    void SetVideoRect(')
    yield '};\n'
    yield function(code, 'void CRenderer::LoadBitmapOptions(')
    yield function(code, 'void CRenderer::SetStereoMode(')

    yield 'namespace KODI::SUBTITLES::BARS\n{\nstruct CBarsMeasureGLES\n{\n'
    for name in ('PERIOD{', 'PERIOD_SHAPE{'):
        yield part(detector, '  static constexpr std::chrono::milliseconds ' + name, '\n') + '\n'
    yield '};\n}\n'
    yield '''struct CLinuxRendererGLES
{
  std::chrono::steady_clock::time_point m_barsSettingRead{};
  bool m_barsForPlayback{false};
  struct
  {
    int count{0};
    std::chrono::milliseconds period{0};
    void Release() { ++count; }
    void SetPeriod(std::chrono::milliseconds wanted) { period = wanted; }
  } m_barsMeasure;
  void SubtitleBarsTick(int);
'''
    yield part(base, '  bool m_subtitleBarsOn = false;', '\nprivate:')
    yield part(base, '  bool SubtitleBarsOn()', '\n  }' + '\n\n  /*!') + '\n  }\n};\n'
    yield part(gl, 'void CLinuxRendererGLES::SubtitleBarsTick(',
               '  if (!m_barsMeasured || m_textureTarget')
    yield '''  (void)index;
}
struct CRenderManager
{
  CLinuxRendererGLES renderer;
  CLinuxRendererGLES* m_pRenderer{&renderer};
  CRenderer m_overlays;
  Active m_activeArea;
  struct SPresent
  {
    int l5Height{0}, l5Bottom{0}, l5Top{0};
    ACTIVEAREA::Decision zoom;
  };
  SPresent m_Queue[1];
  int m_presentsource{0};
  void ReadActiveArea(const VideoPicture&, SPresent&);
  void SubtitleBarsToOverlays();

  void Frame(const VideoPicture& picture = {})
  {
    ReadActiveArea(picture, m_Queue[0]);
'''
    yield part(manager, '      m_pRenderer->SetPictureL5Bars(', ');') + ');\n'
    yield '''    renderer.SubtitleBarsTick(0);
    SubtitleBarsToOverlays();
  }
};
'''
    yield function(manager, 'void CRenderManager::ReadActiveArea(')
    yield function(manager, 'void CRenderManager::SubtitleBarsToOverlays(')


if __name__ == '__main__':
    result = ''.join(fixture(Path(sys.argv[1])))
    (Path(sys.argv[2]) / 'bitmaplive_fixture.h').write_text(result)
