# mutant of ffmpeg-9994-02 for the stage httpcred of run-ffmpeg.sh: the origin not read when a playlist is loaded
FILE = 'libavformat/hls.c'
PAIRS = [('    if (av_opt_get(in, "credentials_origin", AV_OPT_SEARCH_CHILDREN, &credentials_origin) < 0)\n'
          '        credentials_origin = NULL;\n', '')]
