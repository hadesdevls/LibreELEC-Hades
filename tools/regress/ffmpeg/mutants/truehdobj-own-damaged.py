# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the objects given when their own substream is damaged
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('        if ((get_bits(&gb, 8) ^ ff_mlp_calculate_parity(buf, size - 2)) != 0xa9 ||\n             get_bits(&gb, 8) != ff_mlp_checksum8(buf, size - 2))\n            return AVERROR_INVALIDDATA;',
          '        skip_bits(&gb, 16);')]
