# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the origin not exported when a request leaves it
FILE = 'libavformat/http.c'
PAIRS = [('    if (!given) {\n        char *origin = av_strdup(owner);\n',
          '    if (0) {\n        char *origin = av_strdup(owner);\n')]
