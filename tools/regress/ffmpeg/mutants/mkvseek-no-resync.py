# mutant of ffmpeg-9965 for the stage mkvseek of run-ffmpeg.sh: what is damaged taken for the end
FILE = 'libavformat/matroskadec.c'
PAIRS = [('            if (matroska_parse_cluster(matroska) < 0 && !matroska->done)\n                matroska_resync(matroska, matroska->resync_pos);\n',
          '            if (matroska_parse_cluster(matroska) < 0)\n                break;\n')]
