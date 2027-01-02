# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: one bit of the LSBs that are apart, as in the other substreams
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('get_bitsz(gbp, m->objects->matrix[mat].lsb_bits);',
          'get_bitsz(gbp, m->objects->matrix[mat].lsb_bits) & 1;')]
