#ifndef CINEMANA_SUBTITLES_H
#define CINEMANA_SUBTITLES_H

#include "text.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    double start;
    double end;
    char *text; /* points into SubtitleTrack.arena; up to 3 lines separated by '\n' */
    uint32_t text_off;
    uint32_t hash;
} SubCue;

typedef struct {
    SubCue *cues;
    char *arena;         /* contiguous string arena replacing per-cue strdup() */
    size_t arena_used;
    size_t arena_cap;
    int count;
    int cap;
    double max_dur;
    int enabled;
    int font_size_level; /* 0=small (48px), 1=medium (60px), 2=large (72px) */
    double offset_sec;   /* sync offset in seconds [-15.0 .. +15.0] */

    /* Mutable active-cue lookup cache (avoids binary search & scratch copy every frame) */
    int last_cue_idx;
    double last_valid_start;
    double last_valid_end;
    int cached_line_count;
    char cached_scratch[1024];
    int cached_line_offs[4];
    uint64_t cached_hash;
} SubtitleTrack;

void subs_init(SubtitleTrack *st);
void subs_clear(SubtitleTrack *st);

/* Strip invisible BiDi/control/format/replacement codepoints and normalize spaces in-place. */
void subs_sanitize_utf8_inplace(char *s, int *out_stripped);

/* Parse raw SRT, WebVTT, or basic ASS/SSA Dialogue text (tag-stripped, text-only).
 * Auto-detects UTF-8 vs Windows-1256. Returns number of parsed cues. */
int subs_load_bytes(SubtitleTrack *st, const unsigned char *raw, size_t len);

/* Compute hash of currently visible cue(s) at time_sec (for Demand Rendering during playback). */
uint64_t subs_active_hash(SubtitleTrack *st, double time_sec);

/* Render active cue(s) at (time_sec + offset_sec). Moves above OSD when osd_visible != 0. */
void subs_render(SubtitleTrack *st, SDL_Renderer *ren, TextEngine *te, double time_sec, int osd_visible);

#endif
