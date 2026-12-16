// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// seal_rules_test.c: the rules of the seal of the disk of the system (hades_seal_rules.h, as the patches of the recipe
// make it), on the host: the SCSI, ATA, NVMe and MMC commands that may go to a sealed disk, the usbfs ioctls, control
// transfers and drivers of its USB device, the EFI variables that may be written, the changes on the boot partition,
// the new openings for writing of a block device, the bios of a sealed disk and the identity of the partitions of the
// system; and, for every device, where its firmware may come from and the commands that would give an NVMe controller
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

#define REFUSE HADES_SEAL_EFI_REFUSE
#define ALLOW HADES_SEAL_EFI_ALLOW
#define IF_SAME HADES_SEAL_EFI_IF_SAME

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

  // EFI: BootNext to this entry or to Windows, deleted; DUMMY; the rest only as it is already, never nonblocking
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_this, allowed, 2, false) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_windows, allowed, 2, false) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_this, allowed, 2, true) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 0, 0, NULL, allowed, 2, false) == ALLOW); // deleted
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_other, allowed, 2, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, to_this, allowed, 0, false) == REFUSE); // no list
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 6, 2, to_this, allowed, 2, false) == REFUSE); // volatile
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 4, four, allowed, 2, false) == REFUSE);    // 4 bytes
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), GLOBAL, 7, 2, NULL, allowed, 2, false) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("BootNext"), SHIM, 7, 2, to_other, allowed, 2, false) == IF_SAME); // not the global one
  CHECK(hades_seal_efi_rule(ucs2("BootNex"), GLOBAL, 7, 2, to_other, allowed, 2, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("BootNextX"), GLOBAL, 7, 2, to_other, allowed, 2, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), DUMMY, 7, 4, four, allowed, 2, false) == ALLOW);
  CHECK(hades_seal_efi_rule(ucs2("DUMMY"), GLOBAL, 7, 4, four, allowed, 2, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("BootOrder"), GLOBAL, 7, 6, order, allowed, 2, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("BootOrder"), GLOBAL, 7, 6, order, allowed, 2, true) == REFUSE);
  CHECK(hades_seal_efi_rule(ucs2("MokNew"), SHIM, 7, 4, four, allowed, 2, false) == IF_SAME);
  CHECK(hades_seal_efi_rule(ucs2("MokNew"), SHIM, 7, 4, four, allowed, 2, true) == REFUSE);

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

  // a new opening for writing of a block device
  CHECK(hades_seal_open_write_ok(true, false, HADES_SEAL_PART_WHOLE, false)); // a disk that is not the system's
  CHECK(hades_seal_open_write_ok(true, true, HADES_SEAL_PART_OTHER, true));   // another partition, the entry allows it
  CHECK(!hades_seal_open_write_ok(false, false, HADES_SEAL_PART_OTHER, true)); // not looked at yet
  CHECK(!hades_seal_open_write_ok(true, true, HADES_SEAL_PART_OTHER, false));
  CHECK(!hades_seal_open_write_ok(true, true, HADES_SEAL_PART_WHOLE, true));
  CHECK(!hades_seal_open_write_ok(true, true, HADES_SEAL_PART_FLASH, true));
  CHECK(!hades_seal_open_write_ok(true, true, HADES_SEAL_PART_STORAGE, true));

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
