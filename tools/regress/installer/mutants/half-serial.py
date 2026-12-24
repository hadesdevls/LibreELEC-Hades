# a drive with another serial number is taken as the one that the window showed
# fails: 2
PAIRS = [("        return self.disk is not None and all(now[k] == v for k, v in self.disk.items() if v or k in ('name', 'size'))\n",
          "        return self.disk is not None and all(now[k] == v for k, v in self.disk.items() if k in ('name', 'size'))\n")]
