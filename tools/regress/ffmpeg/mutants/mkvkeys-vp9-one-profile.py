# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: profile 3 of VP9 read as the others
FILE = 'libavformat/matroskadec.c'
PAIRS = [('(data[0] & 0x30) == 0x30 ? !(data[0] & 0x06) : !(data[0] & 0x0C)',
          '!(data[0] & 0x0C)')]
