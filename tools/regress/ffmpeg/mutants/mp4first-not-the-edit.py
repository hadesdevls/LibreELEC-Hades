# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: the time of the edit list not used
FILE = 'libavformat/mov.c'
PAIRS = [('if (sc->elst_data[i].time > 0 && FFABS(', 'if (0 && FFABS(')]
