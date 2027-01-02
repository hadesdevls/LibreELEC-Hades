# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: a recovery point of H.264 not taken for a place to start at
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                        if (sei == 6)\n                            return 1;\n',
          '')]
