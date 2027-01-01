/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The patch connman-9005: who tells iwd whether a network is connected by itself, with the plugin itself (plugins/iwd.c is
 * included here) and an iwd and a ConnMan made below. Run by wifi_autoconnect_test.sh.
 * Prints a line for each case; ends with an error when a check fails.
 */
#include <stdio.h>
#include "plugins/iwd.c"

/* ---- iwd: one network that it knows; what the plugin writes comes back as a change, as iwd does it ---- */
struct GDBusProxy {
	const char *path;
	const char *interface;
	GDBusPropertyFunction watch;
	void *data;
};

#define NET "/net/connman/iwd/0/3/n_psk"
#define KNOWN "/net/connman/iwd/n_psk"
#define DEV "/net/connman/iwd/0/3"

static struct GDBusProxy known = { KNOWN, IWD_KNOWN_NETWORK_INTERFACE }, net = { NET, IWD_NETWORK_INTERFACE };
static dbus_bool_t stored;	/* what iwd has: AutoConnect of the network, in its file */
static bool is_known;		/* the network has its KnownNetwork */
static int written;		/* how many times the plugin wrote it */
static GString *said;		/* what it wrote, in order: 0 or 1 */

static void iter_of(DBusMessageIter *iter, int type, const void *value)
{
	static DBusMessage *message;
	DBusMessageIter in;

	if (message)
		dbus_message_unref(message);
	message = dbus_message_new(DBUS_MESSAGE_TYPE_SIGNAL);
	dbus_message_iter_init_append(message, &in);
	dbus_message_iter_append_basic(&in, type, value);
	dbus_message_iter_init(message, iter);
}

const char *g_dbus_proxy_get_path(GDBusProxy *proxy) { return proxy->path; }
const char *g_dbus_proxy_get_interface(GDBusProxy *proxy) { return proxy->interface; }
GDBusProxy *g_dbus_proxy_ref(GDBusProxy *proxy) { return proxy; }
void g_dbus_proxy_unref(GDBusProxy *proxy) { }

gboolean g_dbus_proxy_set_property_watch(GDBusProxy *proxy, GDBusPropertyFunction function, void *user_data)
{
	proxy->watch = function;
	proxy->data = user_data;
	return TRUE;
}

gboolean g_dbus_proxy_get_property(GDBusProxy *proxy, const char *name, DBusMessageIter *iter)
{
	const char *text = NULL;
	dbus_bool_t no = FALSE;

	if (!strcmp(name, "AutoConnect"))
		iter_of(iter, DBUS_TYPE_BOOLEAN, &stored);
	else if (!strcmp(name, "Hidden") || !strcmp(name, "Connected"))
		iter_of(iter, DBUS_TYPE_BOOLEAN, &no);
	else {
		if (!strcmp(name, "Name"))
			text = "n";
		else if (!strcmp(name, "Type"))
			text = "psk";
		else if (!strcmp(name, "Device"))
			text = DEV;
		else if (!strcmp(name, "KnownNetwork") && is_known)
			text = KNOWN;
		if (!text)
			return FALSE;
		iter_of(iter, DBUS_TYPE_STRING, &text);
	}
	return TRUE;
}

static void changed(struct GDBusProxy *proxy, const char *name)
{
	DBusMessageIter iter;

	if (proxy->watch && g_dbus_proxy_get_property(proxy, name, &iter))
		proxy->watch(proxy, name, &iter, proxy->data);
}

gboolean g_dbus_proxy_set_property_basic(GDBusProxy *proxy, const char *name, int type, const void *value,
	GDBusResultFunction function, void *user_data, GDBusDestroyFunction destroy)
{
	DBusError error;

	stored = *(const dbus_bool_t *)value;
	written++;
	g_string_append_c(said, stored ? '1' : '0');
	dbus_error_init(&error);
	changed(proxy, name);
	if (function)
		function(&error, user_data);
	return TRUE;
}

/* ---- ConnMan: the service of that network, a favourite that connects by itself or not ---- */
struct connman_network {
	void *data;
};

static bool favorite;		/* the service was connected before, and connects by itself */
static struct connman_network one;

struct connman_network *connman_network_create(const char *identifier, enum connman_network_type type) { return &one; }
void connman_network_set_data(struct connman_network *network, void *data) { network->data = data; }
void *connman_network_get_data(struct connman_network *network) { return network->data; }

int connman_device_add_network(struct connman_device *device, struct connman_network *network)
{
	/* __connman_service_create_from_network(): trigger_autoconnect() */
	if (favorite)
		network_driver.set_autoconnect(network, true);
	return 0;
}

/* What else the plugin calls answers 0: wifi_autoconnect_test.sh writes those functions from what is missing. */

/* ---- the cases ---- */
static int bad, checks;

static void begin(void)
{
	known_networks = g_hash_table_new(g_str_hash, g_str_equal);
	networks = g_hash_table_new(g_str_hash, g_str_equal);
	devices = g_hash_table_new(g_str_hash, g_str_equal);
	stations = g_hash_table_new(g_str_hash, g_str_equal);
	struct iwd_device *device = g_new0(struct iwd_device, 1);
	device->path = g_strdup(DEV);
	device->name = g_strdup("wlan0");
	g_hash_table_replace(devices, device->path, device);
	known.watch = net.watch = NULL;
	written = 0;
	said = g_string_new(NULL);
}

static void idle(void)
{
	while (g_main_context_iteration(NULL, FALSE))
		;
}

static void end(const char *name, bool iwd, const char *wrote)
{
	idle();
	bool good = stored == iwd && !strcmp(said->str, wrote);

	printf("%s: %s: iwd connects by itself %d (%d), written \"%s\" (\"%s\")\n", good ? "ok" : "FAIL", name, stored, iwd,
		said->str, wrote);
	checks++;
	bad += !good;
}

int main(void)
{
	/* A start: iwd says what it knows before its first scan, and it is not told to forget it. The scan finds the network
	 * and iwd connects to it at once. */
	begin();
	favorite = stored = is_known = true;
	create_known_network(&known);
	changed(&known, "AutoConnect");
	idle();
	end("start, before the scan", true, "");
	create_network(&net);
	end("start, with the network", true, "");
	changed(&known, "AutoConnect");
	end("start, said again", true, "");

	/* The user stops it: iwd is told, and it is not changed back when iwd says so. */
	network_driver.set_autoconnect(&one, false);
	end("turned off by the user", false, "0");
	network_driver.set_autoconnect(&one, true);
	end("turned on by the user", true, "01");

	/* iwd has "no" from another time (as every PC has it where this went wrong), ConnMan says yes when it sees it. */
	begin();
	stored = false;
	create_known_network(&known);
	changed(&known, "AutoConnect");
	end("an old no, before the scan", false, "");
	create_network(&net);
	end("an old no, with the network", true, "1");

	/* A network that the user has turned off: ConnMan says nothing, iwd keeps its no. */
	begin();
	favorite = stored = false;
	create_known_network(&known);
	changed(&known, "AutoConnect");
	create_network(&net);
	end("off since before", false, "");

	/* A new network: it is known when the user connects; not by itself until it has connected, then it is. */
	begin();
	favorite = is_known = false;
	stored = true;
	create_network(&net);
	create_known_network(&known);
	is_known = true;
	changed(&net, "KnownNetwork");
	end("a new network, connecting", false, "0");
	network_driver.set_autoconnect(&one, true);
	end("a new network, connected", true, "01");

	/* ConnMan starts when iwd has both already. */
	begin();
	favorite = stored = true;
	create_network(&net);
	create_known_network(&known);
	changed(&known, "AutoConnect");
	end("ConnMan started later", true, "");

	printf("%s: %d failed of %d checks\n", bad ? "FAILED" : "PASSED", bad, checks);
	return bad ? 1 : 0;
}
