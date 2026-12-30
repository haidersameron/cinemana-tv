#ifndef CINEMANA_POSTER_CACHE_H
#define CINEMANA_POSTER_CACHE_H

#include <SDL2/SDL.h>
#include <stddef.h>
#include <stdint.h>

#define POSTER_W          240
#define POSTER_H          360
#define POSTER_CORNER_RAD 16
#define POSTER_CACHE_MAX  512
#define POSTER_WORKERS    6

/* Pre-cooked binary disk cache header (.cimg, 16 bytes) */
#define CIMG_MAGIC        0x474D4943u /* "CIMG" little-endian */
#define CIMG_VERSION      1u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t accent_rgb;
    uint16_t width;
    uint16_t height;
} CimgHeader;

/* Fixed-point 16.16 cover-fit bilinear downscale (zero float in inner loops) */
unsigned char *poster_downscale_rgba_fp(const unsigned char *src, int sw, int sh, int dw, int dh);

/* Bake anti-aliased rounded corners (radius pixels) into RGBA alpha channel */
void poster_bake_rounded_alpha(unsigned char *rgba, int w, int h, int radius);

/* Pre-cooked .cimg binary disk serialization (Header + 240x360 RGBA + 96x54 frost RGBA) */
int poster_cimg_write_file(const char *path, const unsigned char *thumb_rgba, int w, int h,
                           const unsigned char *frost_rgba, uint32_t accent_rgb);
int poster_cimg_read_file(const char *path, unsigned char **out_thumb, int *out_w, int *out_h,
                          unsigned char **out_frost, uint32_t *out_accent);

/* Lifecycle */
void poster_cache_init(int64_t launch_t0_ms);
void poster_cache_begin_shutdown(void);
void poster_cache_shutdown(void);

/* Advance frame counter once per UI render frame */
void poster_cache_next_frame(void);

/* O(1) hash lookup & priority queue (thread-safe) */
void poster_cache_get_or_queue(const char *url, int priority, int64_t now_ms,
                               SDL_Texture **out_tex, SDL_Texture **out_frost,
                               uint32_t *out_accent, Uint8 *out_alpha);

/* Returns 1 if URL is currently in failed state */
int poster_cache_is_failed(const char *url);

/* Adaptive GPU upload step: pass 2-3 while animating, 10-12 when idle.
 * Returns number of newly uploaded posters (>0 triggers Demand Rendering redraw). */
int poster_cache_upload_step(SDL_Renderer *ren, int max_uploads);

/* Demand Rendering queries */
int poster_cache_has_pending(void);
int poster_cache_has_ready_uploads(void);
int poster_cache_has_fading(int64_t now_ms);

/* Automatic Memory Pressure Safety Valve (webOS 5.6 OOM protection) */
void poster_cache_set_mode_player(int in_player, const char *keep_url);
void poster_cache_on_background(void);
void poster_cache_check_memory_pressure(double rss_mb);

/* Live telemetry for HUD / Settings */
void poster_cache_get_stats(int *out_tex_count, double *out_tex_mb, long *out_first_poster_ms);

#endif
