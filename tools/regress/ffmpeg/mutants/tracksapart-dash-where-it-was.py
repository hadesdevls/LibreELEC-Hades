# mutant of ffmpeg-9999-04 for the stage tracksapart of run-ffmpeg.sh: what the others have read since not looked at
FILE = 'libavformat/dashdec.c'
PAIRS = [('                for (j = 0; j < c->n_videos; j++)\n                    if (c->videos[j]->ctx)\n                        now',
          '                for (j = 0; j < 0; j++)\n                    if (c->videos[j]->ctx)\n                        now'),
         ('                for (j = 0; j < c->n_audios; j++)\n                    if (c->audios[j]->ctx)\n                        now',
          '                for (j = 0; j < 0; j++)\n                    if (c->audios[j]->ctx)\n                        now')]
