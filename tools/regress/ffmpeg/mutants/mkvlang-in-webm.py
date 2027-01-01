# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the element written in WebM
FILE = 'libavformat/matroskaenc.c'
PAIRS = [('    if (IS_WEBM(mkv) || !bcp47 ||\n', '    if (!bcp47 ||\n')]
