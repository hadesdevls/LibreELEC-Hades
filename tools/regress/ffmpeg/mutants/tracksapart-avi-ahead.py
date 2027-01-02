# mutant of ffmpeg-9999-02 for the stage tracksapart of run-ffmpeg.sh: a stream that nobody wants ahead of the others
FILE = 'libavformat/avidec.c'
PAIRS = [('e->timestamp + get_duration(ast, e->size));',
          'e->timestamp + 4 * get_duration(ast, e->size));')]
