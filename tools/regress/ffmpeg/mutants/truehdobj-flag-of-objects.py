# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: any bit of the decimal 80 taken for the one that says that there are objects, as in the first patch
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('!(mh->substream_info & 0x80)',
          '!(mh->substream_info & 80)')]
