# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: the key frame not looked for farther back
FILE = 'libavformat/matroskadec.c'
PAIRS = [('        if (from == before || (i >= 0 &&',
          '        if (1 || from == before || (i >= 0 &&')]
