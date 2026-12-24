/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * What other programs of the system bus can do to libavahi-client and to avahi-daemon (avahi_dbus_test.sh):
 *   client   the library of the recipe, a daemon that is only what the library asks of it, and a stranger who sends
 *            to the library the same signals as the daemon, on a bus with the policy of the system one
 *   group    the answers of the daemon to AddService (avahi-daemon/dbus-entry-group.c), with a server that only counts
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <avahi-client/client.h>
#include <avahi-common/llist.h>
#include <avahi-client/internal.h>
#include <avahi-client/lookup.h>
#include <avahi-common/dbus.h>
#include <avahi-common/error.h>
#include <avahi-common/malloc.h>
#include <avahi-common/simple-watch.h>
#include <avahi-daemon/dbus-internal.h>

static int passed, failed;

static void check(const char *id, int ok, const char *what)
{
  if (ok)
    passed++;
  else
    failed++;
  printf("  %s %s %s\n", ok ? "ok  " : "FAIL", id, what);
}

static int summary(void)
{
  printf("AVAHI-DBUS: %d checks passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}

/* ---- client ---- */

#define RESOLVER "/Client1/ServiceResolver1"

static DBusConnection *bus(void)
{
  DBusError e = DBUS_ERROR_INIT;
  DBusConnection *c = dbus_bus_get_private(DBUS_BUS_SYSTEM, &e);
  if (!c)
  {
    printf("no bus: %s\n", e.message);
    exit(2);
  }
  dbus_connection_set_exit_on_disconnect(c, FALSE);
  return c;
}

static DBusMessage *found(const char *to, const char *host)
{
  const char *name = "Living room", *type = "_airplay._tcp", *domain = "local", *address = "192.168.1.20";
  int32_t interface = 2, protocol = 0;
  uint16_t port = 7000;
  uint32_t flags = 0;
  DBusMessageIter i, a;
  DBusMessage *m = dbus_message_new_signal(RESOLVER, AVAHI_DBUS_INTERFACE_SERVICE_RESOLVER, "Found");
  if (to)
    dbus_message_set_destination(m, to);
  dbus_message_append_args(m, DBUS_TYPE_INT32, &interface, DBUS_TYPE_INT32, &protocol, DBUS_TYPE_STRING, &name,
                           DBUS_TYPE_STRING, &type, DBUS_TYPE_STRING, &domain, DBUS_TYPE_STRING, &host, DBUS_TYPE_INT32,
                           &protocol, DBUS_TYPE_STRING, &address, DBUS_TYPE_UINT16, &port, DBUS_TYPE_INVALID);
  dbus_message_iter_init_append(m, &i);
  dbus_message_iter_open_container(&i, DBUS_TYPE_ARRAY, "ay", &a);
  dbus_message_iter_close_container(&i, &a);
  dbus_message_iter_append_basic(&i, DBUS_TYPE_UINT32, &flags);
  return m;
}

static DBusMessage *state_changed(const char *to, int32_t state)
{
  const char *error = "org.freedesktop.Avahi.Success";
  DBusMessage *m = dbus_message_new_signal("/", AVAHI_DBUS_INTERFACE_SERVER, "StateChanged");
  if (to)
    dbus_message_set_destination(m, to);
  dbus_message_append_args(m, DBUS_TYPE_INT32, &state, DBUS_TYPE_STRING, &error, DBUS_TYPE_INVALID);
  return m;
}

static DBusMessage *owner_changed(const char *to, const char *old, const char *new)
{
  const char *name = AVAHI_DBUS_NAME;
  DBusMessage *m = dbus_message_new_signal(DBUS_PATH_DBUS, DBUS_INTERFACE_DBUS, "NameOwnerChanged");
  dbus_message_set_destination(m, to);
  dbus_message_append_args(m, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &old, DBUS_TYPE_STRING, &new, DBUS_TYPE_INVALID);
  return m;
}

static void post(DBusConnection *c, DBusMessage *m)
{
  dbus_connection_send(c, m, NULL);
  dbus_message_unref(m);
  dbus_connection_flush(c);
}

/* the daemon: the calls that the library makes, and a resolver that answers at once */
static pid_t daemon_start(void)
{
  pid_t p = fork();
  if (p)
    return p;
  DBusConnection *c = bus();
  DBusMessage *m;
  if (dbus_bus_request_name(c, AVAHI_DBUS_NAME, 0, NULL) != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
    _exit(3);
  /* (what came with the answer of the bus is in the queue already) */
  do
    while ((m = dbus_connection_pop_message(c)))
    {
      uint32_t version = 0x0201; /* the one that the library asks for (client.c) */
      int32_t running = AVAHI_SERVER_RUNNING;
      const char *path = RESOLVER, *what = dbus_message_get_member(m);
      if (dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_METHOD_CALL)
      {
        DBusMessage *r = dbus_message_new_method_return(m);
        if (!strcmp(what, "GetAPIVersion"))
          dbus_message_append_args(r, DBUS_TYPE_UINT32, &version, DBUS_TYPE_INVALID);
        else if (!strcmp(what, "GetState"))
          dbus_message_append_args(r, DBUS_TYPE_INT32, &running, DBUS_TYPE_INVALID);
        else if (!strncmp(what, "ServiceResolver", 15))
          dbus_message_append_args(r, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
        post(c, r);
        if (!strncmp(what, "ServiceResolver", 15))
          post(c, found(dbus_message_get_sender(m), "television.local"));
      }
      dbus_message_unref(m);
    }
  while (dbus_connection_read_write(c, -1));
  _exit(0);
}

static int events;
static char last_host[256];

static void on_resolved(AvahiServiceResolver *r, AvahiIfIndex interface, AvahiProtocol protocol, AvahiResolverEvent event,
                        const char *name, const char *type, const char *domain, const char *host, const AvahiAddress *a,
                        uint16_t port, AvahiStringList *txt, AvahiLookupResultFlags flags, void *userdata)
{
  events++;
  snprintf(last_host, sizeof(last_host), "%s", host ? host : "-");
}

static void on_state(AvahiClient *c, AvahiClientState state, void *userdata)
{
}

/* everything that has reached the library is handled: 300 ms is an age for a bus with nobody else in it */
static void settle(AvahiSimplePoll *poll)
{
  for (int i = 0; i < 30; i++)
    avahi_simple_poll_iterate(poll, 10);
}

static int client(void)
{
  AvahiSimplePoll *poll = avahi_simple_poll_new();
  DBusConnection *stranger = bus();
  int error = 0;

  /* the library waits for a daemon that is not there yet */
  AvahiClient *c = avahi_client_new(avahi_simple_poll_get(poll), AVAHI_CLIENT_NO_FAIL, on_state, NULL, &error);
  if (!c)
  {
    printf("no client: %s\n", avahi_strerror(error));
    return 2;
  }
  char me[64];
  snprintf(me, sizeof(me), "%s", dbus_bus_get_unique_name(c->bus));
  settle(poll);
  check("1a", avahi_client_get_state(c) == AVAHI_CLIENT_CONNECTING, "without a daemon it waits");

  pid_t daemon = daemon_start();
  for (int i = 0; i < 20 && avahi_client_get_state(c) == AVAHI_CLIENT_CONNECTING; i++)
    settle(poll);
  check("1b", avahi_client_get_state(c) == AVAHI_CLIENT_S_RUNNING, "the bus says that the daemon has come, and it connects");

  avahi_service_resolver_new(c, AVAHI_IF_UNSPEC, AVAHI_PROTO_UNSPEC, "Living room", "_airplay._tcp", "local", AVAHI_PROTO_UNSPEC,
                             0, on_resolved, NULL);
  settle(poll);
  check("2a", events == 1 && !strcmp(last_host, "television.local"), "what the daemon found arrives");

  post(stranger, found(me, "stranger.local"));
  settle(poll);
  check("3a", events == 1 && !strcmp(last_host, "television.local"), "what a stranger says that was found does not");
  post(stranger, state_changed(me, AVAHI_SERVER_COLLISION));
  settle(poll);
  check("3b", avahi_client_get_state(c) == AVAHI_CLIENT_S_RUNNING, "a stranger does not change the state of the daemon");
  post(stranger, owner_changed(me, ":1.9999", ""));
  settle(poll);
  check("3c", avahi_client_get_state(c) == AVAHI_CLIENT_S_RUNNING, "a stranger cannot say that the daemon has gone");

  kill(daemon, SIGTERM);
  waitpid(daemon, NULL, 0);
  settle(poll);
  check("2b", avahi_client_get_state(c) == AVAHI_CLIENT_FAILURE, "when it does go, the bus says so");
  avahi_client_free(c);
  avahi_simple_poll_free(poll);
  return summary();
}

/* ---- group ---- */

static int added, refused, said_ok;
static char it_is_a_server;

Server *server;
AvahiServer *avahi_server = (AvahiServer *)&it_is_a_server;

int avahi_server_add_service_strlst(AvahiServer *s, AvahiSEntryGroup *g, AvahiIfIndex interface, AvahiProtocol protocol,
                                    AvahiPublishFlags flags, const char *name, const char *type, const char *domain,
                                    const char *host, uint16_t port, AvahiStringList *txt)
{
  added++;
  return AVAHI_OK;
}
int avahi_server_add_service_subtype(AvahiServer *s, AvahiSEntryGroup *g, AvahiIfIndex interface, AvahiProtocol protocol,
                                     AvahiPublishFlags flags, const char *name, const char *type, const char *domain,
                                     const char *subtype)
{
  added++;
  return AVAHI_OK;
}
DBusHandlerResult avahi_dbus_respond_error(DBusConnection *c, DBusMessage *m, int error, const char *text)
{
  if (error == AVAHI_ERR_TOO_MANY_ENTRIES)
    refused++;
  return DBUS_HANDLER_RESULT_HANDLED;
}
DBusHandlerResult avahi_dbus_respond_ok(DBusConnection *c, DBusMessage *m)
{
  said_ok++;
  return DBUS_HANDLER_RESULT_HANDLED;
}

static void add_service(EntryGroupInfo *group, const char *how, uint32_t flags, int times)
{
  const char *name = "Living room", *type = "_airplay._tcp", *none = "", *subtype = "_video._sub._airplay._tcp";
  int32_t any = -1;
  uint16_t port = 7000;
  added = refused = said_ok = 0;
  for (int n = 0; n < times; n++)
  {
    DBusMessageIter i, a;
    DBusMessage *m = dbus_message_new_method_call(AVAHI_DBUS_NAME, group->path, AVAHI_DBUS_INTERFACE_ENTRY_GROUP, how);
    dbus_message_set_sender(m, group->client->name);
    dbus_message_append_args(m, DBUS_TYPE_INT32, &any, DBUS_TYPE_INT32, &any, DBUS_TYPE_UINT32, &flags, DBUS_TYPE_STRING, &name,
                             DBUS_TYPE_STRING, &type, DBUS_TYPE_STRING, &none, DBUS_TYPE_STRING,
                             strcmp(how, "AddService") ? &subtype : &none, DBUS_TYPE_INVALID);
    if (!strcmp(how, "AddService"))
    {
      dbus_message_append_args(m, DBUS_TYPE_UINT16, &port, DBUS_TYPE_INVALID);
      dbus_message_iter_init_append(m, &i);
      dbus_message_iter_open_container(&i, DBUS_TYPE_ARRAY, "ay", &a);
      dbus_message_iter_close_container(&i, &a);
    }
    dbus_message_set_serial(m, n + 1);
    avahi_dbus_msg_entry_group_impl((DBusConnection *)&it_is_a_server, m, group);
    dbus_message_unref(m);
  }
}

static int group(void)
{
  static Client who = {.name = ":1.7"};
  static Server limits = {.n_entries_per_entry_group_max = 32};
  EntryGroupInfo one = {.client = &who, .path = "/Client7/EntryGroup1"}, two = one, three = one;
  server = &limits;
  add_service(&one, "AddService", 0, 100);
  check("4a", added == 32 && refused == 68 && said_ok == 32, "a group takes 32 services, and refuses the others");
  add_service(&two, "AddService", AVAHI_PUBLISH_UPDATE, 100);
  check("4b", added == 32 && refused == 68 && said_ok == 32, "and the same when each says that it is an update");
  add_service(&three, "AddServiceSubtype", AVAHI_PUBLISH_UPDATE, 100);
  check("4c", added == 32 && refused == 68 && said_ok == 32, "and with the subtypes of a service");
  return summary();
}

int main(int argc, char **argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
  alarm(60);
  return argc == 2 && !strcmp(argv[1], "client") ? client() : group();
}
