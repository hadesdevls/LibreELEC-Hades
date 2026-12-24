# a person who does not give the rights is told that this system cannot ask for them
# fails: 1
PAIRS = [("            self.told({'refused': True} if rc == 126 else {'cannot': True} if rc == 127 else",
          "            self.told({'cannot': True} if rc in (126, 127) else")]
