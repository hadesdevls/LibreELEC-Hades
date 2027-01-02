# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: looked for too in a file that marks them
FILE = 'libavformat/matroskadec.c'
PAIRS = [('           (track->nb_marked < 2 ||\n',
          '           (1 ||\n')]
