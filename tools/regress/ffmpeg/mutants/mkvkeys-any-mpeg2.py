# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: any picture of MPEG-2
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                if (code == 0x00)\n                    return 0;\n',
          '                if (code == 0x00)\n                    return 1;\n')]
