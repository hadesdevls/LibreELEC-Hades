/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The address of an interface, set as connman sets it: its __connman_ipconfig_address_add(), cut out of src/ipconfig.c
 * into two_interfaces.h, and its src/inet.c.
 *   two_interfaces <interface> <technology> <address> <prefix length> <PreferredTechnologies, with commas, or ->
 * two_interfaces_test.py runs it.
 */
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/if_link.h>
#include "src/connman.h"

static const char *const names[] = { [CONNMAN_SERVICE_TYPE_ETHERNET] = "ethernet", [CONNMAN_SERVICE_TYPE_WIFI] = "wifi",
	[CONNMAN_SERVICE_TYPE_CELLULAR] = "cellular", [CONNMAN_SERVICE_TYPE_VPN] = "vpn" };
struct connman_service { int index; enum connman_service_type type; } service;
struct connman_ipconfig { int index; enum connman_ipconfig_type type; enum connman_ipconfig_method method;
	struct connman_ipaddress *address; } config;
static unsigned int techs[8];
static bool any;

static int type_of(const char *name)
{
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
		if (names[i] && !strcmp(names[i], name))
			return i;
	exit(2);
}
unsigned int *connman_setting_get_uint_list(const char *key)
{
	return any && !strcmp(key, "PreferredTechnologies") ? techs : NULL;
}
struct connman_service *__connman_service_lookup_from_index(int index)
{
	return index == service.index ? &service : NULL;
}
enum connman_service_type connman_service_get_type(const struct connman_service *s) { return s->type; }

#include "two_interfaces.h"

int main(int argc, char **argv)
{
	struct connman_ipaddress address = { .family = AF_INET, .prefixlen = 0 };
	int n = 0;

	if (argc != 6)
		return 2;
	config.index = service.index = if_nametoindex(argv[1]);
	service.type = type_of(argv[2]);
	any = strcmp(argv[5], "-");
	for (char *t = any ? strtok(argv[5], ",") : NULL; t; t = strtok(NULL, ","))
		techs[n++] = type_of(t);
	address.local = argv[3];
	address.prefixlen = atoi(argv[4]);
	config.type = CONNMAN_IPCONFIG_TYPE_IPV4;
	config.method = CONNMAN_IPCONFIG_METHOD_DHCP;
	config.address = &address;
	return __connman_ipconfig_address_add(&config) < 0;
}
