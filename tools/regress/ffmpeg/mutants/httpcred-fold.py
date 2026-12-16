# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the lines that continue a field taken as fields of their own
FILE = 'libavformat/http.c'
PAIRS = [("        if (p == headers || (*p != ' ' && *p != '\\t')) {\n", '        if (1) {\n')]
