# mutant of ffmpeg-9999-05 for the stage tracksapart of run-ffmpeg.sh: what is inserted at the current sample passed over, as before the patch
FILE = 'libavformat/mov.c'
PAIRS = [('            (index_entry_pos == sc->current_sample && sc->seek_pending)) {',
          '            index_entry_pos == sc->current_sample) {'),
         ('            (index_entry_pos == sc->tts_index && sc->seek_pending))',
          '            index_entry_pos == sc->tts_index)')]
