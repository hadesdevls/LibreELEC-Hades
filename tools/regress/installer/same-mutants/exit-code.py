# a command line that nobody understands gives back 1 and not 2
# fails: 2
PAIRS = [("        return 0 if args.get('help') else 2\n", "        return 0 if args.get('help') else 1\n")]
