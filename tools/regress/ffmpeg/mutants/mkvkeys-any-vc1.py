# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: any picture of VC-1
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                if (code == 0x0D)\n                    return 0;\n',
          '                if (code == 0x0D)\n                    return 1;\n')]
