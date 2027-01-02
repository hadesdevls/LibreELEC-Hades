# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: the offsets left as they are, as before the patch
FILE = 'libavformat/mov.c'
PAIRS = [('    mov_fix_first_offsets(mov, st);\n', '')]
