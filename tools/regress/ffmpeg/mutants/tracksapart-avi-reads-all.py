# mutant of ffmpeg-9999-02 for the stage tracksapart of run-ffmpeg.sh: the chunks of a stream that nobody wants read, as before the patch
FILE = 'libavformat/avidec.c'
PAIRS = [('    if (best_st->discard >= AVDISCARD_ALL &&\n',
          '    if (0 && best_st->discard >= AVDISCARD_ALL &&\n')]
