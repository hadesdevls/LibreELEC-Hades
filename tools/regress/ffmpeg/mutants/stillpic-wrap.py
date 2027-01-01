# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: a clock that wraps
FILE = 'libavformat/mpegts.c'
PAIRS = [('        past = (pcr - pes->picture_dts) & 0x1ffffffffLL;\n', '        past = pcr - pes->picture_dts;\n')]
