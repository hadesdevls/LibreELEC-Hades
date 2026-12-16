# the HTTPS proxy of the environment is not used
# fails: 1
PAIRS = [("    return {'https': address} if address else {}\n", '    return {}\n')]
