#ifndef CINEMANA_PROGRESS_H
#define CINEMANA_PROGRESS_H

#include <stdint.h>

typedef struct {
    char id[32];
    char title[192];
    char poster_url[512];
    char year[16];
    int kind; /* 1=movie, 2=series */
    double current_sec;
    double duration_sec;
    int percent;
    long long updated_at;
} ProgressEntry;

/* Initialize persistent watch progress store (loads existing JSON if present).
 * Starts the async background saver thread so progress_save_meta never blocks UI. */
void progress_init(const char *custom_path);

/* Flush any pending dirty watch progress synchronously to disk. */
void progress_flush_sync(void);

/* Flush pending progress and stop background persistence thread cleanly. */
void progress_shutdown(void);

/* Monotonically increasing generation counter incremented on every progress mutation. */
uint32_t progress_generation(void);

/* Retrieve saved progress for item id. Returns 1 if found with >= 5s, 0 otherwise. */
int progress_get(const char *id, ProgressEntry *out);

/* Save playback position asynchronously (preserves existing metadata if already stored).
 * Marks completed (deletes entry) if >= 93%. */
void progress_save(const char *id, double current_sec, double duration_sec);

/* Save playback position along with Continue Watching metadata (title, poster, year, kind).
 * Updates RAM immediately and schedules async background atomic write + fsync. */
void progress_save_meta(const char *id, const char *title, const char *poster_url,
                        const char *year, int kind,
                        double current_sec, double duration_sec);

/* Copy up to max_count most recently watched entries into out[]. Returns count copied. */
int progress_list_recent(ProgressEntry *out, int max_count);

/* Clear all saved watch progress entries and schedule async persistence. */
void progress_clear_all(void);

#endif
