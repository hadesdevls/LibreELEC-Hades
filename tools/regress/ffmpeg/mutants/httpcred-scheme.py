# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the scheme left out of the origin (another scheme gets the credentials)
FILE = 'libavformat/http.c'
PAIRS = [('    ff_url_join(buf, size, proto, NULL, host, port, NULL);\n',
          '    ff_url_join(buf, size, "http", NULL, host, port, NULL);\n')]
