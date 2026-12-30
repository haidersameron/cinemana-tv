#ifndef CINEMANA_UTIL_H
#define CINEMANA_UTIL_H

#include <SDL2/SDL.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>

struct cJSON;

/* Monotonic clocks */
int64_t util_now_mono_ms(void);
int64_t util_now_mono_us(void);

/* Fast inline math & geometry helpers */
static inline float util_clampf01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static inline float util_clampf_range(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline Uint8 util_clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (Uint8)v;
}

static inline int util_pt_in(int x, int y, SDL_Rect r) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

static inline SDL_Rect util_scale_rect_c(SDL_Rect r, float scale) {
    int nw = (int)roundf((float)r.w * scale);
    int nh = (int)roundf((float)r.h * scale);
    SDL_Rect out = { r.x - (nw - r.w) / 2, r.y - (nh - r.h) / 2, nw, nh };
    return out;
}

static inline SDL_Rect util_intersect_rect(SDL_Rect a, SDL_Rect b) {
    int x0 = a.x > b.x ? a.x : b.x;
    int y0 = a.y > b.y ? a.y : b.y;
    int x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    int y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    SDL_Rect out = { x0, y0, x1 > x0 ? (x1 - x0) : 0, y1 > y0 ? (y1 - y0) : 0 };
    return out;
}

/* FNV-1a 64-bit hashing */
#define UTIL_FNV1A_64_OFFSET 14695981039346656037ULL
#define UTIL_FNV1A_64_PRIME  1099511628211ULL

uint64_t util_fnv1a_64(const char *s);
uint64_t util_fnv1a_64_bytes(const void *data, size_t len, uint64_t seed);

/* String utilities */
int  util_str_icontains(const char *haystack, const char *needle);
void util_trim_ascii(char *s);

/* Filesystem & atomic config storage */
int   util_is_dir_writable(const char *dir);
int   util_ensure_writable_dir(const char *dir);
void  util_pick_config_path(const char *custom_path, const char *filename, char *out, size_t cap);
int   util_atomic_write_file(const char *path, const void *data, size_t len, int do_fsync);
char *util_read_file_text(const char *path, size_t max_bytes, size_t *out_len);

/* Shared cJSON helpers */
const char *util_json_str(const struct cJSON *obj, const char *key);
int         util_json_int(const struct cJSON *obj, const char *key, int def_val);
double      util_json_double(const struct cJSON *obj, const char *key, double def_val);
int         util_json_bool(const struct cJSON *obj, const char *key, int def_val);
void        util_json_copy_id(const struct cJSON *obj, const char *key, char *out, size_t cap);

/* System info */
int  util_cpu_cores(void);
void util_read_proc_memory(double *out_rss_mb, double *out_peak_mb);

#endif
