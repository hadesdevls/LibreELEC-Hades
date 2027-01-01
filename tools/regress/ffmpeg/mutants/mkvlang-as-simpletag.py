# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the tag written among the tags of the track too
FILE = 'libavformat/matroskaenc.c'
PAIRS = [('            (av_strcasecmp(name, "language") &&\n             av_strcasecmp(name, "language_bcp47"))) &&\n', '            av_strcasecmp(name, "language")) &&\n')]
