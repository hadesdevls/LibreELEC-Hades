# mutant of ffmpeg-9999-05 for the stage tracksapart of run-ffmpeg.sh: the other streams sought to the last known sample before the time, as before the patch
FILE = 'libavformat/mov.c'
PAIRS = [('            if (sample >= 0 && mov_hole_after(',
          '            if (0 && mov_hole_after(')]
