# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: looked at past the first group of pictures
FILE = 'libavformat/mov.c'
PAIRS = [('if (e[count].flags & AVINDEX_KEYFRAME || dts', 'if (dts')]
