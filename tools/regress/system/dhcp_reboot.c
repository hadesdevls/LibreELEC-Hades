/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The DHCP client of connman (gdhcp/client.c), asked for the address of the last time, as connman asks at a start:
 *   dhcp_reboot <interface> <last address>
 * Prints "lease <address> <ms>" or "none <ms>", counted from the start of the client. dhcp_reboot_test.py runs it.
 */
#include <net/if.h>
#include <stdio.h>
#include <gdhcp/gdhcp.h>

static GMainLoop *loop;
static gint64 began;

static void ends(const char *what, const char *address)
{
	printf("%s %s %d\n", what, address, (int)((g_get_monotonic_time() - began) / 1000));
	g_main_loop_quit(loop);
}
static void lease(GDHCPClient *client, gpointer data)
{
	char *address = g_dhcp_client_get_address(client);
	ends("lease", address);
	g_free(address);
}
static void none(GDHCPClient *client, gpointer data) { ends("none", "-"); }

int main(int argc, char **argv)
{
	GDHCPClientError error;
	GDHCPClient *client = argc == 3 ? g_dhcp_client_new(G_DHCP_IPV4, if_nametoindex(argv[1]), &error) : NULL;

	if (!client)
		return 2;
	g_dhcp_client_register_event(client, G_DHCP_CLIENT_EVENT_LEASE_AVAILABLE, lease, NULL);
	g_dhcp_client_register_event(client, G_DHCP_CLIENT_EVENT_NO_LEASE, none, NULL);
	loop = g_main_loop_new(NULL, FALSE);
	began = g_get_monotonic_time();
	if (g_dhcp_client_start(client, argv[2]))
		return 2;
	g_main_loop_run(loop);
	return 0;
}
