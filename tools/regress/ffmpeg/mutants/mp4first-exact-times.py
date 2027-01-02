# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: times that are rounded not known
FILE = 'libavformat/mov.c'
PAIRS = [('near = FFMIN(near, (', 'near = FFMIN(0, (')]
