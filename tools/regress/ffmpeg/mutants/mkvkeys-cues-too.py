# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: looked for too in a file with cues
FILE = 'libavformat/matroskadec.c'
PAIRS = [('VIDEO && track->nb_cues < 2 &&\n           (track->nb_marked < 2 ||\n',
          'VIDEO &&\n           (1 ||\n'),
         ('           matroska->cues_parsing_deferred <= 0 &&\n',
          '')]
