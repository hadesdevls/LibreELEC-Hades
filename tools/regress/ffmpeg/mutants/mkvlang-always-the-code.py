# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the code of the tag where Language has the same language written otherwise
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            if (ff_bcp47_to_iso639(language, &old) < 0 || !old ||\n                strcmp(old, code))\n', '            old = NULL;\n            if (!old)\n')]
