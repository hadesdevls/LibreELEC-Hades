# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# resethades_gen.py <Kodi tree> <dir>: for resethades_test.cpp, "Reset LibreELEC Hades settings" as it is, with its
# lists, and what the change of output and of upscaler do where there is nothing to choose.
import os
import sys

K, D = sys.argv[1], sys.argv[2]


def cut(name, start, end, keep_end=True):
    text = open(os.path.join(K, name), encoding='utf-8').read()
    a = text.find(start)
    b = text.find(end, a)
    if a < 0 or b < 0 or text.count(start) != 1:
        sys.exit('resethades_gen: not found once: ' + start)
    return text[a:b + (len(end) if keep_end else 0)] + '\n'


S, V = 'xbmc/settings/DisplaySettings.cpp', 'xbmc/video/dialogs/GUIDialogVideoSettings.cpp'
with open(os.path.join(D, 'reset.inc'), 'w', encoding='utf-8') as f:
    f.write(cut(S, 'constexpr std::string_view HADES_RESET[] = {', '\n};\n'))
    f.write(cut(S, 'constexpr std::string_view HADES_RESET_AT_START[] = {', '};\n'))
    f.write(cut(S, 'constexpr std::string_view HADES_RESET_ASKED[] = {', '\n};\n'))
    f.write(cut(S, 'void ResetHadesSettings()\n{', '\n}\n'))
with open(os.path.join(D, 'notice.inc'), 'w', encoding='utf-8') as f:
    f.write('void NoOutput(const std::vector<IntegerSettingOption>& list)\n{\n' +
            cut(V, '  if (list.size() < 2)\n  {\n', '\n  }\n') + '  g_listShown = true;\n}\n')
    f.write('void NoUpscaler(bool playing)\n{\n' +
            cut(V, '  if (!UpscalerSettingNow(id, from, value))\n  {\n', '\n  }\n').replace(
                'UpscalerSettingNow(id, from, value)', 'playing') + '  g_listShown = true;\n}\n')
