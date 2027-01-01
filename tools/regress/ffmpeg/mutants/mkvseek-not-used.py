# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: the file read from the last key frame known on, as before the patch
FILE = 'libavformat/matroskadec.c'
PAIRS = [('        known = matroska_index_around(',
          '        known = 0 && matroska_index_around(')]
