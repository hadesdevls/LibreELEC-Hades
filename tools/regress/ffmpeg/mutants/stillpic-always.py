# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: the option on where nobody asked for it
FILE = 'libavformat/mpegts.c'
PAIRS = [('offsetof(MpegTSContext, still_pictures), AV_OPT_TYPE_BOOL,\n     {.i64 = 0}', 'offsetof(MpegTSContext, still_pictures), AV_OPT_TYPE_BOOL,\n     {.i64 = 1}')]
