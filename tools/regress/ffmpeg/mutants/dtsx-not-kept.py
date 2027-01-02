# mutant of ffmpeg-9998-45 for the stage dtsx of run-ffmpeg.sh: the speakers come and go with the extension
FILE = 'libavcodec/dca_xll.c'
PAIRS = [('    s->x_heights_decoded = 0;\n', '    s->x_heights_decoded = s->x_heights = 0;\n')]
