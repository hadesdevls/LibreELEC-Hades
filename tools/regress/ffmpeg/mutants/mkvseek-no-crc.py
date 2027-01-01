# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: a cluster with a CRC-32 not known as one
FILE = 'libavformat/matroskadec.c'
PAIRS = [(' && *p == EBML_ID_CRC32) {',
          ' && *p == 0) {')]
