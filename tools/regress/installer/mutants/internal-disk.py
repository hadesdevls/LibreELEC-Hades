# a disk inside the PC may be written
# fails: 1
PAIRS = [("if d.transport not in ('usb', 'mmc') or", "if d.transport not in ('usb', 'mmc', 'nvme', 'sata', 'virtio', 'other', '') or")]
