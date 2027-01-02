# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: the cues of the sound taken for those of the picture
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            no_cues |= tracks[i].nb_cues < 2;\n',
          '            no_cues |= 0;\n')]
