# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: only sizes of up to 4 bytes read
FILE = 'libavformat/matroskadec.c'
PAIRS = [('    if (!length || length > end - p)\n',
          '    if (!length || length > end - p || length > 4)\n')]
