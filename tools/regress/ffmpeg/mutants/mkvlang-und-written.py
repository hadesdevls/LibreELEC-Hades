# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: Language not taken from the tag where only the tag is there
FILE = 'libavformat/matroskaenc.c'
PAIRS = [('        language = code;\n', '        (void)0;\n')]
