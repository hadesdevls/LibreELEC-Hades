// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// beside_uml_init.c: the first program of beside_uml_test.py, in User-Mode Linux. It gives the system tree of a build
// folder (read only, HADES_TREE of the kernel line) a /dev, /proc, /sys, /run and /tmp of its own, the folder of the
// test at /storage (HADES_WORK), runs /storage/run.sh in it, and turns the computer off.
#include <stdio.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void put(const char *what, const char *where, const char *type, unsigned long flags, const char *data)
{
	if (mount(what, where, type, flags, data))
		perror(where);
}

int main(void)
{
	int status = 0;
	pid_t child;

	mkdir("/root", 0755);
	put("none", "/root", "hostfs", MS_RDONLY, getenv("HADES_TREE"));
	put("devtmpfs", "/root/dev", "devtmpfs", 0, NULL);
	put("proc", "/root/proc", "proc", 0, NULL);
	put("sysfs", "/root/sys", "sysfs", 0, NULL);
	put("tmpfs", "/root/run", "tmpfs", 0, NULL);
	put("tmpfs", "/root/tmp", "tmpfs", 0, NULL);
	put("none", "/root/storage", "hostfs", 0, getenv("HADES_WORK"));
	child = fork();
	if (!child) {
		if (chroot("/root") || chdir("/"))
			perror("/root");
		setenv("PATH", "/usr/bin:/usr/sbin", 1);
		setenv("HOME", "/storage", 1);
		execl("/usr/bin/sh", "sh", "/storage/run.sh", (char *)NULL);
		perror("sh");
		_exit(127);
	}
	// (the first program is also given the children that lost their own)
	while (wait(&status) != child)
		;
	printf("LAB END %d\n", WEXITSTATUS(status));
	fflush(stdout);
	sync();
	reboot(RB_POWER_OFF);
	return 0;
}
