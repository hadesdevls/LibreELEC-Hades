# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: only the first message looked at
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                        p += 2 + bytes;\n',
          '                        break;\n')]
