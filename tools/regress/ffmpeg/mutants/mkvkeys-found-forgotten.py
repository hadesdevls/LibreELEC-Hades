# mutant of ffmpeg-9999-06 for the stage mkvkeys of run-ffmpeg.sh: one that was found before the file marked others not known again where a seek goes back to it
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            (matroska->skip_to_keyframe && timecode == matroska->skip_to_timecode)) &&',
          '            0) &&')]
