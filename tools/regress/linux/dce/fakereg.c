// SPDX-License-Identifier: MIT
/*
 * Hades: host test of the DCE byte tunnel. The fake register layer under the display core: the two
 * functions through which every REG_* macro of DC reads and writes a register (amdgpu_dm.c has the
 * real ones), on an array; each write can go to a log as "address value function" (the function of
 * DC that wrote it), so that two builds can be compared write by write.
 */
#include "dm_services.h"

#define FAKE_REGS (1u << 18)

uint32_t fake_regs[FAKE_REGS];
FILE *fake_log;
unsigned long fake_writes, fake_zero_writes, fake_zero_reads, fake_out_of_range;
int shim_warnings;

/* Hades (linux-9281): every value written to one register (the sequential port of the input gamma LUT) */
uint32_t fake_watch_addr;
uint32_t fake_watch[4096];
unsigned int fake_watch_n;

void fake_reset(void)
{
	memset(fake_regs, 0, sizeof(fake_regs));
}

uint32_t dm_read_reg_func(const struct dc_context *ctx, uint32_t address, const char *func_name)
{
	(void)ctx;
	if (!address) {
		/* a register the block does not list (REG() is 0): DC checks most of them first */
		fake_zero_reads++;
		if (fake_log)
			fprintf(fake_log, "read of an unlisted register in %s\n", func_name);
	}
	if (address >= FAKE_REGS) {
		fake_out_of_range++;
		fprintf(stderr, "FAKEREG: read of %#x out of range in %s\n", address, func_name);
		return 0;
	}
	return fake_regs[address];
}

void dm_write_reg_func(const struct dc_context *ctx, uint32_t address, uint32_t value,
		       const char *func_name)
{
	(void)ctx;
	fake_writes++;
	if (!address) {
		fake_zero_writes++;
		if (fake_log)
			fprintf(fake_log, "write of %#010x to an unlisted register in %s\n", value, func_name);
		return;
	}
	if (address >= FAKE_REGS) {
		fake_out_of_range++;
		fprintf(stderr, "FAKEREG: write of %#x out of range in %s\n", address, func_name);
		return;
	}
	fake_regs[address] = value;
	if (address == fake_watch_addr && fake_watch_n < 4096)
		fake_watch[fake_watch_n++] = value;
	if (fake_log)
		fprintf(fake_log, "%#06x %#010x %s\n", address, value, func_name);
}
