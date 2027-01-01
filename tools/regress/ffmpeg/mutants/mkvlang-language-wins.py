# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: Language kept where the tag says another language
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                language = code;\n', '                (void)0;\n')]
