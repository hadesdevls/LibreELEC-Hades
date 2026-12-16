// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The configuration of iwd as iwd 3.12 reads it, with the ell that iwd is built with: the folders of
// CONFIGURATION_DIRECTORY, split at ':', and the first main.conf of them that loads (src/main.c); then the flag
// PowerSaveDisable of each driver name as src/wiphy.c gives it (the group DriverQuirks, the list of
// l_settings_get_string_list with ',', and fnmatch of each of its globs on the name of the driver).
//
// usage: iwd_quirk_check <folders, as CONFIGURATION_DIRECTORY> <driver>...
// prints "loaded <file>" or "loaded none", then "<driver> PowerSaveDisable=<0|1>" for each driver.
#include <fnmatch.h>
#include <stdbool.h>
#include <stdio.h>

#include <ell/ell.h>

int main(int argc, char **argv)
{
	struct l_settings *config;
	char **dirs;
	bool loaded = false;
	int i, j;

	if (argc < 3) {
		fprintf(stderr, "usage: %s <folders> <driver>...\n", argv[0]);
		return 2;
	}

	config = l_settings_new();
	dirs = l_strsplit(argv[1], ':');

	for (i = 0; dirs[i]; i++) {
		char *path = l_strdup_printf("%s/%s", dirs[i], "main.conf");

		if (l_settings_load_from_file(config, path)) {
			printf("loaded %s\n", path);
			loaded = true;
			l_free(path);
			break;
		}

		l_free(path);
	}

	l_strv_free(dirs);

	if (!loaded)
		printf("loaded none\n");

	for (i = 2; i < argc; i++) {
		bool flag = false;

		if (l_settings_has_group(config, "DriverQuirks")) {
			char **list = l_settings_get_string_list(config, "DriverQuirks", "PowerSaveDisable", ',');

			if (list) {
				for (j = 0; list[j]; j++)
					if (!fnmatch(list[j], argv[i], 0))
						flag = true;

				l_strv_free(list);
			}
		}

		printf("%s PowerSaveDisable=%d\n", argv[i], flag ? 1 : 0);
	}

	l_settings_free(config);
	return 0;
}
