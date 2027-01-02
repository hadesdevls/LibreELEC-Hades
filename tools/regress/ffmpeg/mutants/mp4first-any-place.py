# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: a place farther than any decoder keeps a picture
FILE = 'libavformat/mov.c'
PAIRS = [('lost == 1 || places > MAX_REORDER_DELAY)', 'lost == 1)')]
