# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: no free place taken for known where too few are seen
FILE = 'libavformat/mov.c'
PAIRS = [('lost == 2 && hole < 0 && places <= MAX_REORDER_DELAY', '0')]
