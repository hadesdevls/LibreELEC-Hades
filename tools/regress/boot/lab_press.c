// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
/*
 * lab_press.c: a person at the computer, or a device plugged into it, for the tests of the init in User-Mode Linux
 * (uml_pc.py). The kernel gets a real input device from it (uinput).
 *   power        the power button of the computer, as the ACPI firmware shows it, pressed again and again
 *   usb          a USB keyboard that presses Power, Enter, the four arrows and Ctrl+Alt+Del, again and again
 *   usb-as-power the same, that says it is at the place of the power button of the computer
 *   held         the power button of the computer, held down from before the question, never let go, and repeating
 *   virtual      the same place and key, pressed again and again, on the virtual bus: a device that a program made
 *   once FILE    a USB keyboard that types the first code of arrows that FILE shows, and Enter
 *   always FILE  the second one
 *   wrong FILE   the first one with its first arrow changed: a wrong code, again and again
 *   again FILE   as once, by a keyboard that is unplugged once the question is there, and plugged in again: the kernel
 *                gives it the name of before
 *   typist TTY   a USB keyboard on which the program that runs the computer types: each character that comes by that
 *                terminal is a key (0 to 9; u d l r the arrows; E Enter, B Esc, x Backspace, and P Power)
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int fd;

/* a new device of the kernel, with these keys; 0, or -1 */
static int plug(const char *what, int power, int repeat, int bus)
{
	struct uinput_setup s = { .id = { .bustype = bus, .vendor = 1, .product = 1 } };
	int k;

	ioctl(fd, UI_SET_EVBIT, EV_KEY);
	if (repeat)
		ioctl(fd, UI_SET_EVBIT, EV_REP);
	if (power)
		ioctl(fd, UI_SET_KEYBIT, KEY_POWER);
	else
		for (k = 1; k < 255; k++)
			ioctl(fd, UI_SET_KEYBIT, k);
	strcpy(s.name, power ? "Power Button" : "USB Keyboard");
	ioctl(fd, UI_SET_PHYS, power || !strcmp(what, "usb-as-power") ? "LNXPWRBN/button/input0" : "usb-0000:00:14.0-3/input0");
	return ioctl(fd, UI_DEV_SETUP, &s) || ioctl(fd, UI_DEV_CREATE) ? -1 : 0;
}

static void event(int type, int code, int value)
{
	struct input_event e = { .type = type, .code = code, .value = value };

	if (write(fd, &e, sizeof(e)) != sizeof(e))
		perror("lab_press");
}

static void key(int code)
{
	event(EV_KEY, code, 1);
	event(EV_SYN, SYN_REPORT, 0);
	usleep(20000);
	event(EV_KEY, code, 0);
	event(EV_SYN, SYN_REPORT, 0);
	usleep(20000);
}

/* the arrows of the line number which (from 1) that shows some, of the last question of the file */
static int arrows(const char *file, int which, int *code)
{
	char text[16384], *line, *at;
	int n = 0, f = open(file, O_RDONLY), seen = 0, last = -1, lines = 0;
	ssize_t got = f < 0 ? -1 : read(f, text, sizeof(text) - 1);

	if (f >= 0)
		close(f);
	if (got <= 0)
		return 0;
	text[got] = 0;
	/* (each question shows its codes anew: the last ones) */
	for (at = text; (at = strstr(at, "or type these arrows")); at++)
		last = at - text;
	if (last < 0)
		return 0;
	for (line = strtok(text + last, "\n"); line; line = strtok(NULL, "\n")) {
		if (!strstr(line, "\xe2\x86") || strchr(line, 's'))
			continue;
		if (++seen > 2)
			break;
		lines = seen;
		if (seen != which && which != 2)
			continue;
		for (n = 0, at = line; n < 6 && (at = strstr(at, "\xe2\x86")); at += 3)
			code[n++] = (unsigned char)at[2] - 0x90;
	}
	return (which == 1 || lines == 2) && n == 6;
}

static void typist(const char *tty)
{
	static const char WHICH[] = "1234567890udlrEBxP";
	static const int CODE[] = { KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0, KEY_UP, KEY_DOWN, KEY_LEFT,
				    KEY_RIGHT, KEY_ENTER, KEY_ESC, KEY_BACKSPACE, KEY_POWER };
	FILE *f = fopen(tty, "r");
	const char *at;
	int c;

	while (f && (c = fgetc(f)) != EOF)
		if (c != '\n' && (at = strchr(WHICH, c)))
			key(CODE[at - WHICH]);
	perror("lab_press: the terminal");
	pause();
}

int main(int argc, char **argv)
{
	static const int KEY[4] = { KEY_LEFT, KEY_UP, KEY_RIGHT, KEY_DOWN };
	const char *what = argc > 1 ? argv[1] : "";
	int held = !strcmp(what, "held"), virtual = !strcmp(what, "virtual"), again = !strcmp(what, "again");
	int power = !strcmp(what, "power") || held || virtual, k, code[6];
	int bus = virtual ? BUS_VIRTUAL : power ? BUS_HOST : BUS_USB;

	fd = open("/dev/uinput", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		perror("lab_press: /dev/uinput");
		return 1;
	}
	if (plug(what, power, held, bus)) {
		perror("lab_press: the device");
		return 1;
	}
	if (held) {
		event(EV_KEY, KEY_POWER, 1);
		event(EV_SYN, SYN_REPORT, 0);
		pause();
	}
	if (!strcmp(what, "typist") && argc > 2)
		typist(argv[2]);
	for (;;) {
		usleep(200000);
		if (power) {
			key(KEY_POWER);
		} else if (argc > 2) {
			if (!arrows(argv[2], strcmp(what, "always") ? 1 : 2, code))
				continue;
			if (again) {
				again = 0;
				usleep(500000);
				ioctl(fd, UI_DEV_DESTROY);
				usleep(700000);
				if (plug(what, power, held, bus))
					perror("lab_press: the device, again");
				usleep(700000);
			}
			for (k = 0; k < 6; k++)
				key(KEY[k || strcmp(what, "wrong") ? code[k] : (code[k] + 1) % 4]);
			key(KEY_ENTER);
			usleep(500000);
		} else {
			key(KEY_POWER);
			for (k = 0; k < 6; k++)
				key(KEY[k % 4]);
			key(KEY_ENTER);
			event(EV_KEY, KEY_LEFTCTRL, 1);
			event(EV_KEY, KEY_LEFTALT, 1);
			key(KEY_DELETE);
			event(EV_KEY, KEY_LEFTCTRL, 0);
			event(EV_KEY, KEY_LEFTALT, 0);
			event(EV_SYN, SYN_REPORT, 0);
		}
	}
}
