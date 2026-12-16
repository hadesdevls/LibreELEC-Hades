# mutant of ffmpeg-9994-03 for the stage httpcred of run-ffmpeg.sh: the segments opened without the origin of their manifest
FILE = 'libavformat/dashdec.c'
PAIRS = [('                      c->credentials_origin ? c->credentials_origin : "", 0);\n',
          '                      "", 0);\n')]
