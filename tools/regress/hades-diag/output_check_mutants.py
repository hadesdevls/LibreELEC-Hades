#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""output_check_mutants.py --list | --count <name> | <output-check-analysis.c> <name>: the mutants of the input path of AMD's DCE in the
check of the output (packages/sysutils/hades-diag/src/output-check-analysis.c): which path is chosen, the report that
holds it for the next start, the key of a kernel, card and parameters it is held for, and what the kernel log says of
it. Each is one exact edit (its text once in the file, or the edit is not applied, status 1) that must make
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
    'auto-no-marker': ('''	return held == OC_DCE_HELD_NONE && strcmp(key, marker ? marker : "") != 0;''',
                       '''	return held == OC_DCE_HELD_NONE;'''),
    'auto-no-held': ('''	return held == OC_DCE_HELD_NONE && strcmp(key, marker ? marker : "") != 0;''',
                     '''	return strcmp(key, marker ? marker : "") != 0;'''),
    'key-keeps-input': ('''	snprintf(key, size, "system: %s\\ncard: %s\\nparameters:%s\\n", system, card, rest);''',
                        '''	snprintf(key, size, "system: %s\\ncard: %s\\nparameters:%s\\n", system, card, rest[0] ? params : rest);'''),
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

# the failed checks of DCE of each mutant (lines "FAIL <file>:<line>: dce...")
COUNT = {
    'choose-not-exact': 4, 'choose-unset': 2, 'choose-last': 1, 'head-first-tried': 1, 'report-any-result': 3,
    'report-no-system': 1, 'report-no-card': 2, 'report-no-params': 2, 'report-any-input': 2, 'params-keep-input': 4,
    'auto-no-marker': 1, 'auto-no-held': 1, 'key-keeps-input': 1, 'log-crtc-prefix': 5, 'log-no-refusal': 4,
    'log-first-counts': 1, 'holds-no-asked': 1, 'holds-despite-refusal': 4,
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
