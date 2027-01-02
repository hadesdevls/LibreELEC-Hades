# mutant of ffmpeg-9999-02 for the stage tracksapart of run-ffmpeg.sh: the option with the flags that it came from, and not 1
FILE = 'libavformat/avidec.c'
PAIRS = [('        avi->non_interleaved = 1; /* (not the flags that it came from) */\n',
          '')]
