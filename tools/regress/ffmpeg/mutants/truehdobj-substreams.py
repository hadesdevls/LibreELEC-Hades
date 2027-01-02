# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: every substream taken for a part of the objects
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('o->substreams   = 0xf & (0xf << (3 - mh->extended_substream_info));',
          'o->substreams   = 0xf;')]
