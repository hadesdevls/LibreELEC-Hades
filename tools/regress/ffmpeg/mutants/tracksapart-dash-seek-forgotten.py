# mutant of ffmpeg-9999-04 for the stage tracksapart of run-ffmpeg.sh: a seek made without it forgotten
FILE = 'libavformat/dashdec.c'
PAIRS = [('            pls->cur_timestamp = seek_pos_msec * 90;\n',
          '')]
