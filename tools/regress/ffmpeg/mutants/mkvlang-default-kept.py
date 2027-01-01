# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: English said of a language without a code
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            if (!strcmp(language, "eng"))\n', '            if (0)\n')]
