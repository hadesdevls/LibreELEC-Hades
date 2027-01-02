// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
/*
 * Hades: the SHA-256 of everything that can run something by itself (hades-autorun.table): what each of those files
 * holds, where each link points, the names that make an add-on start by itself, and which add-ons the settings of Kodi
 * choose. The init compares it with the one of the last start: where both say the same nothing changed, and
 * hades-autorun, which looks at each thing by itself, is not run. So whatever changes what hades-autorun says has to
 * change this sum; that it changes for more than that only costs a look.
 *
 * It is one small program because every start waits for it. Nothing here waits for anything: only regular files are
 * opened (a pipe would wait), nothing is read of what a link has out of the storage, of a file far too large for what
 * it should be only the first part, its size and its times, and so of every file once there are far too many of them.
 *
 * usage: hades-autorun-sum [ROOT] < LIST
 *   ROOT  the storage: /storage where none is said
 *   LIST  the list that hades-autorun made at the last look. It says what else counts, as the things of the table name it:
 *           file PATH    a file by what it holds
 *           name PATH    only whether it is there, and whether it could be run
 *           some PATH    of the settings of Kodi, the ones that count
 *           look         more than what a list can say: look at every start
 *         (PATH from ROOT, with %XX for what is no plain letter). Other lines are nothing to this.
 * Exit status: 0, the sum on the standard output; 1 there is none; 3 the list says to look; 4 it takes longer than a
 * start may wait.
 *
 * tools/regress/system/autorun_test.py.
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hades-sha256.h"

#define FILE_MAX (4 << 20)	  /* what is read of a file, as hades-autorun reads it */
#define FILES_MAX 5000		  /* the files that are read, */
#define ALL_MAX (256 << 20)	  /* and all that is read of them: after that, their size and times */
#define TEXT_MAX (256 * 1024)	  /* the table; the list */
#define SETTINGS_MAX 32
#define TIME_MAX 15		  /* s */

enum how { HOLDS, NAME, STATE, SOME };

static struct sha sum;
static char here[PATH_MAX];		  /* the storage, with no links */
static char *settings[SETTINGS_MAX + 1]; /* the settings of Kodi that count */
static int files;
static size_t all;

static void die(const char *what)
{
	fprintf(stderr, "hades-autorun-sum: %s: %s\n", what, strerror(errno));
	exit(1);
}

static void too_long(int sig)
{
	(void)sig;
	_exit(4);
}

/* each thing with what it is and how long, so that two of them never read as another one */
static void add(char what, const void *data, size_t n)
{
	uint8_t head[9] = { what };
	int i;

	for (i = 0; i < 8; i++)
		head[1 + i] = (uint64_t)n >> (8 * i);
	sha_add(&sum, head, sizeof(head));
	if (n)
		sha_add(&sum, data, n);
}

static void add_text(char what, const char *s)
{
	add(what, s, strlen(s));
}

/* what changes with every write */
static void add_times(const struct stat *st)
{
	int64_t v[] = { st->st_size, st->st_mtim.tv_sec, st->st_mtim.tv_nsec, st->st_ctim.tv_sec, st->st_ctim.tv_nsec,
			st->st_ino };

	add('t', v, sizeof(v));
}

/* a regular file open for reading, or -1 */
static int open_file(const char *path, struct stat *st)
{
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);

	if (fd >= 0 && (fstat(fd, st) || !S_ISREG(st->st_mode))) {
		close(fd);
		return -1;
	}
	return fd;
}

/* up to max bytes of it, in memory of its own with a zero after them; NULL where it cannot be read */
static uint8_t *read_all(int fd, size_t max, size_t *n)
{
	size_t room = 64 * 1024;
	uint8_t *b = malloc(room + 1), *more;
	ssize_t r = 1;

	for (*n = 0; b && *n < max; *n += r) {
		if (*n == room) {
			more = realloc(b, (room *= 2) + 1);
			if (!more)
				free(b);
			b = more;
			if (!b)
				break;
		}
		r = read(fd, b + *n, (room < max ? room : max) - *n);
		if (r < 0 && errno == EINTR)
			r = 0;
		else if (r <= 0)
			break;
	}
	if (!b)
		die("no memory");
	if (r < 0) {
		free(b);
		return NULL;
	}
	b[*n] = 0;
	return b;
}

/*
 * The settings of Kodi that count, of a guisettings.xml: Kodi writes that file at almost every use, and all of it would
 * say every time that something changed. This knows it only as Kodi writes it, one element of a setting after another from
 * the first letter to the last one; of a file with anything else in it (a comment, a letter as a number, a name of its
 * own), or that is not whole, all of it counts: Kodi may read there what this does not see, or take its last good copy.
 */
static bool add_settings(const uint8_t *b, size_t n)
{
	static const char *const ends[] = { "\">", "\" default=\"true\">", "\" />", "\" default=\"true\" />" };
	static const char *const letters[] = { "&amp;", "&lt;", "&gt;", "&quot;", "&apos;" };
	const char *p = (const char *)b, *id, *end;
	size_t i, k;

	if (strlen(p) != n)
		return false;
#define ANY(list, at)                                                                                                  \
	for (i = 0, k = 0; i < sizeof(list) / sizeof(*list) && !k; i++)                                                \
		k = strncmp(at, list[i], strlen(list[i])) ? 0 : strlen(list[i])
#define SPACE(at) ((at) + strspn(at, " \t\r\n"))
	p = SPACE(p);
	if (strncmp(p, "<settings version=\"", 19) || !isdigit(p[19]) || strncmp(p + 20, "\">", 2))
		return false;
	for (p = SPACE(p + 22); strncmp(p, "</settings>", 11); p = SPACE(p)) {
		if (strncmp(p, "<setting id=\"", 13))
			return false;
		id = p + 13;
		end = id + strcspn(id, "\"<>&' \t\r\n");
		ANY(ends, end);
		if (!k)
			return false;
		p = end + k;
		if (p[-2] == '/')
			continue;
		for (p += strcspn(p, "<&"); *p == '&'; p += strcspn(p, "<&")) {
			ANY(letters, p);
			if (!k)
				return false;
			p += k;
		}
		if (strncmp(p, "</setting>", 10))
			return false;
		p += 10;
	}
	if (*SPACE(p + 11))
		return false;
	for (p = strstr((const char *)b, "<setting id=\""); p; p = strstr(p + 1, "<setting id=\"")) {
		id = p + 13;
		end = strchr(id, '"');
		for (i = 0; settings[i]; i++)
			if (strlen(settings[i]) == (size_t)(end - id) && !memcmp(settings[i], id, end - id))
				add('s', id, strcspn(id, "<"));
	}
	return true;
}

/* what a file holds */
static void add_file(const char *path, enum how how)
{
	struct stat st;
	uint8_t *b;
	size_t n;
	int fd = open_file(path, &st);

	if (fd < 0) {
		add('!', NULL, 0);
		return;
	}
	if (++files > FILES_MAX || all > ALL_MAX) {
		add_times(&st);
	} else {
		b = read_all(fd, how == STATE ? 4 : FILE_MAX, &n);
		if (!b) {
			add('!', NULL, 0);
		} else if (how == STATE) {
			/* (as hades-autorun knows one that can be run) */
			uint8_t runs[2] = { !!(st.st_mode & 0111), !memcmp(b, "#!", 2) || !memcmp(b, "\177ELF", 4) };

			add('r', runs, sizeof(runs));
		} else if (how != SOME || st.st_size > FILE_MAX || !add_settings(b, n)) {
			add('f', b, n);
			if (st.st_size > FILE_MAX)
				add_times(&st);
		}
		all += b ? n : 0;
		free(b);
	}
	close(fd);
}

/* the thing with that name. away: a link on the way to it leads out of the storage */
static void add_path(const char *path, enum how how, bool away)
{
	char to[PATH_MAX];
	struct stat st;
	uint32_t kind;
	ssize_t n;

	if (lstat(path, &st))
		return;
	add_text('n', path);
	kind = st.st_mode & S_IFMT;
	add('k', &kind, sizeof(kind));
	if (S_ISLNK(st.st_mode)) {
		n = readlink(path, to, sizeof(to));
		add('l', to, n < 0 ? 0 : n);
	} else if (S_ISREG(st.st_mode) && how != NAME && !away) {
		add_file(path, how);
	}
}

static int by_name(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

/* the names in a folder that a pattern takes, in order, with a NULL after them */
static char **names(const char *folder, const char *pattern)
{
	size_t n = 0, room = 64;
	char **list = malloc(room * sizeof(*list));
	DIR *d = opendir(folder);
	struct dirent *e;

	while (list && d && (e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || fnmatch(pattern, e->d_name, FNM_PERIOD))
			continue;
		if (n + 1 == room)
			list = reallocarray(list, room *= 2, sizeof(*list));
		if (!list || !(list[n++] = strdup(e->d_name)))
			break;
	}
	if (d)
		closedir(d);
	if (!list || (n && !list[n - 1]))
		die("no memory");
	qsort(list, n, sizeof(*list), by_name);
	list[n] = NULL;
	return list;
}

/*
 * What a pattern names, from the first n letters of path on: rest is what is left of it. plain: the name of one thing,
 * whatever letters it has. A folder on the way that is a link counts by where it points.
 */
static void walk(char *path, size_t n, const char *rest, enum how how, bool plain, bool away)
{
	size_t k = strcspn(rest, "/");
	char part[NAME_MAX + 1], real[PATH_MAX], **list, *one[2] = { part, NULL };
	struct stat st;
	bool out;
	int i;

	if (!k || k > NAME_MAX || n + k + 2 > PATH_MAX - NAME_MAX)
		return;
	memcpy(part, rest, k);
	part[k] = 0;
	path[n] = 0;
	list = plain || !strchr(part, '*') ? one : names(n ? path : ".", part);
	for (i = 0; list[i]; i++) {
		size_t end = n + sprintf(path + n, "%s%s", n ? "/" : "", list[i]);

		if (!rest[k]) {
			add_path(path, how, away);
		} else if (!lstat(path, &st)) {
			out = away;
			if (S_ISLNK(st.st_mode)) {
				add_path(path, NAME, true);
				out = !realpath(path, real) || strncmp(real, here, strlen(here)) ||
				      (real[strlen(here)] && real[strlen(here)] != '/');
			}
			if (S_ISLNK(st.st_mode) || S_ISDIR(st.st_mode))
				walk(path, end, rest + k + 1, how, plain, out);
		}
		path[n] = 0;
		if (list != one)
			free(list[i]);
	}
	if (list != one)
		free(list);
}

/* a path of the list: %XX is a letter */
static bool plain_path(char *s)
{
	char *to = s, hex[3] = { 0 }, *end;

	if (*s == '/')
		return false;
	for (; *s; s++) {
		if (*s == '%') {
			if (!s[1] || !s[2])
				return false;
			memcpy(hex, s + 1, 2);
			*to = strtoul(hex, &end, 16);
			if (*end || !*to++)
				return false;
			s += 2;
		} else {
			*to++ = *s;
		}
	}
	*to = 0;
	return true;
}

static void table(char *text)
{
	static const struct {
		const char *word;
		enum how how;
	} rows[] = { { "tell", HOLDS }, { "odd", HOLDS }, { "addon", HOLDS }, { "module", HOLDS },
		     { "look", HOLDS }, { "names", NAME }, { "some", SOME } };
	char path[PATH_MAX], *line, *save, word[16], pattern[256];
	int n = 0;
	size_t i;

	/* (the settings that count first: a file of settings may come before them) */
	for (line = text; line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL)
		if (!strncmp(line, "value ", 6) && sscanf(line, "value %*s %*s %255s", pattern) == 1 &&
		    (n == SETTINGS_MAX || !(settings[n++] = strdup(pattern))))
			die("too many settings");
	for (line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
		if (sscanf(line, "%15s %*s %*s %255s", word, pattern) == 2)
			for (i = 0; i < sizeof(rows) / sizeof(*rows); i++)
				if (!strcmp(word, rows[i].word))
					walk(path, 0, pattern, rows[i].how, false, false);
}

static int list(char *text)
{
	static const struct {
		const char *word;
		enum how how;
	} rows[] = { { "file ", HOLDS }, { "name ", STATE }, { "some ", SOME } };
	char path[PATH_MAX], *line, *save;
	size_t i;

	for (line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		if (!strcmp(line, "look"))
			return 3;
		for (i = 0; i < sizeof(rows) / sizeof(*rows); i++) {
			if (strncmp(line, rows[i].word, 5))
				continue;
			add_text('w', line);
			if (!plain_path(line + 5)) {
				errno = EINVAL;
				die("the list");
			}
			walk(path, 0, line + 5, rows[i].how, true, false);
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	char where[PATH_MAX], *slash = strrchr(argv[0], '/');
	uint8_t *text, out[32];
	struct stat st;
	size_t n;
	int fd, i;

	signal(SIGALRM, too_long);
	alarm(TIME_MAX);
	if (argc > 2 || !slash ||
	    snprintf(where, sizeof(where), "%.*s/hades-autorun.table", (int)(slash - argv[0]), argv[0]) >= (int)sizeof(where)) {
		fputs("usage: hades-autorun-sum [ROOT] < LIST (its source says how)\n", stderr);
		return 1;
	}
	fd = open_file(where, &st);
	if (fd < 0 || !(text = read_all(fd, TEXT_MAX, &n)))
		die(where);
	close(fd);
	if (!n)
		return 1;
	if (chdir(argc == 2 ? argv[1] : "/storage") || !realpath(".", here))
		die("the storage");
	sha_start(&sum);
	add('T', text, n);
	table((char *)text);
	free(text);
	text = read_all(STDIN_FILENO, TEXT_MAX, &n);
	if (!text || n == TEXT_MAX)
		die("the list");
	i = list((char *)text);
	free(text);
	if (i)
		return i;
	sha_end(&sum, out);
	for (i = 0; i < 32; i++)
		printf("%02x", out[i]);
	return puts("") < 0 || fflush(stdout) ? 1 : 0;
}
