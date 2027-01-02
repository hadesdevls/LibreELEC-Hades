# mutant of ffmpeg-9998-45 for the stage dtsx of run-ffmpeg.sh: a damaged extension played as it is
FILE = 'libavcodec/dca_xll.c'
PAIRS = [('                if (err < 0) {\n', '                if (err == 1) {\n')]
