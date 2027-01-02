# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: any picture of MPEG-4
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                    return data < end && !(data[0] >> 6);',
          '                    return data < end;')]
