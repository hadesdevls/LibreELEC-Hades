# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: a packet without anything given to the player
FILE = 'libavformat/demux.c'
PAIRS = [('        if (!pkt->size && frame_end && !(sti->need_parsing && sti->parser)) {\n', '        if (0 && !pkt->size && frame_end && !(sti->need_parsing && sti->parser)) {\n')]
