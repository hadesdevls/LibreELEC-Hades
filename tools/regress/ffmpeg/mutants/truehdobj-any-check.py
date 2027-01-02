# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: a check that does not agree counted as one that does
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('? FFMIN(FFMAX(m->objects->nb_checked, 0) + 1, INT_MAX - 1) : -1;',
          '? FFMIN(FFMAX(m->objects->nb_checked, 0) + 1, INT_MAX - 1) : m->objects->nb_checked + 1;')]
