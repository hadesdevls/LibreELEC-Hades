# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: (2.0) the help of a setting of Hades that is not at its default says its default first, as its control shows
# a value, so that what was changed, and what to go back to, is known without looking for it
# (GUIDialogSettingsBase.cpp): only the settings of Hades (".hades" in their ids) and only those that are not at their
# default; the help where the focus lands and again when the focused setting changes; each type of setting worded as
# its control words a value (On and Off, the options of a list as they were filled, a slider or a spinner by its
# format), and Estuary's translations of the line, in English and in Spanish.
# usage: settings_default_src.py <the Kodi tree>
import os
import re
import sys

K = sys.argv[1]
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


def read(path):
    return open(os.path.join(K, path), encoding='utf-8').read()


def body(src, signature):
    '''the body of a function of src, from its signature to the brace that closes it'''
    start = src.find(signature)
    if start < 0:
        return ''
    i = src.index('{', start)
    depth = 0
    for j in range(i, len(src)):
        depth += {'{': 1, '}': -1}.get(src[j], 0)
        if depth == 0:
            return src[i:j + 1]
    return ''


cpp = read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')
h = read('xbmc/settings/dialogs/GUIDialogSettingsBase.h')
check('CVariant HadesHelp(const std::shared_ptr<CSetting>& setting) const;' in h and
      'std::string HadesDefaultText(const std::shared_ptr<CSetting>& setting) const;' in h, 'the two functions declared')

focus = re.search(r'm_iSetting = m_focusedControlID;\s+std::shared_ptr<CSetting> setting = '
                  r'GetSettingControl\(m_focusedControlID\)->GetSetting\(\);\s+if \(setting\)\s+'
                  r'description = (\w+)\(setting\);', cpp)
check(focus is not None and focus.group(1) == 'HadesHelp', 'the help where the focus lands is HadesHelp()')
check('description = setting->GetHelp();' not in cpp, 'and nowhere the bare help of a setting')

update = body(cpp, 'void CGUIDialogSettingsBase::UpdateControlsOfSetting(const std::string& settingId)')
check(re.search(r'const BaseSettingControlPtr focused = GetSettingControl\(m_iSetting\);\s+if \(focused && '
                r'focused->GetSetting\(\) && focused->GetSetting\(\)->GetId\(\) == settingId &&\s+'
                r'GetFocusedControlID\(\) == m_iSetting\)\s+SetDescription\(HadesHelp\(focused->GetSetting\(\)\)\);',
                update) is not None, 'a change of the focused setting says its help again (UpdateControlsOfSetting())')
changed = body(cpp, 'void CGUIDialogSettingsBase::OnSettingChanged(')
check('UpdateControlsOfSetting(setting->GetId());' in changed and 'PostSettingChange(setting->GetId(), false);' in changed,
      'which a change on any thread reaches, on the GUI thread')

hh = body(cpp, 'CVariant CGUIDialogSettingsBase::HadesHelp(')
check(re.search(r'if \(setting->GetId\(\)\.find\("\.hades"\) == std::string::npos \|\| setting->IsDefault\(\)\)\s+'
                r'return CVariant\{setting->GetHelp\(\)\};', hh) is not None,
      'a setting of Kodi, or one at its default: its help as before')
check(re.search(r'if \(value\.empty\(\)\)\s+return CVariant\{setting->GetHelp\(\)\};', hh) is not None,
      'a default that cannot be said: the help as before')
check('CGUIUtils::GetHadesString(64563, 64563)' in hh and 'StringUtils::Replace(line, "%s", value);' in hh and
      'const std::string said = "[B]" + line + "[/B]";' in hh and 'said + "[CR]" + help' in hh,
      'the line 64563 first, in bold, before the help, the default in its %s')

dt = body(cpp, 'std::string CGUIDialogSettingsBase::HadesDefaultText(')
check('? 16041' in dt and ': 16039' in dt and 'GetDefault()' in dt, 'a toggle: Kodi\'s On or Off')
check(dt.count('CGUIControlSliderSetting::GetText(') == 2 and dt.count('controlType == "slider"') == 2,
      'a slider of a whole number or of a number: as the slider words it')
check(dt.count('GetDynamicOptions()') == 2 and 'UpdateDynamicOptions' not in dt,
      'a list filled when it was shown: those options, never filled again (which may change the value)')
check(dt.count('GetTranslatableOptions()') == 2 and dt.count('GetOptions()') == 2,
      'the options of a list, translated or not, of numbers and of texts')
check('GetMinimumLabel()' in dt and 'GetFormatLabel()' in dt and 'GetFormatString()' in dt,
      'a spinner: its label of the minimum, its format label or its format, as its options are worded')
for t in ('Boolean', 'Integer', 'Number', 'String'):
    check(f'case SettingType::{t}:' in dt, f'{t} worded')
check(re.search(r'default:\s+return "";\s+}\s+}\s*$', dt) is not None, 'any other type: nothing said')

check('return SettingText(labelId);' in
      body(cpp, 'std::string CGUIDialogSettingsBase::GetLocalizedString(uint32_t labelId) const'),
      'the words of a setting: those of SettingText()')
gls = body(cpp, 'std::string CGUIDialogSettingsBase::SettingText(uint32_t labelId)')
check(re.search(r'if \(labelId >= 64551 && labelId <= 64563\)\s+return CGUIUtils::GetHadesString\(labelId, labelId\);',
                gls) is not None, '64563 has the same number in Estuary')

po = r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"'
core = {m[0]: (m[1], m[2]) for m in re.findall(po, read('addons/resource.language.en_gb/resources/strings.po'))}
check(core.get('16041', ('',))[0] == 'On' and core.get('16039', ('',))[0] == 'Off', 'Kodi\'s 16041 On, 16039 Off')
check(core.get('64563') == ('Changed from its default: %s', ''), 'core en_gb: 64563 ' + repr(core.get('64563')))
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    e = {m[0]: (m[1], m[2]) for m in re.findall(po, read(f'addons/skin.estuary/language/resource.language.{lang}/strings.po'))}
    msgid, msgstr = e.get('64563', ('', ''))
    ok = msgid == core.get('64563', ('x',))[0] and (msgstr == '' if lang == 'en_gb' else msgstr.count('%s') == 1)
    check(ok, f'Estuary {lang}: 64563 {msgstr!r}')

# (3.1.1) the two settings of the headphones that are also in the audio settings of a video: there a setting is made with a
# value, which is what the dialog takes for its default. They are made with the real one, and then get their value
xml = read('system/settings/settings.xml')
made = ' '.join(body(read('xbmc/video/dialogs/GUIDialogAudioSettings.cpp'), 'void CGUIDialogAudioSettings::InitializeSettings()').split())
for what, call, get, known in (('hadesbinaural', r'AddToggle\(groupAudio, CSettings::(\w+), 67448, SettingLevel::Basic, (\w+)\) ?->', 'GetBool', 'false'),
                               ('hadesheadphoneroom', r'room = AddList\(groupAudio, CSettings::(\w+), 66542, SettingLevel::Basic, (\w+), rooms, 66542\); room->',
                                'GetInt', '0')):
    default = re.search(rf'<setting id="audiooutput\.{what}".*?<default>(\w+)</default>', xml, re.S)
    row = re.search(call + rf'SetValue\(settings->{get}\(CSettings::(\w+)\)\);', made)
    check(default and row and default.group(1) == row.group(2) == known and row.group(1) == row.group(3) == 'SETTING_AUDIOOUTPUT_' + what.upper(),
          f'in the audio settings of a video, {what} has its own default and its value')
print('SETTINGS-DEFAULT-SRC PASSED' if not fails else f'SETTINGS-DEFAULT-SRC FAILED ({fails})')
sys.exit(1 if fails else 0)
