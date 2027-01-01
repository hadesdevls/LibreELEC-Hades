# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: a tag that says no language exported
FILE = 'libavformat/mov.c'
PAIRS = [('    if (code && !strcmp(code, "und"))\n        return 0;\n', '')]
