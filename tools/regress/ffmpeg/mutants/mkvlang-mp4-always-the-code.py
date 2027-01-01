# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the code of the tag where the media header has the same language written otherwise
FILE = 'libavformat/mov.c'
PAIRS = [('    if (code && (!t || ff_bcp47_to_iso639(t->value, &old) < 0 || !old ||\n                 strcmp(old, code)))\n', '    if (code)\n')]
