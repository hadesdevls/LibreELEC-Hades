# mutant of ffmpeg-9999-03 for the stage tracksapart of run-ffmpeg.sh: nothing forgotten of the segment where the playlist was left, as before the patch
FILE = 'libavformat/hls.c'
PAIRS = [('            reset_reading(pls);\n            pls->cur_seq_no = select_cur_seq_no(c, pls);\n',
          '            pls->cur_seq_no = select_cur_seq_no(c, pls);\n            pls->first_read_seq_no = -1;\n            pls->pb.pub.eof_reached = 0;\n')]
