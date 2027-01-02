# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: the pictures not looked at, as before the patch
FILE = 'libavformat/matroskadec.c'
PAIRS = [('    return track->type == MATROSKA_TRACK_TYPE_VIDEO && track->nb_cues < 2',
          '    return 0 && track->nb_cues < 2')]
