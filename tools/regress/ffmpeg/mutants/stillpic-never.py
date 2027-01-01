# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: no picture given before the next one
FILE = 'libavformat/mpegts.c'
PAIRS = [('            if (ts->still_pictures) {\n', '            if (0 && ts->still_pictures) {\n')]
