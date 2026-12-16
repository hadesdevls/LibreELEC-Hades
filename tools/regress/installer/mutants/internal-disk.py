# a disk inside the PC may be written (and so it is not said why not, with its bus: selftest_reasons)
# fails: 2
PAIRS = [("if d.transport not in ('usb', 'mmc') or", "if d.transport not in ('usb', 'mmc', 'nvme', 'sata', 'virtio', 'other', '') or")]
