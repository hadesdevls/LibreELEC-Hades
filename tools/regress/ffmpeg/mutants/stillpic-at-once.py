# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: a picture taken as whole as soon as its time comes
FILE = 'libavformat/mpegts.c'
PAIRS = [('#define STILL_PICTURE_DELAY 45000', '#define STILL_PICTURE_DELAY 1')]
