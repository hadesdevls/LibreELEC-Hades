# what /etc/fstab mounts at /, /boot or /boot/efi is not looked at (an automount that is not mounted now)
# fails: 1
PAIRS = [('        for path in spec_paths(spec, dev_root):\n',
          '        for path in []:\n')]
