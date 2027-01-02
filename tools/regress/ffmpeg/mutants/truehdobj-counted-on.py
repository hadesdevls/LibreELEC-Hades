# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: how many times they agreed kept after an access unit without them
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('            s->lossless_check_data = 0xffffffff;\n            m->objects->nb_checked = 0;\n',
          '            s->lossless_check_data = 0xffffffff;\n')]
