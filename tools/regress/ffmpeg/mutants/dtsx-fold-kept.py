# mutant of ffmpeg-9998-45 for the stage dtsx of run-ffmpeg.sh: the heights stay in the bed too
FILE = 'libavcodec/dca_xll.c'
PAIRS = [('(SUINT)mul15(height[k], DCA_XLL_X_HEIGHT_FOLD)', '(SUINT)mul15(height[k], 0)')]
