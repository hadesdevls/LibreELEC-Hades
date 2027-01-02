# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the objects in the order of the matrices
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('        const int ch = s->ch_assign[n];\n\n        for (int i = 0; i < s->blockpos; i++) {\n            const int64_t',
          '        const int ch = n;\n\n        for (int i = 0; i < s->blockpos; i++) {\n            const int64_t')]
