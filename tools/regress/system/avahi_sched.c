/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 LibreELEC Hades */
/* The lists of avahi-core/query-sched.c and response-sched.c against one datagram with
 * thousands of distinct entries (https://github.com/avahi/avahi/issues/1044), and what they
 * have to go on doing: a question or an answer that somebody else has just sent is not sent
 * again. Built with the two source files of the patched package included as they are. */
#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int good, bad;
static unsigned sent;
#define CHECK(c, ...) do { int ok_ = !!(c); printf("  %s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (ok_) good++; else bad++; } while (0)

#define elapse_callback query_elapse_callback
#define job_new query_job_new
#define job_free query_job_free
#define job_set_elapse_time query_job_set_elapse_time
#define job_mark_done query_job_mark_done
#define find_scheduled_job query_find_scheduled_job
#define find_history_job query_find_history_job
#include "query-sched.c"
#undef elapse_callback
#undef job_new
#undef job_free
#undef job_set_elapse_time
#undef job_mark_done
#undef find_scheduled_job
#undef find_history_job
#include "response-sched.c"

struct AvahiTimeEvent { AvahiTimeEventCallback cb; void *data; };
AvahiTimeEvent *avahi_time_event_new(AvahiTimeEventQueue *q, const struct timeval *tv, AvahiTimeEventCallback cb, void *data) {
    AvahiTimeEvent *e = malloc(sizeof *e); (void) q; (void) tv; e->cb = cb; e->data = data; return e; }
void avahi_time_event_free(AvahiTimeEvent *e) { free(e); }
void avahi_time_event_update(AvahiTimeEvent *e, const struct timeval *tv) { (void) e; (void) tv; }
void avahi_interface_send_packet(AvahiInterface *i, AvahiDnsPacket *p) { (void) i; (void) p; sent++; }
void avahi_interface_send_packet_unicast(AvahiInterface *i, AvahiDnsPacket *p, const AvahiAddress *a, uint16_t port) { (void) i; (void) p; (void) a; (void) port; sent++; }
void* avahi_cache_walk(AvahiCache *c, AvahiKey *k, AvahiCacheWalkCallback cb, void *u) { (void) c; (void) k; (void) cb; (void) u; return NULL; }
int avahi_cache_entry_half_ttl(AvahiCache *c, AvahiCacheEntry *e) { (void) c; (void) e; return 0; }
void avahi_server_enumerate_aux_records(AvahiServer *s, AvahiInterface *i, AvahiRecord *r, void (*cb)(AvahiServer *s, AvahiRecord *r, int flush_cache, void* userdata), void* u) { (void) s; (void) i; (void) r; (void) cb; (void) u; }

static double now(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static AvahiKey *key(unsigned n) { char s[32]; snprintf(s, sizeof s, "%x.local", n); return avahi_key_new(s, AVAHI_DNS_CLASS_IN, AVAHI_DNS_TYPE_A); }
static AvahiRecord *rec(unsigned n) { char s[32]; snprintf(s, sizeof s, "%x.local", n); AvahiRecord *r = avahi_record_new_full(s, AVAHI_DNS_CLASS_IN, AVAHI_DNS_TYPE_A, 120); r->data.a.address.address = n; return r; }

int main(int argc, char *argv[]) {
    enum { N = 4000 };
    double budget = argc > 1 ? atof(argv[1]) : 60, t;
    AvahiServer server = { 0 }; AvahiInterfaceMonitor mon = { 0 }; AvahiHwInterface hw = { 0 }; AvahiInterface i = { 0 };
    AvahiAddress who = { .proto = AVAHI_PROTO_INET }, other = who; AvahiKey *k[N]; AvahiRecord *r[N], *mine;
    who.data.ipv4.address = 1; other.data.ipv4.address = 2; mon.server = &server; hw.mtu = 1500; i.monitor = &mon; i.hardware = &hw;
    AvahiQueryScheduler *q = avahi_query_scheduler_new(&i); AvahiResponseScheduler *s = avahi_response_scheduler_new(&i);
    for (unsigned n = 0; n < N; n++) { k[n] = key(n); r[n] = rec(n); }

    /* what the lists are for */
    avahi_query_scheduler_incoming(q, k[7]);
    CHECK(avahi_query_scheduler_post(q, k[7], 1, NULL) == 0 && !q->jobs, "1 a question just asked by another is not asked");
    CHECK(avahi_query_scheduler_post(q, k[8], 0, NULL) == 1 && q->jobs, "2 one that nobody asked is");
    avahi_query_scheduler_incoming(q, k[8]);
    CHECK(!q->jobs, "3 a question that waits is dropped when another asks it");
    avahi_response_scheduler_incoming(s, r[7], 0);
    CHECK(avahi_response_scheduler_post(s, r[7], 0, NULL, 1) == 0 && !s->jobs, "4 an answer just given by another is not given");
    avahi_response_scheduler_suppress(s, r[9], &who);
    CHECK(avahi_response_scheduler_post(s, r[9], 0, &who, 1) == 0 && !s->jobs, "5 an answer that the asker knows is not given to it");
    CHECK(avahi_response_scheduler_post(s, r[9], 0, &other, 1) == 1 && s->jobs, "6 and is given to another");
    avahi_query_scheduler_clear(q); avahi_response_scheduler_clear(s);

    /* one datagram of 60 KB */
    t = now(); for (unsigned n = 0; n < N; n++) avahi_query_scheduler_incoming(q, k[n]); t = now() - t;
    CHECK(t < budget, "7a %d questions: %.1f ms", N, t);
    t = now(); for (unsigned n = 0; n < N; n++) avahi_response_scheduler_incoming(s, r[n], 0); t = now() - t;
    CHECK(t < budget, "7b %d answers: %.1f ms", N, t);
    t = now(); for (unsigned n = 0; n < N; n++) avahi_response_scheduler_suppress(s, r[n], &who); t = now() - t;
    CHECK(t < budget, "7c %d known answers: %.1f ms", N, t);

    /* with the lists full, ours still goes out, once, and is remembered */
    mine = rec(N + 1); sent = 0;
    CHECK(avahi_response_scheduler_post(s, mine, 0, NULL, 1) == 1, "8 an answer of ours is scheduled with the lists full");
    avahi_response_scheduler_force(s);
    CHECK(sent == 1 && avahi_response_scheduler_post(s, mine, 0, NULL, 1) == 0, "9 it is sent, and not again within its time");
    avahi_record_unref(mine);
    avahi_query_scheduler_free(q); avahi_response_scheduler_free(s);
    for (unsigned n = 0; n < N; n++) { avahi_key_unref(k[n]); avahi_record_unref(r[n]); }
    printf("AVAHI: %d checks passed, %d failed\n", good, bad);
    return !!bad;
}
