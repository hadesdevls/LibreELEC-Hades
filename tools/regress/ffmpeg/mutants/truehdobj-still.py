# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the matrices start each access unit where the one before started
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('            mat->coeff[ch] += (unsigned)mat->delta[ch];',
          '            mat->coeff[ch] += 0;')]
