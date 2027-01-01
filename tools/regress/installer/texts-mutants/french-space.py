# a French text with a space that breaks before its question mark
# file: tools/hades-installer/texts/fr.po
# fails: 1
PAIRS = [('msgstr "Windows démarre de nouveau\u00a0?"', 'msgstr "Windows démarre de nouveau ?"')]
