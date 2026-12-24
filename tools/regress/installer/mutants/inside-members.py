# a disk with a part of a RAID, of LVM or ZFS, or an encrypted volume on it may be written
# fails: 2
PAIRS = [("    return fstype.endswith('_member') or fstype in ('crypto_LUKS', 'BitLocker', 'bcache')\n",
          '    return False\n')]
