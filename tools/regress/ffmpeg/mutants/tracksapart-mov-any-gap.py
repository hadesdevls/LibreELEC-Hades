# mutant of ffmpeg-9999-05 for the stage tracksapart of run-ffmpeg.sh: a gap between two fragments that were read taken for one between
FILE = 'libavformat/mov.c'
PAIRS = [('            return unread;',
          '            return 1;')]
