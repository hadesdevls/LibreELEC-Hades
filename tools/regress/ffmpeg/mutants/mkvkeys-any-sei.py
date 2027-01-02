# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: any message of H.264 taken for a recovery point
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                        if (sei == 6)\n',
          '                        if (sei == 6 || sei == 5)\n')]
