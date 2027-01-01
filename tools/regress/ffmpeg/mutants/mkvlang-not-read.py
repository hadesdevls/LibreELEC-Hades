# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the element not read, as before the patch
FILE = 'libavformat/matroskadec.c'
PAIRS = [('    { MATROSKA_ID_TRACKLANGUAGEBCP47,    EBML_STR,   0, 0, offsetof(MatroskaTrack, language_bcp47) },\n', '')]
