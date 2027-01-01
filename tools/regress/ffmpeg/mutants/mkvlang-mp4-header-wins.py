# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: the language of the media header kept where the tag says another one
FILE = 'libavformat/mov.c'
PAIRS = [('    if (code && (!t || ff_bcp47_to_iso639(t->value, &old) < 0 || !old ||\n                 strcmp(old, code)))\n', '    if (code && !t)\n')]
