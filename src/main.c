#include "arabic.h"
#include "catalog.h"
#include "home_ui.h"
#include "http.h"
#include "player_ui.h"
#include "progress.h"
#include "search_fuzzy.h"
#include "settings.h"
#include "subtitles.h"
#include "text.h"
#include "ui_fx.h"
#include "video_webos.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "../third_party/stb_image.h"
#include "../third_party/cJSON.h"

#include <SDL2/SDL.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.1.2"
#endif

#define APP_ID_STR "com.cinemana.c"
#define POSTER_W 240
#define POSTER_H 360
#define POSTER_CACHE_MAX 192
#define POSTER_WORKERS 6
#define SUMMARY_CACHE_MAX 32

/* LG webOS remote scancodes / keycodes */
#define WEBOS_SCANCODE_BACK 482
#define WEBOS_SCANCODE_CURSOR_SHOW 484
#define WEBOS_SCANCODE_CURSOR_HIDE 485
#define WEBOS_SCANCODE_RED 486
#define WEBOS_SCANCODE_GREEN 487
#define WEBOS_SCANCODE_YELLOW 488
#define WEBOS_SCANCODE_EXIT 505

typedef struct {
    char url[512];
    unsigned char *rgba_ready;
    unsigned char *frost_ready;
    int tex_w;
    int tex_h;
    int state; /* 0=empty, 1=queued, 2=fetching, 3=pixels_ready, 4=uploaded, -1=failed */
    int priority; /* 3=focused/hero, 2=visible, 1=prefetch */
    uint64_t req_seq;
    int64_t uploaded_ms;
    SDL_Texture *tex;
    SDL_Texture *frost_tex;
    uint32_t accent_rgb;
    uint64_t last_used;
    uint64_t last_frame;
    int64_t failed_ms;
    int fail_count;
} PosterSlot;

typedef struct {
    char id[32];
    char story[512];
    int duration_min;
    int state; /* 0=empty, 1=fetching, 2=ready, -1=failed */
    uint64_t last_used;
} SummarySlot;

#define MAX_QUALITIES 8
#define MAX_SUB_TRACKS 32

typedef struct {
    char url[2048];
    char label[32];
    char name[64];
    char container[24];
    int height;
    int score;
} StreamQuality;

typedef struct {
    char url[1024];
    char label[64];
    char lang[16];
    int score;
} SubTrackOption;

typedef struct {
    int ready;
    int failed;
    StreamQuality qualities[MAX_QUALITIES];
    int quality_count;
    long api_ms;
    char err_msg[160];
} StreamFetchResult;

typedef struct {
    int ready;
    int is_switch;
    int switch_track_idx;
    SubTrackOption tracks[MAX_SUB_TRACKS];
    int track_count;
    int has_intro_skipping;
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count;
    unsigned char *sub_bytes;
    size_t sub_len;
    long fetch_ms;
} SubFetchResult;

static pthread_mutex_t g_data_lock = PTHREAD_MUTEX_INITIALIZER;

/* Growable Catalog State (no fixed 20-item limit anywhere!) */
static CatalogList g_hero;
static CatalogList g_cw;
static CatalogGroup g_home_groups[MAX_HOME_GROUPS];
static int g_home_group_count = 0;
static unsigned g_home_seq = 0;
static int g_home_state = 0; /* 0=loading, 1=loaded, -1=error */
static char g_home_error[256] = "";
static CollectionItemApi g_collections[MAX_COLLECTIONS];
static int g_collection_count = 0;

static int g_search_years[MAX_SEARCH_YEARS];
static int g_search_year_count = 0;
static CatalogList g_search_list;
static SeriesDetailState g_series_detail;
static CatalogList g_col_videos;

/* Bounded LRU Poster Cache (max 192 slots, anti-thrash eviction, 6 workers, disk cache) */
static PosterSlot g_posters[POSTER_CACHE_MAX];
static uint64_t g_poster_clock = 0;
static uint64_t g_poster_req_seq = 0;
static uint64_t g_poster_frame_id = 0;
static int g_poster_workers_running = 1;
static pthread_cond_t g_poster_cond = PTHREAD_COND_INITIALIZER;
static char g_poster_cache_dir[512] = "";

/* CPU Decode Semaphore (DEC_SLOTS = 2 so 6 workers never starve ARMv7 UI thread) */
#define POSTER_DEC_SLOTS 2
static pthread_mutex_t g_dec_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_dec_cond = PTHREAD_COND_INITIALIZER;
static int g_dec_active = 0;

/* Bounded LRU Summary Ring Cache (32 synopses for Unfold Home unit cards) */
static SummarySlot g_summaries[SUMMARY_CACHE_MAX];
static uint64_t g_summary_clock = 0;

static char g_active_host[128] = "https://cinemana.shabakaty.cc/api/android/";

static StreamFetchResult g_stream_res;
static SubFetchResult g_sub_res;
static unsigned g_play_req_seq = 0;
static unsigned g_stream_req_seq = 0;
static unsigned g_sub_switch_seq = 0;
static int g_stream_fetching = 0;
static int g_sub_fetching = 0;
static SubtitleTrack g_subs;
static int g_active_has_intro_skipping = 0;
static IntroSkipSegment g_active_intro_skips[MAX_INTRO_SKIPS];
static int g_active_intro_skip_count = 0;

/* Live Benchmark Metrics */
static int64_t g_t0_launch_ms = 0;
static long g_first_frame_ms = 0;
static long g_grid_api_ms = 0;
static long g_first_poster_ms = 0;
static int64_t g_play_pressed_ms = 0;
static long g_stream_api_ms = 0;
static long g_sub_api_ms = 0;
static long g_total_ttff_ms = 0;

static int64_t g_last_input_us = 0;
static int g_input_pending = 0;
static double g_input_last_ms = 0.0;
static double g_input_sum_ms = 0.0;
static double g_input_max_ms = 0.0;
static int g_input_samples = 0;

static double g_fps = 0.0;
static double g_rss_mb = 0.0;
static double g_peak_mb = 0.0;
static int g_tex_count = 0;
static double g_tex_mb = 0.0;
static int g_show_hud = 0;
static int g_app_background = 0;

static FILE *g_bench_log = NULL;

static int64_t now_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000LL);
}

static int64_t now_mono_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000LL + (int64_t)(ts.tv_nsec / 1000LL);
}

static void bench_log(const char *msg) {
    fprintf(stderr, "[bench @%lldms] %s\n", (long long)(now_mono_ms() - g_t0_launch_ms), msg);
    if (g_bench_log) {
        fprintf(g_bench_log, "[%lldms] %s\n", (long long)(now_mono_ms() - g_t0_launch_ms), msg);
        fflush(g_bench_log);
    }
}

static void update_proc_memory(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        long kb = 0;
        if (sscanf(line, "VmRSS: %ld kB", &kb) == 1) {
            g_rss_mb = kb / 1024.0;
        } else if (sscanf(line, "VmPeak: %ld kB", &kb) == 1) {
            g_peak_mb = kb / 1024.0;
        }
    }
    fclose(f);
}

static unsigned char *downscale_rgba(const unsigned char *src, int sw, int sh, int dw, int dh) {
    if (!src || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return NULL;
    unsigned char *dst = (unsigned char *)malloc((size_t)dw * (size_t)dh * 4);
    if (!dst) return NULL;

    /* Cover-fit center crop so landscape banners never squish into 2:3 portrait cards */
    float src_aspect = (float)sw / (float)sh;
    float dst_aspect = (float)dw / (float)dh;
    float crop_x = 0.0f, crop_y = 0.0f;
    float crop_w = (float)sw, crop_h = (float)sh;
    if (src_aspect > dst_aspect * 1.02f) {
        crop_w = (float)sh * dst_aspect;
        crop_x = ((float)sw - crop_w) * 0.5f;
    } else if (src_aspect < dst_aspect * 0.98f) {
        crop_h = (float)sw / dst_aspect;
        crop_y = ((float)sh - crop_h) * 0.5f;
    }

    float sx_ratio = crop_w / (float)dw;
    float sy_ratio = crop_h / (float)dh;
    for (int y = 0; y < dh; y++) {
        float fy = crop_y + (y + 0.5f) * sy_ratio - 0.5f;
        int y0 = (int)floorf(fy);
        int y1 = y0 + 1;
        float wy = fy - (float)y0;
        if (y0 < 0) y0 = 0;
        if (y0 >= sh) y0 = sh - 1;
        if (y1 < 0) y1 = 0;
        if (y1 >= sh) y1 = sh - 1;
        for (int x = 0; x < dw; x++) {
            float fx = crop_x + (x + 0.5f) * sx_ratio - 0.5f;
            int x0 = (int)floorf(fx);
            int x1 = x0 + 1;
            float wx = fx - (float)x0;
            if (x0 < 0) x0 = 0;
            if (x0 >= sw) x0 = sw - 1;
            if (x1 < 0) x1 = 0;
            if (x1 >= sw) x1 = sw - 1;

            const unsigned char *p00 = src + ((size_t)y0 * (size_t)sw + (size_t)x0) * 4;
            const unsigned char *p10 = src + ((size_t)y0 * (size_t)sw + (size_t)x1) * 4;
            const unsigned char *p01 = src + ((size_t)y1 * (size_t)sw + (size_t)x0) * 4;
            const unsigned char *p11 = src + ((size_t)y1 * (size_t)sw + (size_t)x1) * 4;
            unsigned char *o = dst + ((size_t)y * (size_t)dw + (size_t)x) * 4;

            for (int c = 0; c < 4; c++) {
                float top = p00[c] * (1.0f - wx) + p10[c] * wx;
                float bot = p01[c] * (1.0f - wx) + p11[c] * wx;
                int v = (int)(top * (1.0f - wy) + bot * wy + 0.5f);
                o[c] = (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v));
            }
        }
    }
    return dst;
}

static int api_get_with_failover(const char *path, long timeout_ms, HttpResponse *out) {
    char base[128];
    pthread_mutex_lock(&g_data_lock);
    snprintf(base, sizeof(base), "%s", g_active_host);
    pthread_mutex_unlock(&g_data_lock);

    char url[1408];
    snprintf(url, sizeof(url), "%s%s", base, path);
    if (http_get(url, timeout_ms, 4 * 1024 * 1024, out)) {
        return 1;
    }
    http_response_free(out);
    const char *alt = strstr(base, ".com")
        ? "https://cinemana.shabakaty.cc/api/android/"
        : "https://cinemana.shabakaty.com/api/android/";
    snprintf(url, sizeof(url), "%s%s", alt, path);
    if (http_get(url, timeout_ms, 4 * 1024 * 1024, out)) {
        pthread_mutex_lock(&g_data_lock);
        snprintf(g_active_host, sizeof(g_active_host), "%s", alt);
        pthread_mutex_unlock(&g_data_lock);
        return 1;
    }
    return 0;
}

static const char *json_str(const cJSON *obj, const char *key) {
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        return it->valuestring;
    }
    return NULL;
}

static int json_int(const cJSON *obj, const char *key, int def_val) {
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsNumber(it)) return (int)it->valuedouble;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) return atoi(it->valuestring);
    return def_val;
}

/* ============================================================================
 * Persistent Poster Disk Cache + libturbojpeg NEON DCT Decode + Anti-Thrash LRU
 * ============================================================================ */
static uint64_t fnv1a_64(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char *p = (const unsigned char *)s; p && *p; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
}

static int ensure_writable_dir(const char *dir) {
    if (!dir || !dir[0]) return 0;
    struct stat st;
    if (stat(dir, &st) != 0) {
        if (mkdir(dir, 0755) != 0 && errno != EEXIST) return 0;
    } else if (!S_ISDIR(st.st_mode)) {
        return 0;
    }
    return (access(dir, W_OK | X_OK) == 0);
}

typedef struct {
    char name[64];
    time_t mtime;
} DiskImgEntry;

static int cmp_disk_img_mtime(const void *a, const void *b) {
    const DiskImgEntry *ea = (const DiskImgEntry *)a;
    const DiskImgEntry *eb = (const DiskImgEntry *)b;
    if (ea->mtime < eb->mtime) return -1;
    if (ea->mtime > eb->mtime) return 1;
    return 0;
}

static void poster_disk_prune_dir(const char *dir) {
    DIR *dp = opendir(dir);
    if (!dp) return;
    int cap = 768, cnt = 0;
    DiskImgEntry *list = (DiskImgEntry *)malloc((size_t)cap * sizeof(DiskImgEntry));
    if (!list) {
        closedir(dp);
        return;
    }
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        size_t nl = strlen(de->d_name);
        if (nl < 5 || nl >= sizeof(list[0].name) || strcmp(de->d_name + nl - 4, ".img") != 0) continue;
        char full[640];
        snprintf(full, sizeof(full), "%s/%s", dir, de->d_name);
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (cnt >= cap) {
            int ncap = cap * 2;
            DiskImgEntry *nlst = (DiskImgEntry *)realloc(list, (size_t)ncap * sizeof(DiskImgEntry));
            if (!nlst) break;
            list = nlst;
            cap = ncap;
        }
        snprintf(list[cnt].name, sizeof(list[cnt].name), "%s", de->d_name);
        list[cnt].mtime = st.st_mtime;
        cnt++;
    }
    closedir(dp);

    if (cnt > 600) {
        qsort(list, (size_t)cnt, sizeof(DiskImgEntry), cmp_disk_img_mtime);
        int to_del = cnt - 450;
        for (int i = 0; i < to_del; i++) {
            char full[640];
            snprintf(full, sizeof(full), "%s/%s", dir, list[i].name);
            unlink(full);
        }
    }
    free(list);
}

static void *poster_disk_prune_thread(void *arg) {
    char *dir = (char *)arg;
    if (dir) {
        poster_disk_prune_dir(dir);
        free(dir);
    }
    return NULL;
}

static void poster_disk_cache_init(void) {
    char cand[4][512];
    int nc = 0;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0]) {
        snprintf(cand[nc++], sizeof(cand[0]), "%s/cinemana-posters", xdg);
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(cand[nc++], sizeof(cand[0]), "%s/.cinemana-posters", home);
    }
    snprintf(cand[nc++], sizeof(cand[0]), "/media/developer/cinemana-posters");
    snprintf(cand[nc++], sizeof(cand[0]), "/tmp/cinemana-posters");

    for (int i = 0; i < nc; i++) {
        if (ensure_writable_dir(cand[i])) {
            snprintf(g_poster_cache_dir, sizeof(g_poster_cache_dir), "%.511s", cand[i]);
            char *dir_copy = strdup(g_poster_cache_dir);
            if (dir_copy) {
                pthread_t ptid;
                if (pthread_create(&ptid, NULL, poster_disk_prune_thread, dir_copy) == 0) {
                    pthread_detach(ptid);
                } else {
                    free(dir_copy);
                }
            }
            return;
        }
    }
    g_poster_cache_dir[0] = '\0';
}

static void poster_disk_path_for_url(const char *url, char *out, size_t cap) {
    if (!g_poster_cache_dir[0] || !url || !url[0]) {
        if (out && cap > 0) out[0] = '\0';
        return;
    }
    uint64_t h = fnv1a_64(url);
    snprintf(out, cap, "%s/%016llx.img", g_poster_cache_dir, (unsigned long long)h);
}

static int poster_disk_read(const char *url, unsigned char **out_buf, size_t *out_sz) {
    *out_buf = NULL;
    *out_sz = 0;
    char path[640];
    poster_disk_path_for_url(url, path, sizeof(path));
    if (!path[0]) return 0;

    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    if (st.st_size < 64 || st.st_size > 5 * 1024 * 1024) return 0;
    time_t now_t = time(NULL);
    if (now_t > st.st_mtime && (now_t - st.st_mtime) > (14 * 86400)) return 0;

    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t sz = (size_t)st.st_size;
    unsigned char *buf = (unsigned char *)malloc(sz);
    if (!buf) {
        fclose(f);
        return 0;
    }
    size_t rd = fread(buf, 1, sz, f);
    fclose(f);
    if (rd != sz) {
        free(buf);
        return 0;
    }
    *out_buf = buf;
    *out_sz = sz;
    return 1;
}

static void poster_disk_write(const char *url, const unsigned char *data, size_t sz) {
    if (!data || sz < 64 || sz > 1536 * 1024 || !g_poster_cache_dir[0]) return;
    char path[640], tmp[704];
    poster_disk_path_for_url(url, path, sizeof(path));
    if (!path[0]) return;
    snprintf(tmp, sizeof(tmp), "%s.tmp.%lu", path, (unsigned long)pthread_self());
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    size_t wr = fwrite(data, 1, sz, f);
    int ok = (wr == sz && fflush(f) == 0);
    fclose(f);
    if (ok) {
        if (rename(tmp, path) != 0) unlink(tmp);
    } else {
        unlink(tmp);
    }
}

/* Optional dlopen(libturbojpeg.so.0) NEON DCT-scaled JPEG decoder */
typedef void *(*TjInitDecompFn)(void);
typedef int (*TjDecompHdr3Fn)(void *, const unsigned char *, unsigned long, int *, int *, int *, int *);
typedef int (*TjDecomp2Fn)(void *, const unsigned char *, unsigned long, unsigned char *, int, int, int, int, int);
typedef int (*TjDestroyFn)(void *);

static pthread_once_t g_tj_once = PTHREAD_ONCE_INIT;
static void *g_tj_lib = NULL;
static TjInitDecompFn p_tjInitDecompress = NULL;
static TjDecompHdr3Fn p_tjDecompressHeader3 = NULL;
static TjDecomp2Fn p_tjDecompress2 = NULL;
static TjDestroyFn p_tjDestroy = NULL;
static int g_tj_ready = 0;

static void tj_load_once(void) {
    g_tj_lib = dlopen("libturbojpeg.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!g_tj_lib) g_tj_lib = dlopen("libturbojpeg.so", RTLD_NOW | RTLD_LOCAL);
    if (!g_tj_lib) return;
    void *s0 = dlsym(g_tj_lib, "tjInitDecompress");
    void *s1 = dlsym(g_tj_lib, "tjDecompressHeader3");
    void *s2 = dlsym(g_tj_lib, "tjDecompress2");
    void *s3 = dlsym(g_tj_lib, "tjDestroy");
    memcpy(&p_tjInitDecompress, &s0, sizeof(p_tjInitDecompress));
    memcpy(&p_tjDecompressHeader3, &s1, sizeof(p_tjDecompressHeader3));
    memcpy(&p_tjDecompress2, &s2, sizeof(p_tjDecompress2));
    memcpy(&p_tjDestroy, &s3, sizeof(p_tjDestroy));
    if (p_tjInitDecompress && p_tjDecompressHeader3 && p_tjDecompress2 && p_tjDestroy) {
        g_tj_ready = 1;
    }
}

/* Optional runtime dlopen(libwebp) decoder for WebP posters & banners */
typedef uint8_t *(*WebPDecodeRGBAFn)(const uint8_t *, size_t, int *, int *);
typedef int (*WebPGetInfoFn)(const uint8_t *, size_t, int *, int *);
typedef void (*WebPFreeFn)(void *);

static pthread_once_t g_webp_once = PTHREAD_ONCE_INIT;
static void *g_webp_lib = NULL;
static WebPDecodeRGBAFn p_WebPDecodeRGBA = NULL;
static WebPGetInfoFn p_WebPGetInfo = NULL;
static WebPFreeFn p_WebPFree = NULL;
static int g_webp_ready = 0;

static void webp_load_once(void) {
    static const char *const libs[] = {
        "libwebp.so.7", "libwebp.so.6", "libwebp.so.5", "libwebp.so"
    };
    for (int i = 0; i < 4; i++) {
        g_webp_lib = dlopen(libs[i], RTLD_NOW | RTLD_LOCAL);
        if (g_webp_lib) break;
    }
    if (!g_webp_lib) return;
    void *s0 = dlsym(g_webp_lib, "WebPDecodeRGBA");
    void *s1 = dlsym(g_webp_lib, "WebPFree");
    void *s2 = dlsym(g_webp_lib, "WebPGetInfo");
    memcpy(&p_WebPDecodeRGBA, &s0, sizeof(p_WebPDecodeRGBA));
    memcpy(&p_WebPFree, &s1, sizeof(p_WebPFree));
    memcpy(&p_WebPGetInfo, &s2, sizeof(p_WebPGetInfo));
    if (p_WebPDecodeRGBA) {
        g_webp_ready = 1;
    }
}

static void poster_free_decoded(unsigned char *buf, int alloc_kind) {
    if (!buf) return;
    if (alloc_kind == 1) {
        stbi_image_free(buf);
    } else if (alloc_kind == 2 && p_WebPFree) {
        p_WebPFree(buf);
    } else {
        free(buf);
    }
}

static int g_poster_fail_logs = 0;

static void poster_log_failure(const char *stage, const char *url, const char *reason,
                               const unsigned char *magic, size_t sz) {
    if (__atomic_fetch_add(&g_poster_fail_logs, 1, __ATOMIC_RELAXED) >= 5) return;
    if (magic && sz >= 4) {
        fprintf(stderr, "[poster] %s failed: url=%.160s reason=%.96s bytes=%zu magic=%02X %02X %02X %02X\n",
                stage ? stage : "err", url ? url : "", reason ? reason : "unknown",
                sz, magic[0], magic[1], magic[2], magic[3]);
    } else {
        fprintf(stderr, "[poster] %s failed: url=%.160s reason=%.96s bytes=%zu magic=none\n",
                stage ? stage : "err", url ? url : "", reason ? reason : "unknown", sz);
    }
}

static void dec_sem_acquire(void) {
    pthread_mutex_lock(&g_dec_lock);
    while (g_dec_active >= POSTER_DEC_SLOTS) {
        pthread_cond_wait(&g_dec_cond, &g_dec_lock);
    }
    g_dec_active++;
    pthread_mutex_unlock(&g_dec_lock);
}

static void dec_sem_release(void) {
    pthread_mutex_lock(&g_dec_lock);
    if (g_dec_active > 0) g_dec_active--;
    pthread_cond_signal(&g_dec_cond);
    pthread_mutex_unlock(&g_dec_lock);
}

static unsigned char *poster_decode_rgba(const unsigned char *data, size_t sz,
                                         int *out_w, int *out_h, int *out_alloc_kind) {
    *out_w = 0;
    *out_h = 0;
    *out_alloc_kind = 0;
    if (!data || sz < 16) return NULL;

    /* Detect RIFF....WEBP magic and decode via dynamically loaded libwebp */
    if (data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' &&
        data[8] == 'W' && data[9] == 'E' && data[10] == 'B' && data[11] == 'P') {
        pthread_once(&g_webp_once, webp_load_once);
        if (g_webp_ready) {
            int ww = 0, hh = 0;
            if (!p_WebPGetInfo ||
                (p_WebPGetInfo(data, sz, &ww, &hh) &&
                 ww > 0 && hh > 0 && ww <= 4096 && hh <= 4096 &&
                 (uint64_t)ww * (uint64_t)hh <= 16000000ULL)) {
                ww = 0;
                hh = 0;
                unsigned char *wbuf = p_WebPDecodeRGBA(data, sz, &ww, &hh);
                if (wbuf && ww > 0 && hh > 0 && ww <= 4096 && hh <= 4096 &&
                    (uint64_t)ww * (uint64_t)hh <= 16000000ULL) {
                    *out_w = ww;
                    *out_h = hh;
                    *out_alloc_kind = 2;
                    return wbuf;
                }
                if (wbuf) poster_free_decoded(wbuf, 2);
            }
        }
        return NULL;
    }

    pthread_once(&g_tj_once, tj_load_once);
    if (g_tj_ready && data[0] == 0xFF && data[1] == 0xD8) {
        void *tjh = p_tjInitDecompress();
        if (tjh) {
            int jw = 0, jh = 0, subsamp = 0, cs = 0;
            if (p_tjDecompressHeader3(tjh, data, (unsigned long)sz, &jw, &jh, &subsamp, &cs) == 0 &&
                jw > 0 && jh > 0 && jw <= 4096 && jh <= 4096 &&
                (uint64_t)jw * (uint64_t)jh <= 16000000ULL) {
                int div = 1;
                static const int divs[4] = { 8, 4, 2, 1 };
                for (int di = 0; di < 4; di++) {
                    int d = divs[di];
                    int sw_try = (jw + d - 1) / d;
                    int sh_try = (jh + d - 1) / d;
                    if (sw_try >= POSTER_W && sh_try >= POSTER_H) {
                        div = d;
                        break;
                    }
                }
                int dw = (jw + div - 1) / div;
                int dh = (jh + div - 1) / div;
                unsigned char *buf = (unsigned char *)malloc((size_t)dw * (size_t)dh * 4);
                if (buf) {
                    /* TJPF_RGBA = 7, TJFLAG_FASTDCT = 2048 */
                    if (p_tjDecompress2(tjh, data, (unsigned long)sz, buf, dw, dw * 4, dh, 7, 2048) == 0) {
                        p_tjDestroy(tjh);
                        *out_w = dw;
                        *out_h = dh;
                        *out_alloc_kind = 0;
                        return buf;
                    }
                    free(buf);
                }
            }
            p_tjDestroy(tjh);
        }
    }

    int iw = 0, ih = 0, ic = 0;
    if (!stbi_info_from_memory(data, (int)sz, &iw, &ih, &ic) ||
        iw <= 0 || ih <= 0 || iw > 4096 || ih > 4096 ||
        (uint64_t)iw * (uint64_t)ih > 16000000ULL) {
        return NULL;
    }
    int sw = 0, sh = 0, ch = 0;
    unsigned char *decoded = stbi_load_from_memory(data, (int)sz, &sw, &sh, &ch, 4);
    if (!decoded || sw <= 0 || sh <= 0) {
        if (decoded) stbi_image_free(decoded);
        return NULL;
    }
    *out_w = sw;
    *out_h = sh;
    *out_alloc_kind = 1;
    return decoded;
}

static Uint8 poster_fade_alpha(int64_t uploaded_ms, int64_t now_ms) {
    if (uploaded_ms <= 0 || now_ms <= 0) return 255;
    int64_t dt = now_ms - uploaded_ms;
    if (dt >= 180) return 255;
    if (dt <= 0) return 12;
    float t = (float)dt / 180.0f;
    float inv = 1.0f - t;
    float eased = 1.0f - inv * inv * inv;
    int a = (int)roundf(12.0f + 243.0f * eased);
    if (a < 1) a = 1;
    if (a > 255) a = 255;
    return (Uint8)a;
}

static void poster_slot_destroy_gpu_locked(PosterSlot *ps) {
    if (ps->tex) {
        SDL_DestroyTexture(ps->tex);
        ps->tex = NULL;
        if (g_tex_count > 0) g_tex_count--;
    }
    if (ps->frost_tex) {
        SDL_DestroyTexture(ps->frost_tex);
        ps->frost_tex = NULL;
    }
}

static void poster_cache_get_or_queue_ex_locked(const char *url,
                                                int priority,
                                                int64_t now_ms,
                                                SDL_Texture **out_tex,
                                                SDL_Texture **out_frost,
                                                uint32_t *out_accent,
                                                Uint8 *out_alpha) {
    if (out_tex) *out_tex = NULL;
    if (out_frost) *out_frost = NULL;
    if (out_accent) *out_accent = 0;
    if (out_alpha) *out_alpha = 255;
    if (!url || !url[0]) return;
    if (priority < 1) priority = 1;
    if (priority > 3) priority = 3;

    g_poster_clock++;
    int empty = -1;
    int lru = -1;
    uint64_t lru_t = UINT64_MAX;

    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].state != 0 && strcmp(g_posters[i].url, url) == 0) {
            g_posters[i].last_used = g_poster_clock;
            g_posters[i].last_frame = g_poster_frame_id;
            if (priority > g_posters[i].priority) g_posters[i].priority = priority;
            if (g_posters[i].state == -1 && g_posters[i].fail_count < 3) {
                int64_t wait_ms = (g_posters[i].fail_count <= 1) ? 3000 : 8000;
                if (now_ms - g_posters[i].failed_ms >= wait_ms) {
                    g_posters[i].state = 1;
                    g_posters[i].priority = priority;
                    g_posters[i].req_seq = ++g_poster_req_seq;
                    pthread_cond_signal(&g_poster_cond);
                }
            }
            if (out_tex) *out_tex = g_posters[i].tex;
            if (out_frost) *out_frost = g_posters[i].frost_tex;
            if (out_accent) *out_accent = g_posters[i].accent_rgb;
            if (out_alpha && g_posters[i].tex) {
                *out_alpha = poster_fade_alpha(g_posters[i].uploaded_ms, now_ms);
            }
            return;
        }
        if (g_posters[i].state == 0 && empty < 0) empty = i;
        /* Anti-thrash: NEVER evict any slot drawn in the current or last 4 frames */
        if ((g_posters[i].state == 4 || g_posters[i].state == -1) &&
            g_posters[i].last_frame + 4 < g_poster_frame_id &&
            g_posters[i].last_used < lru_t) {
            lru_t = g_posters[i].last_used;
            lru = i;
        }
    }

    int slot = (empty >= 0) ? empty : lru;
    if (slot < 0) return; /* All slots visible/in-flight: never destroy visible GPU textures */
    poster_slot_destroy_gpu_locked(&g_posters[slot]);
    free(g_posters[slot].rgba_ready);
    free(g_posters[slot].frost_ready);
    memset(&g_posters[slot], 0, sizeof(g_posters[slot]));
    snprintf(g_posters[slot].url, sizeof(g_posters[slot].url), "%s", url);
    g_posters[slot].state = 1; /* queued */
    g_posters[slot].priority = priority;
    g_posters[slot].req_seq = ++g_poster_req_seq;
    g_posters[slot].last_used = g_poster_clock;
    g_posters[slot].last_frame = g_poster_frame_id;
    pthread_cond_signal(&g_poster_cond);
}

/* Anti-thrash off-screen eviction: only evict when >140 live textures down to 128, unused >=180 frames */
static void poster_cache_evict_stale_locked(void) {
    if (g_tex_count <= 140) return;
    for (int i = 0; i < POSTER_CACHE_MAX && g_tex_count > 128; i++) {
        if (g_posters[i].state == 4 && g_posters[i].tex &&
            g_poster_frame_id > g_posters[i].last_frame + 180) {
            poster_slot_destroy_gpu_locked(&g_posters[i]);
            g_posters[i].state = 0;
            g_posters[i].url[0] = '\0';
            g_posters[i].accent_rgb = 0;
            g_posters[i].uploaded_ms = 0;
        }
    }
    g_tex_mb = (double)g_tex_count * ((POSTER_W * POSTER_H + UI_FROST_W * UI_FROST_H) * 4.0) / (1024.0 * 1024.0);
}

static void poster_cache_upload_step(SDL_Renderer *ren) {
    int uploaded = 0;
    pthread_mutex_lock(&g_data_lock);
    while (uploaded < 6) {
        int best = -1;
        int best_prio = -1;
        uint64_t best_seq = UINT64_MAX;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state == 3 && g_posters[i].rgba_ready) {
                int p = g_posters[i].priority;
                if (p > best_prio || (p == best_prio && g_posters[i].req_seq < best_seq)) {
                    best = i;
                    best_prio = p;
                    best_seq = g_posters[i].req_seq;
                }
            }
        }
        if (best < 0) break;

        unsigned char *px = g_posters[best].rgba_ready;
        unsigned char *fpx = g_posters[best].frost_ready;
        int pw = g_posters[best].tex_w;
        int ph = g_posters[best].tex_h;
        g_posters[best].rgba_ready = NULL;
        g_posters[best].frost_ready = NULL;
        g_posters[best].state = 4;
        pthread_mutex_unlock(&g_data_lock);

        SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                             SDL_TEXTUREACCESS_STATIC, pw, ph);
        if (tex) {
            SDL_UpdateTexture(tex, NULL, px, pw * 4);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            if (g_first_poster_ms == 0) {
                g_first_poster_ms = (long)(now_mono_ms() - g_t0_launch_ms);
            }
        }
        free(px);

        SDL_Texture *ftex = NULL;
        if (fpx) {
            ftex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                     SDL_TEXTUREACCESS_STATIC, UI_FROST_W, UI_FROST_H);
            if (ftex) {
                SDL_UpdateTexture(ftex, NULL, fpx, UI_FROST_W * 4);
                SDL_SetTextureBlendMode(ftex, SDL_BLENDMODE_BLEND);
            }
            free(fpx);
        }

        int64_t up_ms = now_mono_ms();
        pthread_mutex_lock(&g_data_lock);
        if (g_posters[best].state == 4 && tex) {
            g_posters[best].tex = tex;
            g_posters[best].frost_tex = ftex;
            g_posters[best].uploaded_ms = up_ms;
            g_tex_count++;
            g_tex_mb = (double)g_tex_count * ((POSTER_W * POSTER_H + UI_FROST_W * UI_FROST_H) * 4.0) / (1024.0 * 1024.0);
        } else {
            if (tex) SDL_DestroyTexture(tex);
            if (ftex) SDL_DestroyTexture(ftex);
            if (g_posters[best].state == 4) g_posters[best].state = -1;
        }
        uploaded++;
    }
    poster_cache_evict_stale_locked();
    pthread_mutex_unlock(&g_data_lock);
}

static void poster_slot_mark_failed_locked(PosterSlot *ps) {
    if (ps->state == 2) {
        ps->state = -1;
        ps->failed_ms = now_mono_ms();
        ps->fail_count++;
    }
}

static void *poster_worker_loop(void *arg) {
    (void)arg;
    for (;;) {
        int slot = -1;
        char url[512] = "";
        pthread_mutex_lock(&g_data_lock);
        if (!g_poster_workers_running) {
            pthread_mutex_unlock(&g_data_lock);
            break;
        }

        /* Drop stale queued prefetch slots and pick highest-priority work item */
        int best_prio = -1;
        uint64_t best_seq = 0;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state != 1 || !g_posters[i].url[0]) continue;
            if (g_posters[i].priority <= 1 && g_poster_frame_id > g_posters[i].last_frame + 30) {
                g_posters[i].state = 0;
                g_posters[i].url[0] = '\0';
                continue;
            }
            int p = g_posters[i].priority;
            int take = 0;
            if (slot < 0 || p > best_prio) {
                take = 1;
            } else if (p == best_prio) {
                /* Oldest req_seq for visible/hero (>=2) for smooth RTL fill; newest for prefetch (1) */
                if (p >= 2) take = (g_posters[i].req_seq < best_seq);
                else take = (g_posters[i].req_seq > best_seq);
            }
            if (take) {
                slot = i;
                best_prio = p;
                best_seq = g_posters[i].req_seq;
            }
        }
        if (slot < 0) {
            pthread_cond_wait(&g_poster_cond, &g_data_lock);
            pthread_mutex_unlock(&g_data_lock);
            continue;
        }
        g_posters[slot].state = 2; /* fetching */
        snprintf(url, sizeof(url), "%s", g_posters[slot].url);
        pthread_mutex_unlock(&g_data_lock);

        unsigned char *img_bytes = NULL;
        size_t img_size = 0;
        int from_disk = poster_disk_read(url, &img_bytes, &img_size);
        HttpResponse res;
        memset(&res, 0, sizeof(res));
        if (!from_disk) {
            if (!http_get(url, 8000, 5 * 1024 * 1024, &res)) {
                char err_copy[128];
                snprintf(err_copy, sizeof(err_copy), "%s", res.error[0] ? res.error : "http_get_failed");
                http_response_free(&res);
                int log_it = 0;
                pthread_mutex_lock(&g_data_lock);
                log_it = g_poster_workers_running;
                poster_slot_mark_failed_locked(&g_posters[slot]);
                pthread_mutex_unlock(&g_data_lock);
                if (log_it) poster_log_failure("fetch", url, err_copy, NULL, 0);
                continue;
            }
            poster_disk_write(url, res.data, res.size);
            img_bytes = res.data;
            img_size = res.size;
        }

        int still_running = 0;
        pthread_mutex_lock(&g_data_lock);
        still_running = g_poster_workers_running;
        pthread_mutex_unlock(&g_data_lock);
        if (!still_running) {
            if (from_disk) free(img_bytes);
            else http_response_free(&res);
            break;
        }

        unsigned char magic[4] = { 0, 0, 0, 0 };
        size_t magic_sz = img_size;
        if (img_bytes && img_size >= 4) {
            memcpy(magic, img_bytes, 4);
        }

        /* Guard CPU decode/scale/blur with DEC_SLOTS = 2 semaphore */
        dec_sem_acquire();
        int sw = 0, sh = 0, alloc_kind = 0;
        unsigned char *decoded = poster_decode_rgba(img_bytes, img_size, &sw, &sh, &alloc_kind);
        if (from_disk) free(img_bytes);
        else http_response_free(&res);

        if (!decoded || sw <= 0 || sh <= 0) {
            if (decoded) {
                poster_free_decoded(decoded, alloc_kind);
            }
            dec_sem_release();
            poster_log_failure("decode", url,
                               from_disk ? "disk_decode_failed" : "net_decode_failed",
                               magic, magic_sz);
            if (from_disk) {
                char bad_path[640];
                poster_disk_path_for_url(url, bad_path, sizeof(bad_path));
                if (bad_path[0]) unlink(bad_path);
            }
            pthread_mutex_lock(&g_data_lock);
            poster_slot_mark_failed_locked(&g_posters[slot]);
            pthread_mutex_unlock(&g_data_lock);
            continue;
        }

        /* Downscale FIRST -> free full decode immediately -> palette & 96x54 frost on thumb */
        unsigned char *thumb = downscale_rgba(decoded, sw, sh, POSTER_W, POSTER_H);
        poster_free_decoded(decoded, alloc_kind);

        uint32_t accent = 0;
        unsigned char *frost = NULL;
        if (thumb) {
            accent = ui_palette_from_rgba(thumb, POSTER_W, POSTER_H);
            frost = ui_fx_make_frost_rgba(thumb, POSTER_W, POSTER_H);
        }
        dec_sem_release();

        pthread_mutex_lock(&g_data_lock);
        if (thumb && g_posters[slot].state == 2 && g_poster_workers_running) {
            g_posters[slot].rgba_ready = thumb;
            g_posters[slot].frost_ready = frost;
            g_posters[slot].accent_rgb = accent;
            g_posters[slot].tex_w = POSTER_W;
            g_posters[slot].tex_h = POSTER_H;
            g_posters[slot].state = 3;
        } else {
            free(thumb);
            free(frost);
            poster_slot_mark_failed_locked(&g_posters[slot]);
        }
        pthread_mutex_unlock(&g_data_lock);
    }
    return NULL;
}

static int extract_info_poster_url(const cJSON *info, char *out, size_t cap) {
    if (!cJSON_IsObject(info) || !out || cap == 0) return 0;
    out[0] = '\0';
    CatalogItem tmp;
    if (catalog_parse_item(info, 1, &tmp) && tmp.poster_url[0]) {
        snprintf(out, cap, "%s", tmp.poster_url);
        return 1;
    }
    static const char *const keys[] = {
        "imgMediumThumbObjUrl", "imgThumbObjUrl", "imgObjUrl", "img",
        "posterObjUrl", "posterUrl", "poster",
        "bannerThumbObjUrl", "bannerObjUrl", "imageObjUrl", "imageUrl", "image"
    };
    const int nk = (int)(sizeof(keys) / sizeof(keys[0]));
    for (int i = 0; i < nk; i++) {
        const char *v = json_str(info, keys[i]);
        if (!v || !v[0]) continue;
        if (v[0] == '/' && v[1] == '/') {
            snprintf(out, cap, "https:%s", v);
        } else if (v[0] == '/') {
            snprintf(out, cap, "https://cinemana.shabakaty.com%s", v);
        } else {
            snprintf(out, cap, "%s", v);
        }
        return out[0] != '\0';
    }
    return 0;
}

/* ============================================================================
 * Lazy Synopsis LRU Ring Cache (32 entries, fetched via allVideoInfo/id/{id})
 * ============================================================================ */
static int summary_cache_lookup_locked(const char *id, const char **out_story, int *out_dur) {
    if (out_story) *out_story = NULL;
    if (out_dur) *out_dur = 0;
    if (!id || !id[0]) return 0;
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (g_summaries[i].state == 2 && strcmp(g_summaries[i].id, id) == 0) {
            g_summaries[i].last_used = ++g_summary_clock;
            if (out_story) *out_story = g_summaries[i].story;
            if (out_dur) *out_dur = g_summaries[i].duration_min;
            return 1;
        }
    }
    return 0;
}

typedef struct {
    char id[32];
} SummaryFetchReq;

static void *summary_fetch_thread(void *arg) {
    SummaryFetchReq *req = (SummaryFetchReq *)arg;
    char vid[32];
    snprintf(vid, sizeof(vid), "%s", req->id);
    free(req);

    char path[96];
    snprintf(path, sizeof(path), "allVideoInfo/id/%s", vid);
    char story[512] = "";
    char fetched_poster[512] = "";
    int dur_min = 0;
    int ok = 0;

    HttpResponse res;
    if (api_get_with_failover(path, 5000, &res)) {
        cJSON *info = cJSON_ParseWithLength((const char *)res.data, res.size);
        http_response_free(&res);
        if (info && cJSON_IsObject(info)) {
            const char *st = json_str(info, "ar_content");
            if (!st) st = json_str(info, "en_content");
            if (!st) st = json_str(info, "story");
            if (!st) st = json_str(info, "description");
            if (st) snprintf(story, sizeof(story), "%s", st);

            extract_info_poster_url(info, fetched_poster, sizeof(fetched_poster));

            int dur_raw = json_int(info, "duration", 0);
            if (dur_raw <= 0) dur_raw = json_int(info, "time", 0);
            if (dur_raw >= 400) dur_min = (dur_raw + 30) / 60;
            else if (dur_raw > 0) dur_min = dur_raw;
            ok = 1;
        }
        if (info) cJSON_Delete(info);
    } else {
        http_response_free(&res);
    }

    pthread_mutex_lock(&g_data_lock);
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (g_summaries[i].state == 1 && strcmp(g_summaries[i].id, vid) == 0) {
            if (ok) {
                snprintf(g_summaries[i].story, sizeof(g_summaries[i].story), "%s", story);
                g_summaries[i].duration_min = dur_min;
                g_summaries[i].state = 2;
            } else {
                g_summaries[i].state = -1;
            }
            g_summaries[i].last_used = ++g_summary_clock;
            break;
        }
    }
    if (fetched_poster[0]) {
        for (int hi = 0; hi < g_hero.count; hi++) {
            if (strcmp(g_hero.items[hi].id, vid) != 0) continue;
            int need_replace = (g_hero.items[hi].poster_url[0] == '\0');
            if (!need_replace && strcmp(g_hero.items[hi].poster_url, fetched_poster) != 0) {
                for (int pi = 0; pi < POSTER_CACHE_MAX; pi++) {
                    if (g_posters[pi].state == -1 &&
                        strcmp(g_posters[pi].url, g_hero.items[hi].poster_url) == 0) {
                        need_replace = 1;
                        break;
                    }
                }
            }
            if (need_replace) {
                snprintf(g_hero.items[hi].poster_url, sizeof(g_hero.items[hi].poster_url),
                         "%s", fetched_poster);
            }
        }
    }
    pthread_mutex_unlock(&g_data_lock);
    return NULL;
}

static void trigger_summary_fetch(const char *id) {
    if (!id || !id[0]) return;
    int slot = -1;
    pthread_mutex_lock(&g_data_lock);
    int empty = -1, lru = -1;
    uint64_t lru_t = UINT64_MAX;
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (g_summaries[i].state != 0 && strcmp(g_summaries[i].id, id) == 0) {
            g_summaries[i].last_used = ++g_summary_clock;
            pthread_mutex_unlock(&g_data_lock);
            return; /* already cached or in flight */
        }
        if (g_summaries[i].state == 0 && empty < 0) empty = i;
        if (g_summaries[i].state != 1 && g_summaries[i].last_used < lru_t) {
            lru_t = g_summaries[i].last_used;
            lru = i;
        }
    }
    slot = (empty >= 0) ? empty : lru;
    if (slot >= 0) {
        memset(&g_summaries[slot], 0, sizeof(g_summaries[slot]));
        snprintf(g_summaries[slot].id, sizeof(g_summaries[slot].id), "%s", id);
        g_summaries[slot].state = 1;
        g_summaries[slot].last_used = ++g_summary_clock;
    }
    pthread_mutex_unlock(&g_data_lock);
    if (slot < 0) return;

    SummaryFetchReq *req = (SummaryFetchReq *)calloc(1, sizeof(SummaryFetchReq));
    if (!req) {
        pthread_mutex_lock(&g_data_lock);
        if (g_summaries[slot].state == 1 && strcmp(g_summaries[slot].id, id) == 0) {
            g_summaries[slot].state = 0;
        }
        pthread_mutex_unlock(&g_data_lock);
        return;
    }
    snprintf(req->id, sizeof(req->id), "%s", id);
    pthread_t tid;
    if (pthread_create(&tid, NULL, summary_fetch_thread, req) == 0) {
        pthread_detach(tid);
    } else {
        free(req);
        pthread_mutex_lock(&g_data_lock);
        if (g_summaries[slot].state == 1 && strcmp(g_summaries[slot].id, id) == 0) {
            g_summaries[slot].state = 0;
        }
        pthread_mutex_unlock(&g_data_lock);
    }
}

/* ============================================================================
 * JSON Parsing (Verified Cinemana Android API Schema)
 * ============================================================================ */
static int fetch_json_array_into_list(const char *path, int default_kind,
                                      CatalogList *tmp_out, char *err_out, size_t err_cap) {
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "تعذر الاتصال بالسيرفر (%.90s)",
                     res.error[0] ? res.error : "offline");
        }
        http_response_free(&res);
        return -1;
    }
    cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!root) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "استجابة غير صالحة من السيرفر");
        return -1;
    }

    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "videos");
    if (!cJSON_IsArray(arr)) arr = cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(arr)) arr = cJSON_GetObjectItemCaseSensitive(root, "content");
    int count = 0;
    if (cJSON_IsArray(arr)) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, arr) {
            CatalogItem item;
            if (catalog_parse_item(el, default_kind, &item)) {
                catalog_list_push_dedup(tmp_out, &item);
                count++;
            }
        }
    }
    cJSON_Delete(root);
    return count;
}

static int fetch_staff_filmography_into_list(const char *path, CatalogList *tmp_out,
                                             char *err_out, size_t err_cap) {
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "تعذر الاتصال بالسيرفر (%.90s)",
                     res.error[0] ? res.error : "offline");
        }
        http_response_free(&res);
        return -1;
    }
    cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!root) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "استجابة غير صالحة من السيرفر");
        return -1;
    }

    int count = 0;
    const cJSON *sources[2] = { root, cJSON_GetObjectItemCaseSensitive(root, "data") };
    static const char *const keys[] = {
        "videos", "movies", "series", "content", "works", "items", "filmography", "data"
    };
    if (cJSON_IsArray(root)) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, root) {
            CatalogItem it;
            if (catalog_parse_item(el, 1, &it)) {
                catalog_list_push_dedup(tmp_out, &it);
                count++;
            }
        }
    } else {
        for (int s = 0; s < 2; s++) {
            if (!cJSON_IsObject(sources[s])) continue;
            for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
                const cJSON *arr = cJSON_GetObjectItemCaseSensitive(sources[s], keys[k]);
                if (!cJSON_IsArray(arr)) continue;
                int def_k = (strcmp(keys[k], "series") == 0) ? 2 : 1;
                const cJSON *el = NULL;
                cJSON_ArrayForEach(el, arr) {
                    CatalogItem it;
                    if (catalog_parse_item(el, def_k, &it)) {
                        catalog_list_push_dedup(tmp_out, &it);
                        count++;
                    }
                }
            }
        }
    }
    cJSON_Delete(root);
    return count;
}

static void probe_outage_diagnostics(char *out, size_t cap) {
    char comp[128] = "";
    int status_degraded = 0;
    int status_reachable = 0;

    HttpResponse sres;
    if (http_get("https://6b1m6vnfz2jk.statuspage.io/api/v2/components.json",
                 4000, 512 * 1024, &sres)) {
        status_reachable = 1;
        cJSON *sroot = cJSON_ParseWithLength((const char *)sres.data, sres.size);
        if (sroot) {
            status_degraded = catalog_parse_statuspage_degraded(sroot, comp, sizeof(comp));
            cJSON_Delete(sroot);
        }
    }
    http_response_free(&sres);

    HttpResponse hres;
    int ha_ok = http_get("https://cinemana.shabakaty.com/hacheckphp.php", 4000, 64 * 1024, &hres);
    long ha_code = hres.http_code;
    http_response_free(&hres);

    if (status_degraded && comp[0]) {
        snprintf(out, cap, "عطل مؤقت في خوادم شبكتي سينمانا (%.96s)", comp);
    } else if (status_degraded || (!ha_ok && (ha_code >= 500 || status_reachable))) {
        snprintf(out, cap, "عطل مؤقت في خوادم شبكتي سينمانا");
    } else {
        snprintf(out, cap, "تعذر الاتصال — تأكد من الإنترنت أو من اتصالك بشبكة شبكتي المحلية");
    }
}

static void refresh_continue_watching_locked(void) {
    ProgressEntry recent[10];
    int n = progress_list_recent(recent, 10);
    catalog_list_reset(&g_cw);
    for (int i = 0; i < n; i++) {
        CatalogItem c;
        memset(&c, 0, sizeof(c));
        snprintf(c.id, sizeof(c.id), "%.31s", recent[i].id);
        snprintf(c.title, sizeof(c.title), "%.191s", recent[i].title[0] ? recent[i].title : recent[i].id);
        snprintf(c.poster_url, sizeof(c.poster_url), "%.511s", recent[i].poster_url);
        snprintf(c.year, sizeof(c.year), "%.15s", recent[i].year);
        c.kind = (recent[i].kind == 2) ? 2 : 1;
        c.progress_percent = recent[i].percent;
        catalog_list_push_dedup(&g_cw, &c);
    }
}

/* ============================================================================
 * Thread A: Home Bundle Loader (banner/level/0 + videoGroups/lang/ar/level/0)
 * ============================================================================ */
static void *home_loader_thread(void *arg) {
    unsigned seq = (unsigned)(uintptr_t)arg;
    int64_t t0 = now_mono_ms();

    CatalogList banners;
    catalog_list_init(&banners);
    fetch_json_array_into_list("banner/level/0", 1, &banners, NULL, 0);

    /* Fetch Android Home dynamic groups */
    CatalogGroup groups[MAX_HOME_GROUPS];
    int gcount = 0;
    for (int i = 0; i < MAX_HOME_GROUPS; i++) {
        memset(&groups[i], 0, sizeof(groups[i]));
        catalog_list_init(&groups[i].list);
    }

    HttpResponse gres;
    if (api_get_with_failover("videoGroups/lang/ar/level/0", 7000, &gres)) {
        cJSON *groot = cJSON_ParseWithLength((const char *)gres.data, gres.size);
        http_response_free(&gres);
        if (groot) {
            const cJSON *garr = cJSON_IsArray(groot)
                ? groot : cJSON_GetObjectItemCaseSensitive(groot, "groups");
            if (cJSON_IsArray(garr)) {
                const cJSON *grp = NULL;
                cJSON_ArrayForEach(grp, garr) {
                    if (gcount >= MAX_HOME_GROUPS) break;
                    if (!cJSON_IsObject(grp)) continue;
                    const cJSON *content = cJSON_GetObjectItemCaseSensitive(grp, "content");
                    if (!cJSON_IsArray(content)) content = cJSON_GetObjectItemCaseSensitive(grp, "videos");
                    if (!cJSON_IsArray(content) || cJSON_GetArraySize(content) == 0) continue;

                    catalog_parse_group_meta(grp,
                                             groups[gcount].id, sizeof(groups[gcount].id),
                                             groups[gcount].title, sizeof(groups[gcount].title),
                                             &groups[gcount].has_pagination);

                    const cJSON *el = NULL;
                    cJSON_ArrayForEach(el, content) {
                        CatalogItem it;
                        if (catalog_parse_item(el, 1, &it)) {
                            catalog_list_push_dedup(&groups[gcount].list, &it);
                        }
                    }
                    if (groups[gcount].list.count > 0) gcount++;
                }
            }
            cJSON_Delete(groot);
        }
    } else {
        http_response_free(&gres);
    }

    /* Fallback if videoGroups returned empty: newlyVideosItems + latestMovies + latestSeries */
    if (gcount == 0) {
        snprintf(groups[gcount].title, sizeof(groups[gcount].title), "أحدث الإضافات");
        if (fetch_json_array_into_list("newlyVideosItems/level/0/offset/12/", 1,
                                       &groups[gcount].list, NULL, 0) > 0) {
            gcount++;
        }
        if (gcount < MAX_HOME_GROUPS) {
            snprintf(groups[gcount].title, sizeof(groups[gcount].title), "الأفلام المضافة حديثاً");
            if (fetch_json_array_into_list("latestMovies/level/0/itemsPerPage/24/page/0/", 1,
                                           &groups[gcount].list, NULL, 0) > 0) {
                gcount++;
            }
        }
        if (gcount < MAX_HOME_GROUPS) {
            snprintf(groups[gcount].title, sizeof(groups[gcount].title), "المسلسلات المضافة حديثاً");
            if (fetch_json_array_into_list("latestSeries/level/0/itemsPerPage/24/page/0/", 2,
                                           &groups[gcount].list, NULL, 0) > 0) {
                gcount++;
            }
        }
    }

    /* Backfill any missing banner posters from loaded groups by ID, then up to 10 allVideoInfo lookups */
    for (int bi = 0; bi < banners.count; bi++) {
        if (banners.items[bi].poster_url[0]) continue;
        for (int gi = 0; gi < gcount && !banners.items[bi].poster_url[0]; gi++) {
            for (int ki = 0; ki < groups[gi].list.count; ki++) {
                if (groups[gi].list.items[ki].poster_url[0] &&
                    strcmp(groups[gi].list.items[ki].id, banners.items[bi].id) == 0) {
                    snprintf(banners.items[bi].poster_url, sizeof(banners.items[bi].poster_url),
                             "%s", groups[gi].list.items[ki].poster_url);
                    break;
                }
            }
        }
    }
    int backfill_fetched = 0;
    for (int bi = 0; bi < banners.count && backfill_fetched < 10; bi++) {
        if (banners.items[bi].poster_url[0] || !banners.items[bi].id[0]) continue;
        int stale = 0;
        pthread_mutex_lock(&g_data_lock);
        stale = (!g_poster_workers_running || seq != g_home_seq);
        pthread_mutex_unlock(&g_data_lock);
        if (stale) break;

        char ipath[96];
        snprintf(ipath, sizeof(ipath), "allVideoInfo/id/%s", banners.items[bi].id);
        HttpResponse ires;
        backfill_fetched++;
        if (api_get_with_failover(ipath, 4000, &ires)) {
            cJSON *info = cJSON_ParseWithLength((const char *)ires.data, ires.size);
            http_response_free(&ires);
            if (info) {
                extract_info_poster_url(info, banners.items[bi].poster_url,
                                        sizeof(banners.items[bi].poster_url));
                cJSON_Delete(info);
            }
        } else {
            http_response_free(&ires);
        }
    }

    /* If banners failed, build Hero from first items of loaded groups */
    if (banners.count == 0 && gcount > 0) {
        for (int i = 0; i < groups[0].list.count && banners.count < 6; i++) {
            catalog_list_push_dedup(&banners, &groups[0].list.items[i]);
        }
    }

    /* Fetch AvailableSearchYears in background for Phase 3 search filters */
    int years[MAX_SEARCH_YEARS];
    int ycount = 0;
    HttpResponse yres;
    if (api_get_with_failover("AvailableSearchYears", 5000, &yres)) {
        cJSON *yroot = cJSON_ParseWithLength((const char *)yres.data, yres.size);
        http_response_free(&yres);
        if (yroot) {
            const cJSON *yarr = cJSON_IsArray(yroot) ? yroot : cJSON_GetObjectItemCaseSensitive(yroot, "years");
            if (!cJSON_IsArray(yarr)) yarr = cJSON_GetObjectItemCaseSensitive(yroot, "data");
            if (cJSON_IsArray(yarr)) {
                const cJSON *ye = NULL;
                cJSON_ArrayForEach(ye, yarr) {
                    if (ycount >= MAX_SEARCH_YEARS) break;
                    int yv = 0;
                    if (cJSON_IsNumber(ye)) yv = (int)ye->valuedouble;
                    else if (cJSON_IsString(ye) && ye->valuestring) yv = atoi(ye->valuestring);
                    else if (cJSON_IsObject(ye)) yv = json_int(ye, "year", 0);
                    if (yv >= 1900 && yv <= 2100) {
                        years[ycount++] = yv;
                    }
                }
            }
            cJSON_Delete(yroot);
        }
    } else {
        http_response_free(&yres);
    }

    /* Sort search years descending (newest first) */
    for (int i = 0; i < ycount; i++) {
        for (int j = i + 1; j < ycount; j++) {
            if (years[j] > years[i]) {
                int tmp_y = years[i];
                years[i] = years[j];
                years[j] = tmp_y;
            }
        }
    }

    /* Fetch collections / franchises asynchronously when Home is reachable */
    CollectionItemApi cols[MAX_COLLECTIONS];
    memset(cols, 0, sizeof(cols));
    int col_cnt = 0;
    if (gcount > 0 || banners.count > 0) {
        HttpResponse colres;
        if (api_get_with_failover("collectionsId/level/0", 6000, &colres)) {
            cJSON *colroot = cJSON_ParseWithLength((const char *)colres.data, colres.size);
            http_response_free(&colres);
            if (colroot) {
                col_cnt = catalog_parse_collections(colroot, cols, MAX_COLLECTIONS);
                cJSON_Delete(colroot);
            }
        } else {
            http_response_free(&colres);
        }
    }

    char diag_err[256] = "";
    if (gcount == 0 && banners.count == 0) {
        probe_outage_diagnostics(diag_err, sizeof(diag_err));
    }

    pthread_mutex_lock(&g_data_lock);
    if (seq == g_home_seq) {
        if (gcount == 0 && banners.count == 0) {
            g_home_state = -1;
            snprintf(g_home_error, sizeof(g_home_error), "%s", diag_err);
        } else {
            catalog_list_free(&g_hero);
            g_hero = banners;
            memset(&banners, 0, sizeof(banners));

            for (int i = 0; i < g_home_group_count; i++) catalog_list_free(&g_home_groups[i].list);
            g_home_group_count = gcount;
            for (int i = 0; i < gcount; i++) {
                g_home_groups[i] = groups[i];
                memset(&groups[i], 0, sizeof(groups[i]));
            }
            if (ycount > 0) {
                g_search_year_count = ycount;
                for (int i = 0; i < ycount; i++) g_search_years[i] = years[i];
            }
            for (int i = 0; i < g_collection_count; i++) catalog_collection_free(&g_collections[i]);
            g_collection_count = col_cnt;
            for (int i = 0; i < col_cnt; i++) {
                g_collections[i] = cols[i];
                memset(&cols[i], 0, sizeof(cols[i]));
            }
            refresh_continue_watching_locked();
            g_home_state = 1;
            g_grid_api_ms = (long)(now_mono_ms() - t0);
        }
    }
    int log_hero = g_hero.count;
    int log_groups = g_home_group_count;
    int log_years = g_search_year_count;
    long log_ms = g_grid_api_ms;
    pthread_mutex_unlock(&g_data_lock);

    catalog_list_free(&banners);
    for (int i = 0; i < MAX_HOME_GROUPS; i++) catalog_list_free(&groups[i].list);
    for (int i = 0; i < MAX_COLLECTIONS; i++) catalog_collection_free(&cols[i]);

    char msg[192];
    snprintf(msg, sizeof(msg), "Home loaded: %d banners, %d groups, %d years in %ld ms",
             log_hero, log_groups, log_years, log_ms);
    bench_log(msg);
    return NULL;
}

/* ============================================================================
 * Thread B: Infinite-Scroll Page Loader (Movies / Series / Collections)
 * ============================================================================ */
typedef struct {
    HuiScreen target_screen;
    unsigned seq;
    int page;
    int offset;
    CollectionMode col_mode;
    char col_id[32];
} BrowsePageReq;

static void *browse_page_thread(void *arg) {
    BrowsePageReq *req = (BrowsePageReq *)arg;
    BrowsePageReq r = *req;
    free(req);

    char path[384];
    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int fetched = 0;
    int force_no_more = 0;

    if (r.target_screen == HUI_SCREEN_COLLECTION_GRID) {
        if (r.col_mode == COLLECTION_MODE_GROUP) {
            snprintf(path, sizeof(path),
                     "videoListPagination?groupID=%s&level=0&itemsPerPage=24&page=%d",
                     r.col_id, r.page);
            fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            if (fetched <= 0) {
                snprintf(path, sizeof(path),
                         "videoListPagination/groupID/%s/level/0/itemsPerPage/24/page/%d",
                         r.col_id, r.page);
                fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            }
        } else if (r.col_mode == COLLECTION_MODE_FRANCHISE) {
            snprintf(path, sizeof(path), "getCollection/collectionID/%s/level/0", r.col_id);
            fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            if (fetched <= 0) {
                snprintf(path, sizeof(path), "collectionVideos/collectionID/%s", r.col_id);
                fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            }
            force_no_more = 1;
        } else if (r.col_mode == COLLECTION_MODE_STAFF) {
            snprintf(path, sizeof(path), "staff/actorID/%s/level/0", r.col_id);
            fetched = fetch_staff_filmography_into_list(path, &tmp, err, sizeof(err));
            force_no_more = 1;
        }
    }

    pthread_mutex_lock(&g_data_lock);
    CatalogList *dst = &g_col_videos;
    if (r.seq == dst->seq) {
        dst->loading = 0;
        if (fetched < 0) {
            dst->failed = 1;
            snprintf(dst->err_msg, sizeof(dst->err_msg), "%s", err);
        } else {
            dst->failed = 0;
            int added = 0;
            for (int i = 0; i < tmp.count; i++) {
                if (catalog_list_push_dedup(dst, &tmp.items[i])) added++;
            }
            dst->next_page = r.page + 1;
            dst->next_offset = r.offset + (fetched > 0 ? fetched : 0);
            if (force_no_more || fetched == 0 || added == 0) {
                dst->has_more = 0;
            }
        }
    }
    pthread_mutex_unlock(&g_data_lock);

    catalog_list_free(&tmp);
    return NULL;
}

/* ============================================================================
 * Thread C: Android-Aligned Search Loader (AdvancedSearch + Safe Fallbacks)
 * ============================================================================ */
typedef struct {
    char query[192];
    HuiSearchFilter filter;
    int page;
    unsigned seq;
} SearchPageReq;

static void trim_ascii_whitespace(char *s) {
    if (!s || !s[0]) return;
    size_t len = strlen(s);
    size_t start = 0;
    while (start < len && (s[start] == ' ' || s[start] == '\t' ||
                           s[start] == '\r' || s[start] == '\n')) {
        start++;
    }
    while (len > start && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                           s[len - 1] == '\r' || s[len - 1] == '\n')) {
        len--;
    }
    if (start > 0) memmove(s, s + start, len - start);
    s[len - start] = '\0';
}

static const char *search_type_param(HuiSearchFilter filter) {
    if (filter == HUI_SEARCH_MOVIES) return "movies";
    if (filter == HUI_SEARCH_SERIES) return "series";
    return NULL;
}

static void search_build_adv_path(char *out, size_t cap,
                                  const char *title_enc, const char *staff_enc,
                                  const char *type_str, int page) {
    if (!out || cap == 0) return;
    int off = snprintf(out, cap, "AdvancedSearch?level=0");
    if (off < 0 || (size_t)off >= cap) return;
    if (title_enc && title_enc[0]) {
        off += snprintf(out + off, cap - (size_t)off, "&videoTitle=%s", title_enc);
    }
    if (staff_enc && staff_enc[0] && (size_t)off < cap) {
        off += snprintf(out + off, cap - (size_t)off, "&staffTitle=%s", staff_enc);
    }
    if (type_str && type_str[0] && (size_t)off < cap) {
        off += snprintf(out + off, cap - (size_t)off, "&type=%s", type_str);
    }
    if ((size_t)off < cap) {
        snprintf(out + off, cap - (size_t)off, "&page=%d", page >= 0 ? page : 0);
    }
}

static int score_item_bilingual(const char *query, const CatalogItem *it) {
    int s1 = fuzzy_match_score(query, it->title);
    int s2 = it->alt_title[0] ? fuzzy_match_score(query, it->alt_title) : 0;
    return (s1 >= s2) ? s1 : s2;
}

static int fetch_adv_search_page(const char *title_enc, const char *staff_enc,
                                 HuiSearchFilter filter, int page,
                                 CatalogList *out, char *err_out, size_t err_cap) {
    const char *type_str = search_type_param(filter);
    char path[1200];
    search_build_adv_path(path, sizeof(path), title_enc, staff_enc, type_str, page);
    int def_kind = (filter == HUI_SEARCH_SERIES) ? 2 : 1;
    int n = fetch_json_array_into_list(path, def_kind, out, err_out, err_cap);

    /* Defensive fallback: if server rejects/empties text `type`, retry unfiltered and filter locally by kind */
    if (n <= 0 && type_str != NULL) {
        search_build_adv_path(path, sizeof(path), title_enc, staff_enc, NULL, page);
        CatalogList utmp;
        catalog_list_init(&utmp);
        int un = fetch_json_array_into_list(path, 1, &utmp, err_out, err_cap);
        if (un >= 0) {
            if (err_out && err_cap > 0) err_out[0] = '\0';
            int want_k = (filter == HUI_SEARCH_SERIES) ? 2 : 1;
            for (int i = 0; i < utmp.count; i++) {
                if (utmp.items[i].kind == want_k) {
                    catalog_list_push_dedup(out, &utmp.items[i]);
                }
            }
            n = un;
        }
        catalog_list_free(&utmp);
    }
    return n;
}

static void *search_page_thread(void *arg) {
    SearchPageReq *req = (SearchPageReq *)arg;
    SearchPageReq r = *req;
    free(req);

    trim_ascii_whitespace(r.query);
    if (!r.query[0]) {
        pthread_mutex_lock(&g_data_lock);
        if (r.seq == g_search_list.seq) {
            g_search_list.loading = 0;
            g_search_list.has_more = 0;
        }
        pthread_mutex_unlock(&g_data_lock);
        return NULL;
    }

    char orig_enc[768];
    fuzzy_url_encode(r.query, orig_enc, sizeof(orig_enc));

    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int used_staff_fallback = 0;

    /* 1. Primary Android-aligned AdvancedSearch request (no video/V/2 pollution, no 60% prefix truncation) */
    int fetched = fetch_adv_search_page(orig_enc, NULL, r.filter, r.page, &tmp, err, sizeof(err));

    /* 2. Page-0 fallbacks ONLY when AdvancedSearch returns 0 results (never mixed with title hits) */
    if (r.page == 0 && fetched >= 0 && tmp.count == 0) {
        char norm[192];
        fuzzy_normalize_utf8(r.query, norm, sizeof(norm));
        trim_ascii_whitespace(norm);
        if (norm[0] && strcmp(norm, r.query) != 0) {
            char norm_enc[768];
            fuzzy_url_encode(norm, norm_enc, sizeof(norm_enc));
            int nn = fetch_adv_search_page(norm_enc, NULL, r.filter, 0, &tmp, NULL, 0);
            if (nn > 0) fetched = nn;
        }

        if (tmp.count == 0 && orig_enc[0]) {
            int nst = fetch_adv_search_page(NULL, orig_enc, r.filter, 0, &tmp, NULL, 0);
            if (nst > 0) {
                for (int i = 0; i < tmp.count; i++) {
                    tmp.items[i].match_score = 320;
                }
                fetched = nst;
                used_staff_fallback = 1;
            }
        }
    }

    pthread_mutex_lock(&g_data_lock);
    if (r.seq == g_search_list.seq) {
        g_search_list.loading = 0;
        if (fetched < 0 && g_search_list.count == 0) {
            g_search_list.failed = 1;
            snprintf(g_search_list.err_msg, sizeof(g_search_list.err_msg), "%s", err);
        } else {
            g_search_list.failed = 0;
            int added = 0;
            int base_order = g_search_list.count;
            for (int i = 0; i < tmp.count; i++) {
                CatalogItem it = tmp.items[i];
                if (r.filter == HUI_SEARCH_MOVIES && it.kind != 1) continue;
                if (r.filter == HUI_SEARCH_SERIES && it.kind != 2) continue;
                int fsc = score_item_bilingual(r.query, &it);
                if (it.match_score > fsc) fsc = it.match_score;
                it.match_score = fsc;
                it.server_order = base_order + i;
                if (catalog_list_push_dedup(&g_search_list, &it)) added++;
            }
            if (r.page == 0 && !used_staff_fallback) {
                catalog_list_sort_by_score(&g_search_list);
            }
            g_search_list.next_page = r.page + 1;
            /* Avoid cutting off pagination if server overlaps page=0 and page=1 (1-based paging) */
            if (used_staff_fallback || fetched <= 0 || (added == 0 && r.page >= 2)) {
                g_search_list.has_more = 0;
            }
        }
    }
    pthread_mutex_unlock(&g_data_lock);

    catalog_list_free(&tmp);
    return NULL;
}

/* ============================================================================
 * Thread D: Universal Title Detail Loader (allVideoInfo/id/{id} + videoSeason/id/{id})
 * ============================================================================ */
typedef struct {
    char series_id[32];
    int kind; /* 1=movie, 2=series */
    unsigned seq;
} SeriesDetailReq;

static void append_joined_str(char *dst, size_t cap, const char *val, const char *sep) {
    if (!dst || !val || !val[0] || cap == 0) return;
    size_t cur = strlen(dst);
    size_t slen = cur > 0 ? strlen(sep) : 0;
    size_t vlen = strlen(val);
    if (cur + slen + vlen + 1 >= cap) return;
    if (cur > 0) {
        memcpy(dst + cur, sep, slen);
        cur += slen;
    }
    memcpy(dst + cur, val, vlen);
    dst[cur + vlen] = '\0';
}

static void json_copy_str_or_num(const cJSON *obj, const char *key, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!obj || !key) return;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        snprintf(out, cap, "%s", it->valuestring);
    } else if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) {
        snprintf(out, cap, "%.1f", it->valuedouble);
        size_t l = strlen(out);
        if (l >= 2 && out[l - 2] == '.' && out[l - 1] == '0') out[l - 2] = '\0';
    }
}

static int is_numeric_only_str(const char *s) {
    if (!s || !s[0]) return 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return 0;
    int digits = 0;
    while (*p) {
        if (*p >= '0' && *p <= '9') {
            digits++;
        } else if (*p != ' ' && *p != '\t') {
            return 0;
        }
        p++;
    }
    return digits > 0;
}

static void parse_staff_group(const cJSON *arr, const char *role_label,
                              char *joined_out, size_t joined_cap, int max_joined,
                              StaffMember *staff, int *staff_count, int max_staff) {
    if (!cJSON_IsArray(arr)) return;
    const cJSON *el = NULL;
    int jc = 0;
    cJSON_ArrayForEach(el, arr) {
        const char *nm = cJSON_IsObject(el) ? json_str(el, "name")
            : (cJSON_IsString(el) ? el->valuestring : NULL);
        if (!nm || !nm[0]) continue;
        if (jc < max_joined && joined_out && joined_cap > 0) {
            append_joined_str(joined_out, joined_cap, nm, "، ");
            jc++;
        }
        if (staff && staff_count && *staff_count < max_staff && cJSON_IsObject(el)) {
            char sid[32] = "";
            const cJSON *nb = cJSON_GetObjectItemCaseSensitive(el, "nb");
            if (!nb) nb = cJSON_GetObjectItemCaseSensitive(el, "id");
            if (cJSON_IsString(nb) && nb->valuestring && nb->valuestring[0]) {
                snprintf(sid, sizeof(sid), "%s", nb->valuestring);
            } else if (cJSON_IsNumber(nb) && isfinite(nb->valuedouble)) {
                snprintf(sid, sizeof(sid), "%.0f", nb->valuedouble);
            }

            int dup = 0;
            for (int k = 0; k < *staff_count; k++) {
                if ((sid[0] && strcmp(staff[k].id, sid) == 0) ||
                    strcmp(staff[k].name, nm) == 0) {
                    dup = 1;
                    break;
                }
            }
            if (dup) continue;

            StaffMember *sm = &staff[*staff_count];
            memset(sm, 0, sizeof(*sm));
            snprintf(sm->id, sizeof(sm->id), "%s", sid);
            snprintf(sm->name, sizeof(sm->name), "%s", nm);
            const char *role = json_str(el, "role");
            int valid_role = (role && role[0] && !is_numeric_only_str(role));
            snprintf(sm->role, sizeof(sm->role), "%s", valid_role ? role : role_label);
            const char *thumb = json_str(el, "staff_img_medium_thumb");
            if (!thumb) thumb = json_str(el, "staff_img_thumb");
            if (!thumb) thumb = json_str(el, "staff_img");
            if (thumb) snprintf(sm->thumb_url, sizeof(sm->thumb_url), "%s", thumb);
            (*staff_count)++;
        }
    }
}

static void *series_episodes_thread(void *arg) {
    SeriesDetailReq *req = (SeriesDetailReq *)arg;
    SeriesDetailReq r = *req;
    free(req);

    AppSettings cur_set;
    settings_get(&cur_set);

    /* Step 1: Fetch full title metadata from allVideoInfo/id/{id} for BOTH Movies & Series */
    char info_path[128];
    snprintf(info_path, sizeof(info_path), "allVideoInfo/id/%s", r.series_id);
    char story[1024] = "";
    char genres[192] = "";
    char actors[256] = "";
    char directors[256] = "";
    char writers[256] = "";
    char language[64] = "";
    char root_series_id[32] = "";
    char trailer_url[256] = "";
    char age_rating[32] = "";
    char better_title[192] = "";
    char better_poster[512] = "";
    char better_stars[16] = "";
    char better_year[16] = "";
    int use_parent_img = 0;
    int duration_min = 0;
    int detected_kind = r.kind;
    int has_intro_skipping = 0;
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count = 0;
    StaffMember staff[MAX_STAFF_MEMBERS];
    int staff_count = 0;
    EmbeddedSubTrack embedded_subs[MAX_EMBEDDED_SUBS];
    int embedded_sub_count = 0;
    memset(intro_skips, 0, sizeof(intro_skips));
    memset(staff, 0, sizeof(staff));
    memset(embedded_subs, 0, sizeof(embedded_subs));

    HttpResponse ires;
    if (api_get_with_failover(info_path, 7000, &ires)) {
        cJSON *info = cJSON_ParseWithLength((const char *)ires.data, ires.size);
        http_response_free(&ires);
        if (info && cJSON_IsObject(info)) {
            const char *st = json_str(info, "ar_content");
            if (!st) st = json_str(info, "en_content");
            if (!st) st = json_str(info, "story");
            if (!st) st = json_str(info, "description");
            if (st) snprintf(story, sizeof(story), "%s", st);

            const char *bt = json_str(info, "custom_ar_title");
            if (!bt) bt = json_str(info, "ar_title");
            if (!bt) bt = json_str(info, "custom_en_title");
            if (!bt) bt = json_str(info, "en_title");
            if (!bt) bt = json_str(info, "title");
            if (bt) snprintf(better_title, sizeof(better_title), "%s", bt);

            json_copy_str_or_num(info, "filmRating", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "seriesRating", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "rate", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "m_age", age_rating, sizeof(age_rating));
            if (is_numeric_only_str(age_rating)) {
                int age_num = atoi(age_rating);
                if (age_num >= 10) {
                    snprintf(age_rating, sizeof(age_rating), "+%d", age_num);
                } else {
                    age_rating[0] = '\0';
                }
            }

            const char *sr = json_str(info, "stars");
            if (sr) snprintf(better_stars, sizeof(better_stars), "%.3s", sr);

            const char *yr = json_str(info, "year");
            if (yr) snprintf(better_year, sizeof(better_year), "%s", yr);

            const char *img = json_str(info, "imgObjUrl");
            if (!img) img = json_str(info, "imgThumbObjUrl");
            if (img) snprintf(better_poster, sizeof(better_poster), "%s", img);

            const cJSON *vlang = cJSON_GetObjectItemCaseSensitive(info, "videoLanguages");
            if (cJSON_IsObject(vlang)) {
                const char *lt = json_str(vlang, "ar_title");
                if (!lt) lt = json_str(vlang, "en_title");
                if (lt) snprintf(language, sizeof(language), "%s", lt);
            } else if (cJSON_IsArray(vlang)) {
                const cJSON *le = NULL;
                int lc = 0;
                cJSON_ArrayForEach(le, vlang) {
                    if (lc >= 2) break;
                    if (!cJSON_IsObject(le)) continue;
                    const char *lt = json_str(le, "ar_title");
                    if (!lt) lt = json_str(le, "en_title");
                    if (lt) {
                        append_joined_str(language, sizeof(language), lt, " / ");
                        lc++;
                    }
                }
            }

            const cJSON *rs = cJSON_GetObjectItemCaseSensitive(info, "rootSeries");
            if (cJSON_IsString(rs) && rs->valuestring && rs->valuestring[0]) {
                snprintf(root_series_id, sizeof(root_series_id), "%s", rs->valuestring);
            } else if (cJSON_IsNumber(rs) && rs->valuedouble > 0) {
                snprintf(root_series_id, sizeof(root_series_id), "%.0f", rs->valuedouble);
            } else if (cJSON_IsObject(rs)) {
                json_copy_str_or_num(rs, "nb", root_series_id, sizeof(root_series_id));
                if (!root_series_id[0]) json_copy_str_or_num(rs, "id", root_series_id, sizeof(root_series_id));
            }

            const char *tr = json_str(info, "trailer");
            if (tr) snprintf(trailer_url, sizeof(trailer_url), "%s", tr);

            use_parent_img = catalog_json_bool(info, "useParentImg", 0);

            int dur_raw = json_int(info, "duration", 0);
            if (dur_raw >= 400) duration_min = (dur_raw + 30) / 60;
            else if (dur_raw > 0) duration_min = dur_raw;

            int k = json_int(info, "kind", detected_kind);
            if (k == 1 || k == 2) detected_kind = k;

            intro_skip_count = catalog_parse_intro_skips(info, &has_intro_skipping,
                                                         intro_skips, MAX_INTRO_SKIPS);

            const cJSON *cats = cJSON_GetObjectItemCaseSensitive(info, "categories");
            if (cJSON_IsArray(cats)) {
                const cJSON *ce = NULL;
                int gc = 0;
                cJSON_ArrayForEach(ce, cats) {
                    if (gc >= 5) break;
                    if (!cJSON_IsObject(ce)) continue;
                    const char *ct = json_str(ce, "ar_title");
                    if (!ct) ct = json_str(ce, "en_title");
                    if (!ct) ct = json_str(ce, "title");
                    if (ct) {
                        append_joined_str(genres, sizeof(genres), ct, "  •  ");
                        gc++;
                    }
                }
            }

            const cJSON *acts = cJSON_GetObjectItemCaseSensitive(info, "actorsInfo");
            if (!cJSON_IsArray(acts)) acts = cJSON_GetObjectItemCaseSensitive(info, "actors");
            parse_staff_group(acts, "ممثل", actors, sizeof(actors), 5,
                              staff, &staff_count, MAX_STAFF_MEMBERS);

            const cJSON *dirs = cJSON_GetObjectItemCaseSensitive(info, "directorsInfo");
            if (!cJSON_IsArray(dirs)) dirs = cJSON_GetObjectItemCaseSensitive(info, "directors");
            parse_staff_group(dirs, "مخرج", directors, sizeof(directors), 3,
                              staff, &staff_count, MAX_STAFF_MEMBERS);

            const cJSON *wrts = cJSON_GetObjectItemCaseSensitive(info, "writersInfo");
            if (!cJSON_IsArray(wrts)) wrts = cJSON_GetObjectItemCaseSensitive(info, "writers");
            parse_staff_group(wrts, "كاتب", writers, sizeof(writers), 3,
                              staff, &staff_count, MAX_STAFF_MEMBERS);

            embedded_sub_count = catalog_collect_embedded_subs(info, cur_set.preferred_sub_lang,
                                                               embedded_subs, MAX_EMBEDDED_SUBS);
        }
        if (info) cJSON_Delete(info);
    } else {
        http_response_free(&ires);
    }

    /* Publish metadata immediately so story/genres/cast appear without waiting for episodes */
    pthread_mutex_lock(&g_data_lock);
    if (r.seq == g_series_detail.seq) {
        g_series_detail.info_loading = 0;
        g_series_detail.info_ready = 1;
        snprintf(g_series_detail.story, sizeof(g_series_detail.story), "%s", story);
        snprintf(g_series_detail.genres, sizeof(g_series_detail.genres), "%s", genres);
        snprintf(g_series_detail.actors, sizeof(g_series_detail.actors), "%s", actors);
        snprintf(g_series_detail.directors, sizeof(g_series_detail.directors), "%s", directors);
        snprintf(g_series_detail.writers, sizeof(g_series_detail.writers), "%s", writers);
        snprintf(g_series_detail.language, sizeof(g_series_detail.language), "%s", language);
        snprintf(g_series_detail.root_series_id, sizeof(g_series_detail.root_series_id), "%s", root_series_id);
        snprintf(g_series_detail.trailer_url, sizeof(g_series_detail.trailer_url), "%s", trailer_url);
        snprintf(g_series_detail.age_rating, sizeof(g_series_detail.age_rating), "%s", age_rating);
        g_series_detail.use_parent_img = use_parent_img;
        g_series_detail.duration_min = duration_min;
        g_series_detail.has_intro_skipping = has_intro_skipping;
        g_series_detail.intro_skip_count = intro_skip_count;
        for (int i = 0; i < intro_skip_count; i++) {
            g_series_detail.intro_skips[i] = intro_skips[i];
        }
        g_series_detail.staff_count = staff_count;
        for (int i = 0; i < staff_count; i++) {
            g_series_detail.staff[i] = staff[i];
        }
        g_series_detail.embedded_sub_count = embedded_sub_count;
        for (int i = 0; i < embedded_sub_count; i++) {
            g_series_detail.embedded_subs[i] = embedded_subs[i];
        }
        if (better_title[0]) {
            snprintf(g_series_detail.series.title, sizeof(g_series_detail.series.title), "%s", better_title);
        }
        if (detected_kind == 1 || detected_kind == 2) g_series_detail.series.kind = detected_kind;
        if (better_stars[0] && !g_series_detail.series.stars[0]) {
            snprintf(g_series_detail.series.stars, sizeof(g_series_detail.series.stars), "%s", better_stars);
        }
        if (better_year[0] && !g_series_detail.series.year[0]) {
            snprintf(g_series_detail.series.year, sizeof(g_series_detail.series.year), "%s", better_year);
        }
        if (better_poster[0] && !g_series_detail.series.poster_url[0]) {
            snprintf(g_series_detail.series.poster_url, sizeof(g_series_detail.series.poster_url), "%s", better_poster);
        }
        if (detected_kind != 2) {
            g_series_detail.episodes.loading = 0;
            g_series_detail.episodes.failed = 0;
        }
    }
    pthread_mutex_unlock(&g_data_lock);

    if (detected_kind != 2) {
        return NULL;
    }

    /* Step 2: For Series, load all Seasons & Episodes from videoSeason/id/{id} */
    char path[128];
    snprintf(path, sizeof(path), "videoSeason/id/%s", r.series_id);

    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int fetched = fetch_json_array_into_list(path, 2, &tmp, err, sizeof(err));

    pthread_mutex_lock(&g_data_lock);
    if (r.seq == g_series_detail.seq) {
        g_series_detail.episodes.loading = 0;
        if (fetched < 0) {
            g_series_detail.episodes.failed = 1;
            snprintf(g_series_detail.episodes.err_msg, sizeof(g_series_detail.episodes.err_msg), "%s", err);
        } else {
            g_series_detail.episodes.failed = 0;
            catalog_list_reset(&g_series_detail.episodes);
            for (int i = 0; i < tmp.count; i++) {
                if (tmp.items[i].season_num <= 0) tmp.items[i].season_num = 1;
                if (tmp.items[i].episode_num <= 0) tmp.items[i].episode_num = i + 1;
                catalog_list_push_dedup(&g_series_detail.episodes, &tmp.items[i]);
            }
            series_detail_rebuild_seasons(&g_series_detail);
        }
    }
    pthread_mutex_unlock(&g_data_lock);

    catalog_list_free(&tmp);
    return NULL;
}

typedef struct {
    char id[32];
    char title[192];
    unsigned seq;
} DetailRecReq;

static void *detail_recommendations_thread(void *arg) {
    DetailRecReq *req = (DetailRecReq *)arg;
    DetailRecReq r = *req;
    free(req);

    CatalogList tmp;
    catalog_list_init(&tmp);

    char url[256];
    snprintf(url, sizeof(url),
             "https://recommend.shabakaty.com/api/recommendation/recommend?MovieId=%s", r.id);
    HttpResponse res;
    if (http_get(url, 6000, 2 * 1024 * 1024, &res)) {
        cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
        if (root) {
            catalog_parse_recommendations(root, &tmp, MAX_RECOMMENDATIONS);
            cJSON_Delete(root);
        }
    }
    http_response_free(&res);

    if (tmp.count == 0) {
        cJSON *body = cJSON_CreateObject();
        if (body) {
            cJSON_AddStringToObject(body, "MovieId", r.id);
            cJSON_AddStringToObject(body, "MovieName", r.title);
            cJSON_AddBoolToObject(body, "ReProcessIfExpired", 1);
            char *jstr = cJSON_PrintUnformatted(body);
            cJSON_Delete(body);
            if (jstr) {
                HttpResponse pres;
                if (http_post_json("https://recommend.shabakaty.com/api/recommendation/recommend",
                                   jstr, 6000, 2 * 1024 * 1024, &pres)) {
                    cJSON *proot = cJSON_ParseWithLength((const char *)pres.data, pres.size);
                    if (proot) {
                        catalog_parse_recommendations(proot, &tmp, MAX_RECOMMENDATIONS);
                        cJSON_Delete(proot);
                    }
                }
                http_response_free(&pres);
                free(jstr);
            }
        }
    }

    pthread_mutex_lock(&g_data_lock);
    if (r.seq == g_series_detail.seq) {
        catalog_list_reset(&g_series_detail.recommendations);
        g_series_detail.recommendations.loading = 0;
        g_series_detail.recommendations.has_more = 0;
        for (int i = 0; i < tmp.count; i++) {
            catalog_list_push_dedup(&g_series_detail.recommendations, &tmp.items[i]);
        }
    }
    pthread_mutex_unlock(&g_data_lock);

    catalog_list_free(&tmp);
    return NULL;
}

typedef struct {
    char id[32];
    int kind; /* 1=movie, 2=series */
    unsigned seq;
    unsigned sub_seq;
} PlayReq;

static int merge_sub_track(SubTrackOption *tracks, int *count, int max_tracks,
                           const char *url, const char *label, const char *lang, int score) {
    if (!tracks || !count || max_tracks <= 0 || !url || !url[0]) return 0;
    for (int k = 0; k < *count; k++) {
        if (strcmp(tracks[k].url, url) == 0) {
            if (score > tracks[k].score) tracks[k].score = score;
            if (!tracks[k].lang[0] && lang && lang[0]) {
                snprintf(tracks[k].lang, sizeof(tracks[k].lang), "%s", lang);
            }
            return 0;
        }
    }
    if (*count >= max_tracks) return 0;
    SubTrackOption *opt = &tracks[*count];
    memset(opt, 0, sizeof(*opt));
    snprintf(opt->url, sizeof(opt->url), "%s", url);
    snprintf(opt->label, sizeof(opt->label), "%s", (label && label[0]) ? label : "Track");
    snprintf(opt->lang, sizeof(opt->lang), "%s", (lang && lang[0]) ? lang : "");
    opt->score = score;
    (*count)++;
    return 1;
}

static void sort_sub_tracks(SubTrackOption *tracks, int count) {
    for (int i = 0; i < count; i++) {
        for (int j = i + 1; j < count; j++) {
            if (tracks[j].score > tracks[i].score) {
                SubTrackOption tmp = tracks[i];
                tracks[i] = tracks[j];
                tracks[j] = tmp;
            }
        }
    }
}

static int collect_subs_from_array(const cJSON *arr, const char *preferred_lang,
                                   SubTrackOption *tracks, int *count_inout, int max_tracks) {
    if (!cJSON_IsArray(arr) || !tracks || !count_inout || max_tracks <= 0) return 0;
    int added = 0;
    const cJSON *it = NULL;
    cJSON_ArrayForEach(it, arr) {
        if (*count_inout >= max_tracks) break;
        if (!cJSON_IsObject(it)) continue;
        const char *file = json_str(it, "file");
        if (!file) file = json_str(it, "url");
        if (!file) continue;

        const char *name = json_str(it, "name");
        const char *type = json_str(it, "type");
        const char *ext = json_str(it, "extention");
        if (!ext) ext = json_str(it, "extension");

        char lang[16];
        catalog_infer_sub_lang(type, name, file, lang, sizeof(lang));
        int score = catalog_score_sub_track(lang, type, name, ext, file, preferred_lang);

        char label[64];
        if (name && *name) {
            snprintf(label, sizeof(label), "%s", name);
        } else if (strcmp(lang, "ar") == 0) {
            snprintf(label, sizeof(label), "عربي %d", *count_inout + 1);
        } else if (strcmp(lang, "en") == 0) {
            snprintf(label, sizeof(label), "English %d", *count_inout + 1);
        } else if (type && *type) {
            snprintf(label, sizeof(label), "%s", type);
        } else {
            snprintf(label, sizeof(label), "Track %d", *count_inout + 1);
        }
        added += merge_sub_track(tracks, count_inout, max_tracks, file, label, lang, score);
    }
    return added;
}

/* For Series (kind == 2), resolve the first episode's nb via videoSeason/id/{id} */
static void resolve_playable_id(const char *id, int kind, char *out, size_t cap) {
    snprintf(out, cap, "%s", id);
    if (kind != 2 || !id || !id[0]) return;

    char path[128];
    snprintf(path, sizeof(path), "videoSeason/id/%s", id);
    HttpResponse res;
    if (!api_get_with_failover(path, 5000, &res)) {
        http_response_free(&res);
        return;
    }
    cJSON *arr = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (arr && cJSON_IsArray(arr) && cJSON_GetArraySize(arr) > 0) {
        int best_season = INT_MAX;
        int best_ep = INT_MAX;
        char best_id[32] = "";
        const cJSON *ep = NULL;
        cJSON_ArrayForEach(ep, arr) {
            if (!cJSON_IsObject(ep)) continue;
            char eid[32] = "";
            const cJSON *nb = cJSON_GetObjectItemCaseSensitive(ep, "nb");
            if (cJSON_IsString(nb) && nb->valuestring && nb->valuestring[0]) {
                snprintf(eid, sizeof(eid), "%s", nb->valuestring);
            } else if (cJSON_IsNumber(nb) && isfinite(nb->valuedouble) && nb->valuedouble > 0) {
                snprintf(eid, sizeof(eid), "%.0f", nb->valuedouble);
            }
            if (!eid[0]) continue;

            int sn = json_int(ep, "season", 0);
            if (sn <= 0) sn = 1;
            int en = json_int(ep, "episodeNummer", 0);
            if (en <= 0) en = json_int(ep, "episodeNumber", 0);
            if (en <= 0) en = json_int(ep, "episode", 0);
            if (en <= 0) en = INT_MAX;

            if (!best_id[0] || sn < best_season || (sn == best_season && en < best_ep)) {
                best_season = sn;
                best_ep = en;
                snprintf(best_id, sizeof(best_id), "%s", eid);
            }
        }
        if (best_id[0]) {
            snprintf(out, cap, "%s", best_id);
        }
    }
    if (arr) cJSON_Delete(arr);
}

/* Thread 1: Fast stream-only fetch collecting ALL qualities so user can switch live */
static void *stream_loader_thread(void *arg) {
    PlayReq *req = (PlayReq *)arg;
    if (!req) return NULL;
    char raw_id[32], vid[32];
    int kind = req->kind;
    unsigned seq = req->seq;
    snprintf(raw_id, sizeof(raw_id), "%s", req->id);
    free(req);

    int64_t t0 = now_mono_ms();
    StreamFetchResult out;
    memset(&out, 0, sizeof(out));

    resolve_playable_id(raw_id, kind, vid, sizeof(vid));
    char path[128];
    snprintf(path, sizeof(path), "transcoddedFiles/id/%s", vid);
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "Streams API failed: %s", res.error);
        http_response_free(&res);
        goto publish;
    }

    cJSON *files = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!files || !cJSON_IsArray(files)) {
        if (files) cJSON_Delete(files);
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "No playable stream files found");
        goto publish;
    }

    const cJSON *f = NULL;
    cJSON_ArrayForEach(f, files) {
        if (!cJSON_IsObject(f)) continue;
        const char *u = json_str(f, "videoUrl");
        if (!u) u = json_str(f, "url");
        if (!u) continue;
        if (strncasecmp(u, "http://", 7) != 0 && strncasecmp(u, "https://", 8) != 0) continue;
        if (strlen(u) >= sizeof(out.qualities[0].url)) continue;

        char lbl[32];
        int height = catalog_parse_resolution(f, "resolution", lbl, sizeof(lbl));
        const char *name = json_str(f, "name");
        const char *container = json_str(f, "container");
        int sc = catalog_score_stream_quality(lbl, u, container);

        /* Deduplicate across all entries before capping at MAX_QUALITIES */
        int existing = -1;
        for (int k = 0; k < out.quality_count; k++) {
            if (strcasecmp(out.qualities[k].label, lbl) == 0) { existing = k; break; }
        }
        if (existing >= 0) {
            if (sc > out.qualities[existing].score) {
                snprintf(out.qualities[existing].url, sizeof(out.qualities[existing].url), "%s", u);
                snprintf(out.qualities[existing].name, sizeof(out.qualities[existing].name), "%s", name ? name : "");
                snprintf(out.qualities[existing].container, sizeof(out.qualities[existing].container), "%s", container ? container : "");
                out.qualities[existing].height = height;
                out.qualities[existing].score = sc;
            }
            continue;
        }

        StreamQuality q;
        memset(&q, 0, sizeof(q));
        snprintf(q.url, sizeof(q.url), "%s", u);
        snprintf(q.label, sizeof(q.label), "%s", lbl);
        if (name) snprintf(q.name, sizeof(q.name), "%s", name);
        if (container) snprintf(q.container, sizeof(q.container), "%s", container);
        q.height = height;
        q.score = sc;

        if (out.quality_count < MAX_QUALITIES) {
            out.qualities[out.quality_count++] = q;
        } else {
            int worst = 0;
            for (int k = 1; k < out.quality_count; k++) {
                if (out.qualities[k].score < out.qualities[worst].score ||
                    (out.qualities[k].score == out.qualities[worst].score &&
                     out.qualities[k].height < out.qualities[worst].height)) {
                    worst = k;
                }
            }
            if (q.score > out.qualities[worst].score ||
                (q.score == out.qualities[worst].score && q.height > out.qualities[worst].height)) {
                out.qualities[worst] = q;
            }
        }
    }
    cJSON_Delete(files);

    if (out.quality_count == 0) {
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "Empty stream URL");
        goto publish;
    }

    /* Sort qualities strictly descending by resolution height (2160p -> 1080p -> 720p -> 480p -> 360p -> 240p) */
    for (int i = 0; i < out.quality_count; i++) {
        for (int j = i + 1; j < out.quality_count; j++) {
            int better = (out.qualities[j].height > out.qualities[i].height) ||
                         (out.qualities[j].height == out.qualities[i].height &&
                          out.qualities[j].score > out.qualities[i].score);
            if (better) {
                StreamQuality tmp = out.qualities[i];
                out.qualities[i] = out.qualities[j];
                out.qualities[j] = tmp;
            }
        }
    }

    out.api_ms = (long)(now_mono_ms() - t0);
    out.ready = 1;

publish:
    pthread_mutex_lock(&g_data_lock);
    if (seq == g_stream_req_seq) {
        g_stream_res = out;
        g_stream_fetching = 0;
    }
    pthread_mutex_unlock(&g_data_lock);
    return NULL;
}

/* Thread 2: Independent parallel subtitle + per-episode introSkip fetch */
static void *subtitle_loader_thread(void *arg) {
    PlayReq *req = (PlayReq *)arg;
    if (!req) return NULL;
    char raw_id[32], vid[32];
    int kind = req->kind;
    unsigned seq = req->seq;
    unsigned sub_seq = req->sub_seq;
    snprintf(raw_id, sizeof(raw_id), "%s", req->id);
    free(req);

    AppSettings cur_set;
    settings_get(&cur_set);

    int64_t t0 = now_mono_ms();
    SubFetchResult out;
    memset(&out, 0, sizeof(out));

    resolve_playable_id(raw_id, kind, vid, sizeof(vid));

    /* Seed tracks (and introSkipping) from g_series_detail when playing that exact video ID */
    int need_video_info = 1;
    pthread_mutex_lock(&g_data_lock);
    if (strcmp(g_series_detail.series.id, vid) == 0 && g_series_detail.info_ready) {
        for (int i = 0; i < g_series_detail.embedded_sub_count; i++) {
            const EmbeddedSubTrack *es = &g_series_detail.embedded_subs[i];
            int sc = catalog_score_sub_track(es->lang, es->lang, es->label, NULL, es->url,
                                             cur_set.preferred_sub_lang);
            merge_sub_track(out.tracks, &out.track_count, MAX_SUB_TRACKS,
                            es->url, es->label, es->lang, sc);
        }
        out.has_intro_skipping = g_series_detail.has_intro_skipping;
        out.intro_skip_count = g_series_detail.intro_skip_count;
        for (int i = 0; i < out.intro_skip_count; i++) {
            out.intro_skips[i] = g_series_detail.intro_skips[i];
        }
        need_video_info = 0;
    }
    pthread_mutex_unlock(&g_data_lock);

    char path[128];
    HttpResponse res;

    snprintf(path, sizeof(path), "translationFiles/id/%s", vid);
    if (api_get_with_failover(path, 5000, &res)) {
        cJSON *sroot = cJSON_ParseWithLength((const char *)res.data, res.size);
        http_response_free(&res);
        if (sroot) {
            const cJSON *arr = cJSON_IsArray(sroot) ? sroot : cJSON_GetObjectItemCaseSensitive(sroot, "translations");
            collect_subs_from_array(arr, cur_set.preferred_sub_lang, out.tracks, &out.track_count, MAX_SUB_TRACKS);
            cJSON_Delete(sroot);
        }
    } else {
        http_response_free(&res);
    }

    /* Fetch allVideoInfo for the exact playable vid when we lack tracks OR need episode-specific introSkipping */
    if (out.track_count == 0 || need_video_info) {
        snprintf(path, sizeof(path), "allVideoInfo/id/%s", vid);
        if (api_get_with_failover(path, 5000, &res)) {
            cJSON *info = cJSON_ParseWithLength((const char *)res.data, res.size);
            http_response_free(&res);
            if (info) {
                if (out.track_count == 0) {
                    EmbeddedSubTrack emb[MAX_EMBEDDED_SUBS];
                    int en = catalog_collect_embedded_subs(info, cur_set.preferred_sub_lang,
                                                           emb, MAX_EMBEDDED_SUBS);
                    for (int i = 0; i < en; i++) {
                        merge_sub_track(out.tracks, &out.track_count, MAX_SUB_TRACKS,
                                        emb[i].url, emb[i].label, emb[i].lang, emb[i].score);
                    }
                }
                int has_intro = 0;
                IntroSkipSegment segs[MAX_INTRO_SKIPS];
                memset(segs, 0, sizeof(segs));
                int scount = catalog_parse_intro_skips(info, &has_intro, segs, MAX_INTRO_SKIPS);
                out.has_intro_skipping = has_intro;
                out.intro_skip_count = scount;
                for (int i = 0; i < scount; i++) out.intro_skips[i] = segs[i];
                cJSON_Delete(info);
            }
        } else {
            http_response_free(&res);
        }
    }

    sort_sub_tracks(out.tracks, out.track_count);

    if (out.track_count > 0) {
        HttpResponse sres;
        if (http_get(out.tracks[0].url, 6000, 2 * 1024 * 1024, &sres)) {
            out.sub_bytes = sres.data;
            out.sub_len = sres.size;
            sres.data = NULL;
        }
        http_response_free(&sres);
    }

    out.fetch_ms = (long)(now_mono_ms() - t0);
    out.ready = 1;

    pthread_mutex_lock(&g_data_lock);
    if (seq == g_play_req_seq && sub_seq == g_sub_switch_seq) {
        free(g_sub_res.sub_bytes);
        g_sub_res = out;
        g_sub_fetching = 0;
    } else {
        free(out.sub_bytes);
    }
    pthread_mutex_unlock(&g_data_lock);
    return NULL;
}

typedef struct {
    char url[1024];
    int track_idx;
    unsigned seq;
    unsigned sub_seq;
} SubSwitchReq;

static void *subtitle_switch_thread(void *arg) {
    SubSwitchReq *req = (SubSwitchReq *)arg;
    if (!req) return NULL;
    char url[1024];
    int tidx = req->track_idx;
    unsigned seq = req->seq;
    unsigned sub_seq = req->sub_seq;
    snprintf(url, sizeof(url), "%s", req->url);
    free(req);

    int64_t t0 = now_mono_ms();
    unsigned char *bytes = NULL;
    size_t blen = 0;
    HttpResponse sres;
    if (http_get(url, 6000, 2 * 1024 * 1024, &sres)) {
        bytes = sres.data;
        blen = sres.size;
        sres.data = NULL;
    }
    http_response_free(&sres);
    long elapsed = (long)(now_mono_ms() - t0);

    pthread_mutex_lock(&g_data_lock);
    if (seq == g_play_req_seq && sub_seq == g_sub_switch_seq) {
        free(g_sub_res.sub_bytes);
        g_sub_res.sub_bytes = bytes;
        g_sub_res.sub_len = blen;
        g_sub_res.fetch_ms = elapsed;
        g_sub_res.is_switch = 1;
        g_sub_res.switch_track_idx = tidx;
        g_sub_res.ready = 1;
        g_sub_fetching = 0;
    } else {
        free(bytes);
    }
    pthread_mutex_unlock(&g_data_lock);
    return NULL;
}

static void resolve_exe_dir(char *out, size_t cap) {
    ssize_t len = readlink("/proc/self/exe", out, cap - 1);
    if (len <= 0) {
        snprintf(out, cap, ".");
        return;
    }
    out[len] = '\0';
    char *slash = strrchr(out, '/');
    if (slash) *slash = '\0';
}

static void save_active_progress_meta(const char *playing_id, const char *title,
                                      const char *poster_url, const char *year, int kind) {
    if (!playing_id || !playing_id[0]) return;
    VideoStatus vst;
    video_get_status(&vst);
    if (vst.active && vst.duration_sec >= 10.0) {
        progress_save_meta(playing_id, title, poster_url, year, kind,
                           vst.current_sec, vst.duration_sec);
    }
}

static void trigger_home_load(void) {
    pthread_mutex_lock(&g_data_lock);
    g_home_seq++;
    unsigned seq = g_home_seq;
    g_home_state = 0;
    g_home_error[0] = '\0';
    pthread_mutex_unlock(&g_data_lock);

    pthread_t tid;
    if (pthread_create(&tid, NULL, home_loader_thread, (void *)(uintptr_t)seq) == 0) {
        pthread_detach(tid);
    } else {
        pthread_mutex_lock(&g_data_lock);
        if (seq == g_home_seq) {
            g_home_state = -1;
            snprintf(g_home_error, sizeof(g_home_error),
                     "تعذر بدء تحميل الصفحة الرئيسية");
        }
        pthread_mutex_unlock(&g_data_lock);
    }
}

static void trigger_browse_page_ex(HuiScreen target_screen, int reset,
                                   CollectionMode col_mode, const char *col_id) {
    BrowsePageReq *req = (BrowsePageReq *)calloc(1, sizeof(BrowsePageReq));
    if (!req) return;

    pthread_mutex_lock(&g_data_lock);
    CatalogList *dst = &g_col_videos;
    if (reset) {
        dst->seq++;
        catalog_list_reset(dst);
    } else if (dst->loading || !dst->has_more) {
        pthread_mutex_unlock(&g_data_lock);
        free(req);
        return;
    }
    dst->loading = 1;
    dst->failed = 0;
    dst->err_msg[0] = '\0';
    req->target_screen = target_screen;
    req->seq = dst->seq;
    req->page = dst->next_page;
    req->offset = dst->next_offset;
    req->col_mode = col_mode;
    if (col_id) snprintf(req->col_id, sizeof(req->col_id), "%s", col_id);
    pthread_mutex_unlock(&g_data_lock);

    pthread_t tid;
    if (pthread_create(&tid, NULL, browse_page_thread, req) == 0) {
        pthread_detach(tid);
    } else {
        pthread_mutex_lock(&g_data_lock);
        dst->loading = 0;
        pthread_mutex_unlock(&g_data_lock);
        free(req);
    }
}

static void trigger_search_page(const char *query, HuiSearchFilter filter, int reset) {
    char clean_q[192];
    snprintf(clean_q, sizeof(clean_q), "%s", query ? query : "");
    trim_ascii_whitespace(clean_q);
    if (!clean_q[0]) {
        pthread_mutex_lock(&g_data_lock);
        g_search_list.seq++;
        catalog_list_reset(&g_search_list);
        g_search_list.has_more = 0;
        g_search_list.loading = 0;
        pthread_mutex_unlock(&g_data_lock);
        return;
    }
    SearchPageReq *req = (SearchPageReq *)calloc(1, sizeof(SearchPageReq));
    if (!req) return;

    pthread_mutex_lock(&g_data_lock);
    if (reset) {
        g_search_list.seq++;
        catalog_list_reset(&g_search_list);
    } else if (g_search_list.loading || !g_search_list.has_more) {
        pthread_mutex_unlock(&g_data_lock);
        free(req);
        return;
    }
    g_search_list.loading = 1;
    g_search_list.failed = 0;
    g_search_list.err_msg[0] = '\0';
    req->seq = g_search_list.seq;
    req->filter = filter;
    req->page = g_search_list.next_page;
    snprintf(req->query, sizeof(req->query), "%s", clean_q);
    pthread_mutex_unlock(&g_data_lock);

    pthread_t tid;
    if (pthread_create(&tid, NULL, search_page_thread, req) == 0) {
        pthread_detach(tid);
    } else {
        pthread_mutex_lock(&g_data_lock);
        g_search_list.loading = 0;
        pthread_mutex_unlock(&g_data_lock);
        free(req);
    }
}

static void trigger_series_detail(const CatalogItem *series) {
    if (!series || !series->id[0]) return;
    SeriesDetailReq *req = (SeriesDetailReq *)calloc(1, sizeof(SeriesDetailReq));
    if (!req) return;

    pthread_mutex_lock(&g_data_lock);
    g_series_detail.seq++;
    g_series_detail.series = *series;
    series_detail_clear_meta(&g_series_detail);
    g_series_detail.info_loading = 1;
    g_series_detail.info_ready = 0;
    catalog_list_reset(&g_series_detail.episodes);
    catalog_list_reset(&g_series_detail.recommendations);
    g_series_detail.recommendations.loading = 1;
    g_series_detail.recommendations.has_more = 0;
    g_series_detail.season_count = 0;
    g_series_detail.active_season_idx = 0;
    g_series_detail.episodes.loading = (series->kind == 2) ? 1 : 0;
    g_series_detail.episodes.failed = 0;
    g_series_detail.episodes.err_msg[0] = '\0';
    unsigned dseq = g_series_detail.seq;
    req->seq = dseq;
    req->kind = (series->kind == 2) ? 2 : 1;
    snprintf(req->series_id, sizeof(req->series_id), "%s", series->id);
    pthread_mutex_unlock(&g_data_lock);

    pthread_t tid;
    if (pthread_create(&tid, NULL, series_episodes_thread, req) == 0) {
        pthread_detach(tid);
    } else {
        pthread_mutex_lock(&g_data_lock);
        g_series_detail.info_loading = 0;
        g_series_detail.episodes.loading = 0;
        pthread_mutex_unlock(&g_data_lock);
        free(req);
    }

    DetailRecReq *rreq = (DetailRecReq *)calloc(1, sizeof(DetailRecReq));
    if (rreq) {
        rreq->seq = dseq;
        snprintf(rreq->id, sizeof(rreq->id), "%s", series->id);
        snprintf(rreq->title, sizeof(rreq->title), "%s", series->title);
        pthread_t rtid;
        if (pthread_create(&rtid, NULL, detail_recommendations_thread, rreq) == 0) {
            pthread_detach(rtid);
        } else {
            pthread_mutex_lock(&g_data_lock);
            g_series_detail.recommendations.loading = 0;
            pthread_mutex_unlock(&g_data_lock);
            free(rreq);
        }
    }
}

/* Resolve the exact Play/Resume target for the Detail Page primary CTA button */
static void pick_detail_play_target_locked(CatalogItem *out_target,
                                           char *label_out, size_t label_cap,
                                           int *out_resume_pct) {
    if (out_resume_pct) *out_resume_pct = 0;
    if (label_out && label_cap > 0) label_out[0] = '\0';
    CatalogItem target = g_series_detail.series;

    if (g_series_detail.series.kind == 2) {
        /* Prefer the most recently watched episode if any exists in saved progress */
        int best_idx = -1;
        long long best_ts = -1;
        int best_pct = 0;
        for (int i = 0; i < g_series_detail.episodes.count; i++) {
            ProgressEntry pe;
            if (progress_get(g_series_detail.episodes.items[i].id, &pe)) {
                if (pe.updated_at > best_ts) {
                    best_ts = pe.updated_at;
                    best_idx = i;
                    best_pct = pe.percent;
                }
            }
        }
        if (best_idx >= 0) {
            target = g_series_detail.episodes.items[best_idx];
            if (target.episode_num <= 0) target.episode_num = best_idx + 1;
            if (out_resume_pct) *out_resume_pct = best_pct;
            if (label_out && label_cap > 0) {
                snprintf(label_out, label_cap, "متابعة الحلقة %d", target.episode_num);
            }
        } else {
            int idx_buf[512];
            int n = series_detail_filter_episodes(&g_series_detail, idx_buf, 512);
            if (n > 0) {
                target = g_series_detail.episodes.items[idx_buf[0]];
                if (target.episode_num <= 0) target.episode_num = 1;
                if (label_out && label_cap > 0) {
                    snprintf(label_out, label_cap, "تشغيل الحلقة %d", target.episode_num);
                }
            } else if (label_out && label_cap > 0) {
                snprintf(label_out, label_cap, "تشغيل الحلقة 1");
            }
        }
    } else {
        ProgressEntry pe;
        if (progress_get(target.id, &pe)) {
            if (out_resume_pct) *out_resume_pct = pe.percent;
            if (label_out && label_cap > 0) {
                snprintf(label_out, label_cap, "متابعة (%d%%)", pe.percent);
            }
        } else if (label_out && label_cap > 0) {
            snprintf(label_out, label_cap, "تشغيل الفيلم");
        }
    }

    if (out_target) *out_target = target;
}

typedef struct {
    CatalogItem *items;
    HuiCardView *views;
    int items_cap;
    int views_cap;
} ViewBuf;

static int viewbuf_ensure(ViewBuf *vb, int needed) {
    if (needed <= vb->items_cap && needed <= vb->views_cap) return 1;
    int cur = vb->items_cap > vb->views_cap ? vb->items_cap : vb->views_cap;
    int ncap = cur > 0 ? cur * 2 : 64;
    while (ncap < needed) ncap *= 2;
    if (vb->items_cap < ncap) {
        CatalogItem *ni = (CatalogItem *)realloc(vb->items, (size_t)ncap * sizeof(CatalogItem));
        if (!ni) return 0;
        vb->items = ni;
        vb->items_cap = ncap;
    }
    if (vb->views_cap < ncap) {
        HuiCardView *nv = (HuiCardView *)realloc(vb->views, (size_t)ncap * sizeof(HuiCardView));
        if (!nv) return 0;
        vb->views = nv;
        vb->views_cap = ncap;
    }
    return 1;
}

static void viewbuf_free(ViewBuf *vb) {
    free(vb->items);
    free(vb->views);
    vb->items = NULL;
    vb->views = NULL;
    vb->items_cap = 0;
    vb->views_cap = 0;
}

/* Compute scroll-based visible+prefetch index range [vlo..vhi] for a Home Unfold row.
 * Uses actual scroll_x so right-side cards (0..3) are never skipped when col is carried right/left. */
static void calc_home_row_vis_range(int vis_row, int is_stage, float scroll_x,
                                    int col, int count, int *out_vlo, int *out_vhi) {
    if (!vis_row || count <= 0) {
        *out_vlo = 999999;
        *out_vhi = -1;
        return;
    }
    if (scroll_x < 0.0f) scroll_x = 0.0f;
    int pitch = is_stage ? (UF_SW + UF_SGAP) : (UF_CW + UF_CGAP);
    int vlo = (int)floorf(scroll_x / (float)pitch) - 1;
    int vhi = (int)ceilf((scroll_x + 1824.0f) / (float)pitch) + 1;
    if (col >= 0 && col < count) {
        if (col - 1 < vlo) vlo = col - 1;
        if (col + (is_stage ? 3 : 2) > vhi) vhi = col + (is_stage ? 3 : 2);
    }
    if (vlo < 0) vlo = 0;
    if (vhi >= count) vhi = count - 1;
    if (vlo > vhi) {
        vlo = 0;
        vhi = count - 1;
    }
    *out_vlo = vlo;
    *out_vhi = vhi;
}

/* Helper to copy a CatalogList into a growable ViewBuf and lazily queue posters ONLY for visible range [vis_lo..vis_hi] */
static int fill_viewbuf_locked(ViewBuf *vb, const CatalogList *src, int vis_lo, int vis_hi,
                               int is_cw, int focus_idx, int row_prio, int64_t now_ms) {
    int n = src->count;
    if (n <= 0) return 0;
    if (!viewbuf_ensure(vb, n)) return 0;
    for (int i = 0; i < n; i++) {
        vb->items[i] = src->items[i];
        int pct = is_cw ? vb->items[i].progress_percent : 0;
        if (!is_cw) {
            ProgressEntry pe;
            if (progress_get(vb->items[i].id, &pe)) pct = pe.percent;
        }
        SDL_Texture *tex = NULL;
        SDL_Texture *frost_tex = NULL;
        uint32_t accent = 0;
        Uint8 tex_alpha = 255;
        if (i >= vis_lo && i <= vis_hi) {
            int prio = (i == focus_idx) ? 3 : row_prio;
            poster_cache_get_or_queue_ex_locked(vb->items[i].poster_url, prio, now_ms,
                                                &tex, &frost_tex, &accent, &tex_alpha);
        }
        int dur_min = 0;
        summary_cache_lookup_locked(vb->items[i].id, NULL, &dur_min);
        vb->views[i] = (HuiCardView){
            .id = vb->items[i].id,
            .title = vb->items[i].title,
            .year = vb->items[i].year,
            .stars = vb->items[i].stars,
            .kind = vb->items[i].kind,
            .season_num = vb->items[i].season_num,
            .episode_num = vb->items[i].episode_num,
            .progress_percent = pct,
            .tex = tex,
            .frost_tex = frost_tex,
            .accent_rgb = accent,
            .tex_alpha = tex_alpha,
            .story = NULL,
            .duration_min = dur_min
        };
    }
    return n;
}

static double timeline_sec_for_x(int mx, double duration_sec) {
    SDL_Rect tl = pui_timeline_hit_rect();
    double ratio = (tl.w > 0) ? ((double)(mx - tl.x) / (double)tl.w) : 0.0;
    if (ratio < 0.0) ratio = 0.0;
    if (ratio > 1.0) ratio = 1.0;
    return ratio * duration_sec;
}

static int is_ok_key(int sc, SDL_Keycode kc) {
    return (kc == SDLK_RETURN || kc == SDLK_KP_ENTER || kc == SDLK_SPACE ||
            kc == SDLK_SELECT || kc == SDLK_RETURN2 ||
            sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
            sc == SDL_SCANCODE_SELECT || sc == SDL_SCANCODE_RETURN2 ||
            (int)kc == 13);
}

static int point_in_rect(int x, int y, SDL_Rect r) {
    return (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h);
}

static const char *sub_size_label_ar(int level) {
    if (level == 0) return "صغير";
    if (level == 2) return "كبير";
    return "متوسط";
}

static void resolve_asset_path(const char *exe_dir, const char *rel, char *out, size_t cap) {
    snprintf(out, cap, "%s/assets/%s", exe_dir, rel);
    if (access(out, R_OK) != 0) {
        snprintf(out, cap, "assets/%s", rel);
    }
}

typedef struct {
    int kind;      /* 0=CW, 1=group, 2=franchises, 3=featured(hero) */
    int group_idx;
    int count;
    int has_more;
} HomeRowMeta;

static void activate_home_row_card_locked(const HomeRowMeta *rm, int col,
                                          CatalogItem *act_target, int *want_activate,
                                          int *want_open_col, CollectionMode *req_col_mode,
                                          int *req_franchise_idx,
                                          char *req_col_id, size_t id_cap,
                                          char *req_col_title, size_t title_cap) {
    if (!rm || col < 0) return;
    if (rm->kind == 0 && col < g_cw.count) {
        *act_target = g_cw.items[col];
        *want_activate = 1;
    } else if (rm->kind == 3 && col < g_hero.count) {
        *act_target = g_hero.items[col];
        *want_activate = 1;
    } else if (rm->kind == 1 && rm->group_idx >= 0 && rm->group_idx < g_home_group_count) {
        const CatalogGroup *grp = &g_home_groups[rm->group_idx];
        if (rm->has_more && col == rm->count && grp->id[0]) {
            *want_open_col = 1;
            *req_col_mode = COLLECTION_MODE_GROUP;
            snprintf(req_col_id, id_cap, "%s", grp->id);
            snprintf(req_col_title, title_cap, "%s", grp->title);
        } else if (col < grp->list.count) {
            *act_target = grp->list.items[col];
            *want_activate = 1;
        }
    } else if (rm->kind == 2 && col < g_collection_count) {
        *want_open_col = 1;
        *req_col_mode = COLLECTION_MODE_FRANCHISE;
        *req_franchise_idx = col;
        snprintf(req_col_id, id_cap, "%s", g_collections[col].id);
        snprintf(req_col_title, title_cap, "%s", g_collections[col].title);
    }
}

#define PUI_OSD_TIMEOUT_MS 4000

static double cycle_play_rate(double cur) {
    static const double rates[5] = { 0.75, 1.0, 1.25, 1.5, 2.0 };
    for (int i = 0; i < 5; i++) {
        if (fabs(cur - rates[i]) < 0.05) return rates[(i + 1) % 5];
    }
    return 1.25;
}

static int cycle_seek_step(int cur) {
    if (cur == 10) return 15;
    if (cur == 15) return 30;
    return 10;
}

static int find_active_intro_skip(double cur_sec, double dismissed_end, double *out_end) {
    int found = 0;
    double target_end = 0.0;
    pthread_mutex_lock(&g_data_lock);
    if (g_active_has_intro_skipping && g_active_intro_skip_count > 0) {
        for (int i = 0; i < g_active_intro_skip_count && i < MAX_INTRO_SKIPS; i++) {
            double st = g_active_intro_skips[i].start_sec;
            double en = g_active_intro_skips[i].end_sec;
            if (cur_sec >= st && cur_sec < en) {
                if (dismissed_end < 0.0 || fabs(en - dismissed_end) > 0.25) {
                    found = 1;
                    target_end = en;
                }
                break;
            }
        }
    }
    pthread_mutex_unlock(&g_data_lock);
    if (found && out_end) *out_end = target_end;
    return found;
}

int main(int argc, char *argv[]) {
    g_t0_launch_ms = now_mono_ms();
    int smoke_frames = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '{') continue;
        if (strcmp(argv[i], "--smoke-frames") == 0 && i + 1 < argc) {
            smoke_frames = atoi(argv[++i]);
        }
    }

    g_bench_log = fopen("/tmp/cinemana-native-bench.log", "w");
    bench_log("Process started (Cinemana C v" CINEMANA_VERSION ")");

    setenv("EGL_PLATFORM", "wayland", 0);
    setenv("XDG_RUNTIME_DIR", "/tmp/xdg", 0);

    if (SDL_Init(0) != 0) {
        fprintf(stderr, "SDL_Init(0) failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true");
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_EXIT", "true");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_INIT_VIDEO failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

    int disp_w = 1920, disp_h = 1080;
    SDL_DisplayMode mode;
    if (SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.w > 0 && mode.h > 0) {
        disp_w = mode.w;
        disp_h = mode.h;
    }

    Uint32 win_flags = smoke_frames > 0 ? SDL_WINDOW_HIDDEN : SDL_WINDOW_FULLSCREEN;
#ifndef CINEMANA_WEBOS
    if (smoke_frames == 0) {
        win_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
        disp_w = 1280;
        disp_h = 720;
    }
#endif

    SDL_Window *win = SDL_CreateWindow("Cinemana C v" CINEMANA_VERSION,
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       disp_w, disp_h, win_flags);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    Uint32 ren_flags = SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC;
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, ren_flags);
    if (!ren) {
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!ren) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    SDL_RenderSetLogicalSize(ren, 1920, 1080);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    int win_w = 0, win_h = 0, out_w = 0, out_h = 0;
    SDL_GetWindowSize(win, &win_w, &win_h);
    SDL_GetRendererOutputSize(ren, &out_w, &out_h);
    {
        char dmsg[160];
        snprintf(dmsg, sizeof(dmsg),
                 "Display: window=%dx%d renderer_output=%dx%d logical=1920x1080",
                 win_w, win_h, out_w, out_h);
        fprintf(stderr, "[display] %s\n", dmsg);
        bench_log(dmsg);
    }

    char exe_dir[512];
    resolve_exe_dir(exe_dir, sizeof(exe_dir));

    char font_reg[640], font_med[640], font_bold[640], ca_path[640];
    resolve_asset_path(exe_dir, "NotoSansArabic-Regular.ttf", font_reg, sizeof(font_reg));
    resolve_asset_path(exe_dir, "NotoSansArabic-Medium.ttf", font_med, sizeof(font_med));
    resolve_asset_path(exe_dir, "NotoSansArabic-Bold.ttf", font_bold, sizeof(font_bold));
    resolve_asset_path(exe_dir, "cacert.pem", ca_path, sizeof(ca_path));

    TextEngine *te = text_engine_create_multi(ren, font_reg, font_med, font_bold);
    http_global_init(ca_path);
    progress_init(NULL);
    settings_init(NULL);
    subs_init(&g_subs);
    {
        AppSettings boot_cfg;
        settings_get(&boot_cfg);
        g_subs.enabled = boot_cfg.sub_enabled;
        g_subs.font_size_level = boot_cfg.sub_size_level;
        g_show_hud = boot_cfg.show_dev_hud;
    }

    pthread_mutex_lock(&g_data_lock);
    catalog_list_init(&g_hero);
    catalog_list_init(&g_cw);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) catalog_list_init(&g_home_groups[gi].list);
    catalog_list_init(&g_search_list);
    catalog_list_init(&g_series_detail.episodes);
    catalog_list_init(&g_series_detail.recommendations);
    catalog_list_init(&g_col_videos);
    refresh_continue_watching_locked();
    pthread_mutex_unlock(&g_data_lock);

    const char *env_appid = getenv("APPID");
    video_init(disp_w, disp_h, (env_appid && *env_appid) ? env_appid : APP_ID_STR);
    {
        AppSettings boot_vid_cfg;
        settings_get(&boot_vid_cfg);
        video_set_scale_mode(boot_vid_cfg.video_scale_mode);
    }

    poster_disk_cache_init();
    trigger_home_load();
    pthread_t poster_tids[POSTER_WORKERS];
    int poster_tid_ok[POSTER_WORKERS];
    memset(poster_tid_ok, 0, sizeof(poster_tid_ok));
    for (int pw = 0; pw < POSTER_WORKERS; pw++) {
        if (pthread_create(&poster_tids[pw], NULL, poster_worker_loop, NULL) == 0) {
            poster_tid_ok[pw] = 1;
        }
    }

    int running = 1;
    int mode_player = 0;
    int cursor_visible = 0;
    int player_timeline_dragging = 0;
    double player_scrub_sec = 0.0;

    /* Main UI state: 3-Capsule Floating Glass Top Bar + Unfold Home + Search + Settings + Detail */
    HuiScreen active_screen = HUI_SCREEN_HOME;
    NavStack nav_stack;
    nav_stack_init(&nav_stack);
    int sidebar_focused = 0;
    int sidebar_sel = 0;
    int tb_pending_screen = -1;
    int64_t tb_switch_at_ms = 0;
    int64_t exit_prompt_until_ms = 0;

    UiTween tb_pill_x;
    UiTween tb_set_k;
    UiNudge tb_nudge;
    memset(&tb_nudge, 0, sizeof(tb_nudge));
    ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
    ui_tween_set(&tb_set_k, 0.0f);

    UiAmbient ui_ambient;
    memset(&ui_ambient, 0, sizeof(ui_ambient));
    ui_ambient_set_target(&ui_ambient, UI_ACCENT_FALLBACK_RGB);

    UiPtr ptr_ctrl;
    ui_ptr_init(&ptr_ctrl);

    int home_stage_row = 0;
    int home_ptr_hold = 0;
    int home_ptr_row = -1;
    int home_ptr_col = -1;
    int home_col[HUI_MAX_HOME_ROWS];
    UiTween home_uk[HUI_MAX_HOME_ROWS];
    UiTween home_fc[HUI_MAX_HOME_ROWS];
    UiTween home_sx[HUI_MAX_HOME_ROWS];
    UiTween home_sy;
    UiNudge home_nudge;
    memset(home_col, 0, sizeof(home_col));
    memset(&home_nudge, 0, sizeof(home_nudge));
    for (int ri = 0; ri < HUI_MAX_HOME_ROWS; ri++) {
        ui_tween_set(&home_uk[ri], (ri == 0) ? 1.0f : 0.0f);
        ui_tween_set(&home_fc[ri], 0.0f);
        ui_tween_set(&home_sx[ri], 0.0f);
    }
    ui_tween_set(&home_sy, 0.0f);

    char pending_summary_id[32] = "";
    int64_t pending_summary_at_ms = 0;

    char search_query[192] = "";
    char search_editing[64] = "";
    int search_ime_active = 0;
    HuiSearchFilter search_filter = HUI_SEARCH_ALL;
    int search_zone = 0;
    int search_sub_col = 0;
    int search_sel_idx = 0;
    float search_scroll_y = 0.0f;
    int64_t search_debounce_ms = 0;

    int sd_zone = 1;       /* 0=Back, 1=Play CTA, 2=Staff, 3=Seasons, 4=Episodes, 5=Recs */
    int sd_ep_sel = 0;
    int sd_staff_sel = 0;
    int sd_rec_sel = 0;
    float sd_season_scroll_x = 0.0f;
    float sd_staff_scroll_x = 0.0f;
    float sd_rec_scroll_x = 0.0f;
    float sd_scroll_y = 0.0f;
    CollectionMode col_mode = COLLECTION_MODE_NONE;
    char col_id[32] = "";
    char col_title[128] = "";
    int col_sel = 0;
    float col_scroll_y = 0.0f;

    int settings_sel = 0;

    /* Reusable growable render view buffers (no fixed 20-item stack cap!) */
    ViewBuf vb_hero = {0}, vb_cw = {0}, vb_grid = {0}, vb_search = {0}, vb_sd_eps = {0};
    ViewBuf vb_franchises = {0}, vb_sd_recs = {0};
    ViewBuf vb_groups[MAX_HOME_GROUPS];
    memset(vb_groups, 0, sizeof(vb_groups));

    /* Active playback metadata */
    char playing_id[32] = "";
    char playing_title[192] = "";
    char playing_poster[512] = "";
    uint32_t playing_accent_rgb = 0;
    char playing_year[16] = "";
    int playing_kind = 1;
    int playing_is_series_ep = 0;
    char playing_series_id[32] = "";
    int playing_season_num = 0;
    int playing_episode_num = 0;
    char playing_ep_subtitle[96] = "";
    char playing_quality[32] = "";
    char playing_sub_lbl[64] = "";
    double pending_resume_sec = 0.0;
    int64_t osd_until_ms = 0;
    int64_t last_prog_save_ms = 0;

    /* Phase 2 player overlays & controls state */
    double intro_dismissed_end = -1.0;
    int next_ep_cancelled = 0;
    int next_ep_auto_fired = 0;
    int seek_accum_sec = 0;
    int64_t seek_accum_until_ms = 0;
    double cur_play_rate = 1.0;
    unsigned last_play_rate_err_seq = 0;
    int drawer_season_idx = 0;
    int drawer_season_num = 1;
    int drawer_season_count = 0;
    int drawer_ep_count = 0;
    int drawer_cur_ep_idx = -1;
    static CatalogItem drawer_ep_items[PUI_MAX_DRAWER_EPISODES];
    const char *drawer_ep_labels[PUI_MAX_DRAWER_EPISODES];
    int drawer_ep_nums[PUI_MAX_DRAWER_EPISODES];
    int drawer_ep_progress[PUI_MAX_DRAWER_EPISODES];
    memset(drawer_ep_items, 0, sizeof(drawer_ep_items));
    memset(drawer_ep_labels, 0, sizeof(drawer_ep_labels));
    memset(drawer_ep_nums, 0, sizeof(drawer_ep_nums));
    memset(drawer_ep_progress, 0, sizeof(drawer_ep_progress));

    /* Player UI state: Qualities, Subtitle tracks, Focus, Scrollable Side Panel, Rollback */
    StreamQuality active_qualities[MAX_QUALITIES];
    int quality_count = 0;
    int cur_quality_idx = 0;
    int prev_quality_idx = -1;
    double switch_resume_sec = 0.0;
    int auto_recover_attempts = 0;
    int64_t stable_playing_since_ms = 0;
    int pending_stream_recovering = 0;

    SubTrackOption active_sub_tracks[MAX_SUB_TRACKS];
    int sub_track_count = 0;
    int cur_sub_track_idx = -1;

    PlayerUiZone pui_zone = PUI_ZONE_CENTER;
    int pui_col = 1;
    PlayerUiPopup pui_popup = PUI_POPUP_NONE;
    int pui_popup_sel = 0;
    int pui_popup_scroll_y = 0;

    char toast_msg[160] = "";
    int64_t toast_until_ms = 0;

    int fps_frames = 0;
    int64_t fps_t0 = now_mono_ms();
    int64_t last_frame_ms = fps_t0;
    int64_t mem_t0 = 0;
    int total_frames = 0;
    int pending_start_play = 0;
    CatalogItem pending_play_item;
    memset(&pending_play_item, 0, sizeof(pending_play_item));

    while (running) {
        int64_t now_ms = now_mono_ms();
        float dt = (float)(now_ms - last_frame_ms) * 0.001f;
        last_frame_ms = now_ms;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.05f) dt = 0.05f;

        /* Auto-hide TV pointer after 5s stillness (never while holding button or scrubbing timeline) */
        int btn_held = (player_timeline_dragging || ((SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0));
        ui_ptr_tick(&ptr_ctrl, now_ms, btn_held);
        cursor_visible = ptr_ctrl.active;

        /* Fire debounced top-bar tab switch (0 <-> 1 after 150ms) */
        if (!mode_player && tb_pending_screen >= 0 && now_ms >= tb_switch_at_ms) {
            HuiScreen next_scr = (HuiScreen)tb_pending_screen;
            tb_pending_screen = -1;
            if (active_screen != next_scr) {
                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                nav_stack_clear(&nav_stack);
                active_screen = next_scr;
            }
        }

        /* Fire debounced lazy synopsis fetch (250ms) for focused Unfold Home card */
        if (!mode_player && active_screen == HUI_SCREEN_HOME &&
            pending_summary_at_ms > 0 && now_ms >= pending_summary_at_ms) {
            pending_summary_at_ms = 0;
            if (pending_summary_id[0]) {
                trigger_summary_fetch(pending_summary_id);
            }
        }

        /* Fire debounced async search if user paused typing */
        if (search_debounce_ms > 0 && now_ms >= search_debounce_ms) {
            search_debounce_ms = 0;
            trigger_search_page(search_query, search_filter, 1);
        }

        /* Auto-load next infinite-scroll page when within 2 rows of the end */
        if (!mode_player) {
            int need_srch = 0, need_col = 0;

            pthread_mutex_lock(&g_data_lock);
            if (active_screen == HUI_SCREEN_COLLECTION_GRID && col_mode == COLLECTION_MODE_GROUP) {
                if (g_col_videos.count > 0 && !g_col_videos.loading && !g_col_videos.failed && g_col_videos.has_more) {
                    int total_rows = (g_col_videos.count + 4) / 5;
                    int sel_row = col_sel / 5;
                    if (sel_row >= total_rows - 2) need_col = 1;
                }
            } else if (active_screen == HUI_SCREEN_SEARCH && search_query[0]) {
                if (g_search_list.count > 0 && !g_search_list.loading && !g_search_list.failed && g_search_list.has_more) {
                    int total_rows = (g_search_list.count + 4) / 5;
                    int sel_row = search_sel_idx / 5;
                    if (search_zone == 2 && sel_row >= total_rows - 2) need_srch = 1;
                }
            }
            pthread_mutex_unlock(&g_data_lock);

            if (need_col && col_id[0]) {
                trigger_browse_page_ex(HUI_SCREEN_COLLECTION_GRID, 0, col_mode, col_id);
            }
            if (need_srch) trigger_search_page(search_query, search_filter, 0);
        }

        /* 1. Pump SDL / Remote / Magic Pointer / IME Keyboard / Background lifecycle events */
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                running = 0;
                break;
            }
            if (ev.type == SDL_APP_WILLENTERBACKGROUND || ev.type == SDL_APP_DIDENTERBACKGROUND ||
                (ev.type == SDL_WINDOWEVENT && (ev.window.event == SDL_WINDOWEVENT_HIDDEN ||
                                                ev.window.event == SDL_WINDOWEVENT_MINIMIZED ||
                                                ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST))) {
                if (!g_app_background) {
                    g_app_background = 1;
                    if (mode_player) {
                        player_timeline_dragging = 0;
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_pause_for_background();
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    }
                    bench_log("App entered background (video paused + progress saved)");
                }
                continue;
            }
            if (ev.type == SDL_APP_WILLENTERFOREGROUND || ev.type == SDL_APP_DIDENTERFOREGROUND ||
                (ev.type == SDL_WINDOWEVENT && (ev.window.event == SDL_WINDOWEVENT_SHOWN ||
                                                ev.window.event == SDL_WINDOWEVENT_RESTORED ||
                                                ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED))) {
                if (g_app_background) {
                    g_app_background = 0;
                    if (mode_player) {
                        video_notify_foreground();
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    }
                    bench_log("App returned to foreground");
                }
                continue;
            }

            /* System Keyboard (webOS IME) UTF-8 text input for Search screen */
            if (ev.type == SDL_TEXTINPUT && !mode_player && active_screen == HUI_SCREEN_SEARCH) {
                size_t cur_len = strlen(search_query);
                size_t add_len = strlen(ev.text.text);
                if (cur_len + add_len + 1 < sizeof(search_query)) {
                    memcpy(search_query + cur_len, ev.text.text, add_len + 1);
                    search_editing[0] = '\0';
                    search_sel_idx = 0;
                    search_scroll_y = 0.0f;
                    search_debounce_ms = now_ms + 280;
                }
                continue;
            }
            if (ev.type == SDL_TEXTEDITING && !mode_player && active_screen == HUI_SCREEN_SEARCH) {
                snprintf(search_editing, sizeof(search_editing), "%s", ev.edit.text);
                continue;
            }

            int want_activate = 0;
            int want_nav_back = 0;
            int want_open_rec_detail = 0;
            int want_open_col = 0;
            CollectionMode req_col_mode = COLLECTION_MODE_NONE;
            char req_col_id[32] = "";
            char req_col_title[128] = "";
            int req_franchise_idx = -1;
            CatalogItem act_target;
            memset(&act_target, 0, sizeof(act_target));
            int want_ui_retry = 0;
            int want_retry = 0;
            int want_exit_player = 0;
            int activate_tool = -1;
            int activate_center = -1;
            int activate_popup_item = -1;
            int want_skip_intro = 0;
            int want_switch_ep = 0;
            CatalogItem switch_ep_target;
            memset(&switch_ep_target, 0, sizeof(switch_ep_target));
            int do_seek_delta = 0;

            /* Snapshot counts and metadata for hit-testing and D-pad navigation */
            int cw_snap = 0, home_rows_snap = 0;
            HomeRowMeta home_rmeta[HUI_MAX_HOME_ROWS];
            memset(home_rmeta, 0, sizeof(home_rmeta));
            int srch_snap = 0;
            int col_vid_snap = 0;
            int sd_kind_snap = 1, sd_season_cnt_snap = 0, sd_ep_cnt_snap = 0;
            int sd_staff_cnt_snap = 0, sd_rec_cnt_snap = 0;
            int sd_ep_indices[512];
            int screen_failed_snap = 0;

            pthread_mutex_lock(&g_data_lock);
            cw_snap = g_cw.count;
            if (cw_snap > 0 && home_rows_snap < HUI_MAX_HOME_ROWS) {
                home_rmeta[home_rows_snap++] = (HomeRowMeta){ 0, -1, cw_snap, 0 };
            }
            if (g_hero.count > 0 && home_rows_snap < HUI_MAX_HOME_ROWS) {
                home_rmeta[home_rows_snap++] = (HomeRowMeta){ 3, -1, g_hero.count, 0 };
            }
            for (int gi = 0; gi < g_home_group_count && home_rows_snap < HUI_MAX_HOME_ROWS; gi++) {
                if (g_home_groups[gi].list.count > 0) {
                    int hm_flag = (g_home_groups[gi].has_pagination && g_home_groups[gi].id[0]) ? 1 : 0;
                    home_rmeta[home_rows_snap++] = (HomeRowMeta){ 1, gi, g_home_groups[gi].list.count, hm_flag };
                }
            }
            if (g_collection_count > 0 && home_rows_snap < HUI_MAX_HOME_ROWS) {
                home_rmeta[home_rows_snap++] = (HomeRowMeta){ 2, -1, g_collection_count, 0 };
            }
            col_vid_snap = g_col_videos.count;
            srch_snap = g_search_list.count;
            sd_kind_snap = g_series_detail.series.kind;
            sd_season_cnt_snap = g_series_detail.season_count;
            sd_ep_cnt_snap = series_detail_filter_episodes(&g_series_detail, sd_ep_indices, 512);
            sd_staff_cnt_snap = g_series_detail.staff_count;
            sd_rec_cnt_snap = g_series_detail.recommendations.count;
            if (active_screen == HUI_SCREEN_HOME) screen_failed_snap = (g_home_state < 0);
            else if (active_screen == HUI_SCREEN_COLLECTION_GRID) screen_failed_snap = (g_col_videos.failed && col_vid_snap == 0);
            else if (active_screen == HUI_SCREEN_SEARCH) screen_failed_snap = (g_search_list.failed && srch_snap == 0);
            else if (active_screen == HUI_SCREEN_SERIES_DETAIL) screen_failed_snap = (g_series_detail.episodes.failed && sd_ep_cnt_snap == 0);
            pthread_mutex_unlock(&g_data_lock);

            HuiModel hui_hit;
            memset(&hui_hit, 0, sizeof(hui_hit));
            hui_hit.active_screen = active_screen;
            hui_hit.home_row_count = home_rows_snap;
            hui_hit.home_stage_row = home_stage_row;
            for (int ri = 0; ri < home_rows_snap; ri++) {
                hui_hit.home_rows[ri].count = home_rmeta[ri].count;
                hui_hit.home_rows[ri].has_more = home_rmeta[ri].has_more;
                hui_hit.home_row_uk[ri] = home_uk[ri].v;
                hui_hit.home_row_fc[ri] = home_fc[ri].v;
                hui_hit.home_row_scroll[ri] = home_sx[ri].v;
                hui_hit.home_col[ri] = home_col[ri];
            }
            hui_hit.home_scroll_y = home_sy.v;
            if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                hui_hit.grid_count = col_vid_snap;
                hui_hit.grid_scroll_y = col_scroll_y;
            }
            hui_hit.search_count = srch_snap;
            hui_hit.search_scroll_y = search_scroll_y;
            hui_hit.sd_series.kind = sd_kind_snap;
            hui_hit.sd_season_count = sd_season_cnt_snap;
            hui_hit.sd_episode_count = sd_ep_cnt_snap;
            hui_hit.sd_staff_count = sd_staff_cnt_snap;
            hui_hit.sd_staff_scroll_x = sd_staff_scroll_x;
            hui_hit.sd_rec_count = sd_rec_cnt_snap;
            hui_hit.sd_rec_scroll_x = sd_rec_scroll_x;
            hui_hit.sd_scroll_y = sd_scroll_y;

            int sf_ev = 0, sfail_ev = 0;
            int ev_has_prev_ep = 0, ev_has_next_ep = 0;
            CatalogItem ev_prev_ep, ev_next_ep;
            memset(&ev_prev_ep, 0, sizeof(ev_prev_ep));
            memset(&ev_next_ep, 0, sizeof(ev_next_ep));
            pthread_mutex_lock(&g_data_lock);
            sf_ev = g_stream_fetching;
            sfail_ev = g_stream_res.failed;
            if (mode_player && playing_is_series_ep && playing_series_id[0] &&
                strcmp(g_series_detail.series.id, playing_series_id) == 0) {
                ev_has_prev_ep = series_detail_find_adjacent_episode(
                    &g_series_detail, playing_season_num, playing_episode_num, -1, &ev_prev_ep);
                ev_has_next_ep = series_detail_find_adjacent_episode(
                    &g_series_detail, playing_season_num, playing_episode_num, +1, &ev_next_ep);
            }
            pthread_mutex_unlock(&g_data_lock);

            AppSettings ev_cfg;
            settings_get(&ev_cfg);

            VideoStatus vst_ev;
            memset(&vst_ev, 0, sizeof(vst_ev));
            if (mode_player) video_get_status(&vst_ev);
            int player_has_err = mode_player && (vst_ev.has_error || sfail_ev);
            int osd_is_open = mode_player && ((now_ms < osd_until_ms) || sf_ev ||
                                              vst_ev.paused || player_has_err || !vst_ev.playing ||
                                              pui_popup != PUI_POPUP_NONE || player_timeline_dragging);

            int ev_show_next_ep = mode_player && playing_is_series_ep &&
                                  ev_cfg.auto_play_next_episode && ev_has_next_ep &&
                                  !next_ep_cancelled && !vst_ev.paused &&
                                  pui_popup == PUI_POPUP_NONE && !player_has_err &&
                                  ((vst_ev.playing && vst_ev.duration_sec > 30.0 &&
                                    (vst_ev.duration_sec - vst_ev.current_sec) <= 20.0) ||
                                   vst_ev.state == VIDEO_STATE_COMPLETED);
            double ev_skip_intro_end = 0.0;
            int ev_show_skip_intro = mode_player && !ev_show_next_ep && vst_ev.playing && !player_has_err &&
                                     pui_popup == PUI_POPUP_NONE &&
                                     find_active_intro_skip(vst_ev.current_sec, intro_dismissed_end,
                                                            &ev_skip_intro_end);

            /* Lightweight PlayerUiModel snapshot for scrollable side panel hit-testing */
            PlayerUiModel pui_hit;
            memset(&pui_hit, 0, sizeof(pui_hit));
            pui_hit.popup = pui_popup;
            pui_hit.quality_count = quality_count;
            pui_hit.sub_track_count = sub_track_count;
            pui_hit.ep_count = drawer_ep_count;
            pui_hit.popup_scroll_y = pui_popup_scroll_y;
            int popup_items = pui_popup_item_count(&pui_hit);

            if (ev.type == SDL_MOUSEMOTION) {
                if (!ui_ptr_on_motion(&ptr_ctrl, ev.motion.x, ev.motion.y, now_ms, mode_player)) {
                    continue;
                }
                cursor_visible = ptr_ctrl.active;
                if (mode_player) {
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    if (player_timeline_dragging) {
                        pui_zone = PUI_ZONE_TIMELINE;
                        if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0) {
                            player_scrub_sec = timeline_sec_for_x(ev.motion.x, vst_ev.duration_sec);
                        }
                        if (!(ev.motion.state & SDL_BUTTON_LMASK)) {
                            player_timeline_dragging = 0;
                            if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0) {
                                video_seek_absolute(player_scrub_sec);
                            }
                        }
                    } else if (pui_popup != PUI_POPUP_NONE) {
                        int phit = pui_hit_test_popup(&pui_hit, ev.motion.x, ev.motion.y);
                        if (phit >= 0) pui_popup_sel = phit;
                    } else {
                        if (ev_show_next_ep && point_in_rect(ev.motion.x, ev.motion.y, pui_next_ep_now_rect())) {
                            pui_zone = PUI_ZONE_NEXT_EP;
                            pui_col = 0;
                        } else if (ev_show_next_ep && point_in_rect(ev.motion.x, ev.motion.y, pui_next_ep_cancel_rect())) {
                            pui_zone = PUI_ZONE_NEXT_EP;
                            pui_col = 1;
                        } else if (ev_show_skip_intro && point_in_rect(ev.motion.x, ev.motion.y, pui_skip_intro_btn_rect(osd_is_open))) {
                            pui_zone = PUI_ZONE_SKIP_INTRO;
                        } else if (point_in_rect(ev.motion.x, ev.motion.y, pui_back_btn_rect())) {
                            pui_zone = PUI_ZONE_TOP;
                        } else {
                            int chit = pui_hit_test_center_ex(ev.motion.x, ev.motion.y, playing_is_series_ep);
                            if (playing_is_series_ep &&
                                ((chit == 0 && !ev_has_prev_ep) || (chit == 4 && !ev_has_next_ep))) {
                                chit = -1;
                            }
                            int thit = pui_hit_test_tools_ex(ev.motion.x, ev.motion.y, playing_is_series_ep);
                            if (chit >= 0) {
                                pui_zone = PUI_ZONE_CENTER;
                                pui_col = chit;
                            } else if (thit >= 0) {
                                pui_zone = PUI_ZONE_TOOLS;
                                pui_col = thit;
                            } else if (point_in_rect(ev.motion.x, ev.motion.y, pui_timeline_hit_rect())) {
                                pui_zone = PUI_ZONE_TIMELINE;
                            }
                        }
                    }
                } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    if (point_in_rect(ev.motion.x, ev.motion.y, hui_sd_back_rect())) {
                        sd_zone = 0;
                    } else if (point_in_rect(ev.motion.x, ev.motion.y, hui_sd_play_rect())) {
                        sd_zone = 1;
                    } else {
                        int st_hit = hui_hit_test_sd_staff(&hui_hit, ev.motion.x, ev.motion.y);
                        if (st_hit >= 0) {
                            sd_zone = 2; sd_staff_sel = st_hit;
                        } else {
                            int stab = -1;
                            for (int si = 0; si < sd_season_cnt_snap; si++) {
                                if (point_in_rect(ev.motion.x, ev.motion.y, hui_sd_season_tab_rect(si, sd_season_scroll_x))) {
                                    stab = si; break;
                                }
                            }
                            if (stab >= 0) {
                                sd_zone = 3;
                            } else {
                                int ehit = hui_hit_test_sd_episodes(&hui_hit, ev.motion.x, ev.motion.y);
                                if (ehit >= 0) {
                                    sd_zone = 4; sd_ep_sel = ehit;
                                } else {
                                    int rhit = hui_hit_test_sd_recs(&hui_hit, ev.motion.x, ev.motion.y);
                                    if (rhit >= 0) { sd_zone = 5; sd_rec_sel = rhit; }
                                }
                            }
                        }
                    }
                } else {
                    int sbh = hui_hit_test_sidebar(ev.motion.x, ev.motion.y, 0.0f);
                    if (sbh >= 0) {
                        int prev_sel = sidebar_sel;
                        int was_foc = sidebar_focused;
                        sidebar_focused = 1;
                        sidebar_sel = sbh;
                        home_ptr_hold = 0;
                        if (sbh < 2) {
                            float tx = (float)hui_sidebar_item_rect(sbh, 0.0f).x;
                            if (!was_foc || prev_sel == 2) ui_tween_set(&tb_pill_x, tx);
                            else ui_tween_to(&tb_pill_x, tx, 0.28f, UI_EASE_ROW);
                        }
                    } else if (ev.motion.y >= UF_CLIP_TOP) {
                        sidebar_focused = 0;
                        if (active_screen == HUI_SCREEN_HOME) {
                            int hr = 0, hc = 0;
                            if (hui_hit_test_home_row_card(&hui_hit, ev.motion.x, ev.motion.y, &hr, &hc)) {
                                SDL_Rect hcr = hui_unfold_card_rect(&hui_hit, hr, hc);
                                int elem_id = hr * 1024 + hc;
                                if (ui_ptr_check_settle(&ptr_ctrl, elem_id, hcr.x, hcr.y, now_ms)) {
                                    if (hr == home_stage_row) {
                                        home_ptr_hold = 0;
                                        home_col[hr] = hc;
                                    } else {
                                        /* Magic Remote ptrHold: highlight hovered compact poster without vertical jump */
                                        home_ptr_hold = 1;
                                        home_ptr_row = hr;
                                        home_ptr_col = hc;
                                    }
                                }
                            }
                        } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                            int gh = hui_hit_test_browse_grid(&hui_hit, ev.motion.x, ev.motion.y);
                            if (gh >= 0) col_sel = gh;
                        } else if (active_screen == HUI_SCREEN_SEARCH) {
                            if (point_in_rect(ev.motion.x, ev.motion.y, hui_search_input_rect())) {
                                search_zone = 0; search_sub_col = 0;
                            } else if (point_in_rect(ev.motion.x, ev.motion.y, hui_search_clear_rect())) {
                                search_zone = 0; search_sub_col = 1;
                            } else {
                                int fhit = -1;
                                for (int fi = 0; fi < 3; fi++) {
                                    if (point_in_rect(ev.motion.x, ev.motion.y, hui_search_filter_rect(fi))) { fhit = fi; break; }
                                }
                                if (fhit >= 0) {
                                    search_zone = 1; search_sub_col = fhit;
                                } else {
                                    int ghit = hui_hit_test_search_grid(&hui_hit, ev.motion.x, ev.motion.y);
                                    if (ghit >= 0) { search_zone = 2; search_sel_idx = ghit; }
                                }
                            }
                        } else if (active_screen == HUI_SCREEN_SETTINGS) {
                            int shit = hui_hit_test_settings(ev.motion.x, ev.motion.y);
                            if (shit >= 0) settings_sel = shit;
                        }
                    }
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                if (mode_player && player_timeline_dragging) {
                    player_timeline_dragging = 0;
                    if (vst_ev.duration_sec > 5.0) {
                        player_scrub_sec = timeline_sec_for_x(ev.button.x, vst_ev.duration_sec);
                        video_seek_absolute(player_scrub_sec);
                    }
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                }
            } else if (ev.type == SDL_MOUSEWHEEL) {
                if (!mode_player && !ui_ptr_wheel_allow(&ptr_ctrl, now_ms)) {
                    continue;
                }
                g_last_input_us = now_mono_us();
                g_input_pending = 1;
                if (!mode_player) {
                    if (active_screen == HUI_SCREEN_HOME && home_rows_snap > 0) {
                        sidebar_focused = 0;
                        home_ptr_hold = 0;
                        int next_row = home_stage_row;
                        if (ev.wheel.y < 0 && home_stage_row + 1 < home_rows_snap) next_row = home_stage_row + 1;
                        else if (ev.wheel.y > 0 && home_stage_row > 0) next_row = home_stage_row - 1;
                        if (next_row != home_stage_row) {
                            home_col[next_row] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], next_row);
                            home_stage_row = next_row;
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH && srch_snap > 0) {
                        search_zone = 2;
                        if (ev.wheel.y < 0) { search_sel_idx += 5; if (search_sel_idx >= srch_snap) search_sel_idx = srch_snap - 1; }
                        else if (ev.wheel.y > 0) { search_sel_idx -= 5; if (search_sel_idx < 0) search_sel_idx = 0; }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID && col_vid_snap > 0) {
                        if (ev.wheel.y < 0) { col_sel += 5; if (col_sel >= col_vid_snap) col_sel = col_vid_snap - 1; }
                        else if (ev.wheel.y > 0) { col_sel -= 5; if (col_sel < 0) col_sel = 0; }
                    } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                        if (ev.wheel.y < 0) {
                            if (sd_zone < 4 && sd_ep_cnt_snap > 0) { sd_zone = 4; }
                            else if (sd_zone == 4 && sd_ep_sel + 4 < sd_ep_cnt_snap) { sd_ep_sel += 4; }
                            else if (sd_rec_cnt_snap > 0) { sd_zone = 5; }
                        } else if (ev.wheel.y > 0) {
                            if (sd_zone == 5 && sd_ep_cnt_snap > 0) { sd_zone = 4; }
                            else if (sd_zone == 4 && sd_ep_sel >= 4) { sd_ep_sel -= 4; }
                            else { sd_zone = 1; }
                        }
                    }
                } else if (mode_player && pui_popup != PUI_POPUP_NONE && popup_items > 0) {
                    if (ev.wheel.y < 0 && pui_popup_sel + 1 < popup_items) pui_popup_sel++;
                    else if (ev.wheel.y > 0 && pui_popup_sel > 0) pui_popup_sel--;
                    pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int on_timeline = (mode_player && !player_has_err && pui_popup == PUI_POPUP_NONE &&
                                   point_in_rect(ev.button.x, ev.button.y, pui_timeline_hit_rect()));
                if (on_timeline) {
                    ptr_ctrl.last_btn_ms = now_ms;
                } else if (!ui_ptr_dedupe_event(&ptr_ctrl, 1, now_ms)) {
                    continue;
                }
                g_last_input_us = now_mono_us();
                g_input_pending = 1;
                if (mode_player) {
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    if (player_has_err && point_in_rect(ev.button.x, ev.button.y, pui_retry_btn_rect())) {
                        want_retry = 1;
                    } else if (pui_popup != PUI_POPUP_NONE) {
                        int phit = pui_hit_test_popup(&pui_hit, ev.button.x, ev.button.y);
                        if (phit >= 0) {
                            activate_popup_item = phit;
                        } else if (!cursor_visible && popup_items > 0) {
                            activate_popup_item = pui_popup_sel;
                        } else if (!point_in_rect(ev.button.x, ev.button.y, pui_popup_box(&pui_hit))) {
                            pui_popup = PUI_POPUP_NONE;
                        }
                    } else if (ev_show_next_ep && point_in_rect(ev.button.x, ev.button.y, pui_next_ep_now_rect())) {
                        switch_ep_target = ev_next_ep;
                        want_switch_ep = 1;
                    } else if (ev_show_next_ep && point_in_rect(ev.button.x, ev.button.y, pui_next_ep_cancel_rect())) {
                        next_ep_cancelled = 1;
                        pui_zone = PUI_ZONE_CENTER;
                        pui_col = playing_is_series_ep ? 2 : 1;
                    } else if (ev_show_skip_intro && point_in_rect(ev.button.x, ev.button.y, pui_skip_intro_btn_rect(osd_is_open))) {
                        want_skip_intro = 1;
                    } else if (point_in_rect(ev.button.x, ev.button.y, pui_back_btn_rect())) {
                        want_exit_player = 1;
                    } else {
                        int chit = pui_hit_test_center_ex(ev.button.x, ev.button.y, playing_is_series_ep);
                        if (playing_is_series_ep &&
                            ((chit == 0 && !ev_has_prev_ep) || (chit == 4 && !ev_has_next_ep))) {
                            chit = -1;
                        }
                        int thit = pui_hit_test_tools_ex(ev.button.x, ev.button.y, playing_is_series_ep);
                        if (chit >= 0) {
                            pui_zone = PUI_ZONE_CENTER;
                            pui_col = chit;
                            activate_center = chit;
                        } else if (thit >= 0) {
                            pui_zone = PUI_ZONE_TOOLS;
                            pui_col = thit;
                            activate_tool = thit;
                        } else if (point_in_rect(ev.button.x, ev.button.y, pui_timeline_hit_rect())) {
                            pui_zone = PUI_ZONE_TIMELINE;
                            if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0) {
                                player_timeline_dragging = 1;
                                player_scrub_sec = timeline_sec_for_x(ev.button.x, vst_ev.duration_sec);
                            }
                            /* Commit once on MOUSEBUTTONUP (eliminates double-seek on single click) */
                        } else if (!cursor_visible && osd_is_open) {
                            if (pui_zone == PUI_ZONE_TOP) want_exit_player = 1;
                            else if (pui_zone == PUI_ZONE_CENTER) activate_center = pui_col;
                            else if (pui_zone == PUI_ZONE_TOOLS) activate_tool = pui_col;
                            else if (pui_zone == PUI_ZONE_SKIP_INTRO && ev_show_skip_intro) want_skip_intro = 1;
                            else if (pui_zone == PUI_ZONE_NEXT_EP && ev_show_next_ep) {
                                if (pui_col == 0) { switch_ep_target = ev_next_ep; want_switch_ep = 1; }
                                else { next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1; }
                            } else {
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            }
                        } else {
                            save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                            video_toggle_pause();
                        }
                    }
                } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    if (point_in_rect(ev.button.x, ev.button.y, hui_sd_back_rect())) {
                        want_nav_back = 1;
                    } else if (point_in_rect(ev.button.x, ev.button.y, hui_sd_play_rect())) {
                        sd_zone = 1;
                        pthread_mutex_lock(&g_data_lock);
                        pick_detail_play_target_locked(&act_target, NULL, 0, NULL);
                        want_activate = 1;
                        pthread_mutex_unlock(&g_data_lock);
                    } else if (screen_failed_snap && point_in_rect(ev.button.x, ev.button.y, hui_retry_btn_rect())) {
                        want_ui_retry = 1;
                    } else {
                        int st_hit = hui_hit_test_sd_staff(&hui_hit, ev.button.x, ev.button.y);
                        if (st_hit >= 0) {
                            sd_zone = 2; sd_staff_sel = st_hit;
                            pthread_mutex_lock(&g_data_lock);
                            if (st_hit < g_series_detail.staff_count && g_series_detail.staff[st_hit].id[0]) {
                                want_open_col = 1;
                                req_col_mode = COLLECTION_MODE_STAFF;
                                snprintf(req_col_id, sizeof(req_col_id), "%s", g_series_detail.staff[st_hit].id);
                                snprintf(req_col_title, sizeof(req_col_title), "%s", g_series_detail.staff[st_hit].name);
                            }
                            pthread_mutex_unlock(&g_data_lock);
                        } else {
                            int stab = -1;
                            for (int si = 0; si < sd_season_cnt_snap; si++) {
                                if (point_in_rect(ev.button.x, ev.button.y, hui_sd_season_tab_rect(si, sd_season_scroll_x))) {
                                    stab = si; break;
                                }
                            }
                            if (stab >= 0) {
                                pthread_mutex_lock(&g_data_lock);
                                g_series_detail.active_season_idx = stab;
                                pthread_mutex_unlock(&g_data_lock);
                                sd_zone = 3; sd_ep_sel = 0; sd_scroll_y = 0.0f;
                            } else {
                                int ehit = hui_hit_test_sd_episodes(&hui_hit, ev.button.x, ev.button.y);
                                if (ehit >= 0 && ehit < sd_ep_cnt_snap) {
                                    sd_zone = 4; sd_ep_sel = ehit;
                                    pthread_mutex_lock(&g_data_lock);
                                    int ep_raw = sd_ep_indices[ehit];
                                    if (ep_raw >= 0 && ep_raw < g_series_detail.episodes.count) {
                                        act_target = g_series_detail.episodes.items[ep_raw];
                                        if (act_target.episode_num <= 0) act_target.episode_num = ehit + 1;
                                        want_activate = 1;
                                    }
                                    pthread_mutex_unlock(&g_data_lock);
                                } else {
                                    int rhit = hui_hit_test_sd_recs(&hui_hit, ev.button.x, ev.button.y);
                                    if (rhit >= 0) {
                                        sd_zone = 5; sd_rec_sel = rhit;
                                        pthread_mutex_lock(&g_data_lock);
                                        if (rhit < g_series_detail.recommendations.count) {
                                            act_target = g_series_detail.recommendations.items[rhit];
                                            want_open_rec_detail = 1;
                                        }
                                        pthread_mutex_unlock(&g_data_lock);
                                    }
                                }
                            }
                        }
                    }
                } else {
                    int sbh = hui_hit_test_sidebar(ev.button.x, ev.button.y, 0.0f);
                    if (sbh >= 0) {
                        if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                        tb_pending_screen = -1;
                        nav_stack_clear(&nav_stack);
                        sidebar_sel = sbh;
                        active_screen = hui_sidebar_screen_for_index(sbh);
                        sidebar_focused = 0;
                        home_ptr_hold = 0;
                        if (sbh < 2) ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(sbh, 0.0f).x);
                    } else if (hui_hit_test_topbar_brand(ev.button.x, ev.button.y)) {
                        if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                        tb_pending_screen = -1;
                        nav_stack_clear(&nav_stack);
                        sidebar_sel = 0;
                        active_screen = HUI_SCREEN_HOME;
                        sidebar_focused = 0;
                        home_ptr_hold = 0;
                    } else if (screen_failed_snap && point_in_rect(ev.button.x, ev.button.y, hui_retry_btn_rect())) {
                        want_ui_retry = 1;
                    } else if (active_screen == HUI_SCREEN_HOME) {
                        int hr = 0, hc = 0;
                        if (hui_hit_test_home_row_card(&hui_hit, ev.button.x, ev.button.y, &hr, &hc)) {
                            if (hr >= 0 && hr < home_rows_snap) {
                                home_col[hr] = hc;
                                pthread_mutex_lock(&g_data_lock);
                                activate_home_row_card_locked(&home_rmeta[hr], hc,
                                                              &act_target, &want_activate,
                                                              &want_open_col, &req_col_mode, &req_franchise_idx,
                                                              req_col_id, sizeof(req_col_id),
                                                              req_col_title, sizeof(req_col_title));
                                pthread_mutex_unlock(&g_data_lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                        if (point_in_rect(ev.button.x, ev.button.y, hui_grid_back_rect())) {
                            want_nav_back = 1;
                        } else {
                            int gh = hui_hit_test_browse_grid(&hui_hit, ev.button.x, ev.button.y);
                            if (gh >= 0) {
                                col_sel = gh;
                                pthread_mutex_lock(&g_data_lock);
                                if (gh < g_col_videos.count) { act_target = g_col_videos.items[gh]; want_activate = 1; }
                                pthread_mutex_unlock(&g_data_lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH) {
                        if (point_in_rect(ev.button.x, ev.button.y, hui_search_input_rect())) {
                            search_zone = 0; search_sub_col = 0;
                            SDL_Rect ir = hui_search_input_rect();
                            SDL_SetTextInputRect(&ir);
                            SDL_StartTextInput();
                            search_ime_active = 1;
                        } else if (point_in_rect(ev.button.x, ev.button.y, hui_search_clear_rect())) {
                            search_zone = 0; search_sub_col = 1;
                            search_query[0] = '\0';
                            search_editing[0] = '\0';
                            search_debounce_ms = 0;
                            trigger_search_page("", search_filter, 1);
                        } else {
                            int clicked_filter = -1;
                            for (int fi = 0; fi < 3; fi++) {
                                if (point_in_rect(ev.button.x, ev.button.y, hui_search_filter_rect(fi))) {
                                    clicked_filter = fi; break;
                                }
                            }
                            if (clicked_filter >= 0) {
                                search_zone = 1; search_sub_col = clicked_filter;
                                search_filter = (HuiSearchFilter)clicked_filter;
                                search_sel_idx = 0; search_scroll_y = 0.0f;
                                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; }
                                if (search_query[0]) trigger_search_page(search_query, search_filter, 1);
                            } else {
                                int ghit = hui_hit_test_search_grid(&hui_hit, ev.button.x, ev.button.y);
                                if (ghit >= 0) {
                                    if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; }
                                    search_zone = 2; search_sel_idx = ghit;
                                    pthread_mutex_lock(&g_data_lock);
                                    if (ghit < g_search_list.count) {
                                        act_target = g_search_list.items[ghit];
                                        want_activate = 1;
                                    }
                                    pthread_mutex_unlock(&g_data_lock);
                                }
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SETTINGS) {
                        int shit = hui_hit_test_settings(ev.button.x, ev.button.y);
                        if (shit >= 0) {
                            settings_sel = shit;
                            if (shit == 0) {
                                g_subs.font_size_level = (g_subs.font_size_level + 1) % 3;
                                settings_set_sub_size_level(g_subs.font_size_level);
                            } else if (shit == 1) {
                                g_subs.enabled = !g_subs.enabled;
                                settings_set_sub_enabled(g_subs.enabled);
                            } else if (shit == 2) {
                                g_show_hud = !g_show_hud;
                                settings_set_show_dev_hud(g_show_hud);
                            }
                            else if (shit == 3) {
                                progress_clear_all();
                                pthread_mutex_lock(&g_data_lock);
                                refresh_continue_watching_locked();
                                pthread_mutex_unlock(&g_data_lock);
                                snprintf(toast_msg, sizeof(toast_msg), "تم مسح سجل متابعة المشاهدة");
                                toast_until_ms = now_ms + 2400;
                            }
                        }
                    }
                }
            } else if (ev.type == SDL_KEYDOWN) {
                int sc = (int)ev.key.keysym.scancode;
                SDL_Keycode kc = ev.key.keysym.sym;

                if (sc == WEBOS_SCANCODE_CURSOR_SHOW) {
                    ptr_ctrl.active = 1;
                    ptr_ctrl.tv_visible = 1;
                    ptr_ctrl.last_motion_ms = now_ms;
                    cursor_visible = 1;
                    continue;
                }
                if (sc == WEBOS_SCANCODE_CURSOR_HIDE) {
                    ptr_ctrl.active = 0;
                    ptr_ctrl.tv_visible = 0;
                    cursor_visible = 0;
                    continue;
                }

                g_last_input_us = now_mono_us();
                g_input_pending = 1;

                if (sc == WEBOS_SCANCODE_EXIT) {
                    if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                    running = 0;
                    break;
                }
                if (sc == WEBOS_SCANCODE_RED || kc == SDLK_i) {
                    g_show_hud = !g_show_hud;
                    settings_set_show_dev_hud(g_show_hud);
                    continue;
                }

                int is_back = (sc == WEBOS_SCANCODE_BACK || sc == SDL_SCANCODE_AC_BACK ||
                               kc == SDLK_ESCAPE || kc == SDLK_BACKSPACE || (int)kc == 461);

                if (mode_player) {
                    if (is_ok_key(sc, kc) && !ui_ptr_dedupe_event(&ptr_ctrl, 0, now_ms)) {
                        continue;
                    }
                    int play_col = playing_is_series_ep ? 2 : 1;
                    int min_center_col = (playing_is_series_ep && !ev_has_prev_ep) ? 1 : 0;
                    int max_center_col = playing_is_series_ep ? (ev_has_next_ep ? 4 : 3) : 2;
                    int max_tool_col = playing_is_series_ep ? 3 : 2;

                    if (pui_popup != PUI_POPUP_NONE) {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        int tc_cap = sub_track_count > PUI_MAX_SUB_TRACKS ? PUI_MAX_SUB_TRACKS : sub_track_count;
                        int sync_row_idx = 4 + tc_cap;
                        if (pui_popup == PUI_POPUP_SUBTITLES && pui_popup_sel == sync_row_idx &&
                            (kc == SDLK_LEFT || kc == SDLK_RIGHT)) {
                            g_subs.offset_sec += (kc == SDLK_RIGHT) ? 0.5 : -0.5;
                            if (g_subs.offset_sec < -15.0) g_subs.offset_sec = -15.0;
                            if (g_subs.offset_sec > 15.0) g_subs.offset_sec = 15.0;
                            if (fabs(g_subs.offset_sec) < 0.05) g_subs.offset_sec = 0.0;
                            snprintf(toast_msg, sizeof(toast_msg), "مزامنة الترجمة: %+.1f ث", g_subs.offset_sec);
                            toast_until_ms = now_ms + 2000;
                        } else if (pui_popup == PUI_POPUP_EPISODES &&
                                   (kc == SDLK_LEFT || kc == SDLK_RIGHT)) {
                            int new_sidx = drawer_season_idx + (kc == SDLK_LEFT ? 1 : -1);
                            if (new_sidx >= 0 && new_sidx < drawer_season_count) {
                                drawer_season_idx = new_sidx;
                                pthread_mutex_lock(&g_data_lock);
                                drawer_season_count = g_series_detail.season_count;
                                if (drawer_season_idx >= drawer_season_count) drawer_season_idx = 0;
                                drawer_season_num = (drawer_season_count > 0) ? g_series_detail.seasons[drawer_season_idx] : 1;
                                int tmp_idx[PUI_MAX_DRAWER_EPISODES];
                                int ec = series_detail_filter_episodes_by_season(
                                    &g_series_detail, drawer_season_num, tmp_idx, PUI_MAX_DRAWER_EPISODES);
                                drawer_ep_count = ec;
                                drawer_cur_ep_idx = -1;
                                for (int ei = 0; ei < ec; ei++) {
                                    drawer_ep_items[ei] = g_series_detail.episodes.items[tmp_idx[ei]];
                                    drawer_ep_labels[ei] = drawer_ep_items[ei].title;
                                    drawer_ep_nums[ei] = drawer_ep_items[ei].episode_num;
                                    ProgressEntry pe;
                                    drawer_ep_progress[ei] = progress_get(drawer_ep_items[ei].id, &pe) ? pe.percent : 0;
                                    if (strcmp(drawer_ep_items[ei].id, playing_id) == 0) drawer_cur_ep_idx = ei;
                                }
                                pthread_mutex_unlock(&g_data_lock);
                                pui_hit.ep_count = drawer_ep_count;
                                pui_popup_sel = (drawer_cur_ep_idx >= 0) ? drawer_cur_ep_idx : 0;
                                pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                            }
                        } else if (is_back || (pui_popup != PUI_POPUP_EPISODES && kc == SDLK_RIGHT)) {
                            pui_popup = PUI_POPUP_NONE;
                        } else if (kc == SDLK_UP && pui_popup_sel > 0) {
                            cursor_visible = 0;
                            pui_popup_sel--;
                            pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                        } else if (kc == SDLK_DOWN && pui_popup_sel + 1 < popup_items) {
                            cursor_visible = 0;
                            pui_popup_sel++;
                            pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                        } else if (is_ok_key(sc, kc)) {
                            activate_popup_item = pui_popup_sel;
                        }
                    } else if (is_back) {
                        if (ev_show_next_ep) {
                            next_ep_cancelled = 1;
                            if (pui_zone == PUI_ZONE_NEXT_EP) {
                                pui_zone = PUI_ZONE_CENTER;
                                pui_col = play_col;
                            }
                        } else if (osd_is_open && !player_has_err && !vst_ev.paused && vst_ev.playing) {
                            osd_until_ms = 0;
                        } else {
                            want_exit_player = 1;
                        }
                    } else if (player_has_err && is_ok_key(sc, kc)) {
                        want_retry = 1;
                    } else if (sc == WEBOS_SCANCODE_GREEN || kc == SDLK_s) {
                        g_subs.enabled = !g_subs.enabled;
                        settings_set_sub_enabled(g_subs.enabled);
                        snprintf(toast_msg, sizeof(toast_msg), "%s",
                                 g_subs.enabled ? "الترجمة: مفعّلة" : "الترجمة: متوقفة");
                        toast_until_ms = now_ms + 2200;
                    } else if (sc == WEBOS_SCANCODE_YELLOW || kc == SDLK_q) {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        pui_zone = PUI_ZONE_TOOLS;
                        pui_col = 0;
                        activate_tool = 0;
                    } else if (!osd_is_open) {
                        /* OSD hidden: instant Skip Intro / Next Ep on OK, or quick seek / wake OSD */
                        if (ev_show_skip_intro && is_ok_key(sc, kc)) {
                            want_skip_intro = 1;
                        } else if (ev_show_next_ep && is_ok_key(sc, kc)) {
                            switch_ep_target = ev_next_ep;
                            want_switch_ep = 1;
                        } else {
                            osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                            if (kc == SDLK_LEFT || (int)kc == 412) {
                                do_seek_delta = -ev_cfg.seek_step_sec;
                                pui_zone = PUI_ZONE_TIMELINE;
                            } else if (kc == SDLK_RIGHT || (int)kc == 417) {
                                do_seek_delta = ev_cfg.seek_step_sec;
                                pui_zone = PUI_ZONE_TIMELINE;
                            } else if (is_ok_key(sc, kc) || sc == SDL_SCANCODE_AUDIOPLAY ||
                                       (int)kc == 415 || (int)kc == 19) {
                                pui_zone = PUI_ZONE_CENTER;
                                pui_col = play_col;
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            } else if (kc == SDLK_DOWN) {
                                pui_zone = PUI_ZONE_TOOLS;
                                pui_col = 0;
                            } else if (kc == SDLK_UP) {
                                pui_zone = PUI_ZONE_CENTER;
                                pui_col = play_col;
                            }
                        }
                    } else {
                        /* OSD visible: predictable multi-zone D-Pad navigation */
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        if (kc == SDLK_UP) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TOOLS) {
                                pui_zone = PUI_ZONE_TIMELINE;
                            } else if (pui_zone == PUI_ZONE_TIMELINE) {
                                if (ev_show_skip_intro) {
                                    pui_zone = PUI_ZONE_SKIP_INTRO;
                                } else if (ev_show_next_ep) {
                                    pui_zone = PUI_ZONE_NEXT_EP;
                                    pui_col = 0;
                                } else {
                                    pui_zone = PUI_ZONE_CENTER;
                                    pui_col = play_col;
                                }
                            } else if (pui_zone == PUI_ZONE_SKIP_INTRO || pui_zone == PUI_ZONE_NEXT_EP) {
                                pui_zone = PUI_ZONE_CENTER;
                                pui_col = play_col;
                            } else if (pui_zone == PUI_ZONE_CENTER) {
                                pui_zone = PUI_ZONE_TOP;
                            }
                        } else if (kc == SDLK_DOWN) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TOP) {
                                pui_zone = PUI_ZONE_CENTER;
                                pui_col = play_col;
                            } else if (pui_zone == PUI_ZONE_CENTER) {
                                if (ev_show_skip_intro) {
                                    pui_zone = PUI_ZONE_SKIP_INTRO;
                                } else if (ev_show_next_ep) {
                                    pui_zone = PUI_ZONE_NEXT_EP;
                                    pui_col = 0;
                                } else {
                                    pui_zone = PUI_ZONE_TIMELINE;
                                }
                            } else if (pui_zone == PUI_ZONE_SKIP_INTRO || pui_zone == PUI_ZONE_NEXT_EP) {
                                pui_zone = PUI_ZONE_TIMELINE;
                            } else if (pui_zone == PUI_ZONE_TIMELINE) {
                                pui_zone = PUI_ZONE_TOOLS;
                                if (pui_col > max_tool_col) pui_col = 0;
                            }
                        } else if (kc == SDLK_LEFT || (int)kc == 412) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TIMELINE) {
                                do_seek_delta = -ev_cfg.seek_step_sec;
                            } else if (pui_zone == PUI_ZONE_NEXT_EP) {
                                pui_col = 1; /* Cancel button on left */
                            } else if (pui_zone == PUI_ZONE_CENTER && pui_col > min_center_col) {
                                pui_col--;
                            } else if (pui_zone == PUI_ZONE_TOOLS && pui_col > 0) {
                                pui_col--;
                            }
                        } else if (kc == SDLK_RIGHT || (int)kc == 417) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TIMELINE) {
                                do_seek_delta = ev_cfg.seek_step_sec;
                            } else if (pui_zone == PUI_ZONE_NEXT_EP) {
                                pui_col = 0; /* Play Now button on right */
                            } else if (pui_zone == PUI_ZONE_CENTER && pui_col < max_center_col) {
                                pui_col++;
                            } else if (pui_zone == PUI_ZONE_TOOLS && pui_col < max_tool_col) {
                                pui_col++;
                            }
                        } else if (is_ok_key(sc, kc) || sc == SDL_SCANCODE_AUDIOPLAY ||
                                   (int)kc == 415 || (int)kc == 19) {
                            if (pui_zone == PUI_ZONE_TOP) want_exit_player = 1;
                            else if (pui_zone == PUI_ZONE_CENTER) activate_center = pui_col;
                            else if (pui_zone == PUI_ZONE_TOOLS) activate_tool = pui_col;
                            else if (pui_zone == PUI_ZONE_SKIP_INTRO && ev_show_skip_intro) want_skip_intro = 1;
                            else if (pui_zone == PUI_ZONE_NEXT_EP && ev_show_next_ep) {
                                if (pui_col == 0) { switch_ep_target = ev_next_ep; want_switch_ep = 1; }
                                else { next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                            } else {
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            }
                        } else {
                            char kmsg[96];
                            snprintf(kmsg, sizeof(kmsg), "Player key: sc=%d kc=%d (0x%x)", sc, (int)kc, (unsigned)kc);
                            bench_log(kmsg);
                        }
                    }
                } else {
                    /* Non-player D-pad & System Keyboard navigation */
                    int is_arrow = (kc == SDLK_UP || kc == SDLK_DOWN || kc == SDLK_LEFT || kc == SDLK_RIGHT);
                    if (is_arrow) {
                        ui_ptr_on_arrow_key(&ptr_ctrl, now_ms);
                        cursor_visible = 0;
                    }
                    if (!(active_screen == HUI_SCREEN_SEARCH && search_ime_active) && is_ok_key(sc, kc)) {
                        if (!ui_ptr_dedupe_event(&ptr_ctrl, 0, now_ms)) {
                            continue;
                        }
                    }

                    if (active_screen == HUI_SCREEN_SEARCH && search_ime_active) {
                        if (kc == SDLK_BACKSPACE) {
                            utf8_pop_char(search_query);
                            search_editing[0] = '\0';
                            search_sel_idx = 0;
                            search_scroll_y = 0.0f;
                            search_debounce_ms = now_ms + 260;
                        } else if (kc == SDLK_RETURN || kc == SDLK_KP_ENTER) {
                            SDL_StopTextInput();
                            search_ime_active = 0;
                            search_editing[0] = '\0';
                            search_debounce_ms = 0;
                            trigger_search_page(search_query, search_filter, 1);
                        } else if (is_back) {
                            SDL_StopTextInput();
                            search_ime_active = 0;
                            search_editing[0] = '\0';
                        }
                    } else if (sidebar_focused) {
                        /* 3-Capsule Floating Glass Top Bar: 0=Home, 1=Search, 2=Settings */
                        if (is_back) {
                            tb_pending_screen = -1;
                            if (active_screen != HUI_SCREEN_HOME) {
                                active_screen = HUI_SCREEN_HOME;
                                sidebar_sel = 0;
                                sidebar_focused = 0;
                                ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
                            } else if (now_ms < exit_prompt_until_ms) {
                                running = 0;
                            } else {
                                snprintf(toast_msg, sizeof(toast_msg), "اضغط رجوع مرة أخرى للخروج");
                                toast_until_ms = now_ms + 2500;
                                exit_prompt_until_ms = now_ms + 2500;
                            }
                        } else if (kc == SDLK_LEFT) {
                            /* RTL forward: 0 (Home) -> 1 (Search) -> 2 (Settings) */
                            if (sidebar_sel < HUI_SIDEBAR_COUNT - 1) {
                                sidebar_sel++;
                                if (sidebar_sel == 1) {
                                    ui_tween_to(&tb_pill_x, (float)hui_sidebar_item_rect(1, 0.0f).x, 0.28f, UI_EASE_ROW);
                                    tb_pending_screen = (int)HUI_SCREEN_SEARCH;
                                    tb_switch_at_ms = now_ms + 150;
                                } else {
                                    /* Moving onto Settings icon highlights it without forcibly loading Settings */
                                    tb_pending_screen = -1;
                                }
                            } else {
                                ui_nudge_trigger(&tb_nudge, -1.0f, 0.0f);
                            }
                        } else if (kc == SDLK_RIGHT) {
                            /* RTL backward: 2 (Settings) -> 1 (Search) -> 0 (Home) */
                            if (sidebar_sel > 0) {
                                int from_set = (sidebar_sel == 2);
                                sidebar_sel--;
                                float tx = (float)hui_sidebar_item_rect(sidebar_sel, 0.0f).x;
                                if (from_set) ui_tween_set(&tb_pill_x, tx);
                                else ui_tween_to(&tb_pill_x, tx, 0.28f, UI_EASE_ROW);
                                tb_pending_screen = (int)hui_sidebar_screen_for_index(sidebar_sel);
                                tb_switch_at_ms = now_ms + 150;
                            } else {
                                ui_nudge_trigger(&tb_nudge, 1.0f, 0.0f);
                            }
                        } else if (kc == SDLK_UP) {
                            ui_nudge_trigger(&tb_nudge, 0.0f, -0.7f);
                        } else if (kc == SDLK_DOWN) {
                            if (sidebar_sel == 0 || sidebar_sel == 1) {
                                HuiScreen next_scr = hui_sidebar_screen_for_index(sidebar_sel);
                                tb_pending_screen = -1;
                                if (active_screen != next_scr) {
                                    if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                                    nav_stack_clear(&nav_stack);
                                    active_screen = next_scr;
                                }
                                sidebar_focused = 0;
                            } else {
                                /* On Settings icon: DOWN enters Settings if already on Settings, else returns to current page */
                                tb_pending_screen = -1;
                                sidebar_focused = 0;
                            }
                        } else if (is_ok_key(sc, kc)) {
                            HuiScreen next_scr = hui_sidebar_screen_for_index(sidebar_sel);
                            tb_pending_screen = -1;
                            if (active_screen != next_scr) {
                                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                                nav_stack_clear(&nav_stack);
                                active_screen = next_scr;
                            }
                            sidebar_focused = 0;
                        }
                    } else if (screen_failed_snap && is_ok_key(sc, kc)) {
                        want_ui_retry = 1;
                    } else if (active_screen == HUI_SCREEN_HOME) {
                        /* Clear ptrHold on any D-pad arrow key and promote hovered row to stage */
                        if (is_arrow && home_ptr_hold) {
                            if (home_ptr_row >= 0 && home_ptr_row < home_rows_snap) {
                                home_stage_row = home_ptr_row;
                                home_col[home_stage_row] = home_ptr_col;
                            }
                            home_ptr_hold = 0;
                        }
                        int cur_rc = (home_stage_row >= 0 && home_stage_row < home_rows_snap)
                            ? (home_rmeta[home_stage_row].count + home_rmeta[home_stage_row].has_more)
                            : 0;
                        if (is_back) {
                            home_ptr_hold = 0;
                            sidebar_focused = 1;
                            sidebar_sel = 0;
                            ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
                        } else if (kc == SDLK_UP) {
                            if (home_stage_row > 0) {
                                int nr = home_stage_row - 1;
                                home_col[nr] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], nr);
                                home_stage_row = nr;
                            } else {
                                sidebar_focused = 1;
                                sidebar_sel = 0;
                                ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
                            }
                        } else if (kc == SDLK_DOWN) {
                            if (home_stage_row + 1 < home_rows_snap) {
                                int nr = home_stage_row + 1;
                                home_col[nr] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], nr);
                                home_stage_row = nr;
                            } else {
                                ui_nudge_trigger(&home_nudge, 0.0f, 1.0f);
                            }
                        } else if (kc == SDLK_LEFT) {
                            /* Arabic RTL forward along row */
                            if (home_stage_row >= 0 && home_stage_row < home_rows_snap &&
                                home_col[home_stage_row] + 1 < cur_rc) {
                                home_col[home_stage_row]++;
                            } else {
                                ui_nudge_trigger(&home_nudge, -1.0f, 0.0f);
                            }
                        } else if (kc == SDLK_RIGHT) {
                            /* Arabic RTL backward along row */
                            if (home_stage_row >= 0 && home_stage_row < home_rows_snap &&
                                home_col[home_stage_row] > 0) {
                                home_col[home_stage_row]--;
                            } else {
                                ui_nudge_trigger(&home_nudge, 1.0f, 0.0f);
                            }
                        } else if (is_ok_key(sc, kc) || (int)kc == 415) {
                            int act_r = home_ptr_hold ? home_ptr_row : home_stage_row;
                            int act_c = home_ptr_hold ? home_ptr_col
                                : ((act_r >= 0 && act_r < HUI_MAX_HOME_ROWS) ? home_col[act_r] : 0);
                            home_ptr_hold = 0;
                            if (act_r >= 0 && act_r < home_rows_snap) {
                                pthread_mutex_lock(&g_data_lock);
                                activate_home_row_card_locked(&home_rmeta[act_r], act_c,
                                                              &act_target, &want_activate,
                                                              &want_open_col, &req_col_mode, &req_franchise_idx,
                                                              req_col_id, sizeof(req_col_id),
                                                              req_col_title, sizeof(req_col_title));
                                pthread_mutex_unlock(&g_data_lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                        int *sel = &col_sel;
                        int cnt = col_vid_snap;
                        if (is_back) {
                            want_nav_back = 1;
                        } else if (kc == SDLK_UP) {
                            if (*sel >= 5) *sel -= 5;
                            else {
                                sidebar_focused = 1;
                                sidebar_sel = 0;
                                ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
                            }
                        } else if (kc == SDLK_DOWN && cnt > 0) {
                            if (*sel + 5 < cnt) *sel += 5;
                            else *sel = cnt - 1;
                        } else if (kc == SDLK_LEFT && (*sel % 5) > 0) {
                            (*sel)--;
                        } else if (kc == SDLK_RIGHT && *sel + 1 < cnt) {
                            (*sel)++;
                        } else if ((is_ok_key(sc, kc) || (int)kc == 415) && *sel >= 0 && *sel < cnt) {
                            pthread_mutex_lock(&g_data_lock);
                            if (*sel < g_col_videos.count) { act_target = g_col_videos.items[*sel]; want_activate = 1; }
                            pthread_mutex_unlock(&g_data_lock);
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH) {
                        if (is_back) {
                            sidebar_focused = 1;
                            sidebar_sel = 1;
                            ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(1, 0.0f).x);
                        } else if (kc == SDLK_UP) {
                            if (search_zone == 2) {
                                if (search_sel_idx >= 5) search_sel_idx -= 5;
                                else { search_zone = 1; search_sub_col = (int)search_filter; }
                            } else if (search_zone == 1) {
                                search_zone = 0; search_sub_col = 0;
                            } else {
                                sidebar_focused = 1;
                                sidebar_sel = 1;
                                ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(1, 0.0f).x);
                            }
                        } else if (kc == SDLK_DOWN) {
                            if (search_zone == 0) {
                                search_zone = 1; search_sub_col = (int)search_filter;
                            } else if (search_zone == 1 && srch_snap > 0) {
                                search_zone = 2;
                                if (search_sel_idx >= srch_snap) search_sel_idx = 0;
                            } else if (search_zone == 2 && srch_snap > 0) {
                                if (search_sel_idx + 5 < srch_snap) search_sel_idx += 5;
                                else search_sel_idx = srch_snap - 1;
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (search_zone == 0 && search_sub_col == 0) {
                                search_sub_col = 1;
                            } else if (search_zone == 1 && search_sub_col > 0) {
                                search_sub_col--;
                            } else if (search_zone == 2 && (search_sel_idx % 5) > 0) {
                                search_sel_idx--;
                            }
                        } else if (kc == SDLK_RIGHT) {
                            if (search_zone == 0 && search_sub_col == 1) {
                                search_sub_col = 0;
                            } else if (search_zone == 1 && search_sub_col < 2) {
                                search_sub_col++;
                            } else if (search_zone == 2 && search_sel_idx + 1 < srch_snap) {
                                search_sel_idx++;
                            }
                        } else if (is_ok_key(sc, kc)) {
                            if (search_zone == 0) {
                                if (search_sub_col == 0) {
                                    SDL_Rect ir = hui_search_input_rect();
                                    SDL_SetTextInputRect(&ir);
                                    SDL_StartTextInput();
                                    search_ime_active = 1;
                                } else {
                                    search_query[0] = '\0';
                                    search_editing[0] = '\0';
                                    search_debounce_ms = 0;
                                    trigger_search_page("", search_filter, 1);
                                }
                            } else if (search_zone == 1) {
                                search_filter = (HuiSearchFilter)search_sub_col;
                                search_sel_idx = 0; search_scroll_y = 0.0f;
                                if (search_query[0]) trigger_search_page(search_query, search_filter, 1);
                            } else if (search_zone == 2 && search_sel_idx >= 0 && search_sel_idx < srch_snap) {
                                pthread_mutex_lock(&g_data_lock);
                                if (search_sel_idx < g_search_list.count) {
                                    act_target = g_search_list.items[search_sel_idx];
                                    want_activate = 1;
                                }
                                pthread_mutex_unlock(&g_data_lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SETTINGS) {
                        if (is_back) {
                            sidebar_focused = 1;
                            sidebar_sel = 2;
                        } else if (kc == SDLK_UP) {
                            if (settings_sel > 0) settings_sel--;
                            else {
                                sidebar_focused = 1;
                                sidebar_sel = 2;
                            }
                        } else if (kc == SDLK_DOWN && settings_sel < 3) {
                            settings_sel++;
                        } else if (is_ok_key(sc, kc)) {
                            if (settings_sel == 0) {
                                g_subs.font_size_level = (g_subs.font_size_level + 1) % 3;
                                settings_set_sub_size_level(g_subs.font_size_level);
                            } else if (settings_sel == 1) {
                                g_subs.enabled = !g_subs.enabled;
                                settings_set_sub_enabled(g_subs.enabled);
                            } else if (settings_sel == 2) {
                                g_show_hud = !g_show_hud;
                                settings_set_show_dev_hud(g_show_hud);
                            } else if (settings_sel == 3) {
                                progress_clear_all();
                                pthread_mutex_lock(&g_data_lock);
                                refresh_continue_watching_locked();
                                pthread_mutex_unlock(&g_data_lock);
                                snprintf(toast_msg, sizeof(toast_msg), "تم مسح سجل متابعة المشاهدة");
                                toast_until_ms = now_ms + 2400;
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                        cursor_visible = 0;
                        if (is_back) {
                            want_nav_back = 1;
                        } else if (kc == SDLK_UP) {
                            if (sd_zone == 5) {
                                if (sd_ep_cnt_snap > 0) sd_zone = 4;
                                else if (sd_season_cnt_snap > 0) sd_zone = 3;
                                else if (sd_staff_cnt_snap > 0) sd_zone = 2;
                                else sd_zone = 1;
                            } else if (sd_zone == 4) {
                                if (sd_ep_sel >= 4) sd_ep_sel -= 4;
                                else if (sd_season_cnt_snap > 0) sd_zone = 3;
                                else if (sd_staff_cnt_snap > 0) sd_zone = 2;
                                else sd_zone = 1;
                            } else if (sd_zone == 3) {
                                sd_zone = (sd_staff_cnt_snap > 0) ? 2 : 1;
                            } else if (sd_zone == 2) {
                                sd_zone = 1;
                            } else if (sd_zone == 1) {
                                sd_zone = 0;
                            }
                        } else if (kc == SDLK_DOWN) {
                            if (sd_zone == 0) {
                                sd_zone = 1;
                            } else if (sd_zone == 1) {
                                if (sd_staff_cnt_snap > 0) sd_zone = 2;
                                else if (sd_season_cnt_snap > 0) sd_zone = 3;
                                else if (sd_ep_cnt_snap > 0) { sd_zone = 4; if (sd_ep_sel >= sd_ep_cnt_snap) sd_ep_sel = 0; }
                                else if (sd_rec_cnt_snap > 0) { sd_zone = 5; if (sd_rec_sel >= sd_rec_cnt_snap) sd_rec_sel = 0; }
                            } else if (sd_zone == 2) {
                                if (sd_season_cnt_snap > 0) sd_zone = 3;
                                else if (sd_ep_cnt_snap > 0) { sd_zone = 4; if (sd_ep_sel >= sd_ep_cnt_snap) sd_ep_sel = 0; }
                                else if (sd_rec_cnt_snap > 0) { sd_zone = 5; if (sd_rec_sel >= sd_rec_cnt_snap) sd_rec_sel = 0; }
                            } else if (sd_zone == 3) {
                                if (sd_ep_cnt_snap > 0) { sd_zone = 4; if (sd_ep_sel >= sd_ep_cnt_snap) sd_ep_sel = 0; }
                                else if (sd_rec_cnt_snap > 0) { sd_zone = 5; if (sd_rec_sel >= sd_rec_cnt_snap) sd_rec_sel = 0; }
                            } else if (sd_zone == 4 && sd_ep_cnt_snap > 0) {
                                if (sd_ep_sel + 4 < sd_ep_cnt_snap) sd_ep_sel += 4;
                                else if (sd_rec_cnt_snap > 0) { sd_zone = 5; if (sd_rec_sel >= sd_rec_cnt_snap) sd_rec_sel = 0; }
                                else sd_ep_sel = sd_ep_cnt_snap - 1;
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (sd_zone == 1) {
                                sd_zone = 0;
                            } else if (sd_zone == 2) {
                                if (sd_staff_sel + 1 < sd_staff_cnt_snap) sd_staff_sel++;
                                else sd_zone = 0;
                            } else if (sd_zone == 3) {
                                pthread_mutex_lock(&g_data_lock);
                                if (g_series_detail.active_season_idx + 1 < g_series_detail.season_count) {
                                    g_series_detail.active_season_idx++;
                                    sd_ep_sel = 0; sd_scroll_y = 0.0f;
                                }
                                pthread_mutex_unlock(&g_data_lock);
                            } else if (sd_zone == 4 && (sd_ep_sel % 4) > 0) {
                                sd_ep_sel--;
                            } else if (sd_zone == 5 && sd_rec_sel > 0) {
                                sd_rec_sel--;
                            }
                        } else if (kc == SDLK_RIGHT) {
                            if (sd_zone == 0) {
                                sd_zone = 1;
                            } else if (sd_zone == 2 && sd_staff_sel > 0) {
                                sd_staff_sel--;
                            } else if (sd_zone == 3) {
                                pthread_mutex_lock(&g_data_lock);
                                if (g_series_detail.active_season_idx > 0) {
                                    g_series_detail.active_season_idx--;
                                    sd_ep_sel = 0; sd_scroll_y = 0.0f;
                                }
                                pthread_mutex_unlock(&g_data_lock);
                            } else if (sd_zone == 4 && sd_ep_sel + 1 < sd_ep_cnt_snap) {
                                sd_ep_sel++;
                            } else if (sd_zone == 5 && sd_rec_sel + 1 < sd_rec_cnt_snap) {
                                sd_rec_sel++;
                            }
                        } else if (is_ok_key(sc, kc) || (int)kc == 415) {
                            if (sd_zone == 0) {
                                want_nav_back = 1;
                            } else if (sd_zone == 1) {
                                pthread_mutex_lock(&g_data_lock);
                                pick_detail_play_target_locked(&act_target, NULL, 0, NULL);
                                want_activate = 1;
                                pthread_mutex_unlock(&g_data_lock);
                            } else if (sd_zone == 2 && sd_staff_sel >= 0 && sd_staff_sel < sd_staff_cnt_snap) {
                                pthread_mutex_lock(&g_data_lock);
                                if (sd_staff_sel < g_series_detail.staff_count && g_series_detail.staff[sd_staff_sel].id[0]) {
                                    want_open_col = 1;
                                    req_col_mode = COLLECTION_MODE_STAFF;
                                    snprintf(req_col_id, sizeof(req_col_id), "%s", g_series_detail.staff[sd_staff_sel].id);
                                    snprintf(req_col_title, sizeof(req_col_title), "%s", g_series_detail.staff[sd_staff_sel].name);
                                }
                                pthread_mutex_unlock(&g_data_lock);
                            } else if (sd_zone == 4 && sd_ep_sel >= 0 && sd_ep_sel < sd_ep_cnt_snap) {
                                pthread_mutex_lock(&g_data_lock);
                                int ep_raw = sd_ep_indices[sd_ep_sel];
                                if (ep_raw >= 0 && ep_raw < g_series_detail.episodes.count) {
                                    act_target = g_series_detail.episodes.items[ep_raw];
                                    if (act_target.episode_num <= 0) act_target.episode_num = sd_ep_sel + 1;
                                    want_activate = 1;
                                }
                                pthread_mutex_unlock(&g_data_lock);
                            } else if (sd_zone == 5 && sd_rec_sel >= 0 && sd_rec_sel < sd_rec_cnt_snap) {
                                pthread_mutex_lock(&g_data_lock);
                                if (sd_rec_sel < g_series_detail.recommendations.count) {
                                    act_target = g_series_detail.recommendations.items[sd_rec_sel];
                                    want_open_rec_detail = 1;
                                }
                                pthread_mutex_unlock(&g_data_lock);
                            }
                        }
                    }
                }
            }

            if (mode_player && want_exit_player) {
                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                video_stop();
                subs_clear(&g_subs);
                pthread_mutex_lock(&g_data_lock);
                g_play_req_seq++;
                g_stream_req_seq++;
                g_sub_switch_seq++;
                g_stream_fetching = 0;
                g_sub_fetching = 0;
                g_active_has_intro_skipping = 0;
                g_active_intro_skip_count = 0;
                memset(g_active_intro_skips, 0, sizeof(g_active_intro_skips));
                refresh_continue_watching_locked();
                pthread_mutex_unlock(&g_data_lock);
                playing_id[0] = '\0';
                playing_accent_rgb = 0;
                playing_is_series_ep = 0;
                playing_series_id[0] = '\0';
                playing_season_num = 0;
                playing_episode_num = 0;
                playing_ep_subtitle[0] = '\0';
                intro_dismissed_end = -1.0;
                next_ep_cancelled = 0;
                next_ep_auto_fired = 0;
                seek_accum_sec = 0;
                seek_accum_until_ms = 0;
                cur_play_rate = 1.0;
                auto_recover_attempts = 0;
                stable_playing_since_ms = 0;
                pending_stream_recovering = 0;
                quality_count = 0;
                sub_track_count = 0;
                prev_quality_idx = -1;
                pui_popup = PUI_POPUP_NONE;
                pui_popup_scroll_y = 0;
                player_timeline_dragging = 0;
                mode_player = 0;
                bench_log("Returned from Player (progress & Continue Watching updated)");
            }

            if (mode_player && want_skip_intro && ev_show_skip_intro) {
                video_seek_absolute(ev_skip_intro_end);
                intro_dismissed_end = ev_skip_intro_end;
                if (pui_zone == PUI_ZONE_SKIP_INTRO) {
                    pui_zone = PUI_ZONE_CENTER;
                    pui_col = playing_is_series_ep ? 2 : 1;
                }
                snprintf(toast_msg, sizeof(toast_msg), "تم تخطي المقدمة");
                toast_until_ms = now_ms + 1800;
            }

            if (mode_player && activate_center >= 0) {
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                if (playing_is_series_ep) {
                    if (activate_center == 0) {
                        if (ev_has_prev_ep) {
                            switch_ep_target = ev_prev_ep;
                            want_switch_ep = 1;
                        }
                    } else if (activate_center == 1) {
                        do_seek_delta = -ev_cfg.seek_step_sec;
                    } else if (activate_center == 3) {
                        do_seek_delta = ev_cfg.seek_step_sec;
                    } else if (activate_center == 4) {
                        if (ev_has_next_ep) {
                            switch_ep_target = ev_next_ep;
                            want_switch_ep = 1;
                        }
                    } else {
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_toggle_pause();
                    }
                } else {
                    if (activate_center == 0) do_seek_delta = -ev_cfg.seek_step_sec;
                    else if (activate_center == 2) do_seek_delta = ev_cfg.seek_step_sec;
                    else {
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_toggle_pause();
                    }
                }
            }

            if (mode_player && do_seek_delta != 0) {
                video_seek_relative((double)do_seek_delta);
                if (now_ms < seek_accum_until_ms &&
                    ((seek_accum_sec > 0 && do_seek_delta > 0) || (seek_accum_sec < 0 && do_seek_delta < 0))) {
                    seek_accum_sec += do_seek_delta;
                } else {
                    seek_accum_sec = do_seek_delta;
                }
                seek_accum_until_ms = now_ms + 900;
            }

            if (mode_player && activate_tool >= 0) {
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                int settings_tool_col = playing_is_series_ep ? 3 : 2;
                if (activate_tool == 0) {
                    if (quality_count > 1) {
                        pui_popup = PUI_POPUP_QUALITY;
                        pui_popup_sel = cur_quality_idx;
                        pui_hit.popup = pui_popup;
                        pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                    } else {
                        snprintf(toast_msg, sizeof(toast_msg), "تتوفر جودة واحدة فقط (%s)",
                                 playing_quality[0] ? playing_quality : "HD");
                        toast_until_ms = now_ms + 2200;
                    }
                } else if (activate_tool == 1) {
                    pui_popup = PUI_POPUP_SUBTITLES;
                    pui_popup_sel = (g_subs.enabled && cur_sub_track_idx >= 0) ? (1 + cur_sub_track_idx) : 0;
                    pui_hit.popup = pui_popup;
                    pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                } else if (playing_is_series_ep && activate_tool == 2) {
                    pthread_mutex_lock(&g_data_lock);
                    drawer_season_count = g_series_detail.season_count;
                    drawer_season_idx = 0;
                    for (int si = 0; si < drawer_season_count; si++) {
                        if (g_series_detail.seasons[si] == playing_season_num) {
                            drawer_season_idx = si;
                            break;
                        }
                    }
                    drawer_season_num = (drawer_season_count > 0)
                        ? g_series_detail.seasons[drawer_season_idx]
                        : (playing_season_num > 0 ? playing_season_num : 1);
                    int tmp_idx[PUI_MAX_DRAWER_EPISODES];
                    int ec = series_detail_filter_episodes_by_season(
                        &g_series_detail, drawer_season_num, tmp_idx, PUI_MAX_DRAWER_EPISODES);
                    drawer_ep_count = ec;
                    drawer_cur_ep_idx = -1;
                    for (int ei = 0; ei < ec; ei++) {
                        drawer_ep_items[ei] = g_series_detail.episodes.items[tmp_idx[ei]];
                        drawer_ep_labels[ei] = drawer_ep_items[ei].title;
                        drawer_ep_nums[ei] = drawer_ep_items[ei].episode_num;
                        ProgressEntry pe;
                        drawer_ep_progress[ei] = progress_get(drawer_ep_items[ei].id, &pe) ? pe.percent : 0;
                        if (strcmp(drawer_ep_items[ei].id, playing_id) == 0) drawer_cur_ep_idx = ei;
                    }
                    pthread_mutex_unlock(&g_data_lock);
                    if (drawer_ep_count > 0) {
                        pui_popup = PUI_POPUP_EPISODES;
                        pui_popup_sel = (drawer_cur_ep_idx >= 0) ? drawer_cur_ep_idx : 0;
                        pui_hit.popup = pui_popup;
                        pui_hit.ep_count = drawer_ep_count;
                        pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                    } else {
                        snprintf(toast_msg, sizeof(toast_msg), "لا توجد حلقات محمّلة لهذا المسلسل");
                        toast_until_ms = now_ms + 2200;
                    }
                } else if (activate_tool == settings_tool_col) {
                    pui_popup = PUI_POPUP_SETTINGS;
                    pui_popup_sel = 0;
                    pui_popup_scroll_y = 0;
                }
            }

            /* Handle Side Panel selection (Quality / Subtitles / Episodes / Settings) */
            if (mode_player && activate_popup_item >= 0) {
                if (pui_popup == PUI_POPUP_QUALITY && activate_popup_item < quality_count) {
                    if (activate_popup_item != cur_quality_idx) {
                        VideoStatus vst_sw;
                        video_get_status(&vst_sw);
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        prev_quality_idx = cur_quality_idx;
                        switch_resume_sec = vst_sw.current_sec;
                        cur_quality_idx = activate_popup_item;
                        cur_play_rate = 1.0;
                        stable_playing_since_ms = 0;
                        snprintf(playing_quality, sizeof(playing_quality), "%s",
                                 active_qualities[cur_quality_idx].label);
                        snprintf(toast_msg, sizeof(toast_msg), "جاري التبديل إلى %s...", playing_quality);
                        toast_until_ms = now_ms + 3000;
                        video_play_url_ex(active_qualities[cur_quality_idx].url,
                                          switch_resume_sec, VIDEO_STATE_SWITCHING_QUALITY);
                        char bmsg[128];
                        snprintf(bmsg, sizeof(bmsg), "Switching quality -> %s at %.1fs",
                                 playing_quality, switch_resume_sec);
                        bench_log(bmsg);
                    }
                    pui_popup = PUI_POPUP_NONE;
                } else if (pui_popup == PUI_POPUP_SUBTITLES) {
                    int tc = sub_track_count;
                    if (tc > PUI_MAX_SUB_TRACKS) tc = PUI_MAX_SUB_TRACKS;
                    int size_base = 1 + tc;

                    if (activate_popup_item == 0) {
                        g_subs.enabled = 0;
                        settings_set_sub_enabled(0);
                        snprintf(toast_msg, sizeof(toast_msg), "الترجمة: متوقفة");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item >= 1 && activate_popup_item <= tc) {
                        int tidx = activate_popup_item - 1;
                        g_subs.enabled = 1;
                        settings_set_sub_enabled(1);
                        if (active_sub_tracks[tidx].lang[0]) {
                            settings_set_preferred_sub_lang(active_sub_tracks[tidx].lang);
                        }
                        if (tidx != cur_sub_track_idx) {
                            SubSwitchReq *sreq = (SubSwitchReq *)calloc(1, sizeof(SubSwitchReq));
                            if (sreq) {
                                pthread_mutex_lock(&g_data_lock);
                                g_sub_switch_seq++;
                                sreq->seq = g_play_req_seq;
                                sreq->sub_seq = g_sub_switch_seq;
                                sreq->track_idx = tidx;
                                snprintf(sreq->url, sizeof(sreq->url), "%s", active_sub_tracks[tidx].url);
                                g_sub_fetching = 1;
                                pthread_mutex_unlock(&g_data_lock);
                                pthread_t t_sw;
                                if (pthread_create(&t_sw, NULL, subtitle_switch_thread, sreq) == 0) {
                                    pthread_detach(t_sw);
                                    snprintf(toast_msg, sizeof(toast_msg), "جاري تحميل الترجمة: %s",
                                             active_sub_tracks[tidx].label);
                                } else {
                                    free(sreq);
                                    pthread_mutex_lock(&g_data_lock);
                                    g_sub_fetching = 0;
                                    pthread_mutex_unlock(&g_data_lock);
                                    snprintf(toast_msg, sizeof(toast_msg), "تعذر تحميل الترجمة");
                                }
                                toast_until_ms = now_ms + 2500;
                            }
                        } else {
                            snprintf(toast_msg, sizeof(toast_msg), "الترجمة: مفعّلة");
                            toast_until_ms = now_ms + 2200;
                        }
                    } else if (activate_popup_item >= size_base && activate_popup_item < size_base + 3) {
                        g_subs.font_size_level = activate_popup_item - size_base;
                        settings_set_sub_size_level(g_subs.font_size_level);
                        snprintf(toast_msg, sizeof(toast_msg), "حجم الترجمة: %s",
                                 sub_size_label_ar(g_subs.font_size_level));
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == size_base + 3) {
                        g_subs.offset_sec = 0.0;
                        snprintf(toast_msg, sizeof(toast_msg), "مزامنة الترجمة: 0.0 ث");
                        toast_until_ms = now_ms + 2000;
                    }
                } else if (pui_popup == PUI_POPUP_EPISODES && activate_popup_item < drawer_ep_count) {
                    pui_popup = PUI_POPUP_NONE;
                    if (strcmp(drawer_ep_items[activate_popup_item].id, playing_id) != 0) {
                        switch_ep_target = drawer_ep_items[activate_popup_item];
                        want_switch_ep = 1;
                    }
                } else if (pui_popup == PUI_POPUP_SETTINGS) {
                    if (activate_popup_item == 0) {
                        double nr = cycle_play_rate(cur_play_rate);
                        if (video_set_play_rate(nr)) {
                            cur_play_rate = nr;
                            snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل: %.2gx", nr);
                        } else {
                            cur_play_rate = 1.0;
                            snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل غير مدعومة لهذا الفيديو");
                        }
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 1) {
                        int ns = cycle_seek_step(ev_cfg.seek_step_sec);
                        settings_set_seek_step_sec(ns);
                        snprintf(toast_msg, sizeof(toast_msg), "خطوة التقديم: %d ثانية", ns);
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 2) {
                        int na = !ev_cfg.auto_play_next_episode;
                        settings_set_auto_play_next_episode(na);
                        snprintf(toast_msg, sizeof(toast_msg), "الحلقة التالية تلقائياً: %s",
                                 na ? "مفعّل" : "متوقف");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 3) {
                        int nm = (ev_cfg.video_scale_mode == 1) ? 0 : 1;
                        settings_set_video_scale_mode(nm);
                        video_set_scale_mode(nm);
                        snprintf(toast_msg, sizeof(toast_msg), "عرض الفيديو: %s",
                                 nm == 1 ? "ملء الشاشة (تكبير)" : "ملاءمة طبيعية");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 4) {
                        g_show_hud = !g_show_hud;
                        settings_set_show_dev_hud(g_show_hud);
                        snprintf(toast_msg, sizeof(toast_msg), "معلومات المطور: %s",
                                 g_show_hud ? "مفعّل" : "مخفي");
                        toast_until_ms = now_ms + 2200;
                    }
                }
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
            }

            /* Handle Error Retry (re-fetch fresh signed URLs and resume from last position) */
            if (mode_player && want_retry && playing_id[0]) {
                VideoStatus vst_r;
                video_get_status(&vst_r);
                double resume_at = vst_r.current_sec > 5.0 ? vst_r.current_sec : pending_resume_sec;
                video_stop();

                PlayReq *pr_retry = (PlayReq *)calloc(1, sizeof(PlayReq));
                if (pr_retry) {
                    pthread_mutex_lock(&g_data_lock);
                    g_stream_req_seq++;
                    pr_retry->seq = g_stream_req_seq;
                    pr_retry->sub_seq = g_sub_switch_seq;
                    pr_retry->kind = playing_kind;
                    snprintf(pr_retry->id, sizeof(pr_retry->id), "%s", playing_id);
                    memset(&g_stream_res, 0, sizeof(g_stream_res));
                    g_stream_fetching = 1;
                    pthread_mutex_unlock(&g_data_lock);

                    pending_resume_sec = resume_at;
                    prev_quality_idx = -1;
                    cur_play_rate = 1.0;
                    auto_recover_attempts = 0;
                    stable_playing_since_ms = 0;
                    pending_stream_recovering = 0;
                    snprintf(toast_msg, sizeof(toast_msg), "جاري إعادة الاتصال وتجديد رابط البث...");
                    toast_until_ms = now_ms + 3000;

                    pthread_t t_r;
                    if (pthread_create(&t_r, NULL, stream_loader_thread, pr_retry) == 0) {
                        pthread_detach(t_r);
                    } else {
                        free(pr_retry);
                        pthread_mutex_lock(&g_data_lock);
                        g_stream_fetching = 0;
                        g_stream_res.failed = 1;
                        snprintf(g_stream_res.err_msg, sizeof(g_stream_res.err_msg),
                                 "تعذر بدء خيط إعادة الاتصال بالبث");
                        pthread_mutex_unlock(&g_data_lock);
                    }
                    bench_log("Retry requested -> refreshing stream URLs");
                } else {
                    pthread_mutex_lock(&g_data_lock);
                    g_stream_fetching = 0;
                    g_stream_res.failed = 1;
                    snprintf(g_stream_res.err_msg, sizeof(g_stream_res.err_msg),
                             "تعذر إعادة الاتصال بالبث (ذاكرة غير كافية)");
                    pthread_mutex_unlock(&g_data_lock);
                }
            }

            if (want_ui_retry && !mode_player) {
                if (active_screen == HUI_SCREEN_HOME) {
                    trigger_home_load();
                } else if (active_screen == HUI_SCREEN_COLLECTION_GRID && col_id[0]) {
                    trigger_browse_page_ex(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                } else if (active_screen == HUI_SCREEN_SEARCH && search_query[0]) {
                    trigger_search_page(search_query, search_filter, 1);
                } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    CatalogItem s_copy;
                    pthread_mutex_lock(&g_data_lock);
                    s_copy = g_series_detail.series;
                    pthread_mutex_unlock(&g_data_lock);
                    trigger_series_detail(&s_copy);
                }
            }

            if (((want_open_rec_detail && act_target.id[0]) ||
                 (want_open_col && req_col_id[0]) ||
                 (want_activate && act_target.id[0] && active_screen != HUI_SCREEN_SERIES_DETAIL)) &&
                !mode_player) {
                NavStackEntry cur;
                memset(&cur, 0, sizeof(cur));
                cur.screen = (int)active_screen;
                pthread_mutex_lock(&g_data_lock);
                cur.detail_item = g_series_detail.series;
                cur.sd_active_season_idx = g_series_detail.active_season_idx;
                pthread_mutex_unlock(&g_data_lock);
                cur.sd_zone = sd_zone;
                cur.sd_ep_sel = sd_ep_sel;
                cur.sd_staff_sel = sd_staff_sel;
                cur.sd_rec_sel = sd_rec_sel;
                cur.sd_season_scroll_x = sd_season_scroll_x;
                cur.sd_staff_scroll_x = sd_staff_scroll_x;
                cur.sd_rec_scroll_x = sd_rec_scroll_x;
                cur.sd_scroll_y = sd_scroll_y;
                cur.col_mode = (int)col_mode;
                snprintf(cur.col_id, sizeof(cur.col_id), "%s", col_id);
                snprintf(cur.col_title, sizeof(cur.col_title), "%s", col_title);
                cur.col_sel = col_sel;
                cur.col_scroll_y = col_scroll_y;
                cur.home_focus_row = home_stage_row;
                cur.home_scroll_y = home_sy.v;
                cur.search_zone = search_zone;
                cur.search_sel = search_sel_idx;
                nav_stack_push(&nav_stack, &cur);
            }

            if (want_open_rec_detail && !mode_player && act_target.id[0]) {
                active_screen = HUI_SCREEN_SERIES_DETAIL;
                sidebar_focused = 0;
                sd_zone = 1; sd_ep_sel = 0; sd_staff_sel = 0; sd_rec_sel = 0;
                sd_season_scroll_x = 0.0f; sd_staff_scroll_x = 0.0f;
                sd_rec_scroll_x = 0.0f; sd_scroll_y = 0.0f;
                trigger_series_detail(&act_target);
                bench_log("Recommendation selected -> opening Universal Detail Page");
            }

            if (want_open_col && !mode_player && req_col_id[0]) {
                if (search_ime_active) {
                    SDL_StopTextInput();
                    search_ime_active = 0;
                    search_editing[0] = '\0';
                }
                col_mode = req_col_mode;
                snprintf(col_id, sizeof(col_id), "%s", req_col_id);
                snprintf(col_title, sizeof(col_title), "%s", req_col_title);
                col_sel = 0;
                col_scroll_y = 0.0f;
                active_screen = HUI_SCREEN_COLLECTION_GRID;
                sidebar_focused = 0;

                int used_inline = 0;
                if (col_mode == COLLECTION_MODE_FRANCHISE) {
                    pthread_mutex_lock(&g_data_lock);
                    int fidx = req_franchise_idx;
                    if (fidx < 0 || fidx >= g_collection_count) {
                        for (int k = 0; k < g_collection_count; k++) {
                            if (strcmp(g_collections[k].id, col_id) == 0) { fidx = k; break; }
                        }
                    }
                    if (fidx >= 0 && fidx < g_collection_count &&
                        g_collections[fidx].inline_items.count > 0) {
                        g_col_videos.seq++;
                        catalog_list_reset(&g_col_videos);
                        const CatalogList *src = &g_collections[fidx].inline_items;
                        for (int i = 0; i < src->count; i++) {
                            catalog_list_push_dedup(&g_col_videos, &src->items[i]);
                        }
                        g_col_videos.has_more = 0;
                        g_col_videos.loading = 0;
                        used_inline = 1;
                    }
                    pthread_mutex_unlock(&g_data_lock);
                }
                if (!used_inline) {
                    trigger_browse_page_ex(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                }
                bench_log("Collection/Group/Staff grid opened");
            }

            if (want_nav_back && !mode_player) {
                NavStackEntry prev;
                if (nav_stack_pop(&nav_stack, &prev)) {
                    active_screen = (HuiScreen)prev.screen;
                    sidebar_focused = 0;
                    if (active_screen == HUI_SCREEN_SERIES_DETAIL && prev.detail_item.id[0]) {
                        sd_zone = 1;
                        sd_ep_sel = prev.sd_ep_sel;
                        sd_staff_sel = prev.sd_staff_sel;
                        sd_rec_sel = prev.sd_rec_sel;
                        sd_season_scroll_x = prev.sd_season_scroll_x;
                        sd_staff_scroll_x = prev.sd_staff_scroll_x;
                        sd_rec_scroll_x = prev.sd_rec_scroll_x;
                        sd_scroll_y = 0.0f;
                        trigger_series_detail(&prev.detail_item);
                        pthread_mutex_lock(&g_data_lock);
                        g_series_detail.active_season_idx = prev.sd_active_season_idx;
                        pthread_mutex_unlock(&g_data_lock);
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID && prev.col_id[0]) {
                        col_mode = (CollectionMode)prev.col_mode;
                        snprintf(col_id, sizeof(col_id), "%s", prev.col_id);
                        snprintf(col_title, sizeof(col_title), "%s", prev.col_title);
                        col_sel = prev.col_sel;
                        col_scroll_y = prev.col_scroll_y;
                        int reused = 0;
                        if (col_mode == COLLECTION_MODE_FRANCHISE) {
                            pthread_mutex_lock(&g_data_lock);
                            for (int k = 0; k < g_collection_count; k++) {
                                if (strcmp(g_collections[k].id, col_id) == 0 &&
                                    g_collections[k].inline_items.count > 0) {
                                    g_col_videos.seq++;
                                    catalog_list_reset(&g_col_videos);
                                    const CatalogList *src = &g_collections[k].inline_items;
                                    for (int i = 0; i < src->count; i++) {
                                        catalog_list_push_dedup(&g_col_videos, &src->items[i]);
                                    }
                                    g_col_videos.has_more = 0;
                                    g_col_videos.loading = 0;
                                    reused = 1;
                                    break;
                                }
                            }
                            pthread_mutex_unlock(&g_data_lock);
                        }
                        if (!reused) {
                            trigger_browse_page_ex(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                        }
                    } else {
                        home_stage_row = prev.home_focus_row;
                        home_ptr_hold = 0;
                        ui_tween_set(&home_sy, prev.home_scroll_y);
                        search_zone = prev.search_zone;
                        search_sel_idx = prev.search_sel;
                    }
                } else {
                    active_screen = HUI_SCREEN_HOME;
                    sidebar_sel = 0;
                    sidebar_focused = 0;
                }
            }

            if (mode_player && want_switch_ep && switch_ep_target.id[0]) {
                pending_play_item = switch_ep_target;
                pending_start_play = 1;
            }

            if (want_activate && !mode_player && act_target.id[0]) {
                if (search_ime_active) {
                    SDL_StopTextInput();
                    search_ime_active = 0;
                    search_editing[0] = '\0';
                }

                /* ANY work clicked outside Detail -> open Universal Detail Page */
                if (active_screen != HUI_SCREEN_SERIES_DETAIL) {
                    active_screen = HUI_SCREEN_SERIES_DETAIL;
                    sidebar_focused = 0;
                    sd_zone = 1;
                    sd_ep_sel = 0; sd_staff_sel = 0; sd_rec_sel = 0;
                    sd_season_scroll_x = 0.0f; sd_staff_scroll_x = 0.0f;
                    sd_rec_scroll_x = 0.0f; sd_scroll_y = 0.0f;
                    trigger_series_detail(&act_target);
                    bench_log("Title selected -> opening Universal Detail Page");
                } else {
                    pending_play_item = act_target;
                    pending_start_play = 1;
                }
            }
        }

        /* Unified playback launcher (Detail Page, Prev/Next Ep, Auto-Play, Episodes Drawer) */
        if (pending_start_play && pending_play_item.id[0]) {
            pending_start_play = 0;
            player_timeline_dragging = 0;
            playing_accent_rgb = 0;
            if (mode_player && playing_id[0]) {
                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                video_stop();
            }

            PlayReq *pr_stream = (PlayReq *)calloc(1, sizeof(PlayReq));
            PlayReq *pr_sub = (PlayReq *)calloc(1, sizeof(PlayReq));

            pthread_mutex_lock(&g_data_lock);
            snprintf(playing_id, sizeof(playing_id), "%s", pending_play_item.id);
            if (pending_play_item.episode_num > 0) {
                int snum = pending_play_item.season_num > 0 ? pending_play_item.season_num : 1;
                snprintf(playing_title, sizeof(playing_title), "%.190s",
                         g_series_detail.series.title[0] ? g_series_detail.series.title : pending_play_item.title);
                snprintf(playing_ep_subtitle, sizeof(playing_ep_subtitle),
                         "الموسم %d - الحلقة %d", snum, pending_play_item.episode_num);
                snprintf(playing_poster, sizeof(playing_poster), "%s",
                         pending_play_item.poster_url[0] ? pending_play_item.poster_url : g_series_detail.series.poster_url);
                snprintf(playing_year, sizeof(playing_year), "%s",
                         pending_play_item.year[0] ? pending_play_item.year : g_series_detail.series.year);
                playing_kind = 1; /* direct episode nb, do not re-resolve videoSeason */
                playing_is_series_ep = 1;
                snprintf(playing_series_id, sizeof(playing_series_id), "%s", g_series_detail.series.id);
                playing_season_num = snum;
                playing_episode_num = pending_play_item.episode_num;
            } else {
                snprintf(playing_title, sizeof(playing_title), "%s", pending_play_item.title);
                playing_ep_subtitle[0] = '\0';
                snprintf(playing_poster, sizeof(playing_poster), "%s", pending_play_item.poster_url);
                snprintf(playing_year, sizeof(playing_year), "%s", pending_play_item.year);
                playing_kind = (pending_play_item.kind == 2) ? 2 : 1;
                playing_is_series_ep = 0;
                playing_series_id[0] = '\0';
                playing_season_num = 0;
                playing_episode_num = 0;
            }
            g_play_req_seq++;
            g_stream_req_seq++;
            g_sub_switch_seq++;
            if (pr_stream) {
                pr_stream->seq = g_stream_req_seq;
                pr_stream->sub_seq = g_sub_switch_seq;
                pr_stream->kind = playing_kind;
                snprintf(pr_stream->id, sizeof(pr_stream->id), "%s", playing_id);
            }
            if (pr_sub) {
                pr_sub->seq = g_play_req_seq;
                pr_sub->sub_seq = g_sub_switch_seq;
                pr_sub->kind = playing_kind;
                snprintf(pr_sub->id, sizeof(pr_sub->id), "%s", playing_id);
            }
            memset(&g_stream_res, 0, sizeof(g_stream_res));
            free(g_sub_res.sub_bytes);
            memset(&g_sub_res, 0, sizeof(g_sub_res));
            g_active_has_intro_skipping = 0;
            g_active_intro_skip_count = 0;
            memset(g_active_intro_skips, 0, sizeof(g_active_intro_skips));
            if (pr_stream) {
                g_stream_fetching = 1;
            } else {
                g_stream_fetching = 0;
                g_stream_res.failed = 1;
                snprintf(g_stream_res.err_msg, sizeof(g_stream_res.err_msg),
                         "تعذر بدء تحميل البث (ذاكرة غير كافية)");
            }
            g_sub_fetching = pr_sub ? 1 : 0;
            pthread_mutex_unlock(&g_data_lock);

            ProgressEntry saved;
            pending_resume_sec = progress_get(playing_id, &saved) ? saved.current_sec : 0.0;

            playing_quality[0] = '\0';
            playing_sub_lbl[0] = '\0';
            quality_count = 0;
            cur_quality_idx = 0;
            prev_quality_idx = -1;
            sub_track_count = 0;
            cur_sub_track_idx = -1;
            intro_dismissed_end = -1.0;
            next_ep_cancelled = 0;
            next_ep_auto_fired = 0;
            seek_accum_sec = 0;
            seek_accum_until_ms = 0;
            cur_play_rate = 1.0;
            auto_recover_attempts = 0;
            stable_playing_since_ms = 0;
            pending_stream_recovering = 0;
            pui_popup = PUI_POPUP_NONE;
            pui_popup_scroll_y = 0;
            pui_zone = PUI_ZONE_CENTER;
            pui_col = playing_is_series_ep ? 2 : 1;
            g_subs.offset_sec = 0.0;
            subs_clear(&g_subs);

            g_play_pressed_ms = now_mono_ms();
            g_stream_api_ms = 0;
            g_sub_api_ms = 0;
            g_total_ttff_ms = 0;
            last_prog_save_ms = now_ms;
            osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
            mode_player = 1;

            /* Launch Stream & Subtitle fetches IN PARALLEL */
            pthread_t t_stream, t_sub;
            if (pr_stream) {
                if (pthread_create(&t_stream, NULL, stream_loader_thread, pr_stream) == 0) {
                    pthread_detach(t_stream);
                } else {
                    free(pr_stream);
                    pthread_mutex_lock(&g_data_lock);
                    g_stream_fetching = 0;
                    g_stream_res.failed = 1;
                    snprintf(g_stream_res.err_msg, sizeof(g_stream_res.err_msg),
                             "تعذر بدء خيط تحميل البث");
                    pthread_mutex_unlock(&g_data_lock);
                }
            }
            if (pr_sub) {
                if (pthread_create(&t_sub, NULL, subtitle_loader_thread, pr_sub) == 0) {
                    pthread_detach(t_sub);
                } else {
                    free(pr_sub);
                    pthread_mutex_lock(&g_data_lock);
                    g_sub_fetching = 0;
                    pthread_mutex_unlock(&g_data_lock);
                }
            }
            bench_log("Play started -> parallel stream + subtitle fetch launched");
        }

        /* 2. Upload up to 2 ready decoded poster textures per frame */
        poster_cache_upload_step(ren);
        /* 2b. Start video IMMEDIATELY when stream URLs arrive */
        if (mode_player) {
            int stream_arrived = 0;
            char stream_copy[2048] = "";
            AppSettings play_cfg;
            settings_get(&play_cfg);

            pthread_mutex_lock(&g_data_lock);
            if (g_stream_res.ready) {
                quality_count = g_stream_res.quality_count;
                if (quality_count > MAX_QUALITIES) quality_count = MAX_QUALITIES;
                for (int qi = 0; qi < quality_count; qi++) {
                    active_qualities[qi] = g_stream_res.qualities[qi];
                }
                cur_quality_idx = 0;
                int matched_pref = 0;
                if (play_cfg.preferred_quality[0]) {
                    for (int qi = 0; qi < quality_count; qi++) {
                        if (strcasecmp(active_qualities[qi].label, play_cfg.preferred_quality) == 0) {
                            cur_quality_idx = qi;
                            matched_pref = 1;
                            break;
                        }
                    }
                }
                if (!matched_pref) {
                    for (int qi = 0; qi < quality_count; qi++) {
                        if (active_qualities[qi].height > 0 && active_qualities[qi].height <= 1080) {
                            cur_quality_idx = qi;
                            break;
                        }
                    }
                }
                prev_quality_idx = -1;
                snprintf(stream_copy, sizeof(stream_copy), "%s", active_qualities[cur_quality_idx].url);
                snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[cur_quality_idx].label);
                g_stream_api_ms = g_stream_res.api_ms;
                g_stream_res.ready = 0;
                stream_arrived = 1;
            }
            pthread_mutex_unlock(&g_data_lock);

            if (stream_arrived) {
                VideoState init_st = pending_stream_recovering ? VIDEO_STATE_RECOVERING : VIDEO_STATE_LOADING;
                pending_stream_recovering = 0;
                char bmsg[180];
                snprintf(bmsg, sizeof(bmsg),
                         "Stream API ready in %ld ms (%s, %d qualities, resume=%.0fs) -> starting hardware uMS",
                         g_stream_api_ms, playing_quality, quality_count, pending_resume_sec);
                bench_log(bmsg);
                video_play_url_ex(stream_copy, pending_resume_sec, init_st);
            }

            /* 2c. Attach Arabic subtitle (initial or user-switched) asynchronously on the same frame if ready */
            int sub_arrived = 0;
            int is_sw = 0;
            unsigned char *sb = NULL;
            size_t sl = 0;

            pthread_mutex_lock(&g_data_lock);
            if (g_sub_res.ready) {
                is_sw = g_sub_res.is_switch;
                int sw_idx = g_sub_res.switch_track_idx;
                if (!is_sw) {
                    sub_track_count = g_sub_res.track_count;
                    if (sub_track_count > MAX_SUB_TRACKS) sub_track_count = MAX_SUB_TRACKS;
                    for (int si = 0; si < sub_track_count; si++) {
                        active_sub_tracks[si] = g_sub_res.tracks[si];
                    }
                    cur_sub_track_idx = (sub_track_count > 0) ? 0 : -1;
                    g_active_has_intro_skipping = g_sub_res.has_intro_skipping;
                    g_active_intro_skip_count = g_sub_res.intro_skip_count;
                    for (int ii = 0; ii < g_active_intro_skip_count && ii < MAX_INTRO_SKIPS; ii++) {
                        g_active_intro_skips[ii] = g_sub_res.intro_skips[ii];
                    }
                } else if (sw_idx >= 0 && sw_idx < sub_track_count) {
                    cur_sub_track_idx = sw_idx;
                }
                if (cur_sub_track_idx >= 0 && cur_sub_track_idx < sub_track_count) {
                    snprintf(playing_sub_lbl, sizeof(playing_sub_lbl), "%s", active_sub_tracks[cur_sub_track_idx].label);
                }
                g_sub_api_ms = g_sub_res.fetch_ms;
                sb = g_sub_res.sub_bytes;
                sl = g_sub_res.sub_len;
                g_sub_res.sub_bytes = NULL;
                g_sub_res.sub_len = 0;
                g_sub_res.ready = 0;
                g_sub_res.is_switch = 0;
                sub_arrived = 1;
            }
            pthread_mutex_unlock(&g_data_lock);

            if (sub_arrived) {
                int cue_n = 0;
                if (sb && sl > 0) {
                    cue_n = subs_load_bytes(&g_subs, sb, sl);
                }
                free(sb);
                if (is_sw) {
                    snprintf(toast_msg, sizeof(toast_msg),
                             cue_n > 0 ? "تم تفعيل الترجمة: %s" : "تعذر تحميل ملف الترجمة",
                             playing_sub_lbl);
                    toast_until_ms = now_ms + 2500;
                }
                char bmsg[160];
                snprintf(bmsg, sizeof(bmsg), "Subtitle ready (%ld ms, %d cues, %d tracks total)",
                         g_sub_api_ms, cue_n, sub_track_count);
                bench_log(bmsg);
            }
        }

        /* 3. Periodic memory read + 5s playback progress autosave */
        if (now_ms - mem_t0 >= 500) {
            update_proc_memory();
            mem_t0 = now_ms;
        }
        if (mode_player && now_ms - last_prog_save_ms >= 5000) {
            save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
            last_prog_save_ms = now_ms;
        }

        /* 4. Render frame (sleep lightly while backgrounded to save TV CPU) */
        if (g_app_background && smoke_frames == 0) {
            SDL_Delay(100);
            continue;
        }

        video_poll_main_thread();

        if (mode_player) {
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
            SDL_RenderClear(ren);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

            VideoStatus vst;
            video_get_status(&vst);

            /* Automatic Quality Switch Rollback if new quality fails */
            if (vst.state == VIDEO_STATE_PLAYING && prev_quality_idx >= 0) {
                prev_quality_idx = -1;
                settings_set_preferred_quality(playing_quality);
            } else if (vst.state == VIDEO_STATE_ERROR && prev_quality_idx >= 0 &&
                       prev_quality_idx < quality_count) {
                int fallback = prev_quality_idx;
                prev_quality_idx = -1;
                cur_quality_idx = fallback;
                cur_play_rate = 1.0;
                stable_playing_since_ms = 0;
                snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[fallback].label);
                snprintf(toast_msg, sizeof(toast_msg),
                         "فشل تبديل الجودة — تم الرجوع تلقائياً إلى %s", playing_quality);
                toast_until_ms = now_ms + 3500;
                bench_log("Quality switch failed -> automatic rollback to previous quality");
                video_play_url_ex(active_qualities[fallback].url, switch_resume_sec, VIDEO_STATE_RECOVERING);
                video_get_status(&vst);
            }

            /* Track stable playback (~5s) to re-arm single automatic URL expiration recovery */
            if (vst.state == VIDEO_STATE_PLAYING && !vst.has_error) {
                if (stable_playing_since_ms == 0) {
                    stable_playing_since_ms = now_ms;
                } else if (now_ms - stable_playing_since_ms >= 5000) {
                    auto_recover_attempts = 0;
                }
            } else if (vst.state != VIDEO_STATE_PAUSED && vst.state != VIDEO_STATE_SEEKING) {
                stable_playing_since_ms = 0;
            }

            /* Bounded single auto-recovery on playback error (e.g. expired signed stream URL) */
            if (vst.state == VIDEO_STATE_ERROR && prev_quality_idx < 0 &&
                auto_recover_attempts < 1 && playing_id[0]) {
                int can_auto = 0;
                pthread_mutex_lock(&g_data_lock);
                can_auto = (!g_stream_fetching && !g_stream_res.failed);
                pthread_mutex_unlock(&g_data_lock);

                if (can_auto) {
                    double resume_at = vst.current_sec > 5.0 ? vst.current_sec : pending_resume_sec;
                    auto_recover_attempts++;
                    stable_playing_since_ms = 0;
                    cur_play_rate = 1.0;
                    video_stop();

                    PlayReq *pr_rec = (PlayReq *)calloc(1, sizeof(PlayReq));
                    if (pr_rec) {
                        pthread_mutex_lock(&g_data_lock);
                        g_stream_req_seq++;
                        pr_rec->seq = g_stream_req_seq;
                        pr_rec->sub_seq = g_sub_switch_seq;
                        pr_rec->kind = playing_kind;
                        snprintf(pr_rec->id, sizeof(pr_rec->id), "%s", playing_id);
                        memset(&g_stream_res, 0, sizeof(g_stream_res));
                        g_stream_fetching = 1;
                        pthread_mutex_unlock(&g_data_lock);

                        pending_resume_sec = resume_at;
                        pending_stream_recovering = 1;
                        snprintf(toast_msg, sizeof(toast_msg),
                                 "انتهت صلاحية رابط البث — جاري التجديد تلقائياً...");
                        toast_until_ms = now_ms + 3000;

                        pthread_t t_rec;
                        if (pthread_create(&t_rec, NULL, stream_loader_thread, pr_rec) == 0) {
                            pthread_detach(t_rec);
                            bench_log("Playback error -> single auto-recovery stream refresh launched");
                        } else {
                            free(pr_rec);
                            pending_stream_recovering = 0;
                            pthread_mutex_lock(&g_data_lock);
                            g_stream_fetching = 0;
                            g_stream_res.failed = 1;
                            snprintf(g_stream_res.err_msg, sizeof(g_stream_res.err_msg),
                                     "تعذر تجديد رابط البث تلقائياً");
                            pthread_mutex_unlock(&g_data_lock);
                        }
                    } else {
                        pthread_mutex_lock(&g_data_lock);
                        g_stream_fetching = 0;
                        g_stream_res.failed = 1;
                        snprintf(g_stream_res.err_msg, sizeof(g_stream_res.err_msg),
                                 "تعذر تجديد رابط البث تلقائياً (ذاكرة غير كافية)");
                        pthread_mutex_unlock(&g_data_lock);
                    }
                    video_get_status(&vst);
                }
            }

            if (vst.playing && g_total_ttff_ms == 0 && g_play_pressed_ms > 0) {
                g_total_ttff_ms = (long)(now_mono_ms() - g_play_pressed_ms);
                char bmsg[160];
                snprintf(bmsg, sizeof(bmsg),
                         "TOTAL END-TO-END TTFF (Click -> Playing): %ld ms (StreamAPI=%ldms, uMSLoad=%ldms)",
                         g_total_ttff_ms, g_stream_api_ms, vst.load_completed_ms);
                bench_log(bmsg);
            }

            if (vst.simulated) {
                SDL_Rect full = { 0, 0, 1920, 1080 };
                SDL_SetRenderDrawColor(ren, 12, 16, 26, 255);
                SDL_RenderFillRect(ren, &full);
            }

            if (vst.play_rate_err_seq != last_play_rate_err_seq) {
                last_play_rate_err_seq = vst.play_rate_err_seq;
                cur_play_rate = 1.0;
                snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل غير مدعومة لهذا الفيديو");
                toast_until_ms = now_ms + 2500;
            }

            int sf_ren = 0, sfail_ren = 0, subf_ren = 0;
            char serr_ren[160] = "";
            int ren_has_prev_ep = 0, ren_has_next_ep = 0;
            CatalogItem ren_next_ep;
            memset(&ren_next_ep, 0, sizeof(ren_next_ep));
            pthread_mutex_lock(&g_data_lock);
            sf_ren = g_stream_fetching;
            sfail_ren = g_stream_res.failed;
            snprintf(serr_ren, sizeof(serr_ren), "%s", g_stream_res.err_msg);
            subf_ren = g_sub_fetching;
            if (playing_is_series_ep && playing_series_id[0] &&
                strcmp(g_series_detail.series.id, playing_series_id) == 0) {
                ren_has_prev_ep = series_detail_find_adjacent_episode(
                    &g_series_detail, playing_season_num, playing_episode_num, -1, NULL);
                ren_has_next_ep = series_detail_find_adjacent_episode(
                    &g_series_detail, playing_season_num, playing_episode_num, +1, &ren_next_ep);
            }
            pthread_mutex_unlock(&g_data_lock);

            AppSettings ren_cfg;
            settings_get(&ren_cfg);

            if (vst.state == VIDEO_STATE_ERROR || vst.has_error || sfail_ren || pui_popup != PUI_POPUP_NONE) {
                player_timeline_dragging = 0;
            }
            int show_osd = (now_ms < osd_until_ms) || sf_ren || vst.paused ||
                           vst.has_error || sfail_ren || !vst.playing ||
                           (pui_popup != PUI_POPUP_NONE) || player_timeline_dragging;

            int ren_show_next_ep = playing_is_series_ep && ren_cfg.auto_play_next_episode &&
                                   ren_has_next_ep && !next_ep_cancelled && !vst.paused &&
                                   pui_popup == PUI_POPUP_NONE && !vst.has_error && !sfail_ren &&
                                   ((vst.playing && vst.duration_sec > 30.0 &&
                                     (vst.duration_sec - vst.current_sec) <= 20.0) ||
                                    vst.state == VIDEO_STATE_COMPLETED);

            double ren_skip_end = 0.0;
            int ren_show_skip_intro = !ren_show_next_ep && vst.playing && !vst.has_error && !sfail_ren &&
                                      pui_popup == PUI_POPUP_NONE &&
                                      find_active_intro_skip(vst.current_sec, intro_dismissed_end,
                                                             &ren_skip_end);

            if (pui_zone == PUI_ZONE_CENTER) {
                int ren_min_col = (playing_is_series_ep && !ren_has_prev_ep) ? 1 : 0;
                int ren_max_col = playing_is_series_ep ? (ren_has_next_ep ? 4 : 3) : 2;
                if (pui_col < ren_min_col) pui_col = ren_min_col;
                if (pui_col > ren_max_col) pui_col = ren_max_col;
            }
            int ren_next_cd = 0;
            char ren_next_lbl[96] = "";
            if (ren_show_next_ep) {
                if (vst.state == VIDEO_STATE_COMPLETED) {
                    ren_next_cd = 0;
                } else {
                    ren_next_cd = (int)ceil(vst.duration_sec - vst.current_sec);
                    if (ren_next_cd < 0) ren_next_cd = 0;
                    if (ren_next_cd > 20) ren_next_cd = 20;
                }
                int ns = ren_next_ep.season_num > 0 ? ren_next_ep.season_num : 1;
                snprintf(ren_next_lbl, sizeof(ren_next_lbl), "الموسم %d - الحلقة %d",
                         ns, ren_next_ep.episode_num);
                if ((ren_next_cd <= 0 || vst.state == VIDEO_STATE_COMPLETED) && !next_ep_auto_fired) {
                    next_ep_auto_fired = 1;
                    pending_play_item = ren_next_ep;
                    pending_start_play = 1;
                }
            }

            subs_render(&g_subs, ren, te, vst.current_sec, show_osd);

            PlayerUiModel ui;
            memset(&ui, 0, sizeof(ui));
            ui.title = playing_title;
            ui.episode_subtitle = playing_is_series_ep ? playing_ep_subtitle : NULL;
            ui.quality_label = playing_quality;
            ui.sub_label = playing_sub_lbl;
            ui.vst = vst;
            if (player_timeline_dragging && vst.duration_sec > 5.0) {
                ui.vst.current_sec = player_scrub_sec;
            }
            ui.stream_fetching = sf_ren;
            ui.stream_failed = sfail_ren;
            ui.stream_err = serr_ren;
            ui.sub_fetching = subf_ren;
            ui.sub_enabled = g_subs.enabled;
            ui.sub_size_level = g_subs.font_size_level;
            ui.sub_offset_sec = g_subs.offset_sec;
            ui.sub_cue_count = g_subs.count;

            ui.is_series_ep = playing_is_series_ep;
            ui.has_prev_ep = ren_has_prev_ep;
            ui.has_next_ep = ren_has_next_ep;
            ui.show_skip_intro = ren_show_skip_intro;
            ui.skip_intro_target_sec = ren_skip_end;
            ui.show_next_ep_card = ren_show_next_ep;
            ui.next_ep_countdown_sec = ren_next_cd;
            ui.next_ep_label = ren_next_lbl;
            ui.seek_step_sec = ren_cfg.seek_step_sec;
            ui.seek_accum_sec = seek_accum_sec;
            ui.show_seek_accum = (seek_accum_sec != 0 && now_ms < seek_accum_until_ms);
            ui.play_rate = cur_play_rate;
            ui.auto_play_next_episode = ren_cfg.auto_play_next_episode;
            ui.video_scale_mode = ren_cfg.video_scale_mode;

            ui.drawer_season_num = drawer_season_num;
            ui.drawer_season_idx = drawer_season_idx;
            ui.drawer_season_count = drawer_season_count;
            ui.ep_labels = drawer_ep_labels;
            ui.ep_nums = drawer_ep_nums;
            ui.ep_progress = drawer_ep_progress;
            ui.ep_count = drawer_ep_count;
            ui.cur_ep_idx = drawer_cur_ep_idx;

            ui.quality_count = quality_count;
            ui.cur_quality_idx = cur_quality_idx;
            for (int qi = 0; qi < quality_count && qi < PUI_MAX_QUALITIES; qi++) {
                ui.quality_labels[qi] = active_qualities[qi].label;
            }
            ui.sub_track_count = sub_track_count;
            ui.cur_sub_track_idx = cur_sub_track_idx;
            for (int si = 0; si < sub_track_count && si < PUI_MAX_SUB_TRACKS; si++) {
                ui.sub_track_labels[si] = active_sub_tracks[si].label;
            }
            ui.show_osd = show_osd;
            ui.show_dev_hud = g_show_hud;
            ui.total_ttff_ms = g_total_ttff_ms;
            ui.rss_mb = g_rss_mb;
            ui.fps = g_fps;
            ui.win_w = win_w;
            ui.win_h = win_h;
            ui.out_w = out_w;
            ui.out_h = out_h;
            ui.focus_zone = pui_zone;
            ui.focus_col = pui_col;
            ui.popup = pui_popup;
            ui.popup_sel = pui_popup_sel;
            ui.popup_scroll_y = pui_popup_scroll_y;
            ui.toast_msg = toast_msg;
            ui.show_toast = (toast_msg[0] != '\0' && now_ms < toast_until_ms);
            if (playing_accent_rgb == 0 && playing_poster[0]) {
                pthread_mutex_lock(&g_data_lock);
                poster_cache_get_or_queue_ex_locked(playing_poster, 3, now_ms,
                                                    NULL, NULL, &playing_accent_rgb, NULL);
                pthread_mutex_unlock(&g_data_lock);
            }
            ui.accent_rgb = playing_accent_rgb;
            ui.now_ms = now_ms;

            pui_render(ren, te, &ui);
        } else {
            /* Animate 3-capsule floating glass top bar */
            ui_tween_tick(&tb_pill_x, dt);
            ui_tween_to(&tb_set_k,
                        ((sidebar_focused && sidebar_sel == 2) || active_screen == HUI_SCREEN_SETTINGS) ? 1.0f : 0.0f,
                        0.22f, UI_EASE_OUT);
            ui_tween_tick(&tb_set_k, dt);
            ui_nudge_tick(&tb_nudge, dt);
            ui_nudge_tick(&home_nudge, dt);

            HuiModel hm;
            memset(&hm, 0, sizeof(hm));
            hm.active_screen = active_screen;
            hm.sidebar_focused = sidebar_focused;
            hm.sidebar_sel = sidebar_sel;
            hm.topbar_pill_x = tb_pill_x.v;
            ui_fx_stretch(&tb_pill_x, &hm.topbar_pill_sx, &hm.topbar_pill_sy);
            ui_nudge_offset(&tb_nudge, &hm.topbar_nudge_x, &hm.topbar_nudge_y);
            hm.topbar_squish = ui_nudge_squish(&tb_nudge);
            hm.topbar_settings_k = tb_set_k.v;

            char herr[256] = "", gerr[256] = "", serr[256] = "", sderr[256] = "";
            char sd_story_snap[1024] = "", sd_genres_snap[192] = "", sd_actors_snap[256] = "";
            char sd_age_snap[32] = "", sd_lang_snap[64] = "", sd_play_lbl_snap[64] = "";
            StaffMember sd_staff_snap[MAX_STAFF_MEMBERS];
            int sd_staff_cnt = 0;
            char group_titles[MAX_HOME_GROUPS][128];
            CatalogItem sd_series_snap;
            memset(&sd_series_snap, 0, sizeof(sd_series_snap));
            int sd_seasons_snap[MAX_SERIES_SEASONS];
            int sd_season_cnt = 0, sd_active_sidx = 0;
            int sd_ep_idx[512];
            int cw_saved_cnt = 0;
            int tex_cnt_snap = 0;
            double tex_mb_snap = 0.0;
            char active_unfold_story[512] = "";
            int active_unfold_has_summary = 0;
            HuiCardView *home_row_views_w[HUI_MAX_HOME_ROWS];
            memset(home_row_views_w, 0, sizeof(home_row_views_w));

            pthread_mutex_lock(&g_data_lock);
            /* Advance frame stamp under g_data_lock to avoid 64-bit torn reads on 32-bit ARMv7 */
            g_poster_frame_id++;
            cw_saved_cnt = g_cw.count;
            tex_cnt_snap = g_tex_count;
            tex_mb_snap = g_tex_mb;

            if (active_screen == HUI_SCREEN_HOME) {
                hm.home_loading = (g_home_state == 0);
                hm.home_failed = (g_home_state < 0);
                snprintf(herr, sizeof(herr), "%s", g_home_error);
                hm.home_error = herr;

                int rcount = 0;
                if (g_cw.count > 0 && rcount < HUI_MAX_HOME_ROWS) {
                    int vis_row = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int rprio = (rcount == home_stage_row || rcount == home_stage_row + 1) ? 2 : 1;
                    int col = home_col[rcount];
                    int foc_i = (rcount == home_stage_row) ? col : -1;
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis_row, rcount == home_stage_row, home_sx[rcount].v,
                                            col, g_cw.count, &vlo, &vhi);
                    int n = fill_viewbuf_locked(&vb_cw, &g_cw, vlo, vhi, 1, foc_i, rprio, now_ms);
                    hm.home_rows[rcount].title = "متابعة المشاهدة";
                    hm.home_rows[rcount].items = vb_cw.views;
                    home_row_views_w[rcount] = vb_cw.views;
                    hm.home_rows[rcount].count = n;
                    hm.home_rows[rcount].show_progress = 1;
                    rcount++;
                }
                if (g_hero.count > 0 && rcount < HUI_MAX_HOME_ROWS) {
                    int vis_row = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int rprio = (rcount == home_stage_row || rcount == home_stage_row + 1) ? 2 : 1;
                    int col = home_col[rcount];
                    int foc_i = (rcount == home_stage_row) ? col : -1;
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis_row, rcount == home_stage_row, home_sx[rcount].v,
                                            col, g_hero.count, &vlo, &vhi);
                    int n = fill_viewbuf_locked(&vb_hero, &g_hero, vlo, vhi, 0, foc_i, rprio, now_ms);
                    hm.home_rows[rcount].title = "أحدث الأعمال";
                    hm.home_rows[rcount].items = vb_hero.views;
                    home_row_views_w[rcount] = vb_hero.views;
                    hm.home_rows[rcount].count = n;
                    hm.home_rows[rcount].show_progress = 0;
                    rcount++;
                }
                for (int gi = 0; gi < g_home_group_count && rcount < HUI_MAX_HOME_ROWS; gi++) {
                    if (g_home_groups[gi].list.count == 0) continue;
                    snprintf(group_titles[gi], sizeof(group_titles[gi]), "%s", g_home_groups[gi].title);
                    int vis_row = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int rprio = (rcount == home_stage_row || rcount == home_stage_row + 1) ? 2 : 1;
                    int col = home_col[rcount];
                    int foc_i = (rcount == home_stage_row) ? col : -1;
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis_row, rcount == home_stage_row, home_sx[rcount].v,
                                            col, g_home_groups[gi].list.count, &vlo, &vhi);
                    int n = fill_viewbuf_locked(&vb_groups[gi], &g_home_groups[gi].list,
                                                vlo, vhi, 0, foc_i, rprio, now_ms);
                    hm.home_rows[rcount].title = group_titles[gi];
                    hm.home_rows[rcount].items = vb_groups[gi].views;
                    home_row_views_w[rcount] = vb_groups[gi].views;
                    hm.home_rows[rcount].count = n;
                    hm.home_rows[rcount].show_progress = 0;
                    hm.home_rows[rcount].has_more = (g_home_groups[gi].has_pagination && g_home_groups[gi].id[0]) ? 1 : 0;
                    rcount++;
                }
                if (g_collection_count > 0 && rcount < HUI_MAX_HOME_ROWS &&
                    viewbuf_ensure(&vb_franchises, g_collection_count)) {
                    int vis_row = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int rprio = (rcount == home_stage_row || rcount == home_stage_row + 1) ? 2 : 1;
                    int col = home_col[rcount];
                    int foc_i = (rcount == home_stage_row) ? col : -1;
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis_row, rcount == home_stage_row, home_sx[rcount].v,
                                            col, g_collection_count, &vlo, &vhi);
                    for (int ci = 0; ci < g_collection_count; ci++) {
                        memset(&vb_franchises.items[ci], 0, sizeof(CatalogItem));
                        snprintf(vb_franchises.items[ci].id, sizeof(vb_franchises.items[ci].id), "%.31s", g_collections[ci].id);
                        snprintf(vb_franchises.items[ci].title, sizeof(vb_franchises.items[ci].title), "%.127s", g_collections[ci].title);
                        snprintf(vb_franchises.items[ci].poster_url, sizeof(vb_franchises.items[ci].poster_url), "%.511s", g_collections[ci].poster_url);
                        vb_franchises.items[ci].kind = 3;
                        SDL_Texture *ftex = NULL, *ffrost = NULL;
                        uint32_t facc = 0;
                        Uint8 falpha = 255;
                        if (ci >= vlo && ci <= vhi) {
                            int prio = (ci == foc_i) ? 3 : rprio;
                            poster_cache_get_or_queue_ex_locked(vb_franchises.items[ci].poster_url, prio, now_ms,
                                                                &ftex, &ffrost, &facc, &falpha);
                        }
                        vb_franchises.views[ci] = (HuiCardView){
                            .id = vb_franchises.items[ci].id,
                            .title = vb_franchises.items[ci].title,
                            .year = "",
                            .stars = "",
                            .kind = 3,
                            .tex = ftex,
                            .frost_tex = ffrost,
                            .accent_rgb = facc,
                            .tex_alpha = falpha
                        };
                    }
                    hm.home_rows[rcount].title = "السلاسل والمجموعات";
                    hm.home_rows[rcount].items = vb_franchises.views;
                    home_row_views_w[rcount] = vb_franchises.views;
                    hm.home_rows[rcount].count = g_collection_count;
                    hm.home_rows[rcount].show_progress = 0;
                    hm.home_rows[rcount].has_more = 0;
                    rcount++;
                }
                hm.home_row_count = rcount;
                if (rcount > 0) {
                    int sr = home_stage_row;
                    if (sr < 0) sr = 0;
                    if (sr >= rcount) sr = rcount - 1;
                    int sc = home_col[sr];
                    if (sc < 0) sc = 0;
                    if (sc >= hm.home_rows[sr].count) sc = hm.home_rows[sr].count - 1;
                    if (sc >= 0 && home_row_views_w[sr] &&
                        home_row_views_w[sr][sc].kind != 3 &&
                        home_row_views_w[sr][sc].id && home_row_views_w[sr][sc].id[0]) {
                        const char *st_ptr = NULL;
                        int dur_v = 0;
                        if (summary_cache_lookup_locked(home_row_views_w[sr][sc].id, &st_ptr, &dur_v)) {
                            active_unfold_has_summary = 1;
                            if (st_ptr && st_ptr[0]) {
                                snprintf(active_unfold_story, sizeof(active_unfold_story), "%s", st_ptr);
                                home_row_views_w[sr][sc].story = active_unfold_story;
                            }
                            if (dur_v > 0) home_row_views_w[sr][sc].duration_min = dur_v;
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                CatalogList *src = &g_col_videos;
                float cur_sy = col_scroll_y;
                int vis_row = (int)(cur_sy / 482.0f);
                if (vis_row < 0) vis_row = 0;
                int vlo = (vis_row > 1 ? vis_row - 1 : 0) * 5;
                int vhi = (vis_row + 4) * 5 - 1;
                int n = fill_viewbuf_locked(&vb_grid, src, vlo, vhi, 0, col_sel, 2, now_ms);
                hm.grid_title = col_title;
                hm.grid_show_back = 1;
                hm.grid_items = vb_grid.views;
                hm.grid_count = n;
                hm.grid_loading = src->loading;
                hm.grid_has_more = src->has_more;
                hm.grid_failed = src->failed;
                snprintf(gerr, sizeof(gerr), "%s", src->err_msg);
                hm.grid_error = gerr;
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                int vis_row = (int)(search_scroll_y / 482.0f);
                if (vis_row < 0) vis_row = 0;
                int vlo = (vis_row > 1 ? vis_row - 1 : 0) * 5;
                int vhi = (vis_row + 4) * 5 - 1;
                int n = fill_viewbuf_locked(&vb_search, &g_search_list, vlo, vhi, 0, search_sel_idx, 2, now_ms);
                hm.search_results = vb_search.views;
                hm.search_count = n;
                hm.search_loading = g_search_list.loading;
                hm.search_has_more = g_search_list.has_more;
                hm.search_failed = g_search_list.failed;
                snprintf(serr, sizeof(serr), "%s", g_search_list.err_msg);
                hm.search_error = serr;
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                sd_series_snap = g_series_detail.series;
                SDL_Texture *stex = NULL, *sfrost = NULL;
                uint32_t sacc = 0;
                Uint8 salpha = 255;
                poster_cache_get_or_queue_ex_locked(sd_series_snap.poster_url, 3, now_ms,
                                                    &stex, &sfrost, &sacc, &salpha);
                hm.sd_series = (HuiCardView){
                    .id = sd_series_snap.id,
                    .title = sd_series_snap.title,
                    .year = sd_series_snap.year,
                    .stars = sd_series_snap.stars,
                    .kind = sd_series_snap.kind,
                    .tex = stex,
                    .frost_tex = sfrost,
                    .accent_rgb = sacc,
                    .tex_alpha = salpha
                };
                snprintf(sd_story_snap, sizeof(sd_story_snap), "%s", g_series_detail.story);
                snprintf(sd_genres_snap, sizeof(sd_genres_snap), "%s", g_series_detail.genres);
                snprintf(sd_actors_snap, sizeof(sd_actors_snap), "%s", g_series_detail.actors);
                snprintf(sd_age_snap, sizeof(sd_age_snap), "%s", g_series_detail.age_rating);
                snprintf(sd_lang_snap, sizeof(sd_lang_snap), "%s", g_series_detail.language);
                hm.sd_story = sd_story_snap;
                hm.sd_genres = sd_genres_snap;
                hm.sd_actors = sd_actors_snap;
                hm.sd_age_rating = sd_age_snap;
                hm.sd_language = sd_lang_snap;
                sd_staff_cnt = g_series_detail.staff_count;
                if (sd_staff_cnt > MAX_STAFF_MEMBERS) sd_staff_cnt = MAX_STAFF_MEMBERS;
                for (int si = 0; si < sd_staff_cnt; si++) sd_staff_snap[si] = g_series_detail.staff[si];
                hm.sd_staff = sd_staff_snap;
                hm.sd_staff_count = sd_staff_cnt;
                int rec_n = fill_viewbuf_locked(&vb_sd_recs, &g_series_detail.recommendations,
                                                sd_rec_sel - 2, sd_rec_sel + 8, 0, sd_rec_sel, 2, now_ms);
                hm.sd_recs = vb_sd_recs.views;
                hm.sd_rec_count = rec_n;
                hm.sd_rec_loading = g_series_detail.recommendations.loading;
                hm.sd_duration_min = g_series_detail.duration_min;
                hm.sd_info_loading = g_series_detail.info_loading;

                int res_pct = 0;
                pick_detail_play_target_locked(NULL, sd_play_lbl_snap, sizeof(sd_play_lbl_snap), &res_pct);
                hm.sd_play_label = sd_play_lbl_snap;
                hm.sd_resume_percent = res_pct;

                sd_season_cnt = g_series_detail.season_count;
                if (sd_season_cnt > MAX_SERIES_SEASONS) sd_season_cnt = MAX_SERIES_SEASONS;
                for (int si = 0; si < sd_season_cnt; si++) sd_seasons_snap[si] = g_series_detail.seasons[si];
                sd_active_sidx = g_series_detail.active_season_idx;

                int ep_n = series_detail_filter_episodes(&g_series_detail, sd_ep_idx, 512);
                if (ep_n > 0 && viewbuf_ensure(&vb_sd_eps, ep_n)) {
                    for (int ei = 0; ei < ep_n; ei++) {
                        CatalogItem it = g_series_detail.episodes.items[sd_ep_idx[ei]];
                        vb_sd_eps.items[ei] = it;
                        ProgressEntry pe;
                        int pct = progress_get(it.id, &pe) ? pe.percent : 0;
                        vb_sd_eps.views[ei] = (HuiCardView){
                            .id = vb_sd_eps.items[ei].id,
                            .title = vb_sd_eps.items[ei].title,
                            .year = vb_sd_eps.items[ei].year,
                            .stars = vb_sd_eps.items[ei].stars,
                            .kind = vb_sd_eps.items[ei].kind,
                            .season_num = vb_sd_eps.items[ei].season_num,
                            .episode_num = vb_sd_eps.items[ei].episode_num,
                            .progress_percent = pct
                        };
                    }
                    hm.sd_episodes = vb_sd_eps.views;
                    hm.sd_episode_count = ep_n;
                }
                hm.sd_seasons = sd_seasons_snap;
                hm.sd_season_count = sd_season_cnt;
                hm.sd_active_season_idx = sd_active_sidx;
                hm.sd_loading = g_series_detail.episodes.loading;
                hm.sd_failed = g_series_detail.episodes.failed;
                snprintf(sderr, sizeof(sderr), "%s", g_series_detail.episodes.err_msg);
                hm.sd_error = sderr;
            }
            pthread_mutex_unlock(&g_data_lock);

            /* Update Unfold tweens, smooth scrolls, ambient color target, and lazy synopsis debounce */
            uint32_t target_accent = 0;
            float k22 = 1.0f - powf(0.78f, dt * 60.0f);
            float k24 = 1.0f - powf(0.76f, dt * 60.0f);
            if (active_screen == HUI_SCREEN_HOME) {
                if (hm.home_row_count > 0) {
                    if (home_stage_row < 0) home_stage_row = 0;
                    if (home_stage_row >= hm.home_row_count) home_stage_row = hm.home_row_count - 1;
                } else {
                    home_stage_row = 0;
                }
                hm.home_stage_row = home_stage_row;
                hm.home_focus_row = home_ptr_hold ? home_ptr_row : home_stage_row;
                hm.home_ptr_hold = home_ptr_hold;
                hm.home_ptr_row = home_ptr_row;
                hm.home_ptr_col = home_ptr_col;

                float ty_home = hui_home_target_scroll_y(&hm);
                ui_tween_to(&home_sy, ty_home, UF_T_ROW, UI_EASE_EMPH);
                ui_tween_tick(&home_sy, dt);
                hm.home_scroll_y = home_sy.v;
                ui_nudge_offset(&home_nudge, &hm.home_nudge_x, &hm.home_nudge_y);

                for (int ri = 0; ri < hm.home_row_count && ri < HUI_MAX_HOME_ROWS; ri++) {
                    int rc = hm.home_rows[ri].count + (hm.home_rows[ri].has_more ? 1 : 0);
                    if (home_col[ri] < 0) home_col[ri] = 0;
                    if (rc > 0 && home_col[ri] >= rc) home_col[ri] = rc - 1;

                    int is_stage = (ri == home_stage_row);
                    ui_tween_to(&home_uk[ri], is_stage ? 1.0f : 0.0f, UF_T_ROW, UI_EASE_EMPH);
                    ui_tween_to(&home_fc[ri], (float)home_col[ri], UF_T_COL, UI_EASE_EMPH);
                    ui_tween_to(&home_sx[ri], hui_unfold_target_row_scroll_x(home_col[ri], rc, is_stage),
                                UF_T_COL, UI_EASE_EMPH);

                    ui_tween_tick(&home_uk[ri], dt);
                    ui_tween_tick(&home_fc[ri], dt);
                    ui_tween_tick(&home_sx[ri], dt);

                    hm.home_col[ri] = home_col[ri];
                    hm.home_row_uk[ri] = home_uk[ri].v;
                    hm.home_row_fc[ri] = home_fc[ri].v;
                    hm.home_row_scroll[ri] = home_sx[ri].v;
                }

                /* Track focused/hovered card's dominant color & schedule 250ms debounced synopsis fetch */
                int amb_r = (home_ptr_hold && home_ptr_row >= 0 && home_ptr_row < hm.home_row_count)
                    ? home_ptr_row : home_stage_row;
                int amb_c = (home_ptr_hold && home_ptr_row >= 0 && home_ptr_row < hm.home_row_count)
                    ? home_ptr_col : ((amb_r >= 0 && amb_r < HUI_MAX_HOME_ROWS) ? home_col[amb_r] : 0);
                if (amb_r >= 0 && amb_r < hm.home_row_count &&
                    amb_c >= 0 && amb_c < hm.home_rows[amb_r].count && hm.home_rows[amb_r].items) {
                    target_accent = hm.home_rows[amb_r].items[amb_c].accent_rgb;
                }
                if (!active_unfold_has_summary &&
                    home_stage_row >= 0 && home_stage_row < hm.home_row_count) {
                    int sc = home_col[home_stage_row];
                    if (sc >= 0 && sc < hm.home_rows[home_stage_row].count &&
                        hm.home_rows[home_stage_row].items) {
                        const HuiCardView *fcv = &hm.home_rows[home_stage_row].items[sc];
                        if (fcv->kind != 3 && fcv->id && fcv->id[0]) {
                            if (strcmp(pending_summary_id, fcv->id) != 0) {
                                snprintf(pending_summary_id, sizeof(pending_summary_id), "%s", fcv->id);
                                pending_summary_at_ms = now_ms + 250;
                            }
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                if (col_sel >= hm.grid_count && hm.grid_count > 0) col_sel = hm.grid_count - 1;
                float ty = hui_browse_target_scroll_y(col_sel, 202);
                col_scroll_y += (ty - col_scroll_y) * k22;
                if (fabsf(ty - col_scroll_y) < 0.5f) col_scroll_y = ty;
                hm.grid_sel_idx = col_sel;
                hm.grid_scroll_y = col_scroll_y;
                if (col_sel >= 0 && col_sel < hm.grid_count && hm.grid_items) {
                    target_accent = hm.grid_items[col_sel].accent_rgb;
                }
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                if (search_sel_idx >= hm.search_count && hm.search_count > 0) search_sel_idx = hm.search_count - 1;
                float ty_srch = (search_zone == 2) ? hui_search_target_scroll_y(search_sel_idx) : 0.0f;
                search_scroll_y += (ty_srch - search_scroll_y) * k22;
                if (fabsf(ty_srch - search_scroll_y) < 0.5f) search_scroll_y = ty_srch;
                hm.search_query = search_query;
                hm.search_editing = search_editing;
                hm.search_ime_active = search_ime_active;
                hm.search_filter = search_filter;
                hm.search_zone = search_zone;
                hm.search_sub_col = search_sub_col;
                hm.search_sel_idx = search_sel_idx;
                hm.search_scroll_y = search_scroll_y;
                if (search_zone == 2 && search_sel_idx >= 0 && search_sel_idx < hm.search_count && hm.search_results) {
                    target_accent = hm.search_results[search_sel_idx].accent_rgb;
                }
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                if (sd_ep_sel >= hm.sd_episode_count && hm.sd_episode_count > 0) sd_ep_sel = hm.sd_episode_count - 1;
                if (sd_staff_sel >= hm.sd_staff_count && hm.sd_staff_count > 0) sd_staff_sel = hm.sd_staff_count - 1;
                if (sd_rec_sel >= hm.sd_rec_count && hm.sd_rec_count > 0) sd_rec_sel = hm.sd_rec_count - 1;
                float tx_s = hui_sd_target_season_scroll_x(sd_active_sidx, sd_season_cnt);
                sd_season_scroll_x += (tx_s - sd_season_scroll_x) * k24;
                if (fabsf(tx_s - sd_season_scroll_x) < 0.5f) sd_season_scroll_x = tx_s;
                float tx_st = hui_sd_target_staff_scroll_x(sd_staff_sel, hm.sd_staff_count);
                sd_staff_scroll_x += (tx_st - sd_staff_scroll_x) * k24;
                if (fabsf(tx_st - sd_staff_scroll_x) < 0.5f) sd_staff_scroll_x = tx_st;
                float tx_rc = hui_sd_target_rec_scroll_x(sd_rec_sel, hm.sd_rec_count);
                sd_rec_scroll_x += (tx_rc - sd_rec_scroll_x) * k24;
                if (fabsf(tx_rc - sd_rec_scroll_x) < 0.5f) sd_rec_scroll_x = tx_rc;
                float ty_sd = hui_sd_target_scroll_y_ex(sd_zone, sd_ep_sel, hm.sd_episode_count);
                sd_scroll_y += (ty_sd - sd_scroll_y) * k22;
                if (fabsf(ty_sd - sd_scroll_y) < 0.5f) sd_scroll_y = ty_sd;
                hm.sd_zone = sd_zone;
                hm.sd_ep_sel = sd_ep_sel;
                hm.sd_staff_sel = sd_staff_sel;
                hm.sd_rec_sel = sd_rec_sel;
                hm.sd_season_scroll_x = sd_season_scroll_x;
                hm.sd_staff_scroll_x = sd_staff_scroll_x;
                hm.sd_rec_scroll_x = sd_rec_scroll_x;
                hm.sd_scroll_y = sd_scroll_y;
                target_accent = hm.sd_series.accent_rgb;
            }

            if (target_accent != 0) ui_ambient_set_target(&ui_ambient, target_accent);
            ui_ambient_tick(&ui_ambient, dt);
            hm.ambient = ui_ambient;

            hm.settings_sel = settings_sel;
            hm.sub_size_level = g_subs.font_size_level;
            hm.sub_enabled = g_subs.enabled;
            hm.show_dev_hud = g_show_hud;
            hm.cw_saved_count = cw_saved_cnt;

            hm.win_w = win_w;
            hm.win_h = win_h;
            hm.out_w = out_w;
            hm.out_h = out_h;
            hm.rss_mb = g_rss_mb;
            hm.tex_mb = tex_mb_snap;
            hm.tex_count = tex_cnt_snap;
            hm.fps = g_fps;
            hm.toast_msg = toast_msg;
            hm.show_toast = (toast_msg[0] != '\0' && now_ms < toast_until_ms);
            hm.now_ms = now_ms;

            hui_render(ren, te, &hm);
        }

        SDL_RenderPresent(ren);

        if (g_first_frame_ms == 0) {
            g_first_frame_ms = (long)(now_mono_ms() - g_t0_launch_ms);
            char bmsg[96];
            snprintf(bmsg, sizeof(bmsg), "Cold launch -> First UI frame: %ld ms", g_first_frame_ms);
            bench_log(bmsg);
        }
        if (g_input_pending) {
            double lat_ms = (double)(now_mono_us() - g_last_input_us) / 1000.0;
            g_input_last_ms = lat_ms;
            g_input_sum_ms += lat_ms;
            if (lat_ms > g_input_max_ms) g_input_max_ms = lat_ms;
            g_input_samples++;
            g_input_pending = 0;
        }

        fps_frames++;
        total_frames++;
        int64_t fnow = now_mono_ms();
        if (fnow - fps_t0 >= 500) {
            g_fps = (double)fps_frames * 1000.0 / (double)(fnow - fps_t0);
            fps_frames = 0;
            fps_t0 = fnow;
        }

        if (smoke_frames > 0 && total_frames >= smoke_frames) {
            running = 0;
        }
    }

    /* 1. Save active playback progress & stop hardware video BEFORE any thread joins */
    if (search_ime_active) SDL_StopTextInput();
    if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
    video_shutdown();
    subs_clear(&g_subs);

    /* 2. Abort in-flight libcurl transfers (<50ms) and invalidate ALL detached thread seqs */
    http_begin_shutdown();
    pthread_mutex_lock(&g_data_lock);
    g_poster_workers_running = 0;
    g_home_seq++;
    g_search_list.seq++;
    g_series_detail.seq++;
    g_col_videos.seq++;
    g_play_req_seq++;
    g_stream_req_seq++;
    g_sub_switch_seq++;
    pthread_cond_broadcast(&g_poster_cond);
    pthread_mutex_unlock(&g_data_lock);

    /* 3. Join poster worker pool (exits immediately thanks to http_begin_shutdown) */
    for (int pw = 0; pw < POSTER_WORKERS; pw++) {
        if (poster_tid_ok[pw]) pthread_join(poster_tids[pw], NULL);
    }

    viewbuf_free(&vb_hero);
    viewbuf_free(&vb_cw);
    viewbuf_free(&vb_grid);
    viewbuf_free(&vb_search);
    viewbuf_free(&vb_sd_eps);
    viewbuf_free(&vb_franchises);
    viewbuf_free(&vb_sd_recs);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) viewbuf_free(&vb_groups[gi]);

    pthread_mutex_lock(&g_data_lock);
    catalog_list_free(&g_hero);
    catalog_list_free(&g_cw);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) catalog_list_free(&g_home_groups[gi].list);
    catalog_list_free(&g_search_list);
    catalog_list_free(&g_series_detail.episodes);
    catalog_list_free(&g_series_detail.recommendations);
    catalog_list_free(&g_col_videos);
    for (int ci = 0; ci < g_collection_count; ci++) catalog_collection_free(&g_collections[ci]);
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].tex) SDL_DestroyTexture(g_posters[i].tex);
        if (g_posters[i].frost_tex) SDL_DestroyTexture(g_posters[i].frost_tex);
        free(g_posters[i].rgba_ready);
        free(g_posters[i].frost_ready);
    }
    free(g_sub_res.sub_bytes);
    g_sub_res.sub_bytes = NULL;
    pthread_mutex_unlock(&g_data_lock);

    text_engine_destroy(te);
    http_global_cleanup();
    hui_gfx_shutdown();
    pui_gfx_shutdown();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();

    if (g_bench_log) fclose(g_bench_log);
    return 0;
}
