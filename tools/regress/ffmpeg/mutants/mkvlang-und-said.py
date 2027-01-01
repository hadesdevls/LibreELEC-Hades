# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: a tag that says no language exported
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            if (strcmp(code, "und"))\n', '')]
