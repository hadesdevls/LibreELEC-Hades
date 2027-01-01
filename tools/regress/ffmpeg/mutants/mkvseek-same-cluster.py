# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: a key frame in the first cluster read taken as it is
FILE = 'libavformat/matroskadec.c'
PAIRS = [('sti->index_entries[i].pos > from))',
          'sti->index_entries[i].pos >= from))')]
