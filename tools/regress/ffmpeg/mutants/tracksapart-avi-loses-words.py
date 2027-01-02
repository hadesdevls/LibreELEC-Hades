# mutant of ffmpeg-9999-02 for the stage tracksapart of run-ffmpeg.sh: the subtitles of a GAB2 chunk left behind with the rest
FILE = 'libavformat/avidec.c'
PAIRS = [('        (best_st->codecpar->codec_type != AVMEDIA_TYPE_SUBTITLE ||\n         best_st->codecpar->codec_tag)) {',
          '        1) {')]
