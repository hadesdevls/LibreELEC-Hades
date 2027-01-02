// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
/*
 * Hades: the answer of a person at the computer to a question that the init asks before it runs anything of the drive
 * (the drive itself, or a system that this computer cannot check). Only the C library and the kernel: hades-confirm,
 * which asks once the system is there, is a program of that system.
 *
 * What answers is a device of the computer, in one of two ways, the same as in hades-confirm:
 *   - the power button of the computer, on the host bus: that of the ACPI firmware (its place starts with LNXPWRBN/ or
 *     PNP0C0C/), or one that a driver of the board makes (BUTTON_DRIVER), which is how the firmware of many laptops tells
 *     of it. No device plugged into the computer can be it. The power key of a keyboard or of a remote is not it;
 *   - a code of 6 arrows, drawn at random for each attempt and shown only on the screen, and then OK or Enter, typed
 *     with any device that has the four arrows and OK or Enter. A device that types without seeing the screen gets an
 *     attempt right once in 4096, and has 3 attempts; after them only the power button answers.
 * While it asks, Ctrl+Alt+Del and SysRq do nothing: a device that types cannot start the computer again for 3 more.
 *
 * usage: hades-ask [--text TEXT] [--scene LINES] SECONDS once|always [CONSOLE INPUT CLASS PROC]
 *   always: a second code is shown too, for a yes that is kept (the power button says yes for this start)
 *   TEXT: the question, for the console; without it, the init has written it there before
 *   LINES: the question as a scene of hades-picture (packages/sysutils/hades-picture/src/screens.h), whose line "ask"
 *          is where the arrows go: it is drawn over the text of the console, which is written all the same and shows
 *          wherever the screen cannot be drawn, or ends before its time. The arrows go to it through a pipe alone
 *   CONSOLE INPUT CLASS PROC: /dev/console, /dev/input, /sys/class/input and /proc, for the tests
 * Exit status: 0 yes, for this start; 3 yes, always; 1 not in time; 64 used wrongly.
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define LENGTH 6
#define TRIES 3
#define DEVICES 64
#ifndef PICTURE
#define PICTURE "/usr/bin/hades-picture"
#endif
#define UP_MS 3000 /* the longest wait for the screen to be drawn, or to end */

/* left, up, right, down: the key of each, and the arrow on the screen (UTF-8) */
static const int KEY[4] = { KEY_LEFT, KEY_UP, KEY_RIGHT, KEY_DOWN };
static const char *const ARROW[4] = { "\xe2\x86\x90", "\xe2\x86\x91", "\xe2\x86\x92", "\xe2\x86\x93" };

/* the drivers of the platform bus that make the power button: drivers/platform/x86/intel/hid.c and vbtn.c, and
 * drivers/input/keyboard/gpio_keys.c, for which soc_button_array.c finds the pins */
static const char *const BUTTON_DRIVER[] = { "intel-hid", "intel-vbtn", "gpio-keys" };

struct device {
	char name[32];
	int fd; /* -1: looked at, it cannot answer (or it is gone) */
	bool power, code;
	uint8_t held[KEY_MAX / 8 + 1];
};

static struct device dev[DEVICES];
static int devs;
static FILE *console;

static bool bit(const uint8_t *b, int n)
{
	return b[n / 8] >> (n % 8) & 1;
}

static bool read_line(const char *folder, const char *name, const char *what, char *out, size_t max)
{
	char path[512];
	FILE *f;
	bool ok;

	snprintf(path, sizeof(path), "%s/%s/device/%s", folder, name, what);
	f = fopen(path, "re");
	if (!f)
		return false;
	ok = fgets(out, max, f);
	fclose(f);
	if (ok)
		out[strcspn(out, "\n")] = 0;
	return ok;
}

/* whether a driver of the board (the platform bus) that makes the power button made the device: the kernel says it, not
 * the device. One that is plugged in is on the bus of its plug, and one that a program makes is on none */
static bool button_of_board(const char *folder, const char *name)
{
	static const char platform[] = "/bus/platform/drivers/";
	char path[512], link[512], *at;
	ssize_t n;
	size_t i;

	snprintf(path, sizeof(path), "%s/%s/device/device/driver", folder, name);
	n = readlink(path, link, sizeof(link) - 1);
	if (n <= 0)
		return false;
	link[n] = 0;
	at = strstr(link, platform);
	for (i = 0; at && i < sizeof(BUTTON_DRIVER) / sizeof(*BUTTON_DRIVER); i++)
		if (!strcmp(at + sizeof(platform) - 1, BUTTON_DRIVER[i]))
			return true;
	return false;
}

/* the keys that a device says it has: words of 64 bits in hexadecimal, the highest first */
static void keys_of(char *line, uint8_t *keys)
{
	char *w[32], *p;
	int n = 0, i, k;
	uint64_t v;

	memset(keys, 0, KEY_MAX / 8 + 1);
	for (p = strtok(line, " "); p && n < 32; p = strtok(NULL, " "))
		w[n++] = p;
	for (i = 0; i < n; i++) {
		v = strtoull(w[n - 1 - i], NULL, 16);
		for (k = 0; k < 64; k++)
			if (v >> k & 1 && i * 64 + k <= KEY_MAX)
				keys[(i * 64 + k) / 8] |= 1 << (i * 64 + k) % 8;
	}
}

/* what a device can answer, as the kernel says it is */
static void look(const char *input, const char *class, struct device *d)
{
	char line[1024], place[128] = "", path[512];
	uint8_t keys[KEY_MAX / 8 + 1];
	int i, bus = 0;

	d->fd = -1;
	d->power = d->code = false;
	memset(d->held, 0, sizeof(d->held));
	if (!read_line(class, d->name, "capabilities/key", line, sizeof(line)))
		return;
	keys_of(line, keys);
	if (read_line(class, d->name, "id/bustype", line, sizeof(line)))
		bus = strtol(line, NULL, 16);
	read_line(class, d->name, "phys", place, sizeof(place));
	if (bus == BUS_VIRTUAL)
		return;
	d->power = bus == BUS_HOST && bit(keys, KEY_POWER) &&
		   (!strncmp(place, "LNXPWRBN/", 9) || !strncmp(place, "PNP0C0C/", 8) || button_of_board(class, d->name));
	d->code = bit(keys, KEY_ENTER) || bit(keys, KEY_KPENTER) || bit(keys, KEY_OK) || bit(keys, KEY_SELECT);
	for (i = 0; i < 4; i++)
		d->code = d->code && bit(keys, KEY[i]);
	if (!d->power && !d->code)
		return;
	snprintf(path, sizeof(path), "%s/%s", input, d->name);
	d->fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	/* a key held down from before the question has to be let go first */
	if (d->fd >= 0 && ioctl(d->fd, EVIOCGKEY(sizeof(d->held)), d->held) < 0)
		memset(d->held, 0, sizeof(d->held));
}

/* a device that is gone: another may come with its name */
static void forget(int i)
{
	if (dev[i].fd >= 0)
		close(dev[i].fd);
	dev[i] = dev[--devs];
}

/* the devices that came since the last look (a keyboard behind a hub may take a few seconds), and those that went (one
 * that is plugged in again comes back with the name of before) */
static void refresh(const char *input, const char *class)
{
	DIR *f = opendir(input);
	bool there[DEVICES] = { false };
	struct dirent *e;
	int i;

	if (!f)
		return;
	while ((e = readdir(f))) {
		if (strncmp(e->d_name, "event", 5) || strlen(e->d_name) >= sizeof(dev->name))
			continue;
		for (i = 0; i < devs && strcmp(dev[i].name, e->d_name); i++)
			;
		if (i == DEVICES)
			continue;
		there[i] = true;
		if (i < devs)
			continue;
		strcpy(dev[devs].name, e->d_name);
		look(input, class, &dev[devs++]);
	}
	closedir(f);
	for (i = devs - 1; i >= 0; i--)
		if (!there[i])
			forget(i);
}

/* the file of the kernel set to what, and what it was */
static void set(const char *proc, const char *name, const char *what, char *was, size_t max)
{
	char path[512];
	ssize_t n = 0;
	int fd;

	snprintf(path, sizeof(path), "%s/sys/kernel/%s", proc, name);
	fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return;
	if (was)
		n = read(fd, was, max - 1);
	if (was)
		was[n > 0 ? n : 0] = 0;
	if (*what && pwrite(fd, what, strlen(what), 0) < 0)
		perror(path);
	close(fd);
}

/*
 * The font of the console below 3840x2160 is 16 rows high, small on a TV: the question is asked in the kernel's
 * TER16x32 where the font is a shorter one and the screen keeps 24 rows of 76, and the font of before comes back after.
 */
static struct console_font_op was = { 0 };
static uint8_t glyphs[8 * 32 * 512];

static void big_font(void)
{
	static char name[] = "TER16x32";
	struct console_font_op op = { .op = KD_FONT_OP_GET, .width = 64, .height = 32, .charcount = 512, .data = glyphs };
	int fd = fileno(console);
	struct winsize w;

	if (ioctl(fd, KDFONTOP, &op) || op.height >= 32 || ioctl(fd, TIOCGWINSZ, &w) ||
	    w.ws_row * op.height / 32 < 24 || w.ws_col * op.width / 16 < 76)
		return;
	was = op;
	was.op = KD_FONT_OP_SET;
	op = (struct console_font_op){ .op = KD_FONT_OP_SET_DEFAULT, .data = (unsigned char *)name };
	if (ioctl(fd, KDFONTOP, &op))
		was.height = 0;
}

static void font_back(void)
{
	if (was.height && ioctl(fileno(console), KDFONTOP, &was)) {
		was = (struct console_font_op){ .op = KD_FONT_OP_SET_DEFAULT };
		ioctl(fileno(console), KDFONTOP, &was);
	}
}

static void draw(int *code)
{
	uint8_t r[LENGTH];
	size_t n = 0;
	ssize_t k;

	while (n < LENGTH)
		if ((k = getrandom(r + n, LENGTH - n, 0)) > 0)
			n += k;
		else if (errno != EINTR)
			abort();
	for (n = 0; n < LENGTH; n++)
		code[n] = r[n] & 3;
}

static void arrows(const int *code, int n)
{
	int i;

	for (i = 0; i < n; i++)
		fprintf(console, "%s%s", i == 0 ? "" : i % 3 ? "  " : "     ", ARROW[code[i]]);
}

/* ---- the question on a screen of its own (hades-picture screen -) */

static struct {
	pid_t pid; /* 0: none */
	int in, out;
} screen;

/* a line that the program of the screen says: "up", once it is drawn. False when it said nothing in time, or ended */
static bool screen_says(int ms)
{
	struct pollfd p = { .fd = screen.out, .events = POLLIN };
	char s[16];

	return poll(&p, 1, ms) > 0 && read(screen.out, s, sizeof(s)) > 0;
}

/* the console shows its text again: the program of the screen has ended, or does not answer */
static void screen_gone(void)
{
	pid_t pid;

	if (!screen.pid)
		return;
	kill(screen.pid, SIGKILL);
	waitpid(screen.pid, NULL, 0);
	close(screen.in);
	close(screen.out);
	screen.pid = 0;
	pid = fork();
	if (!pid) {
		execl(PICTURE, "hades-picture", "text", NULL);
		_exit(127);
	}
	if (pid > 0)
		waitpid(pid, NULL, 0);
}

static void screen_send(const char *s)
{
	size_t n = strlen(s);
	ssize_t k;

	while (screen.pid && n) {
		k = write(screen.in, s, n);
		if (k < 0 && errno == EINTR)
			continue;
		if (k <= 0) {
			screen_gone();
			return;
		}
		s += k;
		n -= k;
	}
}

static void screen_start(void)
{
	int in[2], out[2];

	signal(SIGPIPE, SIG_IGN);
	if (pipe2(in, O_CLOEXEC))
		return;
	if (pipe2(out, O_CLOEXEC)) {
		close(in[0]);
		close(in[1]);
		return;
	}
	screen.pid = fork();
	if (!screen.pid) {
		if (dup2(in[0], 0) == 0 && dup2(out[1], 1) == 1)
			execl(PICTURE, "hades-picture", "screen", "-", NULL);
		_exit(127);
	}
	close(in[0]);
	close(out[1]);
	screen.in = in[1];
	screen.out = out[0];
	if (screen.pid < 0) {
		screen.pid = 0;
		close(in[1]);
		close(out[0]);
	}
}

/* the arrows of a code as a line of the scene, and how many were typed: of them, those that are right */
static size_t screen_code(char *s, size_t max, const int *code, const int *typed, int n)
{
	static const char *const name[4] = { "L", "U", "R", "D" };
	size_t len = snprintf(s, max, "keys\t");
	int i, right = 0;

	for (i = 0; i < LENGTH; i++)
		len += snprintf(s + len, max - len, "%s%s", i ? " " : "", name[code[i]]);
	while (right < n && typed[right] == code[right])
		right++;
	return len + snprintf(s + len, max - len, "\ntyped\t%d\t%d\n", n, right);
}

/* the scene, with what is asked for where its line "ask" is. What is typed shows on the code that it is so far: with two
 * of them, on the second only while it is right there and wrong on the first */
static void screen_show(const char *scene, const int *once, const int *ever, const int *typed, int n, int tries, int seconds)
{
	const char *ask = strstr(scene, "\nask\n");
	char s[8192];
	size_t len;
	bool second = ever && n && memcmp(typed, once, n * sizeof(*typed)) && !memcmp(typed, ever, n * sizeof(*typed));

	if (!screen.pid || !ask || strlen(scene) > 4096)
		return;
	len = snprintf(s, sizeof(s), "%.*s\n", (int)(ask - scene), scene);
	if (!tries) {
		len += snprintf(s + len, sizeof(s) - len, "cardline\t31670\n");
	} else {
		if (tries < TRIES)
			len += snprintf(s + len, sizeof(s) - len, "cardline\t31669\t%d\n", tries);
		len += snprintf(s + len, sizeof(s) - len, "cardline\t34738\n");
		len += screen_code(s + len, sizeof(s) - len, once, typed, second ? 0 : n);
		if (ever) {
			len += snprintf(s + len, sizeof(s) - len, "card\tenter\tplain\ncardline\t34768\n");
			len += screen_code(s + len, sizeof(s) - len, ever, typed, second ? n : 0);
		}
	}
	snprintf(s + len, sizeof(s) - len, "%scount\t%d\nshow\n", ask + 5, seconds);
	screen_send(s);
}

/* the end: what is on the displays stays there for the next screen */
static void screen_end(void)
{
	screen_send("end next\n");
	if (!screen.pid)
		return;
	/* (it closes its side once it has let go of the displays) */
	while (screen_says(UP_MS))
		;
	{
		int i, status;

		for (i = 0; i < UP_MS / 20; i++) {
			if (waitpid(screen.pid, &status, WNOHANG) == screen.pid) {
				close(screen.in);
				close(screen.out);
				screen.pid = 0;
				return;
			}
			usleep(20000);
		}
	}
	screen_gone();
}

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
	const char *input = "/dev/input", *class = "/sys/class/input", *proc = "/proc", *text = NULL, *scene = NULL;
	int once[LENGTH], ever[LENGTH], typed[LENGTH] = {0}, n = 0, tries = TRIES, shown = -1, answer = 1, seconds, left, i, k;
	bool always, changed = true;
	char cad[16] = "", sysrq[16] = "";
	struct input_event e[32];
	struct pollfd p[DEVICES];
	double end;
	ssize_t got;

	while (argc > 2 && (!strcmp(argv[1], "--text") || !strcmp(argv[1], "--scene"))) {
		*(argv[1][2] == 't' ? &text : &scene) = argv[2];
		argc -= 2;
		argv += 2;
	}
	if ((argc != 3 && argc != 7) || (seconds = atoi(argv[1])) <= 0 || (strcmp(argv[2], "once") && strcmp(argv[2], "always"))) {
		fputs("usage: hades-ask [--text TEXT] [--scene LINES] SECONDS once|always\n", stderr);
		return 64;
	}
	always = !strcmp(argv[2], "always");
	console = fopen(argc == 7 ? argv[3] : "/dev/console", "ae");
	if (argc == 7) {
		input = argv[4];
		class = argv[5];
		proc = argv[6];
	}
	/* (a code that cannot be shown: only the power button) */
	if (!console) {
		console = stderr;
		tries = 0;
	}
	set(proc, "ctrl-alt-del", "0", cad, sizeof(cad));
	set(proc, "sysrq", "0", sysrq, sizeof(sysrq));
	/* (the screen before the text, which would show for a moment otherwise) */
	if (tries) {
		draw(once);
		do
			draw(ever);
		while (!memcmp(once, ever, sizeof(once)));
	}
	if (scene) {
		screen_start();
		screen_show(scene, once, always ? ever : NULL, typed, 0, tries, seconds);
		if (screen.pid && !screen_says(UP_MS))
			screen_gone();
	}
	if (text)
		fprintf(console, "\033[H\033[J\n%s\n", text);
	big_font();
	end = now() + seconds;
	while (answer == 1) {
		left = end - now() + 0.999;
		if (left <= 0)
			break;
		refresh(input, class);
		if (changed) {
			if (tries) {
				fputs("\nTo allow it, press the power button of the computer, or type these arrows on a keyboard or a\n"
				      "remote, and then OK or Enter:\n\n      ", console);
				arrows(once, LENGTH);
				if (always) {
					fputs("\n\nTo allow it now and at every start from now on, these arrows instead, and then OK or Enter:\n\n      ",
					      console);
					arrows(ever, LENGTH);
				}
				fputs("\n\n", console);
			} else {
				fputs("\nTo allow it, press the power button of the computer.\n\n", console);
			}
			changed = false;
			shown = -1;
		}
		/* (the screen has ended, and the console shows its text: it is left at that) */
		if (screen.pid && waitpid(screen.pid, NULL, WNOHANG) == screen.pid) {
			close(screen.in);
			close(screen.out);
			screen.pid = 0;
		}
		if (left != shown) {
			shown = left;
			fprintf(console, "\r\033[K%3d s   ", left);
			arrows(typed, n);
			fflush(console);
		}
		for (i = k = 0; i < devs; i++)
			p[i] = (struct pollfd){ .fd = dev[i].fd, .events = POLLIN };
		if (poll(p, devs, 200) < 0 && errno != EINTR)
			usleep(200000);
		for (i = 0; i < devs && answer == 1; i++) {
			struct device *d = &dev[i];

			if (d->fd < 0 || !p[i].revents)
				continue;
			got = read(d->fd, e, sizeof(e));
			if (got < 0 && (errno == EAGAIN || errno == EINTR))
				continue;
			if (got < (ssize_t)sizeof(*e)) {
				/* (the ones after it have another place now: the next round) */
				forget(i);
				break;
			}
			for (k = 0; k < (int)(got / sizeof(*e)) && answer == 1; k++) {
				int key = e[k].code, a, was = n;

				if (e[k].type != EV_KEY || key > KEY_MAX)
					continue;
				if (!e[k].value) {
					d->held[key / 8] &= ~(1 << key % 8);
					continue;
				}
				if (e[k].value != 1 || bit(d->held, key))
					continue;
				if (key == KEY_POWER) {
					if (d->power)
						answer = 0;
					continue;
				}
				if (!d->code || !tries)
					continue;
				for (a = 0; a < 4 && KEY[a] != key; a++)
					;
				if (a < 4) {
					if (n < LENGTH)
						typed[n++] = a;
				} else if (key == KEY_ESC || key == KEY_BACKSPACE || key == KEY_BACK || key == KEY_EXIT) {
					n = 0;
				} else if ((key == KEY_ENTER || key == KEY_KPENTER || key == KEY_OK || key == KEY_SELECT) && n == LENGTH) {
					if (!memcmp(typed, once, sizeof(once))) {
						answer = 0;
					} else if (always && !memcmp(typed, ever, sizeof(ever))) {
						answer = 3;
					} else {
						n = 0;
						changed = true;
						fprintf(console, "\n\nThat was not the code. %s\n",
							--tries ? "Here is a new one." : "There are no attempts left with the arrows.");
						draw(once);
						do
							draw(ever);
						while (!memcmp(once, ever, sizeof(once)));
					}
				}
				if (scene && answer == 1 && (n != was || changed))
					screen_show(scene, once, always ? ever : NULL, typed, n, tries, seconds);
				shown = -1;
			}
		}
	}
	fputs("\n", console);
	fflush(console);
	screen_end();
	font_back();
	set(proc, "ctrl-alt-del", cad, NULL, 0);
	set(proc, "sysrq", sysrq, NULL, 0);
	return answer;
}
