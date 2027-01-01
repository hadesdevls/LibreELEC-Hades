#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Dolby Vision through an active DisplayPort to HDMI converter on NVIDIA (nvidia-open-kernel-modules-9098 to 9100); see run-nvkms.sh.

dp_converter.py check <tree> [<mutant>]  three programs with the code of the tree: dp_converter_test.c (NVKMS: the packets,
                                         the validation, the route), dp_converter_dpcd_test.cpp (what it reads of the DPCD)
                                         and dp_converter_drm_test.c (nvidia-drm: the verdict and the identity, by the header
                                         of i915 and amdgpu, DRM_PCON_H); then the RULES on where each one is called.
                                         <mutant>: one of MUTANTS made first (status 2 where its text is not there exactly once)
dp_converter.py mutants <tree>           their names, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import vendor_end as V  # noqa: E402  (its makefile flags, its timing code and its cuts)

M = 'src/nvidia-modeset/'
HADES, HDMI, DPY = V.HADES, V.HDMI, V.DPY
FLIP, ATTR, POOL = M + 'src/nvkms-hw-flip.c', M + 'src/nvkms-attributes.c', M + 'src/nvkms-modepool.c'
MODESET, DEVICE = M + 'src/nvkms-modeset.c', M + 'src/dp/nvdp-device.cpp'
SINK, KAPI, KAPI_H = M + 'src/dp/nvdp-connector-event-sink.cpp', M + 'kapi/src/nvkms-kapi.c', M + 'kapi/interface/nvkms-kapi.h'
O = 'kernel-open/nvidia-drm/nvidia-drm-'
CONN, ENC, DRV, OSI = O + 'connector.c', O + 'encoder.c', O + 'drv.c', O + 'os-interface.c'
OPEN_KAPI_H = 'kernel-open/common/inc/nvkms-kapi.h'
FILES = (HADES, HDMI, DPY, FLIP, ATTR, POOL, MODESET, DEVICE, SINK, KAPI, KAPI_H, CONN, ENC, DRV, OSI, OPEN_KAPI_H)

# (the file, what it is, what it becomes)
MUTANTS = {
    # ---- the packets
    'avi-late': (DPY, 'ok = HadesDpTunnelWrite(pDispEvo, head, TRUE, avi, aviSize) &&\n             HadesDpTunnelWrite(',
                 'ok = (aviSize != 0) &&\n             HadesDpTunnelWrite('),
    'half-of-it': (DPY, '    if (!ok || (now == NV_HADES_DP_TUNNEL_OFF)) {', '    if (now == NV_HADES_DP_TUNNEL_OFF) {'),
    'no-end': (HADES, 'return ((size == 0) && (end == NV_HADES_VENDOR_END_DOLBY)) ?\n        NV_HADES_DP_TUNNEL_END',
               'return ((size == 0) && (end == NV_HADES_VENDOR_END_DOLBY)) ?\n        NV_HADES_DP_TUNNEL_OFF'),
    'avi-stays': (DPY, '        if (before == NV_HADES_DP_TUNNEL_ON) {\n', '        if (0) {\n'),
    'every-flip': (DPY, '((now == NV_HADES_DP_TUNNEL_OFF) || !again)', '(now == NV_HADES_DP_TUNNEL_OFF)'),
    'end-after-another': (DPY, '    if ((now == NV_HADES_DP_TUNNEL_OFF) && (pVsif->payloadSize != 0)) {\n', '    if (0) {\n'),
    'slot-of-hdr10plus': (DPY, 'return avi ? NVHDMIPKT_TYPE_SHARED_GENERIC3 :', 'return avi ? NVHDMIPKT_TYPE_SHARED_GENERIC2 :'),
    'slot-of-vsc': (DPY, 'return avi ? NVHDMIPKT_TYPE_SHARED_GENERIC5 :', 'return avi ? NVHDMIPKT_TYPE_SHARED_GENERIC2 :'),
    'over-hdmi': (DPY, '    if (*pState != NV_HADES_DP_TUNNEL_OFF) {\n', '    if (0) {\n'),
    'type': (HDMI, '(NvU8)(0x80 | videoInfoFrame.type)', '(NvU8)videoInfoFrame.type'),
    'header': (HADES, '    packet[2] = NV_HADES_HDR10PLUS_DP_SDP_HB2;\n    packet[3]', '    packet[2] = 0x1B;\n    packet[3]'),
    'version-4': (HDMI, '    length = nvHadesAviForConverter(pPayload, videoInfoFrame.length, &version);', '    length = videoInfoFrame.length;'),
    'eighth-bit': (HADES, '*pVersion = ((payload[3] & 0x80) != 0) ? 3 : 2;', '*pVersion = 2;'),
    'too-long': (HADES, '    if (length > NV_HADES_HDR10PLUS_PAYLOAD_SIZE) {', '    if (length > NV_HADES_HDR10PLUS_DP_SLOT_SIZE) {'),
    'logs-as-hdmi': (HDMI, '        if (!converter) {\n            HadesKeep', '        if (converter) {\n            HadesKeep'),
    # ---- the validation
    'no-low-latency': (HADES, '           ((payload[3] & 0x02) == 0x02);', '           ((payload[3] & 0x03) == 0x02);'),
    'any-dolby': (HADES, '           ((payload[3] & 0x02) == 0x02);', '           ((payload[3] & 0x07) <= 0x03);'),
    'any-depth': (FLIP, '            (pDpyColor->bpc == NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_8) &&\n            (pDpyColor->range', '            (pDpyColor->range'),
    'any-range': (FLIP, '            (pDpyColor->range == NV_KMS_DPY_ATTRIBUTE_COLOR_RANGE_FULL) &&\n            (pTimings->yuv420Mode', '            (pTimings->yuv420Mode'),
    'any-420': (FLIP, ' &&\n            (pTimings->yuv420Mode == NV_YUV420_MODE_NONE),', ','),
    'dsc': (HADES, '    if (dsc) {\n', '    if (dsc && stereo) {\n'),
    'vrr': (HADES, '    if (vrr) {\n        return NV_HADES_DP_TUNNEL_VRR;', '    if (vrr && stereo) {\n        return NV_HADES_DP_TUNNEL_VRR;'),
    'stereo': (HADES, '    if (stereo) {\n        return NV_HADES_DP_TUNNEL_STEREO;', '    if (stereo && hdr) {\n        return NV_HADES_DP_TUNNEL_STEREO;'),
    'with-hdr': (HADES, '    if (hdr) {\n        return NV_HADES_DP_TUNNEL_HDR;', '    if (hdr && vrr) {\n        return NV_HADES_DP_TUNNEL_HDR;'),
    'hdr-later': (FLIP, '    if (!pFlipState->dirty.hdmiVsifMetadata && !hdr) {', '    if (!pFlipState->dirty.hdmiVsifMetadata) {'),
    'every-refusal': (FLIP, '(refusal != NV_HADES_DP_TUNNEL_ALLOWED) && (*pLogged != (NvU8)refusal)', 'refusal != NV_HADES_DP_TUNNEL_ALLOWED'),
    'converts': (HADES, '((pConverter->control[2] & (0x01 | 0x02 | 0x70)) != 0)', '((pConverter->control[2] & (0x02 | 0x70)) != 0)'),
    'unread': (HADES, 'return ((pConverter->flags & NV_HADES_DP_CONVERTER_CONTROL_READ) == 0) ||\n           ((', 'return (('),
    # ---- the way to the display
    'uhbr': (HADES, ' || !hdmiSink ||\n        ((pConverter->caps[6] & 0x02) != 0)', ' || !hdmiSink'),
    'any-branch': (HADES, '                ((pConverter->ports[0] & 0x07) == 3)) ?', '                ((pConverter->ports[0] & 0x07) != 0)) ?'),
    'any-display': (HADES, 'return dolbySink ? NV_HADES_DP_CONVERTER_HIDDEN : NV_HADES_DP_CONVERTER_NONE;',
                    'return (void)dolbySink, NV_HADES_DP_CONVERTER_HIDDEN;'),
    'mst': (HADES, re.compile(r'(const NvU8 needed = NV_HADES_DP_CONVERTER_READ) \| NV_HADES_DP_CONVERTER_SST \|'), r'\1 |'),
    'turing': (HADES, '    return (dpConnector || usbcConnector) && dpLib &&\n           (genericSharedInfoFrames || sharedGenericSlots);',
               '    return (dpConnector || usbcConnector) && dpLib;'),
    'words': (HADES, 'bytes[(word * 8) + i] = (NvU8)(value >> (8 * i));', 'bytes[(word * 8) + i] = (NvU8)(value >> (56 - 8 * i));'),
    # ---- the DPCD
    'short-read': (DEVICE, 'DisplayPort::AuxBus::success) && (done == size);', 'DisplayPort::AuxBus::success);'),
    'extended-always': (DEVICE, '    if (((read.caps[0x00E] & 0x80) != 0) &&\n        Hades', '    if (Hades'),
    'extended-older': (DEVICE, '&&\n        (extended[0] >= read.caps[0])) {', ') {'),
    'sink-as-branch': (DEVICE, 'branch ? 0x500 : 0x400', '0x500'),
    'half-read': (DEVICE, '    if (branch && !HadesReadDpcd(device, 0x080, read.ports, sizeof(read.ports))) {\n        return;\n    }\n',
                  '    if (branch) {\n        HadesReadDpcd(device, 0x080, read.ports, sizeof(read.ports));\n    }\n'),
    'control-before-13': (DEVICE, 'branch && (read.caps[0x000] >= 0x13) &&', 'branch &&'),
    'control-as-read': (DEVICE, '        HadesReadDpcd(device, 0x3050, read.control, sizeof(read.control))) {\n',
                        '        (HadesReadDpcd(device, 0x3050, read.control, sizeof(read.control)) || true)) {\n'),
    'mst-read': (DEVICE, '!packets || nvDpyEvoIsDPMST(pDpyEvo) ||', '!packets ||'),
    # ---- nvidia-drm
    'drm-unread': (CONN, '        *converts = *unread ||\n                    (dpcd', '        *converts = (dpcd'),
    'drm-dsc': (CONN, '                                         DP_PCON_ENABLE_DSC_ENCODER |\n', ''),
    'drm-type': (CONN, '(dpcd->ports[0] & DP_DS_PORT_TYPE_MASK) == DP_DS_PORT_TYPE_HDMI', '(dpcd->ports[0] & DP_DS_PORT_TYPE_MASK) != 0'),
    'drm-packets': (CONN, '    if (!dpcd->read || !dpcd->packets) {', '    if (!dpcd->read) {'),
    'drm-standard-only': (CONN, 'standard || low_latency,', 'standard,'),
    'drm-signal': (CONN, '    if (!(nv_state->hdmi_dv_low_latency ? nv_connector->dv_converter.low_latency :', '    if (0 && !(nv_state->hdmi_dv_low_latency ? nv_connector->dv_converter.low_latency :'),
    'drm-list': (CONN, 'DRM_DVBRIDGE_PCON_ON_NVIDIA', 'DRM_DVBRIDGE_PCON_ON_AMD'),
    'drm-no-property': (CONN, '    /* Hades: Dolby Vision Low-Latency */\n    if (nv_dev->nv_connector_hdmi_dv_low_latency_property) {', '    if (0) {'),
    'drm-blob-every-time': (CONN, 'memcmp(nv_connector->dv_converter.id_blob->data, bytes, sizeof(bytes)) != 0', '1'),
    'drm-blob-stays': (CONN, '        if (nv_connector->dv_converter.id_blob != NULL) {\n', '        if (0) {\n'),
    'drm-log-every-time': (CONN, '    if (verdict == nv_connector->dv_converter.logged &&\n', '    if (0 && verdict == nv_connector->dv_converter.logged &&\n'),
    'drm-tmds': (CONN, '    if (display && nv_drm_connector_drives_dp(nv_connector) &&\n', '    if (display && nv_connector->nv_detected_encoder != NULL &&\n'),
    'drm-why-converts': (CONN, '        .converts = nv_connector->dv_converter.converts,\n', ''),
    'drm-why-hdr': (CONN, '        .hdr10t = nv_state->base.hdr_output_metadata != NULL,\n', ''),
    'drm-why-none': (CONN, '    if (nv_connector->dv_converter.verdict == DRM_DVBRIDGE_PCON_NONE) {\n', '    if (0) {\n'),
    'drm-why-infoframes': (CONN, '    if (!nv_connector->base.display_info.has_hdmi_infoframe) {\n', '    if (0) {\n'),
    # ---- where they are called
    'not-at-the-detect': (DPY, '    nvHadesDPReadConverter(pDpyEvo,\n', '    if (0) nvHadesDPReadConverter(pDpyEvo,\n'),
    'another-display': (DPY, '    nvkms_memset(&pDpyEvo->hadesDpConverter, 0,\n                 sizeof(pDpyEvo->hadesDpConverter));\n\n    pDispEvo->connected',
                        '\n    pDispEvo->connected'),
    'mode-unnamed': (POOL, '        } else if (nvHadesDpyConverterRoute(pDpyEvo) !=\n                   NV_HADES_DP_CONVERTER_NONE) {', '        } else if (0) {'),
    'mode-unnamed-48': (POOL, ' ||\n            (nvHadesDpyConverterRoute(pDpyEvo) != NV_HADES_DP_CONVERTER_NONE)) {', ') {'),
    'vrr-in-it': (MODESET, '        nvHadesIsDolbySignalVsif(\n', '        0 && nvHadesIsDolbySignalVsif(\n'),
    'not-validated': (FLIP, '            return HadesDpTunnelAllowed(pDevEvo, head, pTimings, pFlipState,\n                                        pConnectorEvo, pDpyColor, pDscInfo);\n',
                      '            return TRUE;\n'),
    'on-by-itself': (OSI, 'int nv_drm_dvbridge_pcon_module_param = -1;', 'int nv_drm_dvbridge_pcon_module_param = 1;'),
    'drm-not-asked': (CONN, '        (req_config->flags.hdmiVsifMetadataChanged ||\n         drm_atomic_crtc_needs_modeset(crtc_state))) {\n        const char *why = nv_drm_connector_dv_converter_why',
                      '        0) {\n        const char *why = nv_drm_connector_dv_converter_why'),
    'drm-every-flip': (CONN, '        (req_config->flags.hdmiVsifMetadataChanged ||\n         drm_atomic_crtc_needs_modeset(crtc_state))) {\n        const char *why = nv_drm_connector_dv_converter_why',
                       '        1) {\n        const char *why = nv_drm_connector_dv_converter_why'),
    'drm-old-edid': (CONN, '    nv_drm_connector_update_dv_converter(nv_connector, true);\n', ''),
    'drm-gone': (CONN, '        nv_drm_connector_update_dv_converter(nv_connector, false);\n', ''),
}


def rules(t):
    f = {k: re.sub(r'\s+', ' ', re.sub(r'/\*.*?\*/', ' ', v, flags=re.S)) for k, v in t.items()}
    connect = f[DPY][f[DPY].find('static NvBool DpyConnectEvo('):]
    connect = connect[:connect.find('static ', 10)]
    gone = f[DPY][f[DPY].find('static void DpyDisconnectEvo('):]
    gone = gone[:gone.find('static NvBool DpyConnectEvo(')]
    meta = f[POOL][f[POOL].find('static NvBool ConstructModeTimingsMetaData('):]
    vsif = f[FLIP][f[FLIP].find('static NvBool ValidateHdmiVsif('):f[FLIP].find('NvBool nvValidateFlipEvoHwState(')]
    vrr = f[MODESET][f[MODESET].find('static NvBool AdjustHwModeTimingsForVrr('):]
    modes = f[CONN][f[CONN].find('static int nv_drm_connector_get_modes('):]
    detect = f[CONN][f[CONN].find('__nv_drm_connector_detect_internal('):f[CONN].find('static int nv_drm_connector_get_modes(')]
    atomic = f[CONN][f[CONN].find('static int __nv_drm_connector_atomic_check('):]
    struct = re.compile(r'struct NvKmsKapiHadesDpConverter \{.*?\n\};\n', re.S)
    pointer = re.compile(r'NvBool \(\*getDisplayDpConverter\)\s*\([^;]*;')
    return [
        ('the DPCD is read at the detect of a display, for the connectors with the slots, after what the detect asks of the DisplayPort library',
         0 < connect.find('nvDPGetDpyGUID(pDpyEvo);') < connect.find(' nvHadesDPReadConverter(pDpyEvo, nvHadesConnectorDpTunnelPackets(pDpyEvo->pConnectorEvo));') and
         'if (0) nvHades' not in connect),
        ('and forgotten when the display goes', 'nvkms_memset(&pDpyEvo->hadesDpConverter, 0, sizeof(pDpyEvo->hadesDpConverter));' in gone and
         'nvkms_memset(&pDpyEvo->hadesDpConverter, 0,' in f[SINK]),
        ('a mode names its CTA format for a converter too, as for an HDMI display',
         'if (nvDpyIsHdmiEvo(pDpyEvo)) {' in meta[:meta.find('else if (nvHadesDpyConverterRoute(pDpyEvo) != NV_HADES_DP_CONVERTER_NONE) { NvTiming_ConstructVideoInfoframeCtrl(&timing, &infoFrameCtrl);')]
         if 'else if (nvHadesDpyConverterRoute(pDpyEvo) != NV_HADES_DP_CONVERTER_NONE) { NvTiming_ConstructVideoInfoframeCtrl(&timing, &infoFrameCtrl);' in meta else False),
        ('and a 48 Hz mode made here', 'if (nvDpyIsHdmiEvo(pDpyEvo) || (nvHadesDpyConverterRoute(pDpyEvo) != NV_HADES_DP_CONVERTER_NONE)) {' in meta),
        ('Dolby Vision on a DisplayPort output goes by its own validation, before that of the HDMI connectors',
         0 < vsif.find('nvConnectorUsesDPLib(pConnectorEvo) && nvHadesIsDolbyVisionVsif(') <
         vsif.find('return HadesDpTunnelAllowed(pDevEvo, head, pTimings, pFlipState, pConnectorEvo, pDpyColor, pDscInfo);') <
         vsif.find('!HdmiVsifConnector(pConnectorEvo)')),
        ('its mode set has no VRR', 0 < vrr.find('nvConnectorUsesDPLib(pDpyEvo->pConnectorEvo) && pRequestHead->flip.hdmiVsifMetadata.specified && nvHadesIsDolbySignalVsif(') <
         vrr.find('nvGetAllowedDpyVrrType(')),
        ('nvidia-drm looks at the converter with the EDID that it has just taken',
         0 < modes.find('nv_drm_connector_update_edid(connector, nv_connector);') < modes.find('nv_drm_connector_update_dv_converter(nv_connector, true);')),
        ('and forgets it when the display goes or is on the TMDS output',
         'if (status != connector_status_connected || !nv_drm_connector_drives_dp(nv_connector)) { nv_drm_connector_update_dv_converter(nv_connector, false); }' in detect),
        ('a commit with Dolby Vision on a DisplayPort output is asked for where it starts or its mode is set, not in every flip',
         'if (nv_drm_connector_state_has_dolby_vision(nv_new_connector_state) && nv_drm_connector_drives_dp(nv_connector) && '
         '(req_config->flags.hdmiVsifMetadataChanged || drm_atomic_crtc_needs_modeset(crtc_state))) { const char *why = nv_drm_connector_dv_converter_why(' in atomic),
        ('and the answer comes before anything is given to NVKMS', 'return -EINVAL;' in atomic[atomic.find('nv_drm_connector_dv_converter_why('):atomic.find('nv_drm_connector_dv_converter_why(') + 700]),
        ('no converter is taken as verified by itself', re.search(r'int nv_drm_dvbridge_pcon_module_param = -1;', f[OSI]) is not None),
        ('the properties are read-only and only where the parameter leaves them', re.search(
            r'if \(nv_drm_dvbridge_pcon_module_param != 0\) \{.*?DRM_MODE_PROP_IMMUTABLE, "DVBRIDGE_DV_CONVERTER".*?DRM_MODE_PROP_BLOB \| DRM_MODE_PROP_IMMUTABLE, "DVBRIDGE_DV_CONVERTER_ID"', f[DRV]) is not None),
        ('they are attached to the outputs with the slots, before the device is registered',
         'getDisplayDpConverter(nv_dev->pDevice, hDisplay, &converter) && converter.packets' in f[ENC]),
        ('and with them what Dolby Vision needs, Low-Latency too, once for the connector',
         re.search(r'static void nv_drm_connector_add_hdmi_vsif\([^)]*\) \{[^}]*if \(nv_connector->hdmi_vsif\) \{ return; \}.*?'
                   r'if \(nv_dev->nv_connector_hdmi_dv_low_latency_property\) \{ drm_object_attach_property\([^;]*'
                   r'nv_connector_hdmi_dv_low_latency_property, 0\); \} nv_connector->hdmi_vsif = true; \}', f[CONN]) is not None and
         f[CONN].count('nv_dev->nv_connector_hdmi_dv_low_latency_property, 0);') == 2 and
         'nv_drm_connector_add_hdmi_vsif(nv_connector);' in f[CONN][f[CONN].find('void nv_drm_connector_add_dv_converter('):]),
        ('KAPI has them in its table, and its two headers are the same there', 'funcsTable->getDisplayDpConverter = GetDisplayDpConverter;' in f[KAPI] and
         len(struct.findall(t[KAPI_H])) == 1 and struct.findall(t[KAPI_H]) == struct.findall(t[OPEN_KAPI_H]) and
         len(pointer.findall(t[KAPI_H])) == 1 and pointer.findall(t[KAPI_H]) == pointer.findall(t[OPEN_KAPI_H])),
    ]


def go(name, cmd, tmp):
    """(checks, failed) of a program; not built: status 1 of its own"""
    exe = os.path.join(tmp, name)
    r = subprocess.run(cmd + ['-o', exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        print('FAILED not built: %s: %s' % (name, r.stdout.decode(errors='replace')[:2500]))
        sys.exit(1)
    r = subprocess.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    out = r.stdout.decode(errors='replace')
    m = re.search(r'^(\d+) checks, (\d+) failed$', out, re.M)
    if not m or r.returncode not in (0, 1) or (r.returncode != 0) != (m.group(2) != '0'):
        print('FAILED no verdict: %s: exit %d %s' % (name, r.returncode, out[-900:]))
        sys.exit(1)
    for line in out.splitlines():
        if line.startswith('FAIL: '):
            print('FAILED ' + line[6:])
    return int(m.group(1)), int(m.group(2))


def write(tmp, name, text):
    with open(os.path.join(tmp, name), 'w', encoding='utf-8', newline='\n') as h:
        h.write(text)


def programs(t, tree, tmp):
    inc = ['-I' + tmp] + ['-I' + os.path.join(tree, i) for i in V.INCLUDES]
    # (nvkms-types.h takes the nvkms-hades.h that is next to it: the one of this test comes first)
    ops = ['-include', os.path.join(tree, V.C + 'sdk/nvidia/inc/cpuopsys.h'), '-include', 'stddef.h', '-include', os.path.join(tmp, 'nvkms-hades.h')]
    san = ['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=undefined']
    quiet = ['-Wno-unused-parameter', '-Wno-unused-function', '-Wno-sign-compare', '-Wno-missing-field-initializers',
             '-Wno-unused-but-set-variable', '-Wno-implicit-fallthrough']
    with open(os.environ['DRM_PCON_H'], encoding='utf-8') as h:
        pcon = h.read()
    write(tmp, 'nvkms-hades.h', t[HADES])
    write(tmp, 'nvkms-hdmi.c', t[HDMI])
    # (its two includes are those of the kernel: the types and memcpy() are there already)
    write(tmp, 'drm_dvbridge_pcon.h', re.sub(r'#include <linux/[a-z]+\.h>\n', '', pcon))
    write(tmp, 'dp_converter.inc', '\n'.join(
        [V.func(t[DPY], n) for n in ('HadesDpTunnelSlot', 'HadesDpTunnelWrite', 'HadesDpTunnelOff', 'HadesUpdateDpTunnel', 'HadesDpTunnelOver')] +
        [V.func(t[FLIP], n) for n in ('HadesFlipHdr', 'HadesDpTunnelAllowed')] + [V.func(t[ATTR], 'GetHadesDpConverter')]))
    write(tmp, 'dp_converter_dpcd.inc', V.func(t[DEVICE], 'HadesReadDpcd') + '\n' + V.func(t[DEVICE], 'nvHadesDPReadConverter'))
    kapi = re.search(r'struct NvKmsKapiHadesDpConverter \{.*?\n\};\n', t[KAPI_H], re.S).group(0)
    write(tmp, 'dp_converter_drm.inc', '\n'.join([kapi] + [V.func(t[CONN], n) for n in (
        'nv_drm_connector_drives_dp', 'nv_drm_dv_converter_read', 'nv_drm_connector_update_dv_converter', 'nv_drm_connector_dv_converter_why')]))
    sums = [
        go('nvkms', ['gcc', '-std=gnu11'] + san + ['-Wall', '-Wextra', '-Werror'] + quiet + [
            '-ffunction-sections', '-fdata-sections', '-fno-strict-aliasing', '-Wl,--gc-sections'] + ops + ['-D' + d for d in V.DEFINES] +
           inc + [os.path.join(HERE, 'dp_converter_test.c')] + V.timing(tree), tmp),
        go('dpcd', ['g++', '-std=gnu++11', '-fno-operator-names', '-fpermissive'] + san + ['-Wall', '-Wextra', '-Werror'] + quiet + [
            '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections'] + ops + ['-D' + d for d in V.DEFINES if d != '_LANGUAGE_C'] +
           inc + [os.path.join(HERE, 'dp_converter_dpcd_test.cpp')], tmp),
        go('drm', ['gcc', '-std=gnu11'] + san + ['-Wall', '-Wextra', '-Werror'] + quiet + ['-I' + tmp, os.path.join(HERE, 'dp_converter_drm_test.c')], tmp),
    ]
    return sum(s[0] for s in sums), sum(s[1] for s in sums)


def main():
    tree = sys.argv[2]
    if sys.argv[1] == 'mutants':
        print('\n'.join(MUTANTS))
        return 0
    texts = {f: open(os.path.join(tree, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}
    if len(sys.argv) > 3:
        name, old, new = MUTANTS[sys.argv[3]]
        found = len(old.findall(texts[name])) if hasattr(old, 'findall') else texts[name].count(old)
        if found != 1:
            print('mutant %s: its text is there %d times' % (sys.argv[3], found))
            return 2
        texts[name] = old.sub(new, texts[name]) if hasattr(old, 'sub') else texts[name].replace(old, new)
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        checks, failed = programs(texts, tree, tmp)
    for what, ok in rules(texts):
        checks += 1
        if not ok:
            failed += 1
            print('FAILED ' + what)
    print('dp converter of nvidia-open-kernel-modules: %d checks, %d failed' % (checks, failed))
    return 1 if failed else 0


sys.exit(main())
