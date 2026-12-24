#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""output_check_mutants.py --list | --count <name> | <output-check-analysis.c> <name>: the mutants of the input path of AMD's DCE in the
check of the output (packages/sysutils/hades-diag/src/output-check-analysis.c): which path is chosen, the report that
holds it for the next start, the key of a kernel, card, parameters and display and how often the start tries for it, what
the kernel log says of it, and whether a display takes Dolby Vision. Each is one exact edit (its text once in the file, or the edit is not applied, status 1) that must make
output-check-test fail on its checks of DCE (run-hades-diag.sh, stage outputcheck); COUNT is the number of failed checks
of each, measured when they were written. --list: the names, in order."""
import sys

M = {
    'choose-not-exact': ('''		if (t[i].tried && t[i].set && t[i].verdict == OC_EXACT)
			return (int)i;
	return -1;''', '''		if (t[i].tried && t[i].set && t[i].verdict != OC_NOT_JUDGED)
			return (int)i;
	return -1;'''),
    'choose-unset': ('''		if (t[i].tried && t[i].set && t[i].verdict == OC_EXACT)
			return (int)i;
	return -1;''', '''		if (t[i].tried && t[i].verdict == OC_EXACT)
			return (int)i;
	return -1;'''),
    'choose-last': ('''	for (i = 0; i < n; i++)
		if (t[i].tried && t[i].set && t[i].verdict == OC_EXACT)
			return (int)i;
	return -1;''', '''	for (i = n; i-- > 0;)
		if (t[i].tried && t[i].set && t[i].verdict == OC_EXACT)
			return (int)i;
	return -1;'''),
    'head-first-tried': ('''		if (t[i].set && t[i].verdict == OC_NOT_EXACT)
			return (int)i;
''', ''),
    'report-any-result': ('''	if (!strcmp(result, "exact")) {''', '''	if (strcmp(result, "unavailable")) {'''),
    'report-no-system': ('''!dce_report_line(report, "system: ", rsystem, sizeof(rsystem)) || strcmp(rsystem, system) ||''',
                         '''!dce_report_line(report, "system: ", rsystem, sizeof(rsystem)) ||'''),
    'report-no-card': ('''	if (!card_now)
		return OC_DCE_HELD_NONE;''', ''),
    'report-no-params': ('''	if (strcmp(rest, now))
		return OC_DCE_HELD_NONE;''', ''),
    'report-any-input': ('''			if (!strcmp(value, oc_dce_input_name(i)) && strlen(value) < size) {''',
                         '''			if (value[0] && strlen(value) < size) {'''),
    'params-keep-input': ('''		if (n > strlen(OC_DCE_INPUT_PARAM) && !strncmp(p, OC_DCE_INPUT_PARAM "=", strlen(OC_DCE_INPUT_PARAM) + 1)) {''',
                          '''		if (0) {'''),
    'report-unjudged-holds': ('''		return OC_DCE_HELD_UNJUDGED;''', '''		return OC_DCE_HELD_MEASURED;'''),
    'auto-no-marker': (''' && oc_dce_tried(marker, key) < OC_DCE_TRIES;''', ''';'''),
    'auto-once': (''' && oc_dce_tried(marker, key) < OC_DCE_TRIES;''', ''' && !oc_dce_tried(marker, key);'''),
    'auto-no-held': ('''	return (held == OC_DCE_HELD_NONE || held == OC_DCE_HELD_UNJUDGED) && ''', '''	return '''),
    'auto-unjudged-once': ('''	return (held == OC_DCE_HELD_NONE || held == OC_DCE_HELD_UNJUDGED) && ''',
                           '''	return held == OC_DCE_HELD_NONE && '''),
    'tried-any-key': ('''	if (!marker || strncmp(marker, key, len))''', '''	if (!marker || strlen(marker) <= len)'''),
    'tried-bad-count': (''' && end == '\\n' && n ? n : OC_DCE_TRIES;''', ''' && end == '\\n' && n ? n : 0;'''),
    'key-no-display': ('''\\nparameters:%s\\ndisplay: %s\\n", system, card, rest, display);''',
                       '''\\nparameters:%s\\n", system, card, rest); (void)display;'''),
    'edid-any-vendor': ('''ext[at + 2] == 0x46 && ext[at + 3] == 0xd0 &&
			    ext[at + 4] == 0x00)''', '''true)'''),
    'edid-any-extended': (''' && ext[at + 1] == 0x01 &&''', ''' &&'''),
    'edid-any-tag': ('''ext[at] >> 5 == 7 && ''', ''''''),
    'edid-any-extension': ('''		if (ext[0] != 0x02 || end > 127)''', '''		if (end > 127)'''),
    'edid-first-extension': ('''	for (block = 128; block + 128 <= size; block += 128) {''', '''	for (block = 128; block + 128 <= size && block < 256; block += 128) {'''),
    'edid-past-its-end': ('''			if (at + 1 + len > end)
				break;
''', ''),
    'key-keeps-input': ('''	snprintf(key, size, "system: %s\\ncard: %s\\nparameters:%s\\ndisplay: %s\\n", system, card, rest, display);''',
                        '''	snprintf(key, size, "system: %s\\ncard: %s\\nparameters:%s\\ndisplay: %s\\n", system, card, rest[0] ? params : rest, display);'''),
    'log-crtc-prefix': ('''	snprintf(crtc, sizeof(crtc), "[CRTC:%u:", crtc_id);''', '''	snprintf(crtc, sizeof(crtc), "[CRTC:%u", crtc_id);'''),
    'log-no-refusal': ('''			log->not_as_needed = true;''', '''			;'''),
    'log-first-counts': ('''	log->input_seen = true;
	memcpy(log->held''', '''	if (log->input_seen)
		return;
	log->input_seen = true;
	memcpy(log->held'''),
    'holds-no-asked': ('''!strcmp(log->held, name) && !strcmp(log->asked, name);''', '''!strcmp(log->held, name);'''),
    'holds-despite-refusal': ('''log->input_seen && !log->not_as_needed && ''', '''log->input_seen && '''),
}

# the failed checks of DCE of each mutant (lines "FAIL <file>:<line>: dce...", or "edid...")
COUNT = {
    'choose-not-exact': 4, 'choose-unset': 2, 'choose-last': 1, 'head-first-tried': 1, 'report-any-result': 3,
    'report-no-system': 1, 'report-no-card': 2, 'report-no-params': 2, 'report-any-input': 2, 'params-keep-input': 4,
    'report-unjudged-holds': 1, 'auto-no-marker': 4, 'auto-once': 2, 'auto-no-held': 1, 'auto-unjudged-once': 1,
    'tried-any-key': 3, 'tried-bad-count': 3, 'key-no-display': 1, 'edid-any-vendor': 1, 'edid-any-extended': 1,
    'edid-any-tag': 1, 'edid-any-extension': 1, 'edid-first-extension': 1, 'edid-past-its-end': 1, 'key-keeps-input': 1,
    'log-crtc-prefix': 5, 'log-no-refusal': 4, 'log-first-counts': 1, 'holds-no-asked': 1, 'holds-despite-refusal': 4,
}
assert set(COUNT) == set(M)

if sys.argv[1] == '--list':
    print(' '.join(M))
    sys.exit(0)
if sys.argv[1] == '--count':
    print(COUNT[sys.argv[2]])
    sys.exit(0)
path, name = sys.argv[1:3]
old, new = M[name]
s = open(path, encoding='utf-8').read()
if s.count(old) != 1:
    sys.exit('mutant %s: its text occurs %d times' % (name, s.count(old)))
open(path, 'w', encoding='utf-8').write(s.replace(old, new))
print('mutant %s applied' % name)
