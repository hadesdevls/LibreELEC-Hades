# mutant of ffmpeg-9998-45 for the stage dtsx of run-ffmpeg.sh: the front heights given as the rear ones
FILE = 'libavcodec/dca_xll.c'
PAIRS = [('    DCA_SPEAKER_Lh, DCA_SPEAKER_Rh, DCA_SPEAKER_Lhr, DCA_SPEAKER_Rhr\n',
          '    DCA_SPEAKER_Lhr, DCA_SPEAKER_Rhr, DCA_SPEAKER_Lh, DCA_SPEAKER_Rh\n')]
