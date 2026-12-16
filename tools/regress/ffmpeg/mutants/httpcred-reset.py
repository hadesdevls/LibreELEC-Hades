# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the exported origin kept for the next request of a kept-alive connection
FILE = 'libavformat/http.c'
PAIRS = [('    if (s->credentials_origin_exported) {\n'
          '        av_freep(&s->credentials_origin);\n'
          '        s->credentials_origin_exported = 0;\n'
          '    }\n', '')]
