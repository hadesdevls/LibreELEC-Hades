# the S/MIME capabilities of an Authenticode signature leave out DES (the signature is not the one that sbsign writes)
# fails: 2
PAIRS = [("der_seq(der_oid('1.3.14.3.2.7')),\n", "\n")]
