# mutant of ffmpeg-9998-52 for the stage truehdobj of run-ffmpeg.sh: the channels taken after the matrices of the mix
FILE = 'libavcodec/mlpdec.c'
PAIRS = [('    if (m->objects && m->objects->nb_channels)\n        keep_object_channels(m);\n\n    if ((ret = output_data(m, m->max_decoded_substream, frame, got_frame_ptr)) < 0)\n        return ret;\n',
          '    if ((ret = output_data(m, m->max_decoded_substream, frame, got_frame_ptr)) < 0)\n        return ret;\n\n    if (m->objects && m->objects->nb_channels)\n        keep_object_channels(m);\n')]
