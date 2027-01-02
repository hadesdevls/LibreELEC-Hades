# mutant of ffmpeg-9999-07 for the stage tracksapart of run-ffmpeg.sh: the buffer of an application made larger, as before the patch
FILE = 'libavformat/seek.c'
PAIRS = [('    if (s->flags & AVFMT_FLAG_CUSTOM_IO)\n        return;\n',
          '')]
