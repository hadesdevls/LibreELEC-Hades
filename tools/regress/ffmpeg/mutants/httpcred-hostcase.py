# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the host of the origin compared with its case
FILE = 'libavformat/http.c'
PAIRS = [('    for (char *p = host; *p; p++)\n        *p = av_tolower(*p);\n', '')]
