# the floor of the policy is not looked at
# fails: 3
PAIRS = [("return serial < self.floor or serial in self.revoked", "return serial in self.revoked")]
