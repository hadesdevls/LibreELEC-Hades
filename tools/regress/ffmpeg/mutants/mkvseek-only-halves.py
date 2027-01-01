# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: looked for only by halves
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            if (step % 3 != 2 && to_time',
          '            if (step < 0 && to_time')]
