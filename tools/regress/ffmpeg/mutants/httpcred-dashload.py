# mutant of ffmpeg-9994-03 for the stage httpcred of run-ffmpeg.sh: the origin not read when a manifest is loaded
FILE = 'libavformat/dashdec.c'
PAIRS = [('    if (av_opt_get(in, "credentials_origin", AV_OPT_SEARCH_CHILDREN, (uint8_t**)&c->credentials_origin) < 0)\n'
          '        c->credentials_origin = NULL;\n', '')]
