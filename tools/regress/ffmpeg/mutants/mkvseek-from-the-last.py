# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: looked for from the key frame known, not from the one before it
FILE = 'libavformat/matroskadec.c'
PAIRS = [('sti->index_entries[FFMAX(i - 1, 0)].pos;',
          'sti->index_entries[i].pos;')]
