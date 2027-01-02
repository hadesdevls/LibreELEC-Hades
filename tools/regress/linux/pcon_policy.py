#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The policy of Dolby Vision through a DisplayPort to HDMI converter on i915 (intel_dv_pcon_policy.h, with the
level-shifter mode of an MCDP2800), and what every driver says of it in the same way (drm_dvbridge_pcon.h); see
run-linux.sh.

pcon_policy.py header <out>          the header as the patches of the recipe in $RG_TREE make it (it is not in Linux): every
                                     part of them for it, in the order of scripts/unpack, with -F0, into an empty folder
pcon_policy.py mutants <header> <dir> one copy of the header for each mutant below, each made by one replacement that must
                                     match exactly once; status 1 if one does not
pcon_policy.py header-common <out>, mutants-common <header> <dir>: the same for drm_dvbridge_pcon.h
"""
import glob
import os
import re
import subprocess
import sys
import tempfile

HEADER = 'drivers/gpu/drm/i915/display/intel_dv_pcon_policy.h'
# (the common one: linux-9830 and the patches after it)
HEADER_COMMON = 'include/drm/drm_dvbridge_pcon.h'
# (those that scripts/unpack takes for Generic: the recipe's, PATCH_ARCH, its PKG_PATCH_DIRS, and the project's; as dcn_packets.py)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')

# Each one a rule of the policy taken out or turned around; the test must fail on every one. Each one still builds with
# -Wall -Wextra -Werror (every parameter used, no misleading indentation): one that does not build proves nothing.
MUTANTS = (
    ('ver11', 'display version 11 again, as before (the UHD 6xx of a NUC8 left out)',
     'return dv_lab && display_ver >= 9 &&', 'return dv_lab && display_ver >= 11 &&'),
    ('porta', 'port A taken before version 11 (it has no gamut metadata DIP there)',
     '(display_ver >= 11 || !port_a)', '(display_ver >= 11 || port_a || !port_a)'),
    ('lspconhdr', 'an LSPCON taken without saying that it sends HDR InfoFrames',
     'return lspcon_ready ? INTEL_DV_PCON_ROUTE_LSPCON : INTEL_DV_PCON_ROUTE_NONE;',
     'return lspcon_ready || !lspcon_ready ? INTEL_DV_PCON_ROUTE_LSPCON : INTEL_DV_PCON_ROUTE_NONE;'),
    ('lspconlast', 'an LSPCON taken as any branch device (its own route only where the DPCD declares none)',
     '\tif (lspcon)\n', '\tif (lspcon && !branch)\n'),
    ('nohidden', 'no route through a converter that does not declare itself',
     'return dv ? INTEL_DV_PCON_ROUTE_HIDDEN : INTEL_DV_PCON_ROUTE_NONE;',
     'return (void)dv, INTEL_DV_PCON_ROUTE_NONE;'),
    ('hiddennodv', 'a DisplayPort display with the EDID of its HDMI inputs taken for a converter without Dolby Vision',
     'return dv ? INTEL_DV_PCON_ROUTE_HIDDEN : INTEL_DV_PCON_ROUTE_NONE;',
     'return dv || !dv ? INTEL_DV_PCON_ROUTE_HIDDEN : INTEL_DV_PCON_ROUTE_NONE;'),
    ('branchdv', 'a converter that declares itself refused for a display without Dolby Vision',
     'return ds_hdmi ? INTEL_DV_PCON_ROUTE_BRANCH', 'return ds_hdmi && dv ? INTEL_DV_PCON_ROUTE_BRANCH'),
    ('dshdmi', 'a branch device of another type taken (VGA, DVI)',
     'return ds_hdmi ? INTEL_DV_PCON_ROUTE_BRANCH : INTEL_DV_PCON_ROUTE_NONE;',
     'return (void)ds_hdmi, INTEL_DV_PCON_ROUTE_BRANCH;'),
    # a converter that could go to FRL (linux-9916)
    ('frlver11', 'a converter said to be trained by i915 before display version 12, where nothing does it',
     'return display_ver >= 12 &&', 'return display_ver >= 9 &&'),
    ('frlauto', 'one that chooses its link by itself said to be trained by i915',
     '&& source_ctl && sink_hdmi21;', '&& ((void)source_ctl, sink_hdmi21);'),
    ('frlsink', 'one with an HDMI 2.0 display said to be trained to FRL',
     '&& source_ctl && sink_hdmi21;', '&& ((void)sink_hdmi21, source_ctl);'),
    ('frllisted', 'the lists believed for a converter that has to switch its link, which nobody has seen',
     '\tif (trains_frl)\n\t\treturn false;\n', '\t(void)trains_frl;\n'),
    ('hiddenlisted', 'a converter that does not declare itself taken as listed by the lists of a branch device',
     '\tif (route != INTEL_DV_PCON_ROUTE_BRANCH)\n\t\treturn false;\n', ''),
    ('lspconunlisted', 'an LSPCON on no list in either of its modes, the list of converters either',
     '\tif (route == INTEL_DV_PCON_ROUTE_LSPCON || route == INTEL_DV_PCON_ROUTE_LSPCON_LS)\n\t\treturn converter_listed;\n',
     ''),
    ('noroute', 'a verdict without a route',
     'if (route == INTEL_DV_PCON_ROUTE_NONE || param == 0)', 'if ((void)route, param == 0)'),
    # the level-shifter mode of an MCDP2800 (linux-9835)
    ('pconmc2800', 'the PCON route left on for an MCDP2800, which drops the Dolby vendor InfoFrame there',
     '\tif (lspcon && lspcon_ls)\n\t\treturn INTEL_DV_PCON_ROUTE_LSPCON_LS;\n', '\t(void)lspcon_ls;\n'),
    ('lsanylspcon', 'the level-shifter route for an MCDP2800 that the VBT does not name as the LSPCON of the board',
     '\tif (lspcon && lspcon_ls)\n', '\tif (lspcon_ls)\n'),
    ('ps175ls', 'the level-shifter route for another maker (a Parade PS175) whose id reads MC2800',
     'oui[0] == 0x00 && oui[1] == 0x60 && oui[2] == 0xad &&', ''),
    ('anymegachips', 'the level-shifter route for any chip of MegaChips',
     '!memcmp(device_id, "MC2800", 6)', "device_id[0] == 'M'"),
    ('noswitchback', 'the chip left in its level-shifter mode at the end of the tunnel',
     'return !next_ls;', 'return (void)next_ls, false;'),
    ('noreadback', 'the switch to the level-shifter mode not read back from its mode register',
     '\tif (!mode_ls)\n\t\treturn INTEL_DV_LSPCON_LS_MODE;\n', '\t(void)mode_ls;\n'),
    ('nohpdcheck', 'the switch taken without the display\'s HPD', '\tif (!hpd)\n\t\treturn INTEL_DV_LSPCON_LS_HPD;\n',
     '\t(void)hpd;\n'),
    ('enteredsame', 'the switch taken with the EDID of another display',
     '\tif (!edid_same)\n\t\treturn INTEL_DV_LSPCON_LS_DISPLAY;\n', '\t(void)edid_same;\n'),
    ('pconnoaux', 'the PCON mode taken back without its native AUX',
     'return mode_pcon && native_aux ?', 'return (void)native_aux, mode_pcon ?'),
    ('abovelimit', 'the tunnel let past the 340 MHz of the level-shifter mode',
     'return declared < 340000 ? declared : 340000;', 'return declared;'),
    ('nolimitunknown', 'no limit where the chip declares none', '\tif (declared <= 0)\n\t\treturn 165000;\n', ''),
    ('resumels', 'resume, IRQ_HPD and the link checks let use native AUX in the level-shifter mode',
     'return !ls;', 'return (void)ls, true;'),
    ('holdforever', 'a display gone past the hold taken as still there',
     'return held ? INTEL_DV_LSPCON_LS_OK : INTEL_DV_LSPCON_LS_GONE;', 'return (void)held, INTEL_DV_LSPCON_LS_OK;'),
    ('detectedid', 'another display in the level-shifter mode taken as the same one',
     'return edid_same ? INTEL_DV_LSPCON_LS_OK : INTEL_DV_LSPCON_LS_DISPLAY;',
     'return (void)edid_same, INTEL_DV_LSPCON_LS_OK;'),
    ('unblockchip', 'a refusal about the chip ended by a detection of the same display',
     '\tif (intel_dv_lspcon_ls_chip(fail) && !other_display)\n\t\treturn fail;\n', '\t(void)other_display;\n'),
    ('unblocknoread', 'a refusal ended by a detection that read no EDID',
     'if (fail == INTEL_DV_LSPCON_LS_OK || !display_read)', 'if ((void)display_read, fail == INTEL_DV_LSPCON_LS_OK)'),
    ('chipdisplay', 'a display gone taken for a refusal about the chip, never ended by the display coming back',
     'fail == INTEL_DV_LSPCON_LS_PCON;', 'fail == INTEL_DV_LSPCON_LS_PCON || fail == INTEL_DV_LSPCON_LS_GONE;'),
    ('takesblocked', 'the level-shifter mode taken while it is refused',
     'fail == INTEL_DV_LSPCON_LS_OK && signalling_ok;', 'fail != INTEL_DV_LSPCON_LS_COUNT && signalling_ok;'),
    ('lssignalling', 'Low-Latency or the HDMI 1.4b signal through the level-shifter mode',
     'fail == INTEL_DV_LSPCON_LS_OK && signalling_ok;', '((void)signalling_ok, fail == INTEL_DV_LSPCON_LS_OK);'),
    ('llnone', 'Low-Latency through no converter that does not declare itself',
     'return !low_latency || route == INTEL_DV_PCON_ROUTE_BRANCH ||\n\t       route == INTEL_DV_PCON_ROUTE_HIDDEN;',
     'return !low_latency || route == INTEL_DV_PCON_ROUTE_BRANCH;'),
    ('lllspcon', 'Low-Latency through the LSPCON of the board',
     'route == INTEL_DV_PCON_ROUTE_HIDDEN;\n}', 'route >= INTEL_DV_PCON_ROUTE_HIDDEN;\n}'),
    ('ll14b', 'the HDMI 1.4b signal through a converter', '\tif (hdmi14b)\n\t\treturn false;\n', '\t(void)hdmi14b;\n'),
    ('lsroute', 'the level-shifter mode taken for the PCON route of another LSPCON',
     'return route == INTEL_DV_PCON_ROUTE_LSPCON_LS && intel_dv_pcon_takes(verdict) &&',
     'return (route == INTEL_DV_PCON_ROUTE_LSPCON_LS || route == INTEL_DV_PCON_ROUTE_LSPCON) &&\n\t       intel_dv_pcon_takes(verdict) &&'),
)

# The same for drm_dvbridge_pcon.h: the route, the verdict, the list, the identity, the refusals and the SDP.
MUTANTS_COMMON = (
    ('uhbr', 'a port that can go to 128b/132b taken', 'if (!sink_hdmi || uhbr)', 'if ((void)uhbr, !sink_hdmi)'),
    ('sinkhdmi', 'a DVI sink taken', 'if (!sink_hdmi || uhbr)', 'if ((void)sink_hdmi, uhbr)'),
    ('frl', 'a converter that the driver trains to FRL taken',
     'return ds_hdmi && !frl ? DRM_DVBRIDGE_PCON_WHERE_BRANCH :',
     'return (void)frl, ds_hdmi ? DRM_DVBRIDGE_PCON_WHERE_BRANCH :'),
    ('dshdmi', 'a branch device of another type taken (VGA, DVI)',
     'return ds_hdmi && !frl ? DRM_DVBRIDGE_PCON_WHERE_BRANCH :',
     'return (void)ds_hdmi, !frl ? DRM_DVBRIDGE_PCON_WHERE_BRANCH :'),
    ('hiddennodv', 'a DisplayPort monitor with the EDID of its HDMI inputs taken for a converter',
     'return dv ? DRM_DVBRIDGE_PCON_WHERE_HIDDEN : DRM_DVBRIDGE_PCON_WHERE_NONE;',
     'return (void)dv, DRM_DVBRIDGE_PCON_WHERE_HIDDEN;'),
    ('param0', 'the parameter at 0 not obeyed',
     'if (where == DRM_DVBRIDGE_PCON_WHERE_NONE || param == 0)', 'if (where == DRM_DVBRIDGE_PCON_WHERE_NONE)'),
    ('noroute', 'a verdict without a route',
     'if (where == DRM_DVBRIDGE_PCON_WHERE_NONE || param == 0)', 'if ((void)where, param == 0)'),
    ('notforced', 'the parameter at 1 not taken as every converter verified',
     'return param > 0 ? DRM_DVBRIDGE_PCON_FORCED : DRM_DVBRIDGE_PCON_UNLISTED;',
     'return (void)param, DRM_DVBRIDGE_PCON_UNLISTED;'),
    ('nolisted', 'a converter on the list not said to be',
     '\tif (listed)\n\t\treturn DRM_DVBRIDGE_PCON_LISTED;\n', '\tif (listed && param < -1)\n\t\treturn DRM_DVBRIDGE_PCON_LISTED;\n'),
    ('listsink', 'the identity of a sink matched on the list of converters',
     'if (!id || id->where != DRM_DVBRIDGE_PCON_WHERE_BRANCH ||', 'if (!id ||'),
    ('listzero', 'a device that gives no maker matched',
     '!(id->oui[0] | id->oui[1] | id->oui[2])', 'id->oui[0] > 0xfe'),
    ('listones', 'a device whose OUI is all ones (an unfilled DPCD) matched',
     '(id->oui[0] & id->oui[1] & id->oui[2]) == 0xff)', '(id->oui[0] & id->oui[1] & id->oui[2]) == 0xfe)'),
    ('listhw', 'another hardware revision taken for the one on the list',
     'list->hw_rev == id->hw_rev &&', '(list->hw_rev >> 4) == (id->hw_rev >> 4) &&'),
    ('listsw', 'another firmware taken for the one on the list',
     'list->sw_minor_rev == id->sw_minor_rev)', '(list->sw_minor_rev >> 4) == (id->sw_minor_rev >> 4))'),
    ('liston', 'a converter taken behind graphics that it was not seen behind', '(list->on & on) && ', '(void)on, '),
    ('list11254intel', 'the firmware 112.54 of the CH7218 off the list behind Intel, where it was seen (issue 57)',
     '.sw_major_rev = 112, .sw_minor_rev = 54,\n\t\t\t.on = DRM_DVBRIDGE_PCON_ON_INTEL | DRM_DVBRIDGE_PCON_ON_AMD,\n',
     '.sw_major_rev = 112, .sw_minor_rev = 54,\n\t\t\t.on = DRM_DVBRIDGE_PCON_ON_AMD,\n'),
    ('listll', 'the firmware 112.52, seen with Low-Latency only, on the list',
     '.sw_major_rev = 112, .sw_minor_rev = 54,', '.sw_major_rev = 112, .sw_minor_rev = 52,'),
    ('idformat', 'the format byte of the identity not given', 'out[0] = DRM_DVBRIDGE_PCON_ID_FORMAT;', 'out[0] = 0;'),
    ('iddpcd', 'the DPCD revision left out of the identity', 'out[2] = id->dpcd_rev;', 'out[2] = 0;'),
    ('idflags', 'flags that are not defined given', 'out[15] = id->flags & DRM_DVBRIDGE_PCON_ID_ON_BOARD;',
     'out[15] = id->flags;'),
    ('refmst', 'an MST hub not refused', '\tif (r->mst)\n\t\treturn "the stream goes through an MST hub";\n', ''),
    ('refpackets', 'a stream encoder without the packets not refused',
     '\tif (r->no_packets)\n\t\treturn "the stream encoder of this display core has no packet for the InfoFrame SDPs of the tunnel";\n',
     ''),
    ('refconverts', 'a converter set to convert not refused',
     '\tif (r->converts)\n\t\treturn "the converter is set to convert or compress the picture (its protocol converter control registers)";\n',
     ''),
    ('refdsc', 'DSC not refused', '\tif (r->dsc)\n\t\treturn "the stream is compressed (DSC)";\n', ''),
    ('ref14b', 'the HDMI 1.4b signal not refused', 'if (r->hdmi14b)', 'if (r->hdmi14b && r->dsc)'),
    ('refhdr10plus', 'HDR10+ not refused', 'if (r->hdr10t || r->hdr10plus)', 'if (r->hdr10t)'),
    ('sdplast', 'a payload byte past the room dropped without being zero',
     'if (hdmi[4 + i])', 'if (hdmi[4 + i] && i > 255)'),
    ('sdpshort', 'an InfoFrame shorter than its length taken', ' || len - 4 < hdmi[2])', ')'),
    ('sdptype', 'HB1 not the InfoFrame type', 'header[1] = hdmi[0];', 'header[1] = hdmi[0] & 0x7f;'),
    ('sdphb2', 'another HB2 than the HDR metadata SDP has', 'header[2] = 0x1d;', 'header[2] = 0x1b;'),
    ('sdpchecksum', 'the checksum carried in the payload', 'memcpy(&data[2], &hdmi[4], n);',
     'memcpy(&data[2], &hdmi[3], n);'),
    # the capabilities of the DPCD in the identity (linux-9887)
    ('idv1', 'the first format, which carries no capabilities', '#define DRM_DVBRIDGE_PCON_ID_FORMAT 2',
     '#define DRM_DVBRIDGE_PCON_ID_FORMAT 1'),
    ('idnocaps', 'the receiver capabilities not given', 'memcpy(&out[16], id->caps, DRM_DVBRIDGE_PCON_CAPS_SIZE);',
     'memset(&out[16], 0, DRM_DVBRIDGE_PCON_CAPS_SIZE);'),
    ('idnoports', 'the downstream ports not given',
     'memcpy(&out[16 + DRM_DVBRIDGE_PCON_CAPS_SIZE], id->ports, DRM_DVBRIDGE_PCON_PORTS_SIZE);',
     'memset(&out[16 + DRM_DVBRIDGE_PCON_CAPS_SIZE], 0, DRM_DVBRIDGE_PCON_PORTS_SIZE);'),
    ('idcapsnotkept', 'the receiver capabilities not taken', 'memcpy(id->caps, caps, DRM_DVBRIDGE_PCON_CAPS_SIZE);',
     'memset(id->caps, 0, DRM_DVBRIDGE_PCON_CAPS_SIZE);'),
    ('idportsstale', 'the ports past those declared left as they were',
     'memset(id->ports, 0, DRM_DVBRIDGE_PCON_PORTS_SIZE);', '(void)0;'),
    ('idnotbranch', 'the ports of a port that is no branch device taken', 'if (!branch || caps[0x000] < 0x11)',
     'if ((void)branch, caps[0x000] < 0x11)'),
    ('iddpcd10', 'the ports of a branch device of DPCD 1.0 taken', 'caps[0x000] < 0x11)', 'caps[0x000] < 0x10)'),
    ('iddpcd11', 'the ports of a branch device of DPCD 1.1 left out', 'caps[0x000] < 0x11)', 'caps[0x000] < 0x12)'),
    ('idnotdetailed', 'one byte a port with detailed capabilities too', 'len *= 4;', 'len *= 1;'),
    ('iddetailedbit', 'the detailed capabilities read from another bit', 'detailed = caps[0x005] & 0x10;',
     'detailed = caps[0x005] & 0x08;'),
    ('idcount', 'the port count with the other bits of its byte', 'unsigned int len = caps[0x007] & 0x0f;',
     'unsigned int len = caps[0x007] & 0xff;'),
    ('idall', 'all 16 bytes of the ports taken, whatever is declared', 'memcpy(id->ports, ports, len);',
     'memcpy(id->ports, ports, len ? DRM_DVBRIDGE_PCON_PORTS_SIZE : 0);'),
    ('idclamp', 'the ports of four ports with detailed capabilities cut short',
     'len = DRM_DVBRIDGE_PCON_PORTS_SIZE;', 'len = 12;'),
)


def header(out, wanted=HEADER):
    tree = os.environ['RG_TREE']
    files = parts = 0
    names = []
    with tempfile.TemporaryDirectory() as src:
        for d in DIRS:
            for p in sorted(glob.glob(os.path.join(tree, d, '*.patch'))):
                files += 1
                text = open(p, 'rb').read().decode('utf-8', 'surrogateescape')
                found = [x for x in re.split(r'^(?=diff --git )', text, flags=re.M)[1:]
                         if x.split('\n', 1)[0].split(' b/', 1)[-1] == wanted]
                for x in found:
                    r = subprocess.run(['patch', '-d', src, '-p1', '-F0', '-s', '--no-backup-if-mismatch'],
                                       input=x.encode('utf-8', 'surrogateescape'), stdout=subprocess.PIPE,
                                       stderr=subprocess.STDOUT)
                    if r.returncode != 0:
                        sys.exit('PATCH FAILED %s: %s' % (os.path.basename(p), r.stdout.decode(errors='replace')[:300]))
                    parts += 1
                    names.append(os.path.basename(p).split('-')[1])
        made = os.path.join(src, wanted)
        if not os.path.exists(made):
            sys.exit('no patch of the recipe makes %s (%d patches read)' % (wanted, files))
        open(out, 'wb').write(open(made, 'rb').read())
    print('header: %d parts of %d patches (linux-%s), with -F0' % (parts, files, ', '.join(names)))


def mutants(path, outdir, table=MUTANTS):
    text = open(path, encoding='utf-8').read()
    bad = 0
    for name, why, old, new in table:
        n = text.count(old)
        if n != 1:
            print('MUTANT %s: the text to replace is there %d times, not once' % (name, n))
            bad += 1
            continue
        open(os.path.join(outdir, name + '.h'), 'w', encoding='utf-8').write(text.replace(old, new))
        print('mutant %s: %s' % (name, why))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'header':
        header(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'mutants':
        mutants(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 3 and sys.argv[1] == 'header-common':
        header(sys.argv[2], HEADER_COMMON)
    elif len(sys.argv) == 4 and sys.argv[1] == 'mutants-common':
        mutants(sys.argv[2], sys.argv[3], MUTANTS_COMMON)
    else:
        sys.exit(__doc__)
