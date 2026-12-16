# mmx64.efi and grubx64.efi are looked for in the root of the system partition, not in /EFI/BOOT where its init looks
# fails: 1
PAIRS = [("        boot = inside(inside(root, 'EFI'), 'BOOT')\n", "        boot = root\n")]
