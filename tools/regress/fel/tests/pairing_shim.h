// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CDVPairingTime (C++) for the host tests written in C: the times by which Kodi pairs the pictures of the two layers.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

struct pairing;

struct pairing* pairing_new(void);
void pairing_free(struct pairing* pairing);
// the next packet for the decoder, its times as the demuxer gave them (microseconds)
void pairing_next(struct pairing* pairing, int64_t pts, int64_t dts);
int64_t pairing_time(const struct pairing* pairing);
uint64_t pairing_number(const struct pairing* pairing);
int64_t pairing_zero(const struct pairing* pairing);
void pairing_taken(struct pairing* pairing);
int64_t pairing_time_of(const struct pairing* pairing, uint64_t number);
void pairing_flush(struct pairing* pairing);
unsigned pairing_joins(const struct pairing* pairing);
// the checks of the class alone: how many failed, each one printed with Check()
void pairing_units(void (*check)(int ok, const char* what));

#ifdef __cplusplus
}
#endif
