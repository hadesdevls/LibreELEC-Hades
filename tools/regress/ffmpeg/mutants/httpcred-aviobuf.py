# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the origin not among the options a demuxer copies from its input
FILE = 'libavformat/aviobuf.c'
PAIRS = [('        "headers", "credentials_origin", "user_agent",', '        "headers", "user_agent",')]
