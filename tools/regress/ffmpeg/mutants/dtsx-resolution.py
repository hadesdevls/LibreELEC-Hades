# mutant of ffmpeg-9998-45 for the stage dtsx of run-ffmpeg.sh: heights of fewer bits than the bed taken as if they had as many
FILE = 'libavcodec/dca_xll.c'
PAIRS = [('int adj = p->pcm_bit_res - x->pcm_bit_res;', 'int adj = 0;')]
