# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: both put before the others
FILE = 'libavformat/mov.c'
PAIRS = [('place[1] = hole < 0 ? from - 1 : hole;', 'place[1] = from - 1;')]
