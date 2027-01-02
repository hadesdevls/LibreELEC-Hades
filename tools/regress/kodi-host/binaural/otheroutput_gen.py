# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# otheroutput_gen.py <Kodi tree> <file>: what Kodi does as the audio output of the settings changes, for otheroutput_test.cpp
import os
import sys

tree, out = sys.argv[1:3]
AE = 'xbmc/cores/AudioEngine/'


def part(name, head, end='\n}\n'):
    with open(os.path.join(tree, AE + name), encoding='utf8') as f:
        text = f.read()
    if text.count(head) != 1:
        sys.exit('otheroutput_gen: %s: %s' % (name, head))
    at = text.index(head)
    return text[at:text.index(end, at) + len(end)] + '\n'


SETTINGS = 'Engines/ActiveAE/ActiveAESettings.cpp'
with open(out, 'w', encoding='utf8') as f:
    f.write(part('AESinkFactory.cpp', 'AESinkDevice CAESinkFactory::ParseDevice(')
            + 'namespace ActiveAE\n{\n'
            + part('Engines/ActiveAE/ActiveAE.cpp', 'std::string CActiveAE::KeyOfOutput(')
            + 'namespace\n{\n' + part(SETTINGS, '// Hades: a change of a device setting that is made without', '\n} // namespace\n')
            + part(SETTINGS, 'void CActiveAESettings::OnSettingChanged(')
            + part(SETTINGS, 'void CActiveAESettings::SetAutomaticOutput(') + '} // namespace ActiveAE\n')
