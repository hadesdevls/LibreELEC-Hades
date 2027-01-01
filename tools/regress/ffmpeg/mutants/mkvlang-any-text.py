# mutant of ffmpeg-9964 for the stage mkvlang of run-ffmpeg.sh: a text that is no tag taken for one
FILE = 'libavformat/avlanguage.c'
PAIRS = [('            return AVERROR_INVALIDDATA;\n        if (subtag == tag) {\n            if (letters < len)\n                return AVERROR_INVALIDDATA;\n', '            break;\n        if (subtag == tag) {\n')]
