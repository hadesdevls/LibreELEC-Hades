# a disk on a bus that the kernel does not name ("other") said with the kernel's word, in English
# fails: 1
PAIRS = [('        if d.transport in TRANSPORT_NAMES:\n', '        if d.transport:\n'),
         ("'of LibreELEC Hades, to install there.', TRANSPORT_NAMES[d.transport])",
          "'of LibreELEC Hades, to install there.', TRANSPORT_NAMES.get(d.transport, d.transport))")]
