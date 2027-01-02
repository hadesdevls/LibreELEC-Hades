# mutant of ffmpeg-9999-04 for the stage tracksapart of run-ffmpeg.sh: a file that is wanted again read from its start, as before the patch
FILE = 'libavformat/dashdec.c'
PAIRS = [('            if (pls->n_fragments == 1) {\n                int64_t now',
          '            if (0) {\n                int64_t now')]
