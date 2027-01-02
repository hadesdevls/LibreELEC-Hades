# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: what a matrix grows by is not cut to a whole number before it is scaled
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('seed += (uint64_t)((int64_t)delta >> 18) * (i * step) * 4;',
          'seed += (uint64_t)((int64_t)(delta * (i * step)) >> 16);')]
