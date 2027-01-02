# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: two places taken for one where some pictures last longer
FILE = 'libavformat/mov.c'
PAIRS = [('near = FFMIN(near, (', 'near = FFMAX(near == INT64_MAX ? 0 : near, (')]
