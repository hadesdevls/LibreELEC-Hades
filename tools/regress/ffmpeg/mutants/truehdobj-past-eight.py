# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the check of the ninth channel and those after it not as the one of the first ones
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('(sample & 0xffffff) << (ch & 7)',
          '(uint32_t)((sample & 0xffffff) << ch)')]
