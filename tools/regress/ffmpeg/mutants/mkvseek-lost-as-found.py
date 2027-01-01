# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: what could not be read taken for what is not there, and looked for on and on
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            return pb->error ? pb->error : AVERROR_EOF;\n        pos++;\n',
          '            return AVERROR_EOF;\n        pos++;\n'),
         ('        if (matroska->done && pb->error)\n            return 0;\n', '')]
