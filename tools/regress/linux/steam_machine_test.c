// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// steam_machine_test.c (3.1): the light on the front of the Steam Machine (leds-steam-machine.c, whole) and its HDMI-CEC
// (what linux-9990 changes in cros-ec-cec.c, with cec-notifier.c whole), on made-up ports, DMI and controller. Built by
// steam_machine.py, which gives the parts of the drivers in cec.inc and light.inc. Prints "FAIL: ..." lines, then
// "Checks <n>".
#include "steam_machine_stubs.h"

int said_error, lock_errors, flushed;
static int checks, failures;
static void check(bool ok, const char *what, long got, long want)
{
	checks++;
	if (!ok) {
		failures++;
		printf("FAIL: %s: %ld, not %ld\n", what, got, want);
	}
}
static void is(const char *what, long got, long want)
{
	check(got == want, what, got, want);
}

/* ---- the PC */
static const char *pc_vendor, *pc_product;
bool dmi_match(int slot, const char *what)
{
	return !strcmp(slot == DMI_SYS_VENDOR ? pc_vendor : pc_product, what);
}

/* its ports: those of the light bar, that keep what is written; any other one is not to be touched */
static u8 ports[0x93];
static int written[4096], writes, wrong, taken;
static bool nobody;
u8 inb(int port)
{
	if (port < 0xde8 || port > 0xe7a) {
		wrong++;
		return 0xff;
	}
	return nobody ? 0xff : ports[port - 0xde8];
}
void outb(u8 value, int port)
{
	/* (0xde8 to 0xdee: what its firmware keeps for the next start) */
	if (port < 0xdef || port > 0xe7a) {
		wrong++;
		return;
	}
	ports[port - 0xde8] = value;
	written[writes++ % 4096] = port;
}
bool devm_request_region(struct device *dev, int base, int count, const char *name)
{
	(void)dev, (void)name;
	taken++;
	return base == 0xde8 && count == 0x93;
}

/* ---- the LED class and the platform bus */
static struct led_classdev_mc *led;
static struct platform_driver *driver;
static struct platform_device pdev;
static int probed;
int led_classdev_multicolor_register(struct device *dev, struct led_classdev_mc *mc)
{
	(void)dev;
	led = mc;
	return 0;
}
void led_classdev_multicolor_unregister(struct led_classdev_mc *mc)
{
	/* (as led_classdev_unregister(): off, but for LED_RETAIN_AT_SHUTDOWN) */
	if (!(mc->led_cdev.flags & LED_RETAIN_AT_SHUTDOWN))
		mc->led_cdev.brightness_set_blocking(&mc->led_cdev, LED_OFF);
	led = NULL;
}
int platform_driver_register(struct platform_driver *d) { driver = d; return 0; }
void platform_driver_unregister(struct platform_driver *d) { (void)d; driver = NULL; }
struct platform_device *platform_device_register_simple(const char *name, int id, const void *res, int n)
{
	(void)id, (void)res, (void)n;
	pdev.dev.name = name;
	probed = driver->probe(&pdev);
	return &pdev;
}
void platform_device_unregister(struct platform_device *p)
{
	if (!probed)
		driver->remove(p);
	devices_go();
	p->dev.data = NULL;
}

#include "light.inc"

#define PORT(p) ports[(p) - 0xde8]
static void pulse(void) /* the bar as the PC has it when it starts */
{
	for (int i = 0; i < 0x93; i++)
		ports[i] = (u8)(i * 7 + 1);
	PORT(0xde8) = 0;
	PORT(0xdef) = 1;
	PORT(0xe6c) = 7;	/* an effect that moves */
	PORT(0xe78) = 0x02;	/* the light of the power button */
	PORT(0xe79) = 90;
	writes = wrong = 0;
}
static void set(int brightness)
{
	writes = 0;
	led->led_cdev.brightness = brightness;
	led->led_cdev.brightness_set_blocking(&led->led_cdev, brightness);
}
static int color(int which) /* of the whole bar, or -1 */
{
	for (int i = 0; i < 17; i++)
		if (PORT(0xe39 + 3 * i + which) != PORT(0xe39 + which))
			return -1;
	return PORT(0xe39 + which);
}
static void light(void)
{
	u8 before[0x93];
	ssize_t n;

	/* another PC */
	pulse();
	pc_vendor = "Valve", pc_product = "Jupiter";
	is("a Steam Deck", the_init(), -ENODEV);
	pc_vendor = "Any", pc_product = "Fremont";
	is("a PC of another maker", the_init(), -ENODEV);
	is("... and its ports", writes + wrong + taken, 0);

	pc_vendor = "Valve", pc_product = "Fremont";
	/* nobody answers */
	nobody = true;
	is("no controller: the module stays", the_init(), 0);
	is("no controller: no light", probed, -ENODEV);
	is("no controller: nothing written", writes, 0);
	the_exit();
	nobody = false;

	/* the color of the start: blue, or the owner's */
	memcpy(before, ports, sizeof(ports));
	the_init();
	is("the light is there", probed, 0);
	is("... with the name that Hades looks for", strcmp(led->led_cdev.name, "valve:rgb:status"), 0);
	is("... and nothing written", writes, 0);
	is("the color without one of the owner's: red", led->subled_info[0].intensity, 0);
	is("the color without one of the owner's: blue", led->subled_info[2].intensity, 255);
	the_exit();
	is("nothing written as it goes, if nothing was changed", memcmp(before, ports, sizeof(ports)) || writes, 0);
	PORT(0xde8) = 1, PORT(0xde9) = PORT(0xdea) = PORT(0xdeb) = 0;
	the_init();
	is("a bar that starts dark: blue when it is turned on", led->subled_info[2].intensity, 255);
	the_exit();
	PORT(0xde9) = 200, PORT(0xdea) = 30, PORT(0xdeb) = 4;
	memcpy(before, ports, sizeof(ports));
	the_init();
	is("the owner's color: red", led->subled_info[0].intensity, 200);
	is("the owner's color: green", led->subled_info[1].intensity, 30);
	is("the owner's color: blue", led->subled_info[2].intensity, 4);

	/* on */
	set(55);
	is("on", PORT(0xdef), 1);
	is("steady", PORT(0xe6c), 3);
	is("how bright", PORT(0xe79), 55);
	is("... for the whole bar, and the light of the power button as it was", PORT(0xe78), 0x03);
	is("red on every LED", color(0), 200);
	is("green on every LED", color(1), 30);
	is("blue on every LED", color(2), 4);
	is("the effect stops before the colors are written", written[0], 0xe6c);
	is("the bar is turned on last", written[writes - 1], 0xdef);
	is("what is asked back", led->led_cdev.brightness_get(&led->led_cdev), 55);

	/* off, and on again */
	set(0);
	is("off", PORT(0xdef), 0);
	is("... and nothing else is written", writes, 1);
	is("off, asked back", led->led_cdev.brightness_get(&led->led_cdev), 0);
	led->subled_info[0].intensity = 300;
	set(255);
	is("on again", PORT(0xdef), 1);
	is("a color past the end of the scale", color(0), 255);
	led->subled_info[0].intensity = 200;

	/* given back */
	flushed = 0;
	n = dev_attr_give_back.store(&pdev.dev, &dev_attr_give_back, "1", 1);
	is("give_back takes what is written", n, 1);
	is("... after what waited its turn", flushed, 1);
	is("... and the bar does what it did", memcmp(before, ports, sizeof(ports)), 0);
	writes = 0;
	dev_attr_give_back.store(&pdev.dev, &dev_attr_give_back, "1", 1);
	is("given back twice", writes, 0);
	is("the directory of the device has it", strcmp(driver->driver.dev_groups[0]->attrs[0]->name, "give_back"), 0);

	/* the PC sleeps, and its controller draws again */
	driver->driver.pm->resume(&pdev.dev);
	is("it was left to the PC: nothing after the sleep", writes, 0);
	set(20);
	PORT(0xe6c) = 7, PORT(0xe79) = 90;
	driver->driver.pm->resume(&pdev.dev);
	is("steady again after the sleep", PORT(0xe6c), 3);
	is("as bright as before it", PORT(0xe79), 20);
	set(0);
	PORT(0xdef) = 1;
	driver->driver.pm->resume(&pdev.dev);
	is("off again after the sleep", PORT(0xdef), 0);

	/* the module goes */
	the_exit();
	is("left as it was found", memcmp(before, ports, sizeof(ports)), 0);

	/* a bar that was off when Hades came */
	pulse();
	PORT(0xdef) = 0;
	memcpy(before, ports, sizeof(ports));
	the_init();
	set(80);
	writes = 0;
	the_exit();
	is("a bar that was off goes back to off", memcmp(before, ports, sizeof(ports)), 0);
	is("... and is dark while it is written", written[0], 0xdef);
	is("a port that is not the bar's, or that the PC keeps", wrong, 0);
}

/* ---- HDMI-CEC: what the drivers use of Linux, and the controller of the PC with its messages */
#define CEC_MAX_MSG_SIZE 16
#define CEC_PHYS_ADDR_INVALID 0xffff
#define EC_CEC_MAX_PORTS 16
#define EC_CMD_CEC_READ_MSG 0x00B9
#define CEC_CAP_DEFAULTS 1
#define CEC_CAP_CONNECTOR_INFO 2
#define EDID_LENGTH 128
#define EPROBE_DEFER 517
#define ENOTSUPP 524
struct cec_msg { u32 len; u8 msg[CEC_MAX_MSG_SIZE]; };
struct cec_connector_info { int connector; };
struct cec_notifier;
struct cec_adapter {
	bool adap_controls_phys_addr, registered;
	u16 phys_addr;
	struct cec_connector_info conn_info;
	struct cec_notifier *notifier;
	int received, length[64], first[64];
};
struct cec_adap_ops { int none; };
struct edid { u8 extensions; };
struct notifier_block { int none; };
struct cros_ec_device { struct device *dev; };
struct ec_params_cec_read { u8 port; };
struct ec_response_cec_read { u8 msg_len; u8 msg[CEC_MAX_MSG_SIZE]; };
struct bus_type { int none; };
static struct bus_type pci_bus_type;
static struct device the_card;
static const struct cec_adap_ops cros_ec_cec_ops;
static struct cec_adapter adapters[3];
static int nb_adapters;

static void cec_received_msg(struct cec_adapter *a, struct cec_msg *msg)
{
	a->length[a->received % 64] = msg->len;
	a->first[a->received++ % 64] = msg->msg[0];
}
static void cec_s_phys_addr(struct cec_adapter *a, u16 to, bool block) { (void)block; a->phys_addr = to; }
static void cec_phys_addr_invalidate(struct cec_adapter *a) { a->phys_addr = CEC_PHYS_ADDR_INVALID; }
static void cec_s_conn_info(struct cec_adapter *a, const struct cec_connector_info *info)
{
	a->conn_info = info ? *info : (struct cec_connector_info){ 0 };
}
static u16 cec_get_edid_phys_addr(const u8 *edid, unsigned int size, unsigned int *offset)
{
	(void)edid, (void)size, (void)offset;
	return 0x2000;
}
static struct cec_adapter *cec_allocate_adapter(const struct cec_adap_ops *ops, void *priv, const char *name, u32 caps, u8 las)
{
	(void)ops, (void)priv, (void)name, (void)caps, (void)las;
	adapters[nb_adapters] = (struct cec_adapter){ .phys_addr = CEC_PHYS_ADDR_INVALID };
	return &adapters[nb_adapters++];
}
static int cec_register_adapter(struct cec_adapter *a, struct device *dev) { (void)dev; a->registered = true; return 0; }
static void cec_delete_adapter(struct cec_adapter *a) { (void)a; nb_adapters--; }
static char asked_for[16];
static struct device *bus_find_device_by_name(struct bus_type *bus, struct device *start, const char *name)
{
	(void)bus, (void)start;
	snprintf(asked_for, sizeof(asked_for), "%s", name);
	return &the_card;
}
static void put_device(struct device *d) { (void)d; }

static int waiting, given, asked;
static bool silent;
static int cros_ec_cmd(struct cros_ec_device *ec, unsigned int version, int command, const void *out, size_t outsize,
		       void *in, size_t insize)
{
	struct ec_response_cec_read *answer = in;

	(void)ec, (void)out, (void)outsize, (void)insize;
	asked++;
	if (version || command != EC_CMD_CEC_READ_MSG || silent)
		return -EIO;
	if (given == waiting)
		return -ENODATA; /* (EC_RES_UNAVAILABLE) */
	memset(answer->msg, given % 64 + 1, sizeof(answer->msg));
	answer->msg_len = 2 + given++ % 3;
	return sizeof(*answer);
}

#include "notifier.inc"
#include "cec.inc"

static void cec(void)
{
	static struct device ec_dev;
	struct cros_ec_device ec = { .dev = &ec_dev };
	const struct cec_connector_info card = { .connector = 77 };
	const struct edid edid = { .extensions = 1 };
	const char *const *conns;
	struct device *found;

	/* the card and the CEC of the Steam Machine, in both orders. amdgpu gives its output no name */
	pc_vendor = "Valve", pc_product = "Fremont";
	for (int cec_first = 0; cec_first < 2; cec_first++) {
		struct cros_ec_cec *data = calloc(1, sizeof(*data));
		struct cec_notifier *of_the_card = NULL;

		nb_adapters = 0;
		data->cros_ec = &ec;
		conns = port_b_conns;
		found = cros_ec_cec_find_hdmi_dev(&ec_dev, &conns);
		is("the Steam Machine is known", found == &the_card, 1);
		is("... by the place of its card", strcmp(asked_for, "0000:03:00.0"), 0);
		if (!cec_first) {
			of_the_card = cec_notifier_conn_register(&the_card, NULL, &card);
			cec_notifier_set_phys_addr_from_edid(of_the_card, &edid);
		}
		is("its CEC is there", cros_ec_cec_init_port(&ec_dev, data, 0, found, conns), 0);
		if (cec_first) {
			is("no place in the TV before the card says it", adapters[0].phys_addr, CEC_PHYS_ADDR_INVALID);
			of_the_card = cec_notifier_conn_register(&the_card, NULL, &card);
			cec_notifier_set_phys_addr_from_edid(of_the_card, &edid);
		}
		is(cec_first ? "its place in the TV, the CEC first" : "its place in the TV, the card first",
		   adapters[0].phys_addr, 0x2000);
		is("... and its output", adapters[0].conn_info.connector, 77);
		is("a second port, of a PC that has one output", cros_ec_cec_init_port(&ec_dev, data, 1, found, conns), -ENODEV);
		cec_notifier_conn_unregister(of_the_card);
		is("the card goes, and its place with it", adapters[0].phys_addr, CEC_PHYS_ADDR_INVALID);
		cec_notifier_cec_adap_unregister(data->ports[0]->notify, data->ports[0]->adap);
		devices_go();
		free(data);
	}
	is("nothing is left of them", cec_notifiers.next == &cec_notifiers, 1);

	/* the PCs that Linux knew, as before */
	{
		struct cros_ec_cec *data = calloc(1, sizeof(*data));
		struct cec_notifier *b, *d;

		nb_adapters = 0;
		data->cros_ec = &ec;
		pc_vendor = "Google", pc_product = "Dibbi";
		found = cros_ec_cec_find_hdmi_dev(&ec_dev, &conns);
		is("a Chromebox", strcmp(asked_for, "0000:00:02.0"), 0);
		d = cec_notifier_conn_register(&the_card, "Port D", &card);
		b = cec_notifier_conn_register(&the_card, "Port B", &card);
		is("its first output", cros_ec_cec_init_port(&ec_dev, data, 0, found, conns), 0);
		is("its second output", cros_ec_cec_init_port(&ec_dev, data, 1, found, conns), 0);
		cec_notifier_set_phys_addr(b, 0x3000);
		is("each with its own place: the second", adapters[1].phys_addr, 0x3000);
		is("each with its own place: the first", adapters[0].phys_addr, CEC_PHYS_ADDR_INVALID);
		is("a third one, that it has not", cros_ec_cec_init_port(&ec_dev, data, 2, found, conns), -ENODEV);
		for (int i = 0; i < 2; i++)
			cec_notifier_cec_adap_unregister(data->ports[i]->notify, data->ports[i]->adap);
		devices_go();
		cec_notifier_conn_unregister(b);
		cec_notifier_conn_unregister(d);
		free(data);
	}
	pc_vendor = "Any", pc_product = "PC";
	is("any other PC", PTR_ERR(cros_ec_cec_find_hdmi_dev(&ec_dev, &conns)), -ENODEV);

	/* the messages that wait in the controller when it says that there are some */
	{
		struct cros_ec_cec data = { .cros_ec = &ec };
		static struct cec_adapter adapter;
		struct cros_ec_cec_port port = { .adap = &adapter, .cros_ec_cec = &data };
		static const int many[] = { 1, 2, 5, 15, 40 };

		for (size_t i = 0; i < ARRAY_SIZE(many); i++) {
			char what[80];
			int whole = 0;

			waiting = many[i];
			given = asked = said_error = adapter.received = 0;
			cros_ec_cec_read_message(&port);
			snprintf(what, sizeof(what), "%d messages that waited: those that arrive", many[i]);
			is(what, adapter.received, min(many[i], 16));
			for (int n = 0; n < adapter.received; n++)
				whole += adapter.length[n] == 2 + n % 3 && adapter.first[n] == n + 1;
			is("... whole, and in their order", whole, adapter.received);
			is("... and no error said", said_error, 0);
		}
		silent = true;
		asked = said_error = adapter.received = 0;
		cros_ec_cec_read_message(&port);
		is("a controller that does not answer is said", said_error, 1);
		is("... and asked once", asked, 1);
	}
}

int main(void)
{
	light();
	cec();
	is("each lock taken and let go of once", lock_errors, 0);
	printf("Checks %d\n", checks);
	return failures ? 1 : 0;
}
