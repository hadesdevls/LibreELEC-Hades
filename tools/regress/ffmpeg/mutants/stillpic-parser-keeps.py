# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: the picture left in the parser
FILE = 'libavformat/demux.c'
PAIRS = [('            if (frame_end && (ret = parse_packet(s, pkt, st->index, 1)) < 0)\n', '            if (0 && frame_end && (ret = parse_packet(s, pkt, st->index, 1)) < 0)\n')]
