# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the join of two tracks: the RPUs of the second track of an unverified pair are not held to the bit depth
# of the first track, and every one of them is taken for the RPU of an enhancement layer whose residual is used, also
# one that disables it (as the join was before that rule: CDVLayerMerge::Verify()).
FILE = 'xbmc/cores/VideoPlayer/DVDDemuxers/DVLayerMerge.cpp'
PAIRS = [
    ('  else if (probe.rpu && !probe.layer && probe.rpu_profile == 1)\n'
     '  {\n'
     '    if (m_baseDepth > 0 && probe.bl_bit_depth != static_cast<unsigned int>(m_baseDepth))\n'
     '    {\n'
     '      m_verification = Verification::REFUSED;\n'
     '      m_refusal = "the RPUs of the second track are made for a base layer of another bit depth "\n'
     '                  "than the first track has, and no picture would be drawn from them";\n'
     '    }\n'
     '    else\n'
     '    {\n'
     '      m_layerRpu = true;\n'
     '      m_layerResidual |= !probe.residual_disabled;\n'
     '    }\n'
     '  }\n',
     '  else if (probe.rpu && !probe.layer && probe.rpu_profile == 1)\n'
     '  {\n'
     '    m_layerRpu = true;\n'
     '    m_layerResidual = true;\n'
     '  }\n'),
]
