# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: the edit list compared without the shift of the decoding times
FILE = 'libavformat/mov.c'
PAIRS = [('e[0].timestamp + sc->dts_shift)', 'e[0].timestamp)')]
