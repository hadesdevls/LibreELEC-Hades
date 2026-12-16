# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: no default port in the origin (a port written and the same one implied differ)
FILE = 'libavformat/http.c'
PAIRS = [('    if (port < 0)\n        port = !strcmp(proto, "https") ? 443 : 80;\n', '')]
