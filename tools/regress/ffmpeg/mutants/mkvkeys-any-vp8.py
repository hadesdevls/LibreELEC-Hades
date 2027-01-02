# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: any picture of VP8
FILE = 'libavformat/matroskadec.c'
PAIRS = [('        return size > 2 && !(data[0] & 1);',
          '        return size > 2;')]
