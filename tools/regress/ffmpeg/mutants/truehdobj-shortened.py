# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the matrices of a shortened access unit go as fast as it is short
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('const int step = (1 << 16) / m->access_unit_size;',
          'const int step = (1 << 16) / FFMAX(s->blockpos, 1);')]
