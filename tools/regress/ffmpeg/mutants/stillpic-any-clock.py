# mutant of ffmpeg-9963 for the stage stillpic of run-ffmpeg.sh: the clock of another programme
FILE = 'libavformat/mpegts.c'
PAIRS = [('pes->picture_dts == AV_NOPTS_VALUE ||\n            pes->pcr_pid >= 0 && pes->pcr_pid != ts->current_pid)', 'pes->picture_dts == AV_NOPTS_VALUE)')]
