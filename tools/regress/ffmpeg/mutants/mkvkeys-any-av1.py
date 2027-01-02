# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: any OBU of AV1 taken for a sequence header
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            if (type == 1)\n',
          '            if (type == 1 || type == 5)\n')]
