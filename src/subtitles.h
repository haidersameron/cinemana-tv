#ifndef CINEMANA_SUBTITLES_H
#define CINEMANA_SUBTITLES_H

#include "text.h"
#include <stddef.h>

typedef struct {
    double start;
    double end;
    char *text; /* up to 3 lines separated by '\n' */
} SubCue;

typedef struct {
    SubCue *cues;
    int count;
    int cap;
    double max_dur;
    int enabled;
    int font_size_level; /* 0=small (48px), 1=medium (60px), 2=large (72px) */
    double offset_sec;   /* sync offset in seconds [-15.0 .. +15.0] */
} SubtitleTrack;

void subs_init(SubtitleTrack *st);
void subs_clear(SubtitleTrack *st);

/* Strip invisible BiDi/control/format/replacement codepoints and normalize spaces in-place. */
void subs_sanitize_utf8_inplace(char *s, int *out_stripped);

/* Parse raw SRT, WebVTT, or basic ASS/SSA Dialogue text (tag-stripped, text-only).
 * Auto-detects UTF-8 vs Windows-1256. Returns number of parsed cues. */
int subs_load_bytes(SubtitleTrack *st, const unsigned char *raw, size_t len);

/* Render active cue(s) at (time_sec + offset_sec). Moves above OSD when osd_visible != 0. */
void subs_render(const SubtitleTrack *st, SDL_Renderer *ren, TextEngine *te, double time_sec, int osd_visible);

#endif
