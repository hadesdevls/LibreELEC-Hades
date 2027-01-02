# mutant of ffmpeg-9999-05 for the stage tracksapart of run-ffmpeg.sh: the sample that a seek went to not kept when others are inserted before it
FILE = 'libavformat/mov.c'
PAIRS = [('            (index_entry_pos == sc->current_sample && sc->seek_pending)) {',
          '            0) {'),
         ('            (index_entry_pos == sc->tts_index && sc->seek_pending))',
          '            0)')]
