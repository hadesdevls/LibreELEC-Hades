# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: what follows the substreams taken for metadata where the track does not say so
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('o->has_metadata ? find_object_metadata',
          '1 ? find_object_metadata')]
