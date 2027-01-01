# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
from pathlib import Path
import sys
q=Path(sys.argv[1])
d=Path(sys.argv[2])
b=q/'tools/dvbridge'
g=q/'xbmc/windowing/gbm'
f=(g/'WinSystemGbmGLESContext.cpp').read_text()
def block(source,start,end):
    i=source.index(start)
    j=source.index(end,i)
    return source[i:j+len(end)]+'\n'
h=(b/'dvbridge_render.h').read_text()
types=block(h,'struct dvbridge_view {','\n};')+block(h,'struct dvbridge_picture_info {','\n};')
types+=block((b/'dvbridge_upscale.h').read_text(),'enum dvbridge_upscale_method {','\n};')
# The SDR target belongs to the last drawn picture, including a cached eye.
hp=(b/'dvbridge_placebo.h').read_text()
cp=(b/'dvbridge_placebo.c').read_text()
sh=(b/'dvbridge_shape.h').read_text()
sdr=block(sh,'#define DVBRIDGE_SHAPE_POINTS ','\n')+block(sh,'struct dvbridge_shape {','\n};')
sdr+=block(hp,'enum dvbridge_hdr10_curve {','\n};')+block(hp,'enum dvbridge_hdr10_gamut {','\n};')
sdr+=block(hp,'enum dvbridge_hdr10_target {','\n};')+block(hp,'#define DVBRIDGE_SDR_WHITE ','\n};')
sdr+=block(hp,'#define DVBRIDGE_SDR_WHITE_BRIGHT_ROOM ','\n};')
types+=sdr+block(hp,'#define DVBRIDGE_SDR_CURVE_SETTING_AUTO ','\n}')
types+=block(hp,'static inline enum dvbridge_hdr10_curve dvbridge_sdr_curve_of_setting(', '\n}')
(d/'sdr_display.inc').write_text(''.join(block(cp,head,'\n}') for head in (
    'enum pl_color_transfer dvbridge_sdr_transfer(', 'enum pl_color_primaries dvbridge_sdr_primaries(',
    'struct dvbridge_hdr10_mapping dvbridge_sdr_mapping_for(',
    'struct dvbridge_hdr10_mapping dvbridge_sdr_mapping_custom(')))
types+=block((b/'dvbridge_upscale.c').read_text(),'const char *dvbridge_upscale_name(int method)\n{','\n}')
(d/'processing_types.inc').write_text(types)
(d/'processing_method.inc').write_text(block(f,'void CWinSystemGbmGLESContext::VideoProcessing(','\n}'))
(d/'processing_empty.inc').write_text(block(f,'      {"hades.video.scaling", ""},','      {"hades.video.sdrgamma", ""},'))
(d/'processing_call.inc').write_text(block(f,'    PictureProcessing processing;','VideoProcessing(info, processing);'))
(d/'picture_plus.inc').write_text(block(f,'    const bool hdr10Plus =',';'))
(d/'picture_call.inc').write_text(block(f,'      if (checking && publishing.values)',
                                       'videoFps, processing, input.signal, modeHz, decision.get());'))
(d/'picture_epoch.inc').write_text(block(f,'  if (detailsEpoch != m_detailsHomeEpoch)','\n  }'))
(d/'picture_publish.inc').write_text(block(f,'  if ((!summary || publishing.values) && readerPicture != m_readerPicture)','\n  }'))
(d/'processing_publish.inc').write_text(block(f,'  for (const auto& [key, value] : info)\n  {\n    if (!publishing.values)','\n  }'))
(d/'menu_methods.inc').write_text(''.join(block(f,'void CWinSystemGbmGLESContext::SdrMenus'+name+'(','\n}') for name in ('KeepStep','AskKeep','Revert','Try','Check','End')))
(d/'menu_present.inc').write_text(block(f,'  if (m_sdrMenus && rendered &&','    m_sdrMenusCheck = true;'))
m=(g/'WinSystemGbm.cpp').read_text()
trial=block(m,'const char* TrialPatternOf(','\n}')+block(m,'struct TriedSetting\n','\n};')+block(m,'constexpr TriedSetting TRIED_SETTINGS[] = {','\n};')
trial+=block(m,'constexpr uint32_t TRY_TWO_FORMS =',';')+block(m,'constexpr uint32_t TRY_TWO_RATES =',';')
trial+=block(m,'std::vector<double> DVVideoRates(','\n}')
trial+=block(m,'const TriedSetting& TriedSettingOf(','\n}')+block(m,'std::string DVTrialConverterKey(','\n}')
trial+=''.join(block(m,head,'\n}') for head in (
    'DVBRIDGE::Rasters CWinSystemGbm::DVRasters() const','void CWinSystemGbm::SetDVConverterDisplay(',
    'void CWinSystemGbm::NoteDVTrial(bool native,',
    'CWinSystemGbm::DVTrialOutput CWinSystemGbm::DVTrialOutputNow()','DV_TRIAL::End CWinSystemGbm::RunDVTrial(',
    'void CWinSystemGbm::TestDVConverter()','DV_TRIAL::Way CWinSystemGbm::DVTrialKept(','bool CWinSystemGbm::KeepDVTrial(',
    'DV_TRIAL::Way CWinSystemGbm::TriedWay(DV_TRIAL::Way way) const',
    'void CWinSystemGbm::TriedSettingChanged(const std::string& setting, bool on)',
    'void CWinSystemGbm::TrySetting(DV_TRIAL::Way way)','bool CWinSystemGbm::HDR10PlusOnRequest(',
    'bool CWinSystemGbm::HDR10PlusSends(','bool CWinSystemGbm::SupportsHdr10PlusDpChoice() const',
    'std::vector<DV_TRIAL::Way> CWinSystemGbm::DVDisplayWays() const',
    'bool CWinSystemGbm::SupportsDVTryDisplayChoice() const','CWinSystemGbm::DVDisplayInfo() const',
    'bool CWinSystemGbm::SupportsDVTryStandardChoice() const',
    'std::vector<DV_TRIAL::Way> CWinSystemGbm::DVStandardWays() const','float CWinSystemGbm::VideoModeRate(',
    'bool CWinSystemGbm::DVStandardAside(','void CWinSystemGbm::DVVideoRate(','void CWinSystemGbm::DVMenusRate()',
    'bool CWinSystemGbm::DVTrialRateTaken(','bool CWinSystemGbm::AwaitDVTrialOver(',
    'bool CWinSystemGbm::DVStandardOffered() const',
    'void CWinSystemGbm::OfferDVDisplayReport('))
trial=trial.replace('\nCWinSystemGbm::DVDisplayInfo() const','\nstd::shared_ptr<const KODI::UTILS::CDisplayInfo> CWinSystemGbm::DVDisplayInfo() const')
trial=trial.replace('#ifdef HAVE_DVBRIDGE\n','').replace('#endif\n','').replace('const std::vector<uint8_t>& edid','const std::string& edid')
trial=trial.replace('std::chrono::steady_clock::now()', 'Clock::now()').replace('std::this_thread::sleep_for(', 'Wait(')
(d/'converter_methods.inc').write_text(trial)
wh=(g/'WinSystemGbm.h').read_text()
(d/'converter_types.inc').write_text(block(wh,'  struct DVTrialOutput\n','  bool KeepDVTrial(DV_TRIAL::Way way, bool yes);')
                                     +block(wh,'  bool SendsDVProfile20() const','}'))
frame=block(f,'        if (presented && !m_dvSignalling)','          m_dvSignalling = true;')
(d/'converter_frame.inc').write_text(frame+'        }\n')
(d/'converter_plus.inc').write_text(block(m,'  const bool refused =\n','refused ? "refused" : HdrNotSentCode());'))
(d/'converter_choice.inc').write_text(block(m,'  m_hdr10PlusDpChoice =\n',';'))
(d/'HDR10PlusOutput.h').write_text((g/'HDR10PlusOutput.h').read_text())
c=(b/'dvbridge_render.c').read_text()
(d/'cache_types.inc').write_text(types[:types.index('enum dvbridge_upscale_method')]+sdr)
# The passes and controls reported with the pixels, without a GL context.
trims=(b/'dvbridge_trims.h').read_text()
levels=block((b/'dvbridge_core.h').read_text(),'struct dvbridge_level1 {','\n};')
levels+=''.join(block(trims,head,'\n};') for head in
                ('struct dvbridge_trim {','enum dvbridge_trim_color {','struct dvbridge_trim_variables {'))
levels+=block(c,'struct trim_pass {','\n};')+block(c,'static unsigned mapped_levels(', '\n}')
levels+=block(c,'unsigned dvbridge_render_ll_levels(', '\n}')
(d/'cache_levels.inc').write_text(levels)
(d/'cache_get.inc').write_text(block(c,'const struct dvbridge_picture_info *dvbridge_render_picture_info(', '\n}'))
(d/'cache_write.inc').write_text(block(c[c.index('/* Keep the processing with the pixels'):], '        if (kept < 0)', '            r->hdr10_shown = into;'))

# Use the same raw EDID reader and both sets of player properties as Kodi. Keep
# the decision to send a signal separate from what a skin can say about it.
di=(q/'xbmc/utils/DisplayInfo.cpp').read_text()
reader=''.join(block(di,head,'\n}') for head in (
    'DolbyVideoBlock ScanDolbyVideo(', 'int HfEeodbCount(', 'std::string DolbyBlockKind(', 'std::string Hex(',
    'unsigned int KODI::UTILS::EdidBaseBlockCopy(', 'unsigned int KODI::UTILS::EdidMissingBlocks(',
    'std::string KODI::UTILS::EdidShapeOf('))
reader+=block(di,'double KODI::UTILS::PqLevelToNits(unsigned int level)', '\n}')
reader+='CDisplayInfo::CDisplayInfo(const std::vector<uint8_t>& edid)\n{\n'
reader+=block(di,'  m_dolbyVideo = ScanDolbyVideo(edid);','  m_edid = edid;')+'}\n'
(d/'dolby_reader.inc').write_text(reader)
(d/'DVDisplaySignal.h').write_text((g/'DVDisplaySignal.h').read_text())
start=f.index('  const KODI::UTILS::DolbyVideoBlock& dv = display->GetDolbyVideoBlock();')
end=f.index('  const KODI::UTILS::HdmiForumSink& forum = display->GetHdmiForumSink();', start)
(d/'dolby_declared.inc').write_text(f[start:end])
after_menu=f.index(';', f.index('  const std::string menus = !DVMenusSetting()'))+1
info=f.index('  std::map<std::string, std::string> info{',after_menu)
props=f[after_menu:info]+'  return {\n'+block(f[info:],'      {"hades.dv.reason",','},')
props+=block(f[info:],'      {"hades.dv.display",','},')+'  };\n'
(d/'dolby_player.inc').write_text(props)
