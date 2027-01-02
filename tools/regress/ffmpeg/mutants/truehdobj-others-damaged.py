# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the objects given beside a damaged substream that they are made of
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('    if ((m->intact_substreams | 1 << OBJECT_SUBSTREAM) & o->substreams ^ o->substreams)\n        return AVERROR_INVALIDDATA;\n',
          '')]
