# the size of the list in MokNew leaves out the owner of the signature (not the EFI_SIGNATURE_LIST that shim reads)
# fails: 3
PAIRS = [("    return (uuid.UUID(X509_GUID).bytes_le + struct.pack('<III', 28 + size, 0, size) + uuid.UUID(SHIM_GUID).bytes_le +\n",
          "    return (uuid.UUID(X509_GUID).bytes_le + struct.pack('<III', 28 + len(cert), 0, size) + uuid.UUID(SHIM_GUID).bytes_le +\n")]
