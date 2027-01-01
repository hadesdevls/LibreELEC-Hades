# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: the file read again after it was found
FILE = 'libavformat/matroskadec.c'
PAIRS = [('         (index == sti->nb_index_entries - 1 && !known)) {',
          '         index == sti->nb_index_entries - 1) {')]
