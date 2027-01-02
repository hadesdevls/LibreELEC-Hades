# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: the last of several free places taken
FILE = 'libavformat/mov.c'
PAIRS = [('if (hole >= 0 || lost == 1 ||', 'if (lost == 1 ||')]
