// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The display codec of an Intel chipset that does not answer (linux-9843) and the link at the shutdown of a virtual
 * machine (linux-9844): the functions of the patched sound/hda/controllers/intel.c (driver.inc) on a model of the
 * controller, its two links and the codecs behind them. What brings a stuck codec back is given to each case.
 * Prints a FAIL line for each check that fails and the number of checks; exit 1 when one failed.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
#define __iomem
#define BIT(n) (1UL << (n))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define AZX_REG_ML_MLCD 0x04
#define AZX_ML_BASE 0x40
#define AZX_ML_INTERVAL 0x40
#define AZX_REG_ML_LCAP 0x00
#define AZX_REG_ML_LCTL 0x04
#define AZX_ML_HDA_LCAP_ALT BIT(28)
#define AZX_ML_LCTL_CPA BIT(23)
#define AZX_ML_LCTL_SPA BIT(16)
#define X86_FEATURE_HYPERVISOR 1
#define PCI_D0 0
#define PCI_D3hot 3
enum { AZX_DRIVER_ICH, AZX_DRIVER_PCH, AZX_DRIVER_SKL };

struct pci_dev { bool in_gpu; int state, saved; };
struct hdac_bus { unsigned long codec_mask, codec_powered; void *audio_component; char *mlcap; };
struct card { int *dev; };
struct azx { int driver_type; int codec_probe_mask; struct pci_dev *pci; struct hdac_bus bus; struct card *card; };
static struct hdac_bus *azx_bus(struct azx *chip) { return &chip->bus; }
#define HDA_CONTROLLER_IN_GPU(p) ((p)->in_gpu)

/* the model */
enum { ANSWERS, NEEDS_POWER, NEEDS_LINK, NEEDS_D3, NEVER };
static struct {
	int need;		/* what a stuck display codec needs */
	bool analog, display;	/* the codecs that there are */
	int analog_resets;	/* the analog codec answers this many resets (-1: all) */
	int address;		/* of the display codec */
	bool power, running, chip_init;
	bool power_off_in_reset, link_was_down, was_d3, alt_touched, d3_running, link_down_in_reset;
	int resets, power_offs, on, inits;
	bool guest;
	u32 lctl[3], lcap[3], mlcd;
	char regs[0x200];
} hw;
static char log_[1000];

static int dev_info_(int *d, const char *fmt, ...)
{
	va_list ap; size_t n = strlen(log_);
	(void)d; va_start(ap, fmt); vsnprintf(log_ + n, sizeof(log_) - n, fmt, ap); va_end(ap);
	return 0;
}
#define dev_info(d, ...) dev_info_(d, "info: " __VA_ARGS__)
#define dev_warn(d, ...) dev_info_(d, "warn: " __VA_ARGS__)
static bool boot_cpu_has(int f) { return f == X86_FEATURE_HYPERVISOR && hw.guest; }
static void udelay(int n) { (void)n; }
static void msleep(int n) { (void)n; }
static void usleep_range(int a, int b) { (void)a; (void)b; }
static u32 readl(const void *p)
{
	long o = (const char *)p - hw.regs;
	int i = (o - AZX_ML_BASE) / AZX_ML_INTERVAL;
	if (o == AZX_REG_ML_MLCD) return hw.mlcd;
	if (o < AZX_ML_BASE || i > 2) return ~0u;
	return (o - AZX_ML_BASE) % AZX_ML_INTERVAL == AZX_REG_ML_LCTL ? hw.lctl[i] : hw.lcap[i];
}
static void writel(u32 v, void *p)
{
	long o = (char *)p - hw.regs;
	int i = (o - AZX_ML_BASE) / AZX_ML_INTERVAL;
	if (hw.lcap[i] & AZX_ML_HDA_LCAP_ALT) hw.alt_touched = true;
	if (!hw.running) { hw.link_down_in_reset = true; return; }
	/* the power of the link follows what was asked for */
	hw.lctl[i] = (v & ~AZX_ML_LCTL_CPA) | (v & AZX_ML_LCTL_SPA ? AZX_ML_LCTL_CPA : 0);
	if (i == 1 && !(v & AZX_ML_LCTL_SPA)) hw.link_was_down = true;
}
static void azx_stop_chip(struct azx *chip) { (void)chip; hw.chip_init = false; }
static void azx_enter_link_reset(struct azx *chip) { (void)chip; hw.running = false; }
static void display_power(struct azx *chip, bool on)
{
	(void)chip;
	hw.on += on ? 1 : -1;
	hw.power = hw.on > 0;
	if (!hw.power) { hw.power_offs++; if (!hw.running) hw.power_off_in_reset = true; }
}
static void pci_save_state(struct pci_dev *p) { p->saved++; }
static void pci_restore_state(struct pci_dev *p) { p->saved--; }
static void pci_set_power_state(struct pci_dev *p, int s)
{
	if (s == PCI_D3hot) { hw.was_d3 = true; if (hw.running) hw.d3_running = true; }
	p->state = s;
}
static void azx_init_pci(struct azx *chip) { (void)chip; hw.inits++; }
static void hda_intel_init_chip(struct azx *chip, bool full)
{
	unsigned long mask = 0;
	int i;

	(void)full;
	if (hw.chip_init) return;	/* as snd_hdac_bus_init_chip() */
	hw.resets++;
	for (i = 0; i < 3; i++) hw.lctl[i] |= AZX_ML_LCTL_SPA | AZX_ML_LCTL_CPA;
	hw.running = true; hw.chip_init = true;
	if (hw.need == NEEDS_POWER && hw.power_off_in_reset) hw.need = ANSWERS;
	if (hw.need == NEEDS_LINK && hw.link_was_down && hw.power_off_in_reset) hw.need = ANSWERS;
	if (hw.need == NEEDS_D3 && hw.was_d3 && chip->pci->state == PCI_D0) hw.need = ANSWERS;
	hw.power_off_in_reset = hw.link_was_down = false;
	if (hw.analog && (hw.analog_resets < 0 || hw.resets <= hw.analog_resets)) mask |= BIT(0);
	if (hw.display && hw.need == ANSWERS && hw.power) mask |= BIT(hw.address);
	if (!chip->bus.codec_mask) chip->bus.codec_mask = mask;	/* as snd_hdac_bus_reset_link() */
}

#include "driver.inc"

static int checks, bad;
static const char *name;
static void check(const char *what, long got, long want)
{
	checks++;
	if (got != want) { bad++; printf("FAIL %s: %s (%ld, not %ld)\n", name, what, got, want); }
}

static struct pci_dev pci;
static struct card card;
static struct azx chip;

static void start(const char *n, int need, bool analog, bool display)
{
	name = n;
	memset(&hw, 0, sizeof(hw)); memset(&chip, 0, sizeof(chip)); memset(&pci, 0, sizeof(pci)); log_[0] = 0;
	hw.need = need; hw.analog = analog; hw.display = display; hw.address = 2; hw.analog_resets = -1;
	hw.lcap[2] = AZX_ML_HDA_LCAP_ALT; hw.mlcd = 2;
	for (int i = 0; i < 3; i++) hw.lctl[i] = AZX_ML_LCTL_SPA | AZX_ML_LCTL_CPA;
	chip.driver_type = AZX_DRIVER_SKL; chip.codec_probe_mask = -1; chip.pci = &pci; chip.card = &card;
	chip.bus.audio_component = &hw; chip.bus.mlcap = hw.regs;
}
/* what azx_first_init() does */
static void probe(void)
{
	display_power(&chip, true);
	hda_intel_init_chip(&chip, true);
	if (azx_display_codec_missing(&chip))
		azx_wake_display_codec(&chip);
}
static void sound_state(void)
{
	check("the display has its power, once", hw.on, 1);
	check("the controller runs", hw.running && hw.chip_init, 1);
	check("the device is in D0", pci.state, PCI_D0);
	check("its state was given back as often as it was kept", pci.saved, 0);
	check("a link of another kind is left alone", hw.alt_touched, 0);
	check("no link is powered down while it is in reset", hw.link_down_in_reset, 0);
	check("no D3 with the link running", hw.d3_running, 0);
}
static void expect(unsigned long mask, int resets, const char *said)
{
	probe();
	check("the codecs", chip.bus.codec_mask, mask);
	check("resets of the link", hw.resets, resets);
	check("what is said", said ? strstr(log_, said) != NULL : log_[0] == 0, 1);
	sound_state();
}

int main(void)
{
	start("it answers", ANSWERS, true, true); expect(5, 1, NULL);
	start("power", NEEDS_POWER, false, true); expect(4, 2, "does since its power was taken away");
	start("link", NEEDS_LINK, false, true); expect(4, 3, "does since its link was powered down");
	start("D3", NEEDS_D3, false, true); expect(4, 4, "does since the controller was in D3");
	check("the PCI registers are set again after D3", hw.inits, 1);
	start("never", NEVER, false, true); expect(0, 4, "warn: the codec of the display does not answer");
	start("analog", NEEDS_LINK, true, true); expect(5, 3, "does since its link was powered down");
	start("analog, never", NEVER, true, true); expect(1, 4, "warn: the codec of the display does not answer");
	start("analog lost on the way", NEVER, true, true); hw.analog_resets = 1; expect(1, 4, "warn: ");
	start("no links to power down", NEEDS_D3, false, true); chip.bus.mlcap = NULL; expect(4, 4, "in D3");
	start("no registers of the links", NEEDS_D3, false, true); hw.mlcd = ~0u; expect(4, 4, "in D3");
	start("another controller", NEVER, false, true); chip.driver_type = AZX_DRIVER_PCH; expect(0, 1, NULL);
	start("no graphics driver bound", NEVER, true, false); chip.bus.audio_component = NULL; expect(1, 1, NULL);
	start("codecs given by the user", NEVER, true, false); chip.codec_probe_mask = 1; expect(1, 1, NULL);
	start("discrete GPU, at another address", ANSWERS, false, true); pci.in_gpu = true; hw.address = 0; expect(1, 1, NULL);
	start("discrete GPU, nothing", NEEDS_POWER, false, true); pci.in_gpu = true; hw.address = 0; expect(1, 2, "power");

	for (int i = 0; i < 8; i++) {
		start("shutdown", ANSWERS, true, true);
		chip.driver_type = i & 1 ? AZX_DRIVER_SKL : AZX_DRIVER_PCH;
		hw.guest = i & 2;
		chip.bus.codec_powered = i & 4 ? BIT(2) : 0;
		check("the link in reset only in a virtual machine, with every codec suspended",
		      azx_reset_link_at_shutdown(&chip), i == 3);
	}
	printf("Checks %d\n", checks);
	return bad ? 1 : 0;
}
