# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: the first one put where the second one goes
FILE = 'libavformat/mov.c'
PAIRS = [('before   = lost == 2 && hole < 0 ? 2 : 1;', 'before   = 1;')]
