# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the last bits of the channels with a larger step left in
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('const int32_t mask = -(1U << s->quant_step_size[mat->out_ch]);',
          'const int32_t mask = -1;')]
