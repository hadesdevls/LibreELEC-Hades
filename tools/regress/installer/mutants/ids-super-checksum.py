# the superblocks of the storage of a drive get its UUID without their checksum made again (e2fsck would refuse them)
# fails: 1
PAIRS = [("            struct.pack_into('<I', sb, 0x3FC, crc32c(sb[:0x3FC]))\n", "            pass\n")]
