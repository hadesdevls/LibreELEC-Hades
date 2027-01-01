# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the tag written where the language was changed to another one
FILE = 'libavformat/matroskaenc.c'
PAIRS = [('                      strcmp(old, code)))\n        bcp47 = NULL;\n', '                      strcmp(old, code)))\n        (void)0;\n')]
