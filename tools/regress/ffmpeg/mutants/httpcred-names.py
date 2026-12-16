# mutant of ffmpeg-9994-01 for the stage httpcred of run-ffmpeg.sh: the names of the fields compared with their case
FILE = 'libavformat/http.c'
PAIRS = [('    return (n == 13 && !av_strncasecmp(line, "Authorization", 13)) ||\n'
          '           (n == 6  && !av_strncasecmp(line, "Cookie", 6));\n',
          '    return (n == 13 && !strncmp(line, "Authorization", 13)) ||\n'
          '           (n == 6  && !strncmp(line, "Cookie", 6));\n')]
