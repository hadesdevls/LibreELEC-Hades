# the system partition of a disk inside the PC keeps the type of the image (not an EFI system partition)
# fails: 1
PAIRS = [('        if esp:\n            entries[(scan.system[2] - 1) * 128:',
          '        if False:\n            entries[(scan.system[2] - 1) * 128:')]
