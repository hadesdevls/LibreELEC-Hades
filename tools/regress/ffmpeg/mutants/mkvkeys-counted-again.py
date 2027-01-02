# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: the first key frame counted each time it is read
FILE = 'libavformat/matroskadec.c'
PAIRS = [('(track->nb_marked < 2 && timecode != track->marked)',
          'track->nb_marked < 2')]
