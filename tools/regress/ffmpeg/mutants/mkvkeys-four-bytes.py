# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: each length taken as one of 4 bytes
FILE = 'libavformat/matroskadec.c'
PAIRS = [('        length = (par->extradata[hevc ? 21 : 4] & 3) + 1;',
          '        length = 4;')]
