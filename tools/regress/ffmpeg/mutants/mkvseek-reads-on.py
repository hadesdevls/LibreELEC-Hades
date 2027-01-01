# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: read on after the time
FILE = 'libavformat/matroskadec.c'
PAIRS = [('                if (cluster->timecode / track->time_scale > timestamp)\n',
          '                if (cluster->timecode / track->time_scale > timestamp + 60000)\n')]
