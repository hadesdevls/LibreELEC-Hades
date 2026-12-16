# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The mutants of color_format_test.c (run-nvkms.sh, stage colorformat): each one changes one rule of
# nvidia-legacy-open-9100 or 9101 in a copy of the file it names (nvkms-hades.h of the tree, or color-format-drm.h,
# the functions of nvidia-drm-connector.c that run-nvkms.sh takes), and the test must fail on it with exactly that
# many failed checks (lines "FAIL (line ...)").
#   color_format_mutants.py list               the names, one a line, with their counts and files
#                                              ("<name> <count> <file>")
#   color_format_mutants.py <name> <out.py>    the edit of that mutant, as rg_edit takes it (PAIRS)
import sys

H = 'nvkms-hades.h'
D = 'color-format-drm.h'

MUTANTS = {
    # "auto" specified to NVKMS: the request is no longer the one of before
    'nvkms-auto-specified': (3, H, [('        *pSpecified = NV_FALSE;', '        *pSpecified = NV_TRUE;')]),
    # YCbCr422 of the KAPI asked of NVKMS as YCbCr444
    'nvkms-422-as-444': (2, H, [('        *pColorSpace = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_SPACE_YCbCr422;',
                                 '        *pColorSpace = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_SPACE_YCbCr444;')]),
    # a value that the KAPI does not have taken
    'nvkms-bad-value-taken': (4, H, [('        *pColorSpace = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_SPACE_RGB;\n'
                                      '        return NV_TRUE;\n    }\n    return NV_FALSE;',
                                      '        *pColorSpace = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_SPACE_RGB;\n'
                                      '        return NV_TRUE;\n    }\n    return NV_TRUE;')]),
    # "auto" of the property given to the KAPI as RGB
    'drm-auto-as-rgb': (2, D, [('        *nvkms_fmt = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_UNKNOWN;',
                                '        *nvkms_fmt = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_RGB;')]),
    # YCbCr422 of the property given to the KAPI as YCbCr444
    'drm-422-as-444': (2, D, [('        *nvkms_fmt = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_YCbCr422;',
                               '        *nvkms_fmt = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_YCbCr444;')]),
    # a value that the property does not have taken
    'drm-bad-value-taken': (1, D, [('    }\n    return -EINVAL;\n}', '    }\n    return 0;\n}')]),
    # Dolby Vision taken in YCbCr
    'dv-ycbcr-taken': (8, D, [('        (format != NV_DRM_CONNECTOR_COLOR_FORMAT_RGB)) {',
                               '        (format != NV_DRM_CONNECTOR_COLOR_FORMAT_RGB) && 0) {')]),
    # Dolby Vision refused in RGB
    'dv-rgb-refused': (4, D, [('    if ((format != NV_DRM_CONNECTOR_COLOR_FORMAT_AUTO) &&\n'
                               '        (format != NV_DRM_CONNECTOR_COLOR_FORMAT_RGB)) {',
                               '    if (format != NV_DRM_CONNECTOR_COLOR_FORMAT_AUTO) {')]),
    # Dolby Vision refused with "auto"
    'dv-auto-refused': (4, D, [('    if ((format != NV_DRM_CONNECTOR_COLOR_FORMAT_AUTO) &&\n'
                                '        (format != NV_DRM_CONNECTOR_COLOR_FORMAT_RGB)) {',
                                '    if (format != NV_DRM_CONNECTOR_COLOR_FORMAT_RGB) {')]),
    # a state without Dolby Vision refused in YCbCr
    'no-dv-refused': (6, D, [('    if (!dolby_vision) {\n        return 0;\n    }',
                              '    if (!dolby_vision && 0) {\n        return 0;\n    }')]),
}

if __name__ == '__main__':
    if sys.argv[1] == 'list':
        for name, (count, path, _) in MUTANTS.items():
            print(name, count, path)
    else:
        with open(sys.argv[2], 'w', encoding='utf-8') as out:
            out.write('PAIRS = %r\n' % (MUTANTS[sys.argv[1]][2],))
