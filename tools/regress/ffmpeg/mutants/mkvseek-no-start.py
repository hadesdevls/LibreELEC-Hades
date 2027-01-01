# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: nothing done where no key frame is known yet
FILE = 'libavformat/matroskadec.c'
PAIRS = [('    while (no_cues && !sti->nb_index_entries) {',
          '    while (0 && no_cues && !sti->nb_index_entries) {')]
