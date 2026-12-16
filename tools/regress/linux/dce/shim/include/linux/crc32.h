/* SPDX-License-Identifier: MIT */
/* Hades: host test shim of <linux/crc32.h> (dc_resource.c of Linux 7.4): the bitwise little-endian CRC-32 */
#ifndef HADES_SHIM_CRC32_H
#define HADES_SHIM_CRC32_H
#include <stddef.h>
#include <stdint.h>
static inline uint32_t crc32_le(uint32_t crc, const unsigned char *p, size_t len)
{
	int k;

	while (len--) {
		crc ^= *p++;
		for (k = 0; k < 8; k++)
			crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1));
	}
	return crc;
}
#endif
