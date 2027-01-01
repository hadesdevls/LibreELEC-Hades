# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: a picture given before its time
FILE = 'libavformat/mpegts.c'
PAIRS = [('        if (past < STILL_PICTURE_DELAY || past >= 1LL << 32)\n            continue;\n', '')]
