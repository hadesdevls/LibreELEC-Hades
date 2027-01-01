// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The channel that a MediaTek MT7921, MT7922 or MT7925 keeps for a join (its ROC), with the functions of the
// driver (roc.inc) over a firmware of the test, in the order in which mac80211 calls them: on a network without
// a password the station is authorized before mgd_complete_tx(). See join_roc.py.
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
#define HZ 1000
#define jiffies_to_msecs(j) (j)
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#include <stddef.h>

enum { MT76_STATE_ROC = 3 };
enum { NL80211_IFTYPE_STATION = 2, NL80211_IFTYPE_AP = 3 };
enum { IEEE80211_STYPE_ASSOC_REQ = 0x00, IEEE80211_STYPE_REASSOC_REQ = 0x20, IEEE80211_STYPE_AUTH = 0xb0,
       IEEE80211_STYPE_DEAUTH = 0xc0 };
enum { MT7921_ROC_REQ_JOIN, MT7921_ROC_REQ_ROC };
enum { MT7925_ROC_REQ_JOIN, MT7925_ROC_REQ_ROC };
#define mt7921_roc_req roc_req
#define mt7925_roc_req roc_req
enum roc_req { ROC_REQ };
enum mt76_sta_event { MT76_STA_EVENT_ASSOC, MT76_STA_EVENT_AUTHORIZE, MT76_STA_EVENT_DISASSOC };
#define IEEE80211_IFACE_ITER_RESUME_ALL 0

struct ieee80211_channel { int n; };
struct ctx { struct { struct ieee80211_channel *chan; } def; };
struct work_struct { bool queued; };
struct timer_list { bool on; };
struct mt76_phy { unsigned long state; void *hw; };
struct mt792x_dev;
struct mt792x_phy {
	struct mt76_phy *mt76;
	struct mt792x_dev *dev;
	struct work_struct roc_work;
	struct timer_list roc_timer;
	int roc_wait;
	u8 roc_token_id;
	bool roc_grant;
};
struct mt792x_bss_conf { struct { struct ctx *ctx; } mt76; };
struct mt792x_vif { struct mt792x_bss_conf bss_conf; struct mt792x_phy *phy; bool roc_join_held; };
struct mt792x_dev { struct mt792x_phy phy; };
struct ieee80211_hw { struct mt792x_dev *dev; };
struct ieee80211_vif { int type; bool mld; void *drv_priv; };
struct ieee80211_sta { bool tdls; };
struct ieee80211_prep_tx_info { u16 duration, subtype; u8 success; int link_id; };

static struct mt76_phy mphy;
static struct mt792x_dev dev = { .phy = { .mt76 = &mphy, .dev = &dev } };
static struct ieee80211_channel channel = { 36 };
static struct ctx chanctx = { { &channel } };
static struct mt792x_vif mvif = { .phy = &dev.phy };
static struct ieee80211_vif vif = { NL80211_IFTYPE_STATION, false, &mvif };
static struct ieee80211_hw hw = { &dev };

// the firmware: the ROC that it has (0: none), and what the kernel was told of one that ended
static int firmware, told, checks, failed, held;
static void (*meanwhile)(void);

static bool test_and_set_bit(int n, unsigned long *w) { bool b = *w >> n & 1; *w |= 1ul << n; return b; }
static bool test_and_clear_bit(int n, unsigned long *w) { bool b = *w >> n & 1; *w &= ~(1ul << n); return b; }
static void clear_bit(int n, unsigned long *w) { *w &= ~(1ul << n); }
static bool ieee80211_vif_is_mld(struct ieee80211_vif *v) { return v->mld; }
static struct mt792x_dev *mt792x_hw_dev(struct ieee80211_hw *h) { return h->dev; }
static void mt792x_mutex_acquire(struct mt792x_dev *d)
{
	void (*f)(void) = meanwhile;

	(void)d;
	meanwhile = NULL;
	if (f)
		f();
	if (held++)
		{ printf("FAILED the mutex taken twice\n"); failed++; }
}
static void mt792x_mutex_release(struct mt792x_dev *d) { (void)d; held--; }
static void timer_delete_sync(struct timer_list *t) { t->on = false; }
static void cancel_work_sync(struct work_struct *w)
{
	if (held)
		{ printf("FAILED the work waited for with the mutex held\n"); failed++; }
	w->queued = false;
}
static void ieee80211_remain_on_channel_expired(void *h) { (void)h; told++; }
static void ieee80211_iterate_active_interfaces(void *h, int f, void (*it)(void *, u8 *, struct ieee80211_vif *), void *p)
{
	(void)h; (void)f;
	it(p, NULL, &vif);
}
static int set_roc_fw(struct mt792x_phy *phy, int token)
{
	firmware = token;
	phy->roc_grant = true;
	phy->roc_timer.on = true;
	return 0;
}
static int abort_roc_fw(int token) { if (firmware == token) firmware = 0; return 0; }
#define mt7921_mcu_set_roc(phy, vif, chan, duration, type, token) set_roc_fw(phy, token)
#define mt7925_mcu_set_roc(phy, conf, chan, duration, type, token) set_roc_fw(phy, token)
#define mt7921_mcu_abort_roc(phy, vif, token) ((void)(vif), abort_roc_fw(token))
#define mt7925_mcu_abort_roc(phy, conf, token) ((void)(conf), abort_roc_fw(token))
#define wait_event_timeout(q, c, t) (c)

#include "roc.inc"

static void sta_event(enum mt76_sta_event ev)
{
	struct ieee80211_sta one = { false }, *sta = &one;
	struct mt792x_vif *mvif = vif.drv_priv;
#include "event.inc"
}

static void Check(bool good, const char *what)
{
	checks++;
	if (!good) {
		failed++;
		printf("FAILED " DRIVER ": %s\n", what);
	}
}

static void prepare(u16 subtype) { struct ieee80211_prep_tx_info i = { .subtype = subtype }; PREPARE(&hw, &vif, &i); }
static void complete(u16 subtype, u8 good) { struct ieee80211_prep_tx_info i = { .subtype = subtype, .success = good }; COMPLETE(&hw, &vif, &i); }
static void expire(void) { if (dev.phy.roc_timer.on) { dev.phy.roc_timer.on = false; dev.phy.roc_work.queued = true; } }
static void worker(void) { if (dev.phy.roc_work.queued) { dev.phy.roc_work.queued = false; WORK(&dev.phy.roc_work); } }
static bool on(void) { return mphy.state >> MT76_STATE_ROC & 1; }
static void idle(void)
{
	memset(&mphy, 0, sizeof(mphy));
	dev.phy.roc_work.queued = dev.phy.roc_timer.on = false;
	firmware = told = 0;
	mvif.roc_join_held = false;
	mvif.bss_conf.mt76.ctx = &chanctx;
	vif.type = NL80211_IFTYPE_STATION;
	vif.mld = false;
}
static int another(void)
{
	int err;

	mt792x_mutex_acquire(&dev);
	err = SET_ROC(&dev.phy, CONF, &channel, 100, ROC_REQ);
	mt792x_mutex_release(&dev);
	return err;
}
static void auth(void) { prepare(IEEE80211_STYPE_AUTH); complete(IEEE80211_STYPE_AUTH, 1); }

static int second;
static void a_new_join(void) { prepare(IEEE80211_STYPE_ASSOC_REQ); second = firmware; }

int main(void)
{
	for (int re = 0; re < 2; re++) {
		const u16 join = re ? IEEE80211_STYPE_REASSOC_REQ : IEEE80211_STYPE_ASSOC_REQ;

		idle();
		prepare(IEEE80211_STYPE_AUTH);
		Check(on() && firmware && !mvif.roc_join_held, "the authentication has the channel, not kept");
		complete(IEEE80211_STYPE_AUTH, 1);
		Check(!on() && !firmware, "and gives it back");

		/* without a password: authorized inside the answer to the association */
		prepare(join);
		Check(on() && firmware, "the join has the channel");
		sta_event(MT76_STA_EVENT_ASSOC);
		Check(on() && firmware, "associated, it is still kept");
		sta_event(MT76_STA_EVENT_AUTHORIZE);
		Check(!on() && !firmware, "no password: given back as the station is authorized");
		complete(join, 1);
		Check(!on() && !firmware && !mvif.roc_join_held, "no password: and not said to be kept afterwards");
		Check(!another() && on(), "no password: the channel can be asked for by another");
		sta_event(MT76_STA_EVENT_DISASSOC);
		Check(on() && firmware, "no password: leaving the network does not end what another has");

		/* with one: authorized after the handshake */
		idle();
		auth();
		prepare(join);
		sta_event(MT76_STA_EVENT_ASSOC);
		complete(join, 1);
		Check(on() && firmware && mvif.roc_join_held, "a password: kept over the handshake");
		sta_event(MT76_STA_EVENT_AUTHORIZE);
		Check(!on() && !firmware && !mvif.roc_join_held, "a password: given back once authorized");

		/* ... or never */
		prepare(join);
		complete(join, 1);
		sta_event(MT76_STA_EVENT_DISASSOC);
		Check(!on() && !firmware && !mvif.roc_join_held, "a wrong password: given back as the station leaves");

		/* asked again, as mac80211 does where there is no answer */
		idle();
		prepare(join);
		prepare(join);
		complete(join, 1);
		Check(on() && mvif.roc_join_held, "asked twice: kept");
		sta_event(MT76_STA_EVENT_AUTHORIZE);
		Check(!on() && !firmware, "asked twice: given back");

		/* refused */
		idle();
		prepare(join);
		complete(join, 0);
		Check(!on() && !firmware && !mvif.roc_join_held, "refused: given back");

		/* a handshake longer than the time asked for */
		idle();
		prepare(join);
		complete(join, 1);
		expire();
		worker();
		Check(!on() && !firmware && !mvif.roc_join_held && told == 1, "over its time: it ends by itself");
		Check(!another() && firmware, "over its time: another has the channel");
		sta_event(MT76_STA_EVENT_AUTHORIZE);
		Check(on() && firmware, "over its time: authorized late, what another has does not end");

		/* the channel is another's */
		idle();
		Check(!another(), "another's: it has the channel");
		prepare(join);
		complete(join, 1);
		sta_event(MT76_STA_EVENT_AUTHORIZE);
		Check(on() && firmware, "another's: the join does not end it");
	}

	/* a frame that is no join */
	idle();
	prepare(IEEE80211_STYPE_ASSOC_REQ);
	complete(IEEE80211_STYPE_ASSOC_REQ, 1);
	prepare(IEEE80211_STYPE_DEAUTH);
	complete(IEEE80211_STYPE_DEAUTH, 1);
	Check(!on() && !firmware && !mvif.roc_join_held, "leaving: given back");
	idle();
	vif.type = NL80211_IFTYPE_AP;
	prepare(IEEE80211_STYPE_ASSOC_REQ);
	complete(IEEE80211_STYPE_ASSOC_REQ, 1);
	Check(!on() && !firmware, "not a station: given back");
	if (MLO) {
		idle();
		vif.mld = true;
		prepare(IEEE80211_STYPE_ASSOC_REQ);
		Check(on() && !mvif.roc_join_held, "MLD: the channel, not kept");
		complete(IEEE80211_STYPE_ASSOC_REQ, 1);
		Check(!on() && !firmware, "MLD: given back before the links are set");
	}

	/* a new join while the work of an earlier one that ended is about to run */
	idle();
	prepare(IEEE80211_STYPE_ASSOC_REQ);
	expire();
	second = 0;
	meanwhile = a_new_join;
	dev.phy.roc_work.queued = false;
	const int first = firmware;
	WORK(&dev.phy.roc_work);
	Check(second == first || firmware == second, "the end of an earlier one does not take the channel of a new join");
	Check(!held, "the mutex given back");

	printf("checks %d failed %d\n", checks, failed);
	return failed != 0;
}
