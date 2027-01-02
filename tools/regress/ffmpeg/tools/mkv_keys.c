/*
 * Jumps in Matroska films that only mark their first picture as a key frame (ffmpeg-9999-06): the films and the jumps
 * are those of mkv_seek.c, which says what each one is and what must be.
 */
#define MKV_KEYS
#include "mkv_seek.c"
