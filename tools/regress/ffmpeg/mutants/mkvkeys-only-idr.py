# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: only the IDR pictures of HEVC
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                    return type >= 16 && type <= 21;',
          '                    return type == 19 || type == 20;')]
