# the installer for Linux looks up a text that is not written in the call, T(variable): no catalog can hold it
# file: tools/hades-installer-linux/LibreELEC-Hades-Installer.py
# fails: 1
PAIRS = [('    me = os.path.basename(__file__)\n    # Translators: the name of a value in the help of the commands',
          '    me = os.path.basename(__file__)\n    me = T(me)\n    # Translators: the name of a value in the help of the commands')]
