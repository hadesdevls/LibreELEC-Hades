# mutant of ffmpeg-9994-02 for the stage httpcred of run-ffmpeg.sh: the segments opened without the origin of their playlist
FILE = 'libavformat/hls.c'
PAIRS = [('pls->credentials_origin ? pls->credentials_origin : "", 0);\n    if (ret < 0)\n        goto cleanup;\n',
          '"", 0);\n    if (ret < 0)\n        goto cleanup;\n')]
