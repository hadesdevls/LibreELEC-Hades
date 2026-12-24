# a disk inside the PC with an encrypted LibreELEC Hades cannot be written nor freed
# fails: 1
PAIRS = [('            if is_member(p.fstype) and not (before and hades_pair(before, p)):\n', '            if is_member(p.fstype):\n')]
