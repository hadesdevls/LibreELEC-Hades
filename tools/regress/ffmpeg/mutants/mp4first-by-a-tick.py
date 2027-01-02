# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: a picture that is in its place moved by the rounding
FILE = 'libavformat/mov.c'
PAIRS = [('FFABS(offset[i]) <= near)', '0)')]
