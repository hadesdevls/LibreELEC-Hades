// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// raid_rules_test.c: the rules of the disks of a SATA controller in RAID mode (hades_raid_rules.h, as the patches of the
// recipe make it), on the host and on simulated disks in memory: a disk is shown only when its GPT is wholly its own.
// Disks with a whole GPT (sectors of 512 and of 4096 bytes, small and large lists of partitions), with a copy missing,
// damaged, different or in another place, with something outside, with an MBR, a hybrid one, the first sector of a file
// system, nothing; every byte of the headers and one in nine of the lists changed, one at a time; and a sector that cannot
// be read, wherever the look reads. Volumes of RAID 0 with NTFS (its boot sector, its copy, its records and files) over 2
// to 4 disks with blocks of 64, 128 and 256 KiB, of RAID 1, RAID 10 and one disk after another, alone and beside disks that
// are on their own, and with the old table that a disk had before still on it. And the ATA commands that reach such a disk:
// each of the 256 with each feature that has a meaning here, against the list of those that only read. Each check that keeps
// a disk out has a check here that fails without it (raid_rules.py mutants). Built by run-linux.sh against the header
// (RULES_H); prints one line per failed check and a summary; status 1 if one failed.
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static u32 crc_table[256];

static u32 crc32_le(u32 crc, const u8 *p, size_t n)
{
  while (n--)
    crc = crc >> 8 ^ crc_table[(crc ^ *p++) & 0xff];
  return crc;
}

#include RULES_H

static int checks, failed;
static sigjmp_buf crash;

static void on_crash(int sig)
{
  siglongjmp(crash, sig);
}

#define CHECK(cond)                                    \
  do                                                   \
  {                                                    \
    ++checks;                                          \
    if (!(cond))                                       \
    {                                                  \
      ++failed;                                        \
      printf("FAILED line %d: %s\n", __LINE__, #cond); \
    }                                                  \
  } while (0)

// a disk or a volume in memory
struct sim
{
  u8* data;
  u64 sectors;
  u32 ss;
  long long bad; // a sector that cannot be read, or -1
  int reads;     // sectors read
  bool out;      // a read outside of the disk was asked for
};

static struct sim new_sim(u64 sectors, u32 ss)
{
  struct sim m = {calloc(sectors, ss), sectors, ss, -1, 0, false};
  if (!m.data)
    exit(3);
  return m;
}

static struct sim copy_sim(const struct sim* from)
{
  struct sim m = new_sim(from->sectors, from->ss);
  memcpy(m.data, from->data, from->sectors * from->ss);
  return m;
}

static int sim_read(void* ctx, u64 lba, u32 count, u8* buf)
{
  struct sim* m = ctx;
  if (count == 0 || (u64)count * m->ss > HADES_RAID_CHUNK || lba >= m->sectors || count > m->sectors - lba)
  {
    m->out = true;
    return -1;
  }
  m->reads += count;
  if (m->bad >= (long long)lba && m->bad < (long long)(lba + count))
    return -1;
  memcpy(buf, m->data + lba * m->ss, (size_t)count * m->ss);
  return 0;
}

static u8 bufs[2 * HADES_RAID_CHUNK];
// a look that crashed, or did not end in 20 s: no answer that a check waits for
#define CRASHED 0xff

static struct hades_raid_disk look(struct sim* m)
{
  struct hades_raid_disk d = {.sectors = m->sectors, .sector_size = m->ss};
  m->reads = 0;
  alarm(20);
  if (sigsetjmp(crash, 1) != 0 || hades_raid_look(&d, sim_read, m, bufs, bufs + HADES_RAID_CHUNK) != d.why)
    d.why = CRASHED;
  alarm(0);
  return d;
}

static u8 why(struct sim* m)
{
  return look(m).why;
}

// looked at to the end, and not one that is shown
static bool kept(struct sim* m)
{
  u8 w = why(m);
  return w != HADES_RAID_OWN && w != CRASHED;
}

static void put(u8* p, u64 v, int n)
{
  for (int i = 0; i < n; i++)
    p[i] = v >> (8 * i);
}

static u32 crc(const u8* p, size_t n)
{
  return crc32_le(~0U, p, n) ^ ~0U;
}

static u32 rnd_state = 1;

static u32 rnd(void)
{
  rnd_state = rnd_state * 1664525 + 1013904223;
  return rnd_state >> 8;
}

struct part
{
  u64 start, end; // 0, 0: none
};

// a GPT, both copies; the fields that a test wants otherwise are set in between and sealed again with gpt_seal()
struct gpt
{
  u32 revision, header_size, count, entry_size;
  u64 first, last, list1, list2, last_lba;
  u32 pmbr_size;
  u8 guid;
  struct part parts[3];
};

static struct gpt gpt_for(const struct sim* m, u8 guid)
{
  u32 list = 16384 / m->ss;
  u64 mib = 1048576 / m->ss;
  struct gpt g = {0x00010000, 92, 128, 128, 2 + list, m->sectors - 2 - list, 2, m->sectors - 1 - list, m->sectors - 1, 0xffffffff, guid,
                  {{mib, 2 * mib - 1}, {2 * mib, m->sectors - mib - 1}, {0, 0}}};
  return g;
}

static void gpt_entries(const struct gpt* g, u8* list)
{
  memset(list, 0, (size_t)g->count * g->entry_size);
  for (u32 i = 0; i < 3 && i < g->count; i++)
  {
    // the third of them goes last in the list, so that all of it counts
    u8* e = list + (size_t)(i == 2 ? g->count - 1 : i) * g->entry_size;
    if (!g->parts[i].start && !g->parts[i].end)
      continue;
    memset(e, 0xa2 + i, 16);
    memset(e + 16, g->guid + i, 16);
    put(e + 32, g->parts[i].start, 8);
    put(e + 40, g->parts[i].end, 8);
  }
}

static void gpt_header(const struct gpt* g, u8* s, u64 my, u64 other, u64 list, u32 list_crc)
{
  memset(s, 0, 512);
  memcpy(s, "EFI PART", 8);
  put(s + 8, g->revision, 4);
  put(s + 12, g->header_size, 4);
  put(s + 24, my, 8);
  put(s + 32, other, 8);
  put(s + 40, g->first, 8);
  put(s + 48, g->last, 8);
  memset(s + 56, g->guid, 16);
  put(s + 72, list, 8);
  put(s + 80, g->count, 4);
  put(s + 84, g->entry_size, 4);
  put(s + 88, list_crc, 4);
  put(s + 16, crc(s, g->header_size <= 512 ? g->header_size : 92), 4);
}

static void put_mbr(u8* s, int i, u8 type, u32 start, u32 count)
{
  u8* r = s + 446 + 16 * i;
  r[4] = type;
  put(r + 8, start, 4);
  put(r + 12, count, 4);
  s[510] = 0x55;
  s[511] = 0xaa;
}

// one copy: 1 the first, 2 the second
static void gpt_copy(struct sim* m, const struct gpt* g, int copy)
{
  size_t bytes = (size_t)g->count * g->entry_size;
  u8* list = calloc(1, bytes + 1024);
  gpt_entries(g, list);
  u32 c = crc(list, bytes);
  u64 at = copy == 1 ? g->list1 : g->list2;
  if (at < m->sectors && bytes <= (m->sectors - at) * m->ss)
    memcpy(m->data + at * m->ss, list, bytes);
  if (copy == 1)
    gpt_header(g, m->data + m->ss, 1, g->last_lba, g->list1, c);
  else if (g->last_lba < m->sectors)
    gpt_header(g, m->data + g->last_lba * m->ss, g->last_lba, 1, g->list2, c);
  free(list);
}

static void put_gpt(struct sim* m, const struct gpt* g)
{
  memset(m->data, 0, 512);
  put_mbr(m->data, 0, 0xee, 1, g->pmbr_size);
  gpt_copy(m, g, 1);
  gpt_copy(m, g, 2);
}

static u8* header1(struct sim* m)
{
  return m->data + m->ss;
}

static u8* header2(struct sim* m)
{
  return m->data + (m->sectors - 1) * m->ss;
}

// the CRC of a header made good again after a change
static void reseal(u8* h)
{
  put(h + 16, 0, 4);
  put(h + 16, crc(h, hades_raid_le(h + 12, 4)), 4);
}

// an NTFS file system in the partition [start, end]: its boot sector and the copy of it, its table of files and files
static void put_ntfs(struct sim* v, u64 start, u64 end)
{
  u8 boot[512] = {0xeb, 0x52, 0x90, 'N', 'T', 'F', 'S', ' ', ' ', ' ', ' '};
  u64 count = end - start; // the last sector has the copy
  put(boot + 11, v->ss, 2);
  boot[13] = 4096 / v->ss;
  boot[21] = 0xf8;
  put(boot + 28, start, 4);
  put(boot + 40, count, 8);
  put(boot + 48, 4, 8);
  put(boot + 56, 2, 8);
  boot[510] = 0x55;
  boot[511] = 0xaa;
  for (int i = 84; i < 510; i++)
    boot[i] = "\r\nA disk read error occurred"[i % 28];
  // every sector has data, so that a disk of the volume that starts or ends in one never does so by zeros
  for (u64 i = start * v->ss; i < (end + 1) * v->ss; i += 4)
    put(v->data + i, rnd(), 4);
  for (int i = 0; i < 64; i++)
  {
    u8* r = v->data + start * v->ss + 4 * 4096 + i * 1024;
    memcpy(r, "FILE0\0\3\0", 8);
    put(r + 510, 1, 2);
    put(r + 1022, 1, 2);
  }
  memcpy(v->data + start * v->ss, boot, 512);
  memcpy(v->data + end * v->ss, boot, 512);
}

// the disk @i of the @n over which the volume goes in blocks of @block bytes; each has @more sectors that it does not use
static struct sim stripe(const struct sim* v, int n, int i, u32 block, u64 more)
{
  u64 each = v->sectors / n;
  struct sim m = new_sim(each + more, v->ss);
  u32 b = block / v->ss;
  for (u64 lba = 0; lba < each; lba += b)
    memcpy(m.data + lba * v->ss, v->data + (lba / b * n + i) * (u64)block, (size_t)(each - lba < b ? each - lba : b) * v->ss);
  return m;
}

// how many of the @n are shown, as a mask
static unsigned int shown(struct sim* const* sims, int n)
{
  struct hades_raid_disk d[8];
  const struct hades_raid_disk* p[8] = {0};
  unsigned int mask = 0;
  for (int i = 0; i < n; i++)
  {
    d[i] = look(sims[i]);
    p[i] = &d[i];
  }
  for (int i = 0; i < n; i++)
    if (hades_raid_verdict(p, n, i) == HADES_RAID_OWN)
      mask |= 1U << i;
  return mask;
}

static u8 verdict(struct sim* const* sims, int n, int which)
{
  struct hades_raid_disk d[8];
  const struct hades_raid_disk* p[8] = {0};
  for (int i = 0; i < n; i++)
  {
    d[i] = look(sims[i]);
    p[i] = &d[i];
  }
  return hades_raid_verdict(p, n, which);
}

static void one_disk(u32 ss)
{
  const u64 size = 8 * 1048576 / ss;
  struct sim m = new_sim(size, ss), w;
  struct gpt g = gpt_for(&m, 7), h;
  struct hades_raid_disk d;
  u8 *a, *b;

  // whole: shown; its GUID is known, and it speaks of no larger volume. What is read is little, and all inside
  put_gpt(&m, &g);
  CHECK(why(&m) == HADES_RAID_OWN);
  d = look(&m);
  CHECK(d.has_guid && d.guid[0] == 7 && d.guid[15] == 7 && d.claims == 0);
  CHECK(!m.out && m.reads == (int)(3 + 2 * 16384 / ss));
  w = copy_sim(&m);
  look(&m);
  CHECK(!memcmp(w.data, m.data, m.sectors * ss));
  // the protective MBR may give the size of the disk; not one sector more, not from another sector, not twice
  put_mbr(m.data, 0, 0xee, 1, size - 1);
  CHECK(why(&m) == HADES_RAID_OWN);
  put_mbr(m.data, 0, 0xee, 1, size);
  CHECK(why(&m) == HADES_RAID_OTHER_SIZE);
  put_mbr(m.data, 0, 0xee, 2, 0xffffffff);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  put_mbr(m.data, 0, 0xee, 1, 0xffffffff);
  put_mbr(m.data, 1, 0xee, 1, 0xffffffff);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  // a hybrid MBR: a partition beside the GPT
  put_mbr(m.data, 1, 0x07, 256, 256);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  memset(m.data, 0, 512);
  CHECK(why(&m) == HADES_RAID_UNCLEAR); // no MBR
  put_mbr(m.data, 0, 0x07, 256, 256);
  CHECK(why(&m) == HADES_RAID_UNCLEAR); // an MBR put over it

  // no partitions, and one to the last sector that it may use
  h = g;
  memset(h.parts, 0, sizeof(h.parts));
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_OWN);
  h.parts[2] = (struct part){h.first, h.last};
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_OWN);
  // one that goes out at each end, and one that ends before it starts, also as the last of the list
  h.parts[2] = (struct part){h.first - 1, h.last};
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h.parts[2] = (struct part){h.first, h.last + 1};
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h.parts[2] = (struct part){h.first + 9, h.first + 8};
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h.parts[2] = (struct part){h.first, size * 5};
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);

  // lists of other sizes: more entries, larger ones, and one whose last sector is not full
  h = g;
  h.count = 1024;
  h.first = 2 + 131072 / ss;
  h.last = size - 2 - 131072 / ss;
  h.list2 = h.last + 1;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_OWN);
  h.parts[2] = (struct part){h.last, h.last + 1}; // in the last piece that is read
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h = g;
  h.entry_size = 512;
  h.count = 27;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_OWN);
  // the space after the list, as long as it stays before the first sector that may be used
  h = g;
  h.first = g.first + 100;
  h.last = g.last - 100;
  h.list1 = 50;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_OWN);
  // a list of a size that is none
  h = g;
  h.entry_size = 192;
  h.count = 16;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h.entry_size = 64;
  h.count = 128;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h.entry_size = 0;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h = g;
  h.count = 0;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h = g;
  h.count = 16384; // 2 MiB
  h.first = 2 + 2097152 / ss;
  h.last = size - 2 - 2097152 / ss;
  h.list2 = h.last + 1;
  h.parts[0] = h.parts[1] = (struct part){h.first, h.last};
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);

  // the lists out of their places
  memset(m.data, 0, size * ss);
  h = g;
  h.first = g.first - 1;
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h = g;
  h.last = g.last + 1; // over the first sector of the second list
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h = g;
  h.list2 = g.list2 + 1; // over the last header
  gpt_copy(&m, &g, 1);
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);
  h = g;
  h.last = h.first - 1;
  h.first = h.last + 1;
  memset(h.parts, 0, sizeof(h.parts));
  put_gpt(&m, &h);
  CHECK(why(&m) == HADES_RAID_UNCLEAR);

  // a copy that is missing or damaged
  memset(m.data, 0, size * ss);
  put_gpt(&m, &g);
  memset(header2(&m), 0, ss);
  CHECK(why(&m) == HADES_RAID_ONE_COPY);
  put_gpt(&m, &g);
  memset(header1(&m), 0, ss);
  CHECK(why(&m) == HADES_RAID_ONE_COPY);
  d = look(&m);
  CHECK(d.has_guid && d.claims == 0); // the second copy says the size of the disk
  memset(header2(&m), 0, ss);
  d = look(&m);
  CHECK(d.why == HADES_RAID_ONE_COPY && !d.has_guid && d.claims == HADES_RAID_UNKNOWN);
  put_gpt(&m, &g);
  memset(m.data + g.list2 * ss, 0, 16384);
  CHECK(why(&m) == HADES_RAID_ONE_COPY);

  // two whole copies that differ, each field in turn
  for (int i = 0; i < 9; i++)
  {
    h = g;
    put_gpt(&m, &g);
    switch (i)
    {
      case 0: h.guid = 8; memcpy(h.parts, g.parts, sizeof(h.parts)); break;
      case 1: h.first += 1; break;
      case 2: h.last -= 1; break;
      case 3: h.revision = 0x00010001; break;
      case 4: h.header_size = 96; break;
      case 5: h.count = 120; break;
      case 6: h.count = 64; h.entry_size = 256; break;
      case 7: h.parts[1].end -= 8; break;
      case 8: h.parts[2] = (struct part){m.sectors - 1024, m.sectors - 1000}; break;
    }
    gpt_copy(&m, &h, 2);
    CHECK(why(&m) == HADES_RAID_ONE_COPY);
    put_gpt(&m, &g);
    gpt_copy(&m, &h, 1);
    CHECK(why(&m) == HADES_RAID_ONE_COPY);
  }
  // only one field of the second header, the lists being equal
  static const struct { int at, n; } fields[] = {{8, 4}, {40, 8}, {48, 8}, {56, 16}, {80, 4}, {88, 4}, {32, 8}};
  for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
  {
    put_gpt(&m, &g);
    header2(&m)[fields[i].at + (fields[i].n == 16 ? 9 : 0)] ^= 0x10;
    reseal(header2(&m));
    CHECK(why(&m) == HADES_RAID_ONE_COPY);
  }
  put_gpt(&m, &g);
  put(header2(&m) + 12, 100, 4);
  reseal(header2(&m));
  CHECK(why(&m) == HADES_RAID_ONE_COPY);
  put_gpt(&m, &g);
  put(header2(&m) + 84, 256, 4);
  reseal(header2(&m));
  CHECK(why(&m) == HADES_RAID_ONE_COPY);
  // the same change in both lists, with the headers as they were
  put_gpt(&m, &g);
  m.data[g.list1 * ss + 60] ^= 1;
  m.data[g.list2 * ss + 60] ^= 1;
  CHECK(why(&m) == HADES_RAID_ONE_COPY);

  // a header that is not one: a wrong signature, size or place, with its CRC good
  for (int copy = 0; copy < 2; copy++)
  {
    a = copy ? header2(&m) : header1(&m);
    put_gpt(&m, &g);
    a[0] = 'e';
    reseal(a);
    b = copy ? header1(&m) : header2(&m);
    CHECK(why(&m) == HADES_RAID_ONE_COPY);
    b[0] = 'e';
    reseal(b);
    CHECK(why(&m) == HADES_RAID_ONE_COPY); // both the same
    put_gpt(&m, &g);
    put(a + 24, copy ? 1 : 2, 8);
    reseal(a);
    CHECK(why(&m) == HADES_RAID_ONE_COPY);
    put_gpt(&m, &g);
    for (int i = 0; i < 2; i++)
    {
      u8* s = i ? header2(&m) : header1(&m);
      put(s + 12, copy ? 88 : ss + 1, 4);
      put(s + 16, 0, 4);
      // (the CRC of what would be read; a sector larger than the disk's is there in memory)
      put(s + 16, crc(s, copy ? 88 : ss), 4);
    }
    CHECK(why(&m) == HADES_RAID_ONE_COPY);
  }

  // the table of a disk of another size: this one was copied onto a larger one, or is the start of a larger volume
  w = new_sim(size + 2048, ss);
  put_gpt(&w, &g);
  CHECK(why(&w) == HADES_RAID_OTHER_SIZE);
  CHECK(look(&w).claims == 0);
  // also where the last sector of the larger one has a copy of its own
  h = gpt_for(&w, 7);
  gpt_copy(&w, &h, 2);
  CHECK(why(&w) == HADES_RAID_OTHER_SIZE);
  free(w.data);
  w = new_sim(size * 3, ss);
  h = gpt_for(&w, 9);
  put_gpt(&w, &h);
  memcpy(m.data, w.data, size * ss);
  d = look(&m);
  CHECK(d.why == HADES_RAID_OTHER_SIZE && d.has_guid && d.guid[0] == 9 && d.claims == size * 3 * ss);
  // the volume that the last sector to be used says, where the place of the copy says less
  put(header1(&m) + 32, size - 1, 8);
  reseal(header1(&m));
  d = look(&m);
  CHECK(d.why == HADES_RAID_OTHER_SIZE && d.claims == (h.last + 1) * ss);
  put(header1(&m) + 32, 0xfffffffffffffff0ULL, 8);
  reseal(header1(&m));
  CHECK(look(&m).claims == HADES_RAID_UNKNOWN);
  free(w.data);

  // an MBR: one that fits, one whose partitions go beyond the disk, an empty one; the first sector of a file system
  memset(m.data, 0, size * ss);
  CHECK(why(&m) == HADES_RAID_NO_TABLE);
  CHECK(look(&m).claims == 0 && !look(&m).has_guid);
  put_mbr(m.data, 0, 0x07, 256, 512);
  m.data[446] = 0x80;
  put_mbr(m.data, 3, 0x0f, 1024, size - 1024);
  CHECK(why(&m) == HADES_RAID_MBR);
  CHECK(look(&m).claims == 0);
  put_mbr(m.data, 3, 0x0f, 1024, size - 1023);
  CHECK(why(&m) == HADES_RAID_OTHER_SIZE);
  CHECK(look(&m).claims == (size + 1) * ss);
  memset(m.data, 0, 512);
  m.data[510] = 0x55;
  m.data[511] = 0xaa;
  CHECK(why(&m) == HADES_RAID_NO_TABLE);
  put_ntfs(&m, 0, size - 1);
  CHECK(why(&m) == HADES_RAID_NO_TABLE);
  CHECK(look(&m).claims == 0); // what its text would say as a table
  for (u64 i = 0; i < size * ss; i++)
    m.data[i] = rnd();
  CHECK(why(&m) == HADES_RAID_NO_TABLE);

  // each byte of the two headers, and one in nine of the lists and of what the MBR says: none may change
  memset(m.data, 0, size * ss);
  put_gpt(&m, &g);
  int wrong = 0;
  for (int copy = 0; copy < 2; copy++)
    for (int i = 0; i < 92; i++)
    {
      a = (copy ? header2(&m) : header1(&m)) + i;
      *a ^= 0x20;
      wrong += !kept(&m);
      *a ^= 0x20;
    }
  CHECK(wrong == 0);
  for (int copy = 0; copy < 2; copy++)
    for (int i = 0; i < 16384; i += 9)
    {
      a = m.data + (copy ? g.list2 : g.list1) * ss + i;
      *a ^= 0x01;
      wrong += !kept(&m);
      *a ^= 0x01;
    }
  CHECK(wrong == 0);
  CHECK(why(&m) == HADES_RAID_OWN);
  for (int i = 446; i < 512; i++)
  {
    // (the first byte of the record is the flag of the partition to start, the next three and those after the type its
    // place in cylinders, which say nothing of the size)
    if (i == 446 || (i >= 447 && i < 450) || (i > 450 && i < 454))
      continue;
    m.data[i] ^= 0x04;
    wrong += !kept(&m);
    m.data[i] ^= 0x04;
  }
  // (a size of the protective MBR one bit under 0xffffffff is more than the disk)
  CHECK(wrong == 0);

  // a sector that cannot be read, in each place that is looked at; and one that is not looked at
  const long long places[] = {0, 1, (long long)size - 1, 2, (long long)g.list2, (long long)g.first - 1, (long long)size - 2};
  for (size_t i = 0; i < sizeof(places) / sizeof(places[0]); i++)
  {
    m.bad = places[i];
    d = look(&m);
    CHECK(d.why == HADES_RAID_UNREAD && d.claims == HADES_RAID_UNKNOWN);
  }
  m.bad = g.first;
  CHECK(why(&m) == HADES_RAID_OWN);
  m.bad = -1;
  // a size or a sector that cannot be
  d = (struct hades_raid_disk){.sectors = 0, .sector_size = ss};
  CHECK(hades_raid_look(&d, sim_read, &m, bufs, bufs + HADES_RAID_CHUNK) == HADES_RAID_UNREAD);
  d = (struct hades_raid_disk){.sectors = size, .sector_size = 520};
  CHECK(hades_raid_look(&d, sim_read, &m, bufs, bufs + HADES_RAID_CHUNK) == HADES_RAID_UNREAD);
  CHECK(!m.out);
  free(m.data);
}

// a volume of @n disks of @each sectors, with a GPT and NTFS
static struct sim volume(int n, u64 each, u8 guid)
{
  struct sim v = new_sim(each * n, 512);
  struct gpt g = gpt_for(&v, guid);
  put_gpt(&v, &g);
  put_ntfs(&v, g.parts[1].start, g.parts[1].end);
  return v;
}

static struct sim single(u64 sectors, u8 guid)
{
  return volume(1, sectors, guid);
}

static void volumes(void)
{
  const u64 each = 6 * 2048; // 6 MiB
  struct sim a = single(5 * 2048, 0x11), b = single(9 * 2048, 0x22);
  struct sim *set[8], disk[8], v, w;
  struct gpt g;

  CHECK(shown((struct sim* [2]){&a, &b}, 2) == 3);
  // RAID 0: none of its disks is shown; beside it, the two that are on their own are
  for (int n = 2; n <= 4; n++)
    for (u32 block = 65536; block <= 262144; block *= 2)
      for (int more = 0; more <= 2048; more += 2048)
      {
        v = volume(n, each, 0x33);
        for (int i = 0; i < n; i++)
        {
          disk[i] = stripe(&v, n, i, block, more);
          set[i] = &disk[i];
        }
        set[n] = &a;
        set[n + 1] = &b;
        CHECK(shown(set, n) == 0);
        CHECK(shown(set, n + 2) == 3U << n);
        CHECK(look(set[0]).why == HADES_RAID_OTHER_SIZE);
        // a disk is missing: the volume is larger than what is there, and nothing is shown
        CHECK(shown(set + 1, n + 1) == 3U << (n - 1)); // (its start is the missing one: nothing speaks of it)
        struct sim* less[8];
        less[0] = set[0];
        memcpy(less + 1, set + 2, sizeof(set[0]) * n);
        CHECK(shown(less, n + 1) == 0);
        CHECK(n > 2 || verdict(less, n + 1, n) == HADES_RAID_MISSING);
        // the second disk was on its own before: its old table is still there, whole, where the volume wrote nothing
        w = copy_sim(set[1]);
        g = gpt_for(&w, 0x44);
        put_gpt(&w, &g);
        CHECK(why(&w) == HADES_RAID_OWN);
        set[1] = &w;
        CHECK(shown(set, n) == 0);
        CHECK(shown(set, n + 2) == 0);
        // with the disk of the MBR that fits beside them it is the same: it does not make up for it
        struct sim mbr = new_sim(each * 4, 512);
        put_mbr(mbr.data, 0, 0x07, 2048, each);
        set[n + 2] = &mbr;
        CHECK(shown(set, n + 3) == 0);
        CHECK(verdict(set, n + 3, n + 2) == HADES_RAID_MBR);
        // and with an old MBR in its place, its other disks are still not shown
        memset(w.data, 0, 34 * 512);
        memset(header2(&w), 0, 512);
        put_mbr(w.data, 0, 0x07, 2048, each - 2048);
        CHECK(why(&w) == HADES_RAID_MBR);
        CHECK(shown(set, n + 2) == 0);
        free(mbr.data);
        free(w.data);
        free(v.data);
        for (int i = 0; i < n; i++)
          free(disk[i].data);
      }
  // RAID 0 with an MBR on it
  v = volume(2, each, 0);
  memset(v.data, 0, 34 * 512);
  put_mbr(v.data, 0, 0x07, 4096, each * 2 - 4096);
  disk[0] = stripe(&v, 2, 0, 65536, 0);
  disk[1] = stripe(&v, 2, 1, 65536, 0);
  set[0] = &disk[0];
  set[1] = &disk[1];
  set[2] = &a;
  CHECK(shown(set, 3) == 4);
  CHECK(shown((struct sim* [2]){&disk[0], &a}, 2) == 0);
  free(v.data);
  free(disk[0].data);
  free(disk[1].data);

  // RAID 1 from the first sector to the last: each half has a whole table; both are kept away, the others are not
  v = single(each, 0x55);
  w = copy_sim(&v);
  CHECK(why(&v) == HADES_RAID_OWN);
  CHECK(shown((struct sim* [4]){&v, &a, &w, &b}, 4) == (2 | 8));
  CHECK(verdict((struct sim* [4]){&v, &a, &w, &b}, 4, 2) == HADES_RAID_TWIN);
  // also when only one copy of the table of the other half is still good
  memset(header1(&w), 0, 512);
  CHECK(shown((struct sim* [2]){&v, &w}, 2) == 0);
  free(w.data);
  // a volume of one whole disk, or the half of a mirror whose other one is gone, cannot be told from a disk on its own:
  // its table is its own. That is said in hades_raid_verdict(), and it is why no such disk is ever written
  CHECK(shown((struct sim* [2]){&v, &a}, 2) == 3);
  free(v.data);
  // RAID 1 that leaves the end of the disks to the firmware
  v = single(each, 0x66);
  w = stripe(&v, 1, 0, 65536, 64);
  struct sim w2 = copy_sim(&w);
  CHECK(why(&w) == HADES_RAID_OTHER_SIZE);
  CHECK(shown((struct sim* [3]){&w, &w2, &a}, 3) == 4);
  free(v.data);
  free(w.data);
  free(w2.data);

  // RAID 10: two mirrors, over which the volume goes; and with the old tables on the second mirror's disks
  v = volume(2, each, 0x77);
  disk[0] = stripe(&v, 2, 0, 65536, 0);
  disk[1] = copy_sim(&disk[0]);
  disk[2] = stripe(&v, 2, 1, 65536, 0);
  disk[3] = copy_sim(&disk[2]);
  for (int i = 0; i < 4; i++)
    set[i] = &disk[i];
  set[4] = &a;
  CHECK(shown(set, 5) == 16);
  g = gpt_for(&disk[2], 0x78);
  put_gpt(&disk[2], &g);
  g.guid = 0x79;
  put_gpt(&disk[3], &g);
  CHECK(shown(set, 5) == 0);
  free(v.data);
  for (int i = 0; i < 4; i++)
    free(disk[i].data);

  // one disk after another
  v = volume(3, each, 0x7a);
  for (int i = 0; i < 3; i++)
  {
    disk[i] = new_sim(each, 512);
    memcpy(disk[i].data, v.data + i * each * 512, each * 512);
    set[i] = &disk[i];
  }
  set[3] = &b;
  CHECK(shown(set, 4) == 8);
  CHECK(shown(set + 1, 3) == 4);
  CHECK(shown((struct sim* [3]){set[0], set[1], set[3]}, 3) == 0);
  free(v.data);
  for (int i = 0; i < 3; i++)
    free(disk[i].data);

  // a disk that cannot be read could be any of them
  w = copy_sim(&a);
  w.bad = 0;
  CHECK(shown((struct sim* [2]){&w, &b}, 2) == 0);
  // a disk whose GPT is lost does not say how large it was
  free(w.data);
  w = new_sim(each, 512);
  put_mbr(w.data, 0, 0xee, 1, 0xffffffff);
  CHECK(shown((struct sim* [2]){&w, &b}, 2) == 0);
  // an empty one says nothing, and hides no other
  memset(w.data, 0, 512);
  CHECK(shown((struct sim* [2]){&w, &b}, 2) == 2);
  free(w.data);
  free(a.data);
  free(b.data);
}

static void commands(void)
{
  // what reads the disk, or what it says of itself, or sets its power
  static const u8 reads[] = {0x20, 0x24, 0x25, 0x29, 0x60, 0xc4, 0xc8, 0x40, 0x42, 0x2f, 0x47, 0x4a, 0x65,
                             0xec, 0xa1, 0xe5, 0xe0, 0xe1, 0xe2, 0xe3, 0xe6, 0xe7, 0xea};
  static const u8 smart[] = {0xd0, 0xd1, 0xd5, 0xda};
  static const u8 set[] = {0x02, 0x82, 0x55, 0xaa, 0x05, 0x85, 0x42, 0xc2};
  int wrong = 0, out = 0, let = 0;

  for (int c = 0; c < 256; c++)
    for (int f = 0; f < 256; f++)
    {
      bool ok = memchr(reads, c, sizeof(reads)) || (c == 0xb0 && memchr(smart, f, sizeof(smart))) ||
                (c == 0xef && memchr(set, f, sizeof(set)));
      wrong += hades_raid_ata_ok(c, f, false) != ok;
      out += hades_raid_ata_ok(c, f, true);
      let += ok;
    }
  CHECK(let == 23 * 256 + 4 + 8);
  CHECK(wrong == 0);
  CHECK(out == 0);
  // those that write, by their names: WRITE (PIO, DMA, queued, FUA, stream, long, uncorrectable), DATA SET MANAGEMENT,
  // ZERO EXT, WRITE LOG, SEND FPDMA, NCQ NON-DATA, ZAC OUT, SANITIZE, SECURITY, SET MAX, DEVICE CONFIGURATION, microcode,
  // TRUSTED SEND, CFA ERASE, and SMART WRITE LOG (which carries WRITE SAME of SCT)
  static const u8 writes[] = {0x30, 0x34, 0x35, 0x39, 0x3a, 0x3b, 0x3d, 0x3e, 0x36, 0xca, 0xcc, 0xc5, 0xce, 0xcd, 0x38, 0x32,
                              0x33, 0x45, 0x61, 0x06, 0x07, 0x44, 0x3f, 0x57, 0x64, 0x63, 0x9f, 0xb4, 0xf1, 0xf2, 0xf3, 0xf4,
                              0xf6, 0xf9, 0x37, 0xb1, 0x92, 0x93, 0x5e, 0x5f, 0xc0, 0x7c, 0x7d, 0x7e, 0x77, 0x78};
  for (size_t i = 0; i < sizeof(writes); i++)
    CHECK(!hades_raid_ata_ok(writes[i], 0, false));
  CHECK(!hades_raid_ata_ok(0xb0, 0xd6, false) && !hades_raid_ata_ok(0xb0, 0xd4, false));
}

int main(void)
{
  for (u32 i = 0; i < 256; i++)
  {
    crc_table[i] = i;
    for (int j = 0; j < 8; j++)
      crc_table[i] = crc_table[i] & 1 ? crc_table[i] >> 1 ^ 0xedb88320 : crc_table[i] >> 1;
  }
  signal(SIGSEGV, on_crash);
  signal(SIGBUS, on_crash);
  signal(SIGFPE, on_crash);
  signal(SIGALRM, on_crash);

  CHECK(crc((const u8*)"123456789", 9) == 0xcbf43926);
  one_disk(512);
  one_disk(4096);
  volumes();
  commands();
  printf("raid rules: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
