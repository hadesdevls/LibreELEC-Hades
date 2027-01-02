# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: a sample of more than 24 bits cut to them
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('            if (sample != sign_extend(sample, 24)) {',
          '            if (0) {')]
