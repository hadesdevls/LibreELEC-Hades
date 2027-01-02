# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: a matrix that stops goes on
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('            memset(mat->delta, 0, sizeof(mat->delta));\n    } else',
          '            (void)mat;\n    } else')]
