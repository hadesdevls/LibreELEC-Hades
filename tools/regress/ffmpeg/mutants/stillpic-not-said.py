# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: a picture that was given to the parser whole, and not said
FILE = 'libavformat/mpegts.c'
PAIRS = [('            /* all of it was given already: say that it is whole */\n', '            continue;\n')]
