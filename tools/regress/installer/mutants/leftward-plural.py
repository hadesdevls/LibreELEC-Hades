# Arabic takes 10 as it takes 11
# fails: 1
PAIRS = [("3 if 3 <= n % 100 <= 10 else 4 if n % 100 >= 11 else 5\n", "3 if 3 <= n % 100 <= 9 else 4 if n % 100 >= 10 else 5\n")]
