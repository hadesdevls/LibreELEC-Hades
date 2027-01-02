# mutant of ffmpeg-9998-51 for the stage dtsx of run-ffmpeg.sh: the heights given to who asks for nothing
FILE = 'libavcodec/dcadec.c'
PAIRS = [('s->x_bed_only = 1;', 's->x_bed_only = 0;')]
