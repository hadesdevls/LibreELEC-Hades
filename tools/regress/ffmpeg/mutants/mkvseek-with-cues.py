# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: done in the files that have cues too
FILE = 'libavformat/matroskadec.c'
PAIRS = [('    no_cues = matroska->index.nb_elem < 2;\n',
          '    no_cues = 1;\n')]
