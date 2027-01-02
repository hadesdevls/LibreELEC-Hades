# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the noise as loud as where the coefficients have four bits less
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('(1LL << (mat->noise_shift + 11))',
          '(1LL << (mat->noise_shift + 7))')]
