# mutant of ffmpeg-9999-08 for the stage mp4first of run-ffmpeg.sh: places that later pictures have taken for free
FILE = 'libavformat/mov.c'
PAIRS = [('dts[i] + shift <= end; i++, places++', '1; i++, places++')]
