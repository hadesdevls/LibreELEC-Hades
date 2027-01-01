# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: any key frame after the time that is known taken for the first one
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                if (i >= 0 && sti->index_entries[i].pos <= cluster->pos)\n',
          '                if (i >= 0)\n')]
