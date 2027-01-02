# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: any picture of H.264
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                    return type == 5;\n',
          '                    return 1;\n')]
