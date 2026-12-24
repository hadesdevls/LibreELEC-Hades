# a text of the installer for Linux says of a drive that it is not supported
# file: tools/hades-installer-linux/LibreELEC-Hades-Installer.py
# fails: 15
PAIRS = [("T('It has no LibreELEC Hades.') if d.name not in hades else None", "T('Not supported.') if d.name not in hades else None")]
