# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: a code of the bibliography, as those of Matroska are
FILE = 'libavformat/mov.c'
PAIRS = [('ff_convert_lang_to(code, AV_LANG_ISO639_2_TERM)', 'code')]
