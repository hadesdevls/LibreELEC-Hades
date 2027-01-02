# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the objects go on after an access unit that did not have them
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('        if (ret < 0 || s->end_of_stream)\n            s->restart_seen = 0;\n',
          '        if (s->end_of_stream)\n            s->restart_seen = 0;\n        else\n            s->restart_seen = 1;\n')]
