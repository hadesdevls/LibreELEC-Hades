// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// seal_rules_test.c: the rules of the seal of the disk of the system (hades_seal_rules.h, as the patches of the recipe
// make it), on the host: the SCSI, ATA, NVMe and MMC commands that may go to a sealed disk, the usbfs ioctls, control
// transfers and drivers of its USB device, the EFI variables that may be written, the changes on the boot partition,
// the path of the slot of the key, the lockdown that the seal needs, the list of the drives (and a list that cannot be read), the secret of a drive, the disk it was proven on and the map of its places, the disks of the PC, the new openings for writing of
// a block device, the bios of a sealed disk, the partition that the firmware started from (an EFI load option) and the
// identity of the partitions of the system; and, for every device, where its firmware may come from and the commands that would give an NVMe controller
// or a disk that is not sealed new firmware, or have the controller use memory of the PC at an address of its own. Each check that keeps something out has a check here that fails without it (seal_rules.py mutants); the checks
// that let something through are here as well, so that a rule that keeps out too much is seen too. Built by run-linux.sh
// against the header (RULES_H) with a shim of linux/types.h; prints one line per failed check and a summary; status 1 if
// one failed. A check that crashes (a mutant without a test for a missing name) counts as failed, on its line.
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

#include RULES_H

static int checks, failed;
static sigjmp_buf crash;

static void on_crash(int sig)
{
  siglongjmp(crash, sig);
}

#define CHECK(cond)                                                    \
  do                                                                   \
  {                                                                    \
    ++checks;                                                          \
    if (sigsetjmp(crash, 1) != 0)                                      \
    {                                                                  \
      ++failed;                                                        \
      printf("FAILED line %d: %s (crashed)\n", __LINE__, #cond);      \
    }                                                                  \
    else if (!(cond))                                                  \
    {                                                                  \
      ++failed;                                                        \
      printf("FAILED line %d: %s\n", __LINE__, #cond);                 \
    }                                                                  \
  } while (0)

// a CDB of <len> bytes: the operation code, then the bytes given (the rest 0)
static const u8 *cdb(u8 op, u8 b1)
{
  static u8 c[16];
  memset(c, 0, sizeof(c));
  c[0] = op;
  c[1] = b1;
  return c;
}

// ATA PASS-THROUGH(16) and (12) with an ATA command, its features and its protocol
static const u8 *ata16(u8 command, u8 features, u8 protocol)
{
  static u8 c[16];
  memset(c, 0, sizeof(c));
  c[0] = 0x85;
  c[1] = (u8)(protocol << 1);
  c[4] = features;
  c[14] = command;
  return c;
}

static const u8 *ata12(u8 command, u8 features, u8 protocol)
{
  static u8 c[12];
  memset(c, 0, sizeof(c));
  c[0] = 0xa1;
  c[1] = (u8)(protocol << 1);
  c[3] = features;
  c[9] = command;
  return c;
}

// ATA PASS-THROUGH(32) (variable length, service action 0x1ff0) with an ATA command
static const u8 *ata32(u8 command)
{
  static u8 c[32];
  memset(c, 0, sizeof(c));
  c[0] = 0x7f;
  c[7] = 0x18;
  c[8] = 0x1f;
  c[9] = 0xf0;
  c[25] = command;
  return c;
}

// another command of variable length: READ(32), service action 0x0009
static const u8 *read32(void)
{
  static u8 c[32];
  memset(c, 0, sizeof(c));
  c[0] = 0x7f;
  c[7] = 0x18;
  c[9] = 0x09;
  return c;
}

// an ASCII name in UCS-2, as the firmware names a variable
static const u16 *ucs2(const char *s)
{
  static u16 n[64];
  int i = 0;
  for (; s[i] && i < 63; i++)
    n[i] = (u8)s[i];
  n[i] = 0;
  return n;
}

static const u8 GLOBAL[16] = {0x61, 0xdf, 0xe4, 0x8b, 0xca, 0x93, 0xd2, 0x11,
                              0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c};
static const u8 DUMMY[16] = {0x57, 0xac, 0x24, 0x44, 0x4b, 0xbe, 0xdd, 0x47,
                             0x9e, 0x97, 0xed, 0x50, 0xf0, 0x9f, 0x92, 0xa9};
// the vendor GUID of shim (MokNew, MokList)
static const u8 SHIM[16] = {0x23, 0x00, 0x5f, 0x60, 0x3e, 0x61, 0x5b, 0x43,
                            0x8f, 0xd5, 0x8e, 0x62, 0xd7, 0x2f, 0x63, 0x9b};
// Hades' own (HadesDrives), 950551e4-7795-4444-a31d-91365264cad8
static const u8 HADES[16] = {0xe4, 0x51, 0x05, 0x95, 0x95, 0x77, 0x44, 0x44,
                             0xa3, 0x1d, 0x91, 0x36, 0x52, 0x64, 0xca, 0xd8};

// an EFI load option (a Boot#### variable) into o: its attributes, the length of its device path, the description in
// UCS-2 (not ended when desc_end is false), the device path, then extra bytes (its optional data); its size
static unsigned long load_option(u8 *o, unsigned long fpl, const char *desc, bool desc_end, const u8 *path,
                                 unsigned long plen, const u8 *extra, unsigned long elen)
{
  unsigned long n = 0;
  o[n++] = 1;
  o[n++] = 0;
  o[n++] = 0;
  o[n++] = 0;
  o[n++] = (u8)fpl;
  o[n++] = (u8)(fpl >> 8);
  for (; *desc; desc++)
  {
    o[n++] = (u8)*desc;
    o[n++] = 0;
  }
  if (desc_end)
  {
    o[n++] = 0;
    o[n++] = 0;
  }
  memcpy(o + n, path, plen);
  n += plen;
  if (extra)
  {
    memcpy(o + n, extra, elen);
    n += elen;
  }
  return n;
}

// device path nodes: a hard drive (number, signature of 16 bytes, its format and kind), PCI, a file, the end
static unsigned long node_hd(u8 *p, u32 number, const u8 *sig, u8 format, u8 kind, u16 len)
{
  memset(p, 0, len);
  p[0] = 0x04;
  p[1] = 0x01;
  p[2] = (u8)len;
  p[3] = (u8)(len >> 8);
  p[4] = (u8)number;
  p[5] = (u8)(number >> 8);
  p[6] = (u8)(number >> 16);
  p[7] = (u8)(number >> 24);
  p[8] = 0x00; // its start: 2048 sectors
  p[9] = 0x08;
  memcpy(p + 24, sig, 16);
  p[40] = format;
  p[41] = kind;
  return len;
}

static unsigned long node_pci(u8 *p)
{
  static const u8 n[6] = {0x01, 0x01, 0x06, 0x00, 0x00, 0x1f};
  memcpy(p, n, 6);
  return 6;
}

static unsigned long node_file(u8 *p, const char *name)
{
  unsigned long n = 4;
  p[0] = 0x04;
  p[1] = 0x04;
  for (; *name; name++)
  {
    p[n++] = (u8)*name;
    p[n++] = 0;
  }
  p[n++] = 0;
  p[n++] = 0;
  p[2] = (u8)n;
  p[3] = (u8)(n >> 8);
  return n;
}

static unsigned long node_end(u8 *p)
{
  static const u8 n[4] = {0x7f, 0xff, 0x04, 0x00};
  memcpy(p, n, 4);
  return 4;
}

// the GUID 1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d as a GPT keeps it (the first three parts little-endian)
static const u8 GPT_SIG[16] = {0x4d, 0x3c, 0x2b, 0x1a, 0x6f, 0x5e, 0x1b, 0x4a,
                               0x8c, 0x2d, 0x3e, 0x4f, 0x5a, 0x6b, 0x7c, 0x8d};
static const char GPT_UUID[] = "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d";
// an MBR disk's signature 0x12345678 (little-endian), then zeros
static const u8 MBR_SIG[16] = {0x78, 0x56, 0x34, 0x12};

static void boot_partition_checks(void)
{
  static u8 o[1024], path[512], hd[64];
  char out[40];
  unsigned long n, pl;

  // a GPT partition: PCI, the hard drive, the file of the boot loader, the end
  memset(o, 0, sizeof(o));
  pl = node_pci(path);
  pl += node_hd(path + pl, 1, GPT_SIG, 2, 2, 42);
  pl += node_file(path + pl, "\\EFI\\BOOT\\BOOTX64.EFI");
  pl += node_end(path + pl);
  n = load_option(o, pl, "LibreELEC Hades", true, path, pl, (const u8 *)"opt", 3);
  CHECK(hades_seal_boot_partition(o, n, out) && strcmp(out, GPT_UUID) == 0);
  // an MBR partition, the 2nd: the disk's signature and its number
  pl = node_hd(path, 2, MBR_SIG, 1, 1, 42);
  pl += node_end(path + pl);
  n = load_option(o, pl, "USB", true, path, pl, NULL, 0);
  CHECK(hades_seal_boot_partition(o, n, out) && strcmp(out, "12345678-02") == 0);
  // the firmware's own entry of a removable disk: no hard drive node
  pl = node_pci(path);
  pl += node_end(path + pl);
  n = load_option(o, pl, "UEFI: USB", true, path, pl, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n, out) && out[0] == 0);
  // a hard drive node in the optional data, after the device path: not the device path's
  node_hd(hd, 1, GPT_SIG, 2, 2, 42);
  n = load_option(o, pl, "UEFI: USB", true, path, pl, hd, 42);
  CHECK(!hades_seal_boot_partition(o, n, out));
  // an MBR partition whose number does not fit the kernel's form, and a signature of no kind
  pl = node_hd(path, 0x100, MBR_SIG, 1, 1, 42);
  pl += node_end(path + pl);
  n = load_option(o, pl, "x", true, path, pl, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n, out));
  pl = node_hd(path, 1, GPT_SIG, 2, 0, 42);
  pl += node_end(path + pl);
  n = load_option(o, pl, "x", true, path, pl, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n, out));
  // a hard drive node of another length than its own (44)
  pl = node_hd(path, 1, GPT_SIG, 2, 2, 44);
  pl += node_end(path + pl);
  n = load_option(o, pl, "x", true, path, pl, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n, out));
  // the end of the device path before the hard drive node
  pl = node_end(path);
  pl += node_hd(path + pl, 1, GPT_SIG, 2, 2, 42);
  n = load_option(o, pl, "x", true, path, pl, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n, out));
  // a node longer than the device path that it is in (which says 30 bytes of the hard drive node's 42)
  pl = node_hd(path, 1, GPT_SIG, 2, 2, 42);
  n = load_option(o, 30, "x", true, path, pl, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n, out));
  // a device path longer than the option: the option ends inside the hard drive node, the rest of it after its end
  pl = node_hd(path, 1, GPT_SIG, 2, 2, 42);
  pl += node_end(path + pl);
  n = load_option(o, pl, "x", true, path, pl, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n - 20, out));
  // a description that does not end: a device path after the end of the option is not read
  memset(o, 0, sizeof(o));
  n = load_option(o, 46, "ab", false, path, 0, NULL, 0);
  pl = node_hd(o + n + 2, 1, GPT_SIG, 2, 2, 42);
  node_end(o + n + 2 + pl);
  CHECK(!hades_seal_boot_partition(o, n, out));
  // a node too short to go on from, and nothing at all
  path[0] = 0x01;
  path[1] = 0x01;
  path[2] = 0x02;
  path[3] = 0x00;
  n = load_option(o, 4, "x", true, path, 4, NULL, 0);
  CHECK(!hades_seal_boot_partition(o, n, out));
  CHECK(!hades_seal_boot_partition(NULL, 0, out));
  CHECK(!hades_seal_boot_partition(o, 5, out));
}

#define REFUSE HADES_SEAL_EFI_REFUSE
#define ALLOW HADES_SEAL_EFI_ALLOW
#define IF_SAME HADES_SEAL_EFI_IF_SAME

// a list of the drives: the head, then @n entries; entry i of PARTUUID uuids[i], at 2048 + 8 * i, numbered serials[i]
static unsigned long drives(u8 *out, int n, const char *const *uuids, const unsigned int *serials)
{
  int i, j;

  memset(out, 0, HADES_DRIVE_HEAD + 20 * HADES_DRIVE_ENTRY);
  memcpy(out, "HadesDrv", 8);
  out[8] = 1;
  out[9] = (u8)n;
  for (i = 0; i < n; i++) {
    u8 *e = out + HADES_DRIVE_HEAD + i * HADES_DRIVE_ENTRY;
    unsigned long long start = 2048 + 8 * i;

    memset(e, 0x11 * (i + 1), 32);
    memcpy(e + HADES_DRIVE_UUID, uuids[i], strlen(uuids[i]));
    for (j = 0; j < 8; j++)
      e[HADES_DRIVE_START + j] = (u8)(start >> (8 * j));
    e[HADES_DRIVE_COUNT] = HADES_DRIVE_SECTORS;
    for (j = 0; j < 4; j++)
      e[HADES_DRIVE_SERIAL + j] = (u8)(serials[i] >> (8 * j));
  }
  return HADES_DRIVE_HEAD + n * HADES_DRIVE_ENTRY;
}

static void drive_checks(void)
{
  static const char *const uuids[17] = {
    "0a6f0a1e-1111-4f00-8000-000000000001", "0a6f0a1e-1111-4f00-8000-000000000002",
    "0a6f0a1e-1111-4f00-8000-000000000003", "0a6f0a1e-1111-4f00-8000-000000000004",
    "0a6f0a1e-1111-4f00-8000-000000000005", "0a6f0a1e-1111-4f00-8000-000000000006",
    "0a6f0a1e-1111-4f00-8000-000000000007", "0a6f0a1e-1111-4f00-8000-000000000008",
    "0a6f0a1e-1111-4f00-8000-000000000009", "0a6f0a1e-1111-4f00-8000-00000000000a",
    "0a6f0a1e-1111-4f00-8000-00000000000b", "0a6f0a1e-1111-4f00-8000-00000000000c",
    "0a6f0a1e-1111-4f00-8000-00000000000d", "0a6f0a1e-1111-4f00-8000-00000000000e",
    "0a6f0a1e-1111-4f00-8000-00000000000f", "0a6f0a1e-1111-4f00-8000-000000000010",
    "0a6f0a1e-1111-4f00-8000-000000000011" };
  static const unsigned int serials[17] = { 9, 4, 7, 12, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42 };
  u8 list[HADES_DRIVE_HEAD + 20 * HADES_DRIVE_ENTRY];
  unsigned long size;

  // the list: its head, its version, its number of entries and its size
  size = drives(list, 3, uuids, serials);
  CHECK(hades_seal_drives_count(list, size) == 3);
  CHECK(hades_seal_drives_count(list, HADES_DRIVE_HEAD) == -1);      // cut short
  CHECK(hades_seal_drives_count(list, size + 1) == -1);              // longer than its entries
  CHECK(hades_seal_drives_count(list, 8) == -1);
  CHECK(hades_seal_drives_count(NULL, 0) == -1);
  list[3] = 'X';
  CHECK(hades_seal_drives_count(list, size) == -1);                  // not "HadesDrv"
  size = drives(list, 3, uuids, serials);
  list[8] = 2;
  CHECK(hades_seal_drives_count(list, size) == -1);                  // another version
  size = drives(list, 0, uuids, serials);
  CHECK(hades_seal_drives_count(list, size) == 0);
  size = drives(list, 16, uuids, serials);
  CHECK(hades_seal_drives_count(list, size) == 16);
  size = drives(list, 17, uuids, serials);
  CHECK(hades_seal_drives_count(list, size) == -1);                  // more than 16

  // what of a partition may be read: only with an entry of its PARTUUID, only its 8 sectors, inside it
  CHECK(hades_seal_drive_read_ok(true, 2048, 8, 65536));
  CHECK(hades_seal_drive_read_ok(true, 65528, 8, 65536));            // its last 8 sectors
  CHECK(!hades_seal_drive_read_ok(false, 2048, 8, 65536));           // a partition that no entry names (a disk of the PC)
  CHECK(!hades_seal_drive_read_ok(true, 2048, 16, 65536));
  CHECK(!hades_seal_drive_read_ok(true, 2048, 0, 65536));
  CHECK(!hades_seal_drive_read_ok(true, 65529, 8, 65536));           // past its end
  CHECK(!hades_seal_drive_read_ok(true, 70000, 8, 65536));
  CHECK(!hades_seal_drive_read_ok(true, 0xfffffffffffffffcULL, 8, 65536)); // wraps around
  CHECK(!hades_seal_drive_read_ok(true, 0, 8, 65536));               // the start of its file system
  CHECK(!hades_seal_drive_read_ok(true, 7, 8, 65536));
  CHECK(hades_seal_drive_read_ok(true, 8, 8, 65536));

  // the entry of a PARTUUID, any letter case in the list
  size = drives(list, 3, uuids, serials);
  CHECK(hades_seal_drives_find(list, 3, uuids[1]) == 1);
  CHECK(hades_seal_drives_find(list, 3, uuids[5]) == -1);
  CHECK(hades_seal_drives_find(list, 0, uuids[0]) == -1);
  CHECK(hades_seal_drives_find(list, 3, "") == -1);

  // the entry that a new secret takes: the one of its PARTUUID, else a new one, else the one written first
  CHECK(hades_seal_drives_index(list, 3, uuids[1]) == 1);
  memcpy(list + HADES_DRIVE_HEAD + 2 * HADES_DRIVE_ENTRY + HADES_DRIVE_UUID, "0A6F0A1E-1111-4F00-8000-000000000003", 36);
  CHECK(hades_seal_drives_index(list, 3, uuids[2]) == 2);            // written in capitals
  CHECK(hades_seal_drives_find(list, 3, uuids[2]) == 2);
  CHECK(hades_seal_drives_index(list, 3, uuids[5]) == 3);
  CHECK(hades_seal_drives_index(list, 0, uuids[0]) == 0);
  size = drives(list, 16, uuids, serials);
  CHECK(hades_seal_drives_index(list, 16, uuids[16]) == 1);          // full: the lowest number, 4
  CHECK(hades_seal_drives_index(list, 16, uuids[12]) == 12);
  (void)size;

  // a list that could not be read: only a kernel without EFI variables is a start without a list; any other error is
  // a list that the PC may have (the init asks at the computer)
  CHECK(hades_seal_drives_none(-ENODEV));
  CHECK(!hades_seal_drives_none(-EINVAL));                            // a variable that is not a list
  CHECK(!hades_seal_drives_none(-ENOMEM));
  CHECK(!hades_seal_drives_none(-EINTR));
  CHECK(!hades_seal_drives_none(-EIO));

  // a partition proven in this start counts only on the disk it was proven on: its sequence number
  CHECK(hades_seal_proven_same(7, 7));
  CHECK(!hades_seal_proven_same(7, 8));                               // a medium put in its place
  CHECK(!hades_seal_proven_same(8, 7));
  CHECK(!hades_seal_proven_same(0, 0));                               // none known
  CHECK(!hades_seal_proven_same(0, 7));
}

// a map of the places of the drive's secrets: its head, then the numbers given (one for each place)
static void map_of(u8 *map, const unsigned int *numbers)
{
  int k, j;

  memset(map, 0, HADES_MAP_SIZE);
  memcpy(map, "HadesMap", 8);
  map[8] = 1;
  for (k = 0; k < HADES_MAP_PLACES; k++)
    for (j = 0; j < 4; j++)
      map[HADES_MAP_NUMBERS + 4 * k + j] = (u8)(numbers[k] >> (8 * j));
}

static void map_checks(void)
{
  static const unsigned int none[16] = { 0 };
  // (places 2, 4 and 15 free; 1 taken first)
  static const unsigned int some[16] = { 5, 3, 0, 9, 0, 6, 7, 8, 10, 11, 12, 13, 14, 15, 16, 0 };
  // (every place taken; 1 first)
  static const unsigned int full[16] = { 9, 4, 7, 12, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41 };
  // (every place taken; the last one first)
  static const unsigned int last[16] = { 9, 8, 7, 12, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 2 };
  u8 map[HADES_MAP_SIZE], other[HADES_MAP_SIZE];
  int i, k, seen[HADES_MAP_PLACES] = { 0 }, twice = 0;

  // the file: a map and 16 places of 4096 bytes, in 3 runs of sectors or fewer (the seal keeps 4 ranges)
  CHECK(HADES_MAP_FILE == 69632);
  CHECK(HADES_MAP_RUNS == 3);

  // a map: its head, its version, a number left for a place
  map_of(map, some);
  CHECK(hades_seal_map_ok(map));
  map[5] = 'x';
  CHECK(!hades_seal_map_ok(map));                                    // not "HadesMap"
  map_of(map, some);
  map[8] = 2;
  CHECK(!hades_seal_map_ok(map));                                    // another version
  map_of(map, some);
  memset(map + HADES_MAP_NUMBERS + 4 * 7, 0xff, 4);
  CHECK(!hades_seal_map_ok(map));                                    // no number left after 0xffffffff
  map[HADES_MAP_NUMBERS + 4 * 7] = 0xfe;
  CHECK(hades_seal_map_ok(map));
  memset(map, 0, HADES_MAP_SIZE);
  CHECK(!hades_seal_map_ok(map));                                    // zeros: the file as the init makes it
  memset(map, '\n', HADES_MAP_SIZE);
  CHECK(!hades_seal_map_ok(map));                                    // the file of the image, before a secret

  // a map made anew: every place free
  memset(map, 0xa5, HADES_MAP_SIZE);
  hades_seal_map_fresh(map);
  map_of(other, none);
  CHECK(!memcmp(map, other, HADES_MAP_SIZE));
  CHECK(hades_seal_map_ok(map));

  // the place that a PC takes: its own, wherever it is; else the one taken first, a free one before any
  map_of(map, some);
  CHECK(hades_seal_map_pick(map, 3) == 3);                           // its own, though it is not the first
  CHECK(hades_seal_map_pick(map, 15) == 15);
  CHECK(hades_seal_map_pick(map, 0) == 0);
  CHECK(hades_seal_map_pick(map, -1) == 2);                          // the first free one
  CHECK(hades_seal_map_pick(map, 16) == 2);                          // no place of this file
  CHECK(hades_seal_map_pick(map, -7) == 2);
  map_of(map, none);
  CHECK(hades_seal_map_pick(map, -1) == 0);
  map_of(map, full);
  CHECK(hades_seal_map_pick(map, -1) == 1);                          // none free: the lowest number
  map_of(map, last);
  CHECK(hades_seal_map_pick(map, -1) == 15);
  CHECK(hades_seal_map_oldest(map) == 15);

  // a place taken: a number higher than those of the others, which stay as they are
  map_of(map, full);
  hades_seal_map_take(map, 1);
  CHECK(hades_seal_map_number(map, 1) == 42);
  map_of(other, full);
  memcpy(other + HADES_MAP_NUMBERS + 4, map + HADES_MAP_NUMBERS + 4, 4);
  CHECK(!memcmp(map, other, HADES_MAP_SIZE));
  map_of(map, none);
  hades_seal_map_take(map, 6);
  CHECK(hades_seal_map_number(map, 6) == 1);
  CHECK(hades_seal_map_number(map, 5) == 0);
  CHECK(hades_seal_map_pick(map, -1) == 0);
  // (the last number: the map is then no longer one in which a place may be taken, and the kernel makes it anew)
  map_of(map, none);
  memset(map + HADES_MAP_NUMBERS + 4 * 3, 0xff, 3);
  map[HADES_MAP_NUMBERS + 4 * 3 + 3] = 0xff;
  map[HADES_MAP_NUMBERS + 4 * 3] = 0xfe;
  CHECK(hades_seal_map_ok(map));
  hades_seal_map_take(map, 9);
  CHECK(hades_seal_map_number(map, 9) == 0xffffffff);
  CHECK(!hades_seal_map_ok(map));

  // sixteen PCs, one after another: each in a place of its own; a 17th in the place taken first, an 18th in the next
  map_of(map, none);
  for (i = 0; i < HADES_MAP_PLACES; i++) {
    k = hades_seal_map_pick(map, -1);
    if (k < 0 || k >= HADES_MAP_PLACES || seen[k]++)
      twice++;
    hades_seal_map_take(map, k);
  }
  CHECK(twice == 0);
  CHECK(hades_seal_map_pick(map, -1) == 0);
  hades_seal_map_take(map, 0);
  CHECK(hades_seal_map_pick(map, -1) == 1);
}

int main(void)
{
  // the entries that the init names when it seals: this one (Boot0003) and Windows (Boot0000)
  static const u16 allowed[2] = {0x0003, 0x0000};
  static const u8 to_this[2] = {0x03, 0x00}, to_windows[2] = {0x00, 0x00}, to_other[2] = {0x07, 0x00};
  static const u8 four[4] = {0x03, 0x00, 0x00, 0x00};
  static const u16 order[3] = {0x0003, 0x0000, 0};

  signal(SIGSEGV, on_crash);
  signal(SIGBUS, on_crash);

  // SCSI: what reads what the disk says of itself, nothing with data out, no READ or WRITE
  CHECK(hades_seal_scsi_ok(cdb(0x00, 0), 6, false));  // TEST UNIT READY
  CHECK(hades_seal_scsi_ok(cdb(0x12, 0), 6, false));  // INQUIRY
  CHECK(hades_seal_scsi_ok(cdb(0x1a, 0), 6, false));  // MODE SENSE(6)
  CHECK(hades_seal_scsi_ok(cdb(0x25, 0), 10, false)); // READ CAPACITY(10)
  CHECK(hades_seal_scsi_ok(cdb(0x35, 0), 10, false)); // SYNCHRONIZE CACHE(10)
  CHECK(hades_seal_scsi_ok(cdb(0x9e, 0x10), 16, false)); // READ CAPACITY(16)
  CHECK(hades_seal_scsi_ok(cdb(0xa3, 0x0c), 12, false)); // REPORT SUPPORTED OPCODES
  CHECK(!hades_seal_scsi_ok(cdb(0x12, 0), 6, true));  // INQUIRY with data to the device
  CHECK(!hades_seal_scsi_ok(cdb(0x2a, 0), 10, false)); // WRITE(10)
  CHECK(!hades_seal_scsi_ok(cdb(0x28, 0), 10, false)); // READ(10): sectors only through the block layer
  CHECK(!hades_seal_scsi_ok(cdb(0x04, 0), 6, false));  // FORMAT UNIT
  CHECK(!hades_seal_scsi_ok(cdb(0x42, 0), 10, false)); // UNMAP
  CHECK(!hades_seal_scsi_ok(cdb(0x3b, 0), 10, false)); // WRITE BUFFER (firmware)
  CHECK(!hades_seal_scsi_ok(cdb(0x9e, 0x11), 16, false)); // SERVICE ACTION IN, another action
  CHECK(!hades_seal_scsi_ok(cdb(0xa3, 0x05), 12, false)); // MAINTENANCE IN, another action
  CHECK(!hades_seal_scsi_ok(cdb(0x9e, 0x10), 1, false)); // too short to say its action
  CHECK(!hades_seal_scsi_ok(cdb(0x12, 0), 0, false));

  // ATA PASS-THROUGH: IDENTIFY, the power mode, SMART data and logs; no data out, no sectors
  CHECK(hades_seal_scsi_ok(ata16(0xec, 0, 4), 16, false));    // IDENTIFY DEVICE, PIO data-in
  CHECK(hades_seal_scsi_ok(ata12(0xec, 0, 4), 12, false));
  CHECK(hades_seal_scsi_ok(ata16(0xe5, 0, 3), 16, false));    // CHECK POWER MODE, non-data
  CHECK(hades_seal_scsi_ok(ata16(0xb0, 0xd0, 4), 16, false)); // SMART READ DATA
  CHECK(hades_seal_scsi_ok(ata16(0xb0, 0xda, 3), 16, false)); // SMART RETURN STATUS
  CHECK(hades_seal_scsi_ok(ata16(0x2f, 0, 4), 16, false));    // READ LOG EXT
  CHECK(!hades_seal_scsi_ok(ata16(0xec, 0, 5), 16, false));   // IDENTIFY with PIO data-out
  CHECK(!hades_seal_ata_ok(0xec, 0, 5));
  CHECK(!hades_seal_ata_ok(0xec, 0, 1));                      // hardware reset
  CHECK(!hades_seal_scsi_ok(ata16(0xca, 0, 6), 16, false));   // WRITE DMA
  CHECK(!hades_seal_scsi_ok(ata16(0xc8, 0, 6), 16, false));   // READ DMA
  CHECK(!hades_seal_scsi_ok(ata16(0xf4, 0, 3), 16, false));   // SECURITY ERASE UNIT
  CHECK(!hades_seal_scsi_ok(ata16(0x92, 0, 5), 16, false));   // DOWNLOAD MICROCODE
  CHECK(!hades_seal_scsi_ok(ata16(0xb0, 0xd6, 5), 16, false)); // SMART WRITE LOG
  CHECK(!hades_seal_scsi_ok(ata16(0xb0, 0xd8, 3), 16, false)); // SMART ENABLE OPERATIONS
  CHECK(!hades_seal_scsi_ok(ata16(0xec, 0, 4), 12, false));   // a PASS-THROUGH(16) that is too short
  // ... and its power and its cache, as hdparm sets them (-y, -S, -W, -B, -M); nothing else of SET FEATURES
  CHECK(hades_seal_scsi_ok(ata16(0xe0, 0, 3), 16, false));    // STANDBY IMMEDIATE
  CHECK(hades_seal_scsi_ok(ata16(0xe1, 0, 3), 16, false));    // IDLE IMMEDIATE
  CHECK(hades_seal_scsi_ok(ata16(0xe2, 0, 3), 16, false));    // STANDBY, with its timer
  CHECK(hades_seal_scsi_ok(ata16(0xe3, 0, 3), 16, false));    // IDLE, with its timer
  CHECK(hades_seal_ata_ok(0xef, 0x02, 3));                    // SET FEATURES: write cache on
  CHECK(hades_seal_ata_ok(0xef, 0x82, 3));                    // ... off
  CHECK(hades_seal_ata_ok(0xef, 0x05, 3));                    // APM on
  CHECK(hades_seal_ata_ok(0xef, 0x85, 3));                    // ... off
  CHECK(hades_seal_ata_ok(0xef, 0x42, 3));                    // AAM on
  CHECK(hades_seal_ata_ok(0xef, 0xc2, 3));                    // ... off
  CHECK(!hades_seal_ata_ok(0xef, 0x03, 3));                   // SET FEATURES: the transfer mode
  CHECK(!hades_seal_ata_ok(0xef, 0x10, 3));                   // ... a feature of SATA
  CHECK(!hades_seal_ata_ok(0xef, 0x02, 4));                   // with data in
  CHECK(!hades_seal_ata_ok(0xe6, 0, 3));                      // SLEEP: only a reset wakes it

  // NVMe: the admin commands that read what the controller says of itself; no I/O command
  CHECK(hades_seal_nvme_ok(0x06, true)); // Identify
  CHECK(hades_seal_nvme_ok(0x02, true)); // Get Log Page
  CHECK(hades_seal_nvme_ok(0x0a, true)); // Get Features
  CHECK(!hades_seal_nvme_ok(0x02, false)); // I/O Read (the same number)
  CHECK(!hades_seal_nvme_ok(0x01, false)); // I/O Write
  CHECK(!hades_seal_nvme_ok(0x80, true));  // Format NVM
  CHECK(!hades_seal_nvme_ok(0x84, true));  // Sanitize
  CHECK(!hades_seal_nvme_ok(0x11, true));  // Firmware Image Download
  CHECK(!hades_seal_nvme_ok(0x09, true));  // Set Features
  CHECK(!hades_seal_nvme_ok(0x19, true));  // Security Send

  // NVMe, to a controller with no sealed disk: everything for the user's disks, but its firmware and what has it use
  // memory of the PC at an address of the command from then on
  CHECK(hades_seal_nvme_other_ok(0x06, true, 0));          // Identify
  CHECK(hades_seal_nvme_other_ok(0x02, true, 0));          // Get Log Page
  CHECK(hades_seal_nvme_other_ok(0x80, true, 0));          // Format NVM
  CHECK(hades_seal_nvme_other_ok(0x84, true, 0));          // Sanitize
  CHECK(hades_seal_nvme_other_ok(0x81, true, 0));          // Security Send
  CHECK(hades_seal_nvme_other_ok(0x0d, true, 0));          // Namespace Management
  CHECK(hades_seal_nvme_other_ok(0x14, true, 0));          // Device Self-test
  CHECK(hades_seal_nvme_other_ok(0x09, true, 0x06));       // Set Features: Volatile Write Cache
  CHECK(hades_seal_nvme_other_ok(0x09, true, 0x80000002)); // Set Features: Power Management, saved
  CHECK(hades_seal_nvme_other_ok(0x01, false, 0));         // I/O Write
  CHECK(hades_seal_nvme_other_ok(0x02, false, 0));         // I/O Read
  CHECK(hades_seal_nvme_other_ok(0x7d, false, 0));         // I/O Zone Append
  CHECK(!hades_seal_nvme_other_ok(0x11, true, 0));         // Firmware Image Download
  CHECK(!hades_seal_nvme_other_ok(0x10, true, 0));         // Firmware Commit
  CHECK(!hades_seal_nvme_other_ok(0x00, true, 0));         // Delete I/O Submission Queue
  CHECK(!hades_seal_nvme_other_ok(0x01, true, 0));         // Create I/O Submission Queue
  CHECK(!hades_seal_nvme_other_ok(0x04, true, 0));         // Delete I/O Completion Queue
  CHECK(!hades_seal_nvme_other_ok(0x05, true, 0));         // Create I/O Completion Queue
  CHECK(!hades_seal_nvme_other_ok(0x7c, true, 0));         // Doorbell Buffer Config
  CHECK(!hades_seal_nvme_other_ok(0x1d, true, 0));         // NVMe-MI Send
  CHECK(!hades_seal_nvme_other_ok(0x0c, true, 0));         // Asynchronous Event Request (the kernel's)
  CHECK(!hades_seal_nvme_other_ok(0x45, true, 0));         // Controller Data Queue
  CHECK(!hades_seal_nvme_other_ok(0xc0, true, 0));         // its maker's own
  CHECK(!hades_seal_nvme_other_ok(0xff, true, 0));
  CHECK(!hades_seal_nvme_other_ok(0x09, true, 0x0d));       // Set Features: Host Memory Buffer
  CHECK(!hades_seal_nvme_other_ok(0x09, true, 0x8000000d)); // the same, saved
  CHECK(!hades_seal_nvme_other_ok(0x09, true, 0xc1));       // a feature of its maker's
  CHECK(!hades_seal_nvme_other_ok(0x80, false, 0));         // I/O of its maker's
  CHECK(!hades_seal_nvme_other_ok(0xff, false, 0));

  // SCSI, to a device with no sealed disk: everything, but the standard ways to give it new firmware
  CHECK(hades_seal_scsi_other_ok(cdb(0x28, 0), 10));        // READ(10)
  CHECK(hades_seal_scsi_other_ok(cdb(0x2a, 0), 10));        // WRITE(10): the user's disk
  CHECK(hades_seal_scsi_other_ok(cdb(0x12, 0), 6));         // INQUIRY
  CHECK(hades_seal_scsi_other_ok(cdb(0, 0), 0));            // nothing to say
  CHECK(!hades_seal_scsi_other_ok(cdb(0x3b, 0x05), 10));    // WRITE BUFFER: download microcode and save
  CHECK(!hades_seal_scsi_other_ok(cdb(0x3b, 0x02), 10));    // WRITE BUFFER: data
  CHECK(hades_seal_scsi_other_ok(ata16(0xec, 0, 4), 16));   // IDENTIFY DEVICE
  CHECK(hades_seal_scsi_other_ok(ata16(0x35, 0, 6), 16));   // WRITE DMA EXT: the user's disk
  CHECK(!hades_seal_scsi_other_ok(ata16(0x92, 0x03, 5), 16)); // DOWNLOAD MICROCODE
  CHECK(!hades_seal_scsi_other_ok(ata16(0x93, 0x03, 6), 16)); // DOWNLOAD MICROCODE DMA
  CHECK(!hades_seal_scsi_other_ok(ata16(0xec, 0, 4), 15));  // too short to say its command
  CHECK(hades_seal_scsi_other_ok(ata12(0xec, 0, 4), 12));
  CHECK(!hades_seal_scsi_other_ok(ata12(0x92, 0x03, 5), 12));
  CHECK(!hades_seal_scsi_other_ok(ata12(0xec, 0, 4), 11));
  CHECK(hades_seal_scsi_other_ok(ata32(0xec), 32));
  CHECK(!hades_seal_scsi_other_ok(ata32(0x93), 32));
  CHECK(!hades_seal_scsi_other_ok(ata32(0xec), 31));
  CHECK(hades_seal_scsi_other_ok(read32(), 32));            // READ(32)

  // MMC: reads of the registers of the card
  CHECK(hades_seal_mmc_ok(8, false));
  CHECK(hades_seal_mmc_ok(13, false));
  CHECK(!hades_seal_mmc_ok(8, true));  // with data out
  CHECK(!hades_seal_mmc_ok(6, false)); // SWITCH (EXT_CSD writes)
  CHECK(!hades_seal_mmc_ok(25, false)); // WRITE MULTIPLE BLOCK
  CHECK(!hades_seal_mmc_ok(38, false)); // ERASE

  // USB: the standard requests that read, through usbfs
  CHECK(hades_seal_usb_control_ok(0x80, 0x06)); // GET_DESCRIPTOR
  CHECK(hades_seal_usb_control_ok(0x80, 0x00)); // GET_STATUS
  CHECK(hades_seal_usb_control_ok(0x81, 0x0a)); // GET_INTERFACE
  CHECK(!hades_seal_usb_control_ok(0x00, 0x06)); // the same number, host to device
  CHECK(!hades_seal_usb_control_ok(0x00, 0x09)); // SET_CONFIGURATION
  CHECK(!hades_seal_usb_control_ok(0xc0, 0x06)); // a vendor request that reads
  CHECK(!hades_seal_usb_control_ok(0xa1, 0x06)); // a class request that reads
  CHECK(!hades_seal_usb_control_ok(0x80, 0x07)); // SET_DESCRIPTOR, said to read

  CHECK(hades_seal_usbfs_ioctl_ok('U', HADES_USBFS_CONTROL));
  CHECK(hades_seal_usbfs_ioctl_ok('U', HADES_USBFS_GETDRIVER));
  CHECK(hades_seal_usbfs_ioctl_ok('U', HADES_USBFS_CONNINFO_EX));
  CHECK(!hades_seal_usbfs_ioctl_ok('V', HADES_USBFS_CONTROL)); // another type, the same number
  CHECK(!hades_seal_usbfs_ioctl_ok('U', 2));  // BULK
  CHECK(!hades_seal_usbfs_ioctl_ok('U', 10)); // SUBMITURB
  CHECK(!hades_seal_usbfs_ioctl_ok('U', 18)); // IOCTL (another driver's ioctl, DISCONNECT, CONNECT)
  CHECK(!hades_seal_usbfs_ioctl_ok('U', 20)); // RESET
  CHECK(!hades_seal_usbfs_ioctl_ok('U', 15)); // CLAIMINTERFACE

  CHECK(hades_seal_usb_driver_ok("usb-storage"));
  CHECK(hades_seal_usb_driver_ok("uas"));
  CHECK(hades_seal_usb_driver_ok("ums-realtek"));
  CHECK(!hades_seal_usb_driver_ok(NULL));
  CHECK(!hades_seal_usb_driver_ok("usbfs"));
  CHECK(!hades_seal_usb_driver_ok("usbserial_generic"));
  CHECK(!hades_seal_usb_driver_ok("ftdi_sio"));
  CHECK(!hades_seal_usb_driver_ok("um"));

  // EFI: BootNext to an entry that the seal names, deleted; DUMMY; the rest only as it is already, never nonblocking
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_this, allowed, 2, false, false) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_windows, allowed, 2, false, false) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_this, allowed, 2, true, false) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 0, 0, NULL, allowed, 2, false, false) == ALLOW); // deleted
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_other, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_this, allowed, 0, false, false) == REFUSE); // no list
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 6, 2, to_this, allowed, 2, false, false) == REFUSE); // volatile
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 4, four, allowed, 2, false, false) == REFUSE);    // 4 bytes
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, NULL, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), SHIM, 7, 2, to_other, allowed, 2, false, false) == IF_SAME); // not the global one
  CHECK(hades_seal_efi_rule(ucs2("BootNex"), GLOBAL, 7, 2, to_other, allowed, 2, false, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("BootNextX"), GLOBAL, 7, 2, to_other, allowed, 2, false, false) == IF_SAME);
  // its list, as the init writes it: up to 10 entries of 4 hexadecimal digits each, or none of it is taken
  {
    u16 out[16];
    memset(out, 0, sizeof(out));
    CHECK(hades_seal_bootnext_list("0003", out) == 1 && out[0] == 3);
    CHECK(hades_seal_bootnext_list("0003,0a2F", out) == 2 && out[0] == 3 && out[1] == 0x0a2f);
    CHECK(hades_seal_bootnext_list("0000,0001,0002,0003,0004,0005,0006,0007,0008,FFFF", out) == 10 && out[0] == 0 &&
          out[8] == 8 && out[9] == 0xffff);
    CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, "\xff\xff", out, 10, false, false) == ALLOW); // the last
    CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, "\xff\xff", out, 9, false, false) == REFUSE);
    CHECK(hades_seal_bootnext_list("0000,0001,0002,0003,0004,0005,0006,0007,0008,0009,000A", out) == -EINVAL); // 11
    CHECK(hades_seal_bootnext_list("", out) == -EINVAL);
    CHECK(hades_seal_bootnext_list("3\0\0\0", out) == -EINVAL);     // not 4 digits
    CHECK(hades_seal_bootnext_list("0x03", out) == -EINVAL);
    CHECK(hades_seal_bootnext_list("000G", out) == -EINVAL);
    CHECK(hades_seal_bootnext_list("0003,\0\0\0\0", out) == -EINVAL); // a comma, and nothing after it
    CHECK(hades_seal_bootnext_list("0003,,0004", out) == -EINVAL);
    CHECK(hades_seal_bootnext_list("00030004", out) == -EINVAL);     // no comma
    CHECK(hades_seal_bootnext_list("0003 0004", out) == -EINVAL);
    CHECK(hades_seal_bootnext_list("0003\n", out) == -EINVAL);
  }
  // DUMMY: only from the kernel's own collection of garbage (arch/x86/platform/efi/quirks.c), with its attributes
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), DUMMY, 7, 4, four, allowed, 2, false, true) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), DUMMY, 7, 0, NULL, allowed, 2, false, true) == ALLOW); // deleted by it
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), DUMMY, 7, 4, four, allowed, 2, false, false) == REFUSE); // efivarfs
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), DUMMY, 7, 0, NULL, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), DUMMY, 3, 4, four, allowed, 2, false, true) == REFUSE); // other attributes
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), GLOBAL, 7, 4, four, allowed, 2, false, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("BootOrder"), GLOBAL, 7, 6, order, allowed, 2, false, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("BootOrder"), GLOBAL, 7, 6, order, allowed, 2, true, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("MokNew"), SHIM, 7, 4, four, allowed, 2, false, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("MokNew"), SHIM, 7, 4, four, allowed, 2, true, false) == REFUSE);
  // Hades' own variables (the list of the drives): never after the seal, whatever is written, even what it holds
  CHECK(hades_seal_efi_rule(ucs2("HadesDrives"), HADES, 7, 4, four, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("HadesDrives"), HADES, 0, 0, NULL, allowed, 2, false, false) == REFUSE); // deleted
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), HADES, 7, 2, to_this, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("HadesDrives"), SHIM, 7, 4, four, allowed, 2, false, false) == IF_SAME); // another GUID
  // an append, never: not even BootNext to this entry, nor what a variable may hold already
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 0x47, 2, to_this, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("MokNew"), SHIM, 0x47, 4, four, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("db"), SHIM, 0x67, 4, four, allowed, 2, false, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("MokNew"), SHIM, 0x27, 4, four, allowed, 2, false, false) == IF_SAME); // time-based, no append

  // the boot partition: hades-diag and the switch of the diagnostics, nothing else
  CHECK(hades_seal_flash_change_ok("hades-diag", true));
  CHECK(hades_seal_flash_change_ok("HADES-DIAG", false));
  CHECK(hades_seal_flash_change_ok("DIAG-ON.TXT", true));
  CHECK(hades_seal_flash_change_ok("diag-on-kernel.txt", true));
  CHECK(hades_seal_flash_change_ok("DIAG-OFF.TXT", true));
  CHECK(!hades_seal_flash_change_ok(NULL, true));
  CHECK(!hades_seal_flash_change_ok("KERNEL", true));
  CHECK(!hades_seal_flash_change_ok("SYSTEM", true));
  CHECK(!hades_seal_flash_change_ok("EFI", false));
  CHECK(!hades_seal_flash_change_ok("syslinux.cfg", true));
  CHECK(!hades_seal_flash_change_ok("hades-diagx", false));
  CHECK(!hades_seal_flash_change_ok("DIAG-ON.TXT", false)); // a folder of that name, not the switch
  CHECK(!hades_seal_flash_change_ok("diag-off.txt.bak", true));

  CHECK(hades_seal_flash_rename_ok("hades-diag", false, "hades-diag", false));
  CHECK(hades_seal_flash_rename_ok("DIAG-OFF.TXT", true, "DIAG-ON.TXT", true));
  CHECK(!hades_seal_flash_rename_ok(NULL, true, "hades-diag", false));
  CHECK(!hades_seal_flash_rename_ok("hades-diag", false, NULL, true));
  CHECK(!hades_seal_flash_rename_ok("hades-diag", false, "KERNEL", true)); // out of hades-diag
  CHECK(!hades_seal_flash_rename_ok("KERNEL", true, "hades-diag", false)); // into it
  CHECK(!hades_seal_flash_rename_ok("DIAG-OFF.TXT", true, "KERNEL", true));
  CHECK(!hades_seal_flash_rename_ok("KERNEL", true, "DIAG-ON.TXT", true));

  // the disks of the PC, as LibreELEC's rule of mounts takes them: NVMe, SCSI or SATA neither on USB nor removable, eMMC
  CHECK(hades_seal_disk_internal("nvme0n1", false, false, false));
  CHECK(hades_seal_disk_internal("sda", false, false, false));
  CHECK(hades_seal_disk_internal("mmcblk0", false, false, true));
  CHECK(!hades_seal_disk_internal("sdb", false, true, false));      // on USB
  CHECK(!hades_seal_disk_internal("sdc", true, false, false));      // removable media (a card reader)
  CHECK(!hades_seal_disk_internal("mmcblk1", false, false, false)); // an SD card
  CHECK(!hades_seal_disk_internal("loop0", false, false, false));
  CHECK(!hades_seal_disk_internal("vda", false, false, false));
  CHECK(!hades_seal_disk_internal(NULL, false, false, false));

  // a new opening for writing of a block device: on the sealed disk and on the disks of the PC, only a partition made
  // writable; never a whole disk, /flash or /storage
  CHECK(hades_seal_open_write_ok(true, false, false, HADES_SEAL_PART_WHOLE, false)); // a USB disk that is not the system's
  CHECK(hades_seal_open_write_ok(true, false, false, HADES_SEAL_PART_OTHER, false)); // a partition of one
  CHECK(hades_seal_open_write_ok(true, true, false, HADES_SEAL_PART_OTHER, true));   // of the sealed disk, made writable
  CHECK(hades_seal_open_write_ok(true, false, true, HADES_SEAL_PART_OTHER, true));   // of a disk of the PC, made writable
  CHECK(!hades_seal_open_write_ok(false, false, false, HADES_SEAL_PART_OTHER, true)); // not looked at yet
  CHECK(!hades_seal_open_write_ok(true, true, false, HADES_SEAL_PART_OTHER, false));
  CHECK(!hades_seal_open_write_ok(true, false, true, HADES_SEAL_PART_OTHER, false)); // of a disk of the PC, not made so
  CHECK(!hades_seal_open_write_ok(true, false, true, HADES_SEAL_PART_WHOLE, true));  // a disk of the PC itself
  CHECK(!hades_seal_open_write_ok(true, true, false, HADES_SEAL_PART_WHOLE, true));
  CHECK(!hades_seal_open_write_ok(true, true, false, HADES_SEAL_PART_FLASH, true));
  CHECK(!hades_seal_open_write_ok(true, true, false, HADES_SEAL_PART_STORAGE, true));

  // the bios of a sealed disk: the slot at sectors 1000-1007
  CHECK(hades_seal_bio_ok(true, 2048, 8, true, 1000, 8));   // a write inside a partition
  CHECK(hades_seal_bio_ok(false, 0, 8, false, 1000, 8));    // a read of the table of partitions
  CHECK(hades_seal_bio_ok(false, 992, 8, true, 1000, 8));   // just before the slot
  CHECK(hades_seal_bio_ok(false, 1008, 8, true, 1000, 8));  // just after it
  CHECK(hades_seal_bio_ok(true, 0, 0, false, 1000, 8));     // a flush
  CHECK(hades_seal_bio_ok(false, 996, 8, true, 0, 0));      // no slot
  CHECK(!hades_seal_bio_ok(false, 996, 8, true, 1000, 8)); // a read that reaches into the slot
  CHECK(!hades_seal_bio_ok(false, 1007, 1, true, 1000, 8));
  CHECK(!hades_seal_bio_ok(true, 1000, 8, true, 1000, 8));
  CHECK(!hades_seal_bio_ok(true, 0, 8, false, 0, 0));      // a write of the table of partitions
  CHECK(!hades_seal_bio_ok(true, 34, 8, false, 0, 0));     // between the partitions
  CHECK(hades_seal_range_inside(2048, 8, 2048, 100));
  CHECK(!hades_seal_range_inside(2040, 16, 2048, 100));
  CHECK(!hades_seal_range_inside(2140, 16, 2048, 100));

  // the slot of the key, found by its path from the top of the storage: it, and every folder on its path, by whole names
  CHECK(hades_seal_path_holds("/.hades-secureboot/key", "/.hades-secureboot/key"));
  CHECK(hades_seal_path_holds("/.hades-secureboot", "/.hades-secureboot/key"));
  CHECK(hades_seal_path_holds("/a", "/a/b/key"));
  CHECK(hades_seal_path_holds("/a/b", "/a/b/key"));
  CHECK(!hades_seal_path_holds("/.hades-secureboox", "/.hades-secureboot/key"));   // another name, as long
  CHECK(!hades_seal_path_holds("/.hades-secure", "/.hades-secureboot/key"));       // the start of a name
  CHECK(!hades_seal_path_holds("/.hades-secureboot/other", "/.hades-secureboot/key"));
  CHECK(!hades_seal_path_holds("/a/b/key/x", "/a/b/key"));                          // below the slot
  CHECK(!hades_seal_path_holds("", ""));                                             // no path
  CHECK(!hades_seal_path_holds(".hades-secureboot", "/.hades-secureboot/key"));     // not from the top
  CHECK(!hades_seal_path_holds(NULL, "/.hades-secureboot/key"));
  CHECK(!hades_seal_path_holds("/.hades-secureboot", NULL));
  // a rename or removal: never of the slot or a folder on its path, nor onto one
  CHECK(hades_seal_slot_move_ok(false, false));
  CHECK(!hades_seal_slot_move_ok(true, false));
  CHECK(!hades_seal_slot_move_ok(false, true));
  CHECK(!hades_seal_slot_move_ok(true, true));
  // the lockdown of the seal: integrity and confidentiality, in every sealed start
  CHECK(hades_seal_lockdown_ok(true, true));
  CHECK(!hades_seal_lockdown_ok(true, false));
  CHECK(!hades_seal_lockdown_ok(false, true));
  CHECK(!hades_seal_lockdown_ok(false, false));

  // /flash and /storage alone with their PARTUUID, or a copy of a drive whose storage this start proved
  CHECK(hades_seal_unique_ok(1, 1, true, false));
  CHECK(hades_seal_unique_ok(1, 0, false, false));   // no storage on a partition (live)
  CHECK(hades_seal_unique_ok(2, 2, true, true));     // a copy, the storage proven
  CHECK(hades_seal_unique_ok(1, 2, true, true));
  CHECK(!hades_seal_unique_ok(2, 1, true, false));
  CHECK(!hades_seal_unique_ok(1, 2, true, false));
  CHECK(!hades_seal_unique_ok(2, 2, true, false));
  CHECK(!hades_seal_unique_ok(0, 1, true, false));   // /flash not there at all
  drive_checks();
  map_checks();

  // the slots that a bio keeps off: the key's from any bio, the secret of the drive's from reads only
  CHECK(hades_seal_slot_kept(false, 0));
  CHECK(hades_seal_slot_kept(true, 0));
  CHECK(hades_seal_slot_kept(false, 1));
  CHECK(!hades_seal_slot_kept(true, 1));

  boot_partition_checks();

  // firmware for a device: only the system image's own file of the name asked for; data for the kernel (an EDID)
  // from anywhere
  CHECK(hades_seal_firmware_ok(true, true, false));
  CHECK(!hades_seal_firmware_ok(true, false, false));  // another file of the image under that name
  CHECK(!hades_seal_firmware_ok(false, true, false));  // not on the image
  CHECK(!hades_seal_firmware_ok(false, false, false));
  CHECK(hades_seal_firmware_ok(false, false, true));
  CHECK(hades_seal_firmware_ok(true, false, true));

  // the identity of the partitions of the system
  CHECK(hades_seal_uuid_is("1A2B3C4D-0001-4E5F-8A9B-0C1D2E3F4A5B", "1a2b3c4d-0001-4e5f-8a9b-0c1d2e3f4a5b"));
  CHECK(!hades_seal_uuid_is("1a2b3c4d-0001-4e5f-8a9b-0c1d2e3f4a5c", "1a2b3c4d-0001-4e5f-8a9b-0c1d2e3f4a5b"));
  CHECK(!hades_seal_uuid_is("", ""));   // a partition with no PARTUUID is not one of them
  CHECK(!hades_seal_uuid_is(NULL, "1a2b"));
  CHECK(!hades_seal_uuid_is("1a2b", NULL));

  printf("seal rules: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
