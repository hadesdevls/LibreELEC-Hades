# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the origin exported also by a request that does not leave it
FILE = 'libavformat/http.c'
PAIRS = [('    if (!strcmp(here, owner))\n        return 1;\n',
          '    if (!strcmp(here, owner)) {\n'
          '        if (!given) {\n'
          '            av_free(s->credentials_origin);\n'
          '            s->credentials_origin = av_strdup(owner);\n'
          '            s->credentials_origin_exported = 1;\n'
          '        }\n'
          '        return 1;\n'
          '    }\n')]
