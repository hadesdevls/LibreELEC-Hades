# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the box of MP4 not read, as before the patch
FILE = 'libavformat/mov.c'
PAIRS = [("{ MKTAG('e','l','n','g'), mov_read_elng },\n", "{ MKTAG('e','l','n','g'), mov_read_default },\n")]
