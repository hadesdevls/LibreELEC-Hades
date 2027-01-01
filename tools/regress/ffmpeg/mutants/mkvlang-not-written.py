# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the element not written
FILE = 'libavformat/matroskaenc.c'
PAIRS = [('    if (bcp47)\n        put_ebml_string(pb, MATROSKA_ID_TRACKLANGUAGEBCP47', '    if (0)\n        put_ebml_string(pb, MATROSKA_ID_TRACKLANGUAGEBCP47')]
