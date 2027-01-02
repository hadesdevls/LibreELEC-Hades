# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: damaged metadata given
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('    if ((ff_mlp_calculate_parity(p + 2, length) ^ p[2 + length]) != 0xa9)\n        return 0;\n',
          '')]
