#ifndef CINEMANA_SETTINGS_H
#define CINEMANA_SETTINGS_H

typedef struct {
    char preferred_quality[32];  /* "" = auto highest <= 1080p, or e.g. "1080p", "720p" */
    char preferred_sub_lang[16]; /* default "ar" */
    int sub_enabled;             /* 0 or 1, default 1 */
    int sub_size_level;          /* 0=48px, 1=60px, 2=72px (default 1) */
    int seek_step_sec;           /* 10 | 15 | 30 (default 10) */
    int auto_play_next_episode;  /* 0 or 1, default 1 */
    int video_scale_mode;        /* 0=Fit | 1=Zoom (default 0) */
    int show_dev_hud;            /* 0 or 1, default 0 */
} AppSettings;

/* Populate out with sanitized default settings. */
void settings_defaults(AppSettings *out);

/* Clamp/validate all fields in s to legal values. */
void settings_sanitize(AppSettings *s);

/* Initialize persistent settings store (loads cinemana-native-settings.json if present).
 * If custom_path is NULL, picks a writable directory matching progress.c. */
void settings_init(const char *custom_path);

/* Thread-safe copy of the current in-memory settings. */
void settings_get(AppSettings *out);

/* Sanitize, update in-memory settings, and persist atomically to disk. */
void settings_save(const AppSettings *in);

/* Atomic single-field setters (update + sanitize + persist). */
void settings_set_preferred_quality(const char *quality);
void settings_set_preferred_sub_lang(const char *lang);
void settings_set_sub_enabled(int enabled);
void settings_set_sub_size_level(int level);
void settings_set_seek_step_sec(int sec);
void settings_set_auto_play_next_episode(int enabled);
void settings_set_video_scale_mode(int mode);
void settings_set_show_dev_hud(int show);

#endif
