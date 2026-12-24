// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// A typeface with only the letters that are asked for, and what the scripts of those letters need to be written with it
// (packages/sysutils/hades-picture/tools/make-kit.py; run on the build host, not part of the image).
//
//   subset-font <typeface> <out> < code points, one a line in hexadecimal
//   subset-font <typeface>       the code points that it has, in the same way
//
// The glyphs of the code points that the typeface has, those that its layout tables can put in their place, no hints
// (the letters are drawn without them), and its copyright and licence as they are in its name table.

#include <cstdio>

#include "hb-subset.h"

int main(int argc, char **argv)
{
	unsigned long code;

	if (argc != 2 && argc != 3) {
		fputs("usage: subset-font <typeface> [<out> < code points]\n", stderr);
		return 2;
	}
	hb_blob_t *blob = hb_blob_create_from_file_or_fail(argv[1]);
	hb_face_t *face = blob ? hb_face_create(blob, 0) : nullptr;
	hb_subset_input_t *input = hb_subset_input_create_or_fail();
	if (!face || !input || !hb_face_get_glyph_count(face)) {
		fprintf(stderr, "subset-font: %s is not a typeface\n", argv[1]);
		return 1;
	}
	if (argc == 2) {
		hb_set_t *has = hb_set_create();
		hb_codepoint_t c = HB_SET_VALUE_INVALID;

		hb_face_collect_unicodes(face, has);
		while (hb_set_next(has, &c))
			printf("%x\n", c);
		return 0;
	}
	while (scanf("%lx", &code) == 1)
		hb_set_add(hb_subset_input_unicode_set(input), (hb_codepoint_t)code);
	hb_set_t *names = hb_subset_input_set(input, HB_SUBSET_SETS_NAME_ID);
	hb_set_add(names, HB_OT_NAME_ID_LICENSE);
	hb_set_add(names, HB_OT_NAME_ID_LICENSE_URL);
	hb_subset_input_set_flags(input, HB_SUBSET_FLAGS_NO_HINTING);
	hb_face_t *out = hb_subset_or_fail(face, input);
	hb_blob_t *made = out ? hb_face_reference_blob(out) : nullptr;
	unsigned int len = 0;
	const char *data = made ? hb_blob_get_data(made, &len) : nullptr;
	FILE *f = data && len ? fopen(argv[2], "wb") : nullptr;
	if (!f || fwrite(data, 1, len, f) != len || fclose(f)) {
		fprintf(stderr, "subset-font: %s could not be made from %s\n", argv[2], argv[1]);
		return 1;
	}
	return 0;
}
