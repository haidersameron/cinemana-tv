#include "poster_cache.h"
#include "http.h"
#include "ui_fx.h"
#include "util.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "../third_party/stb_image.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define POSTER_HASH_CAP  1024 /* Power of 2, 2x POSTER_CACHE_MAX */
#define POSTER_HASH_MASK (POSTER_HASH_CAP - 1)
#define HASH_EMPTY       (-1)
#define HASH_TOMBSTONE   (-2)

#define DISK_CACHE_PRUNE_HIGH 500
#define DISK_CACHE_PRUNE_LOW  400
#define PLAYER_MODE_TEX_CAP   144
#define BACKGROUND_TEX_CAP    96
#define RSS_GUARD_HIGH_MB     300.0
#define RSS_GUARD_TARGET_MB   240.0

typedef struct {
    char url[512];
    uint64_t url_hash;
    unsigned char *rgba_ready;
    unsigned char *frost_ready;
    int tex_w;
    int tex_h;
    int state;    /* 0=empty, 1=queued, 2=fetching, 3=pixels_ready, 4=uploaded, -1=failed */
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

static pthread_mutex_t g_pc_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_pc_cond = PTHREAD_COND_INITIALIZER;

static PosterSlot g_posters[POSTER_CACHE_MAX];
static int16_t    g_hash[POSTER_HASH_CAP];
static int        g_hash_tombstones = 0;

static uint64_t g_poster_clock = 0;
static uint64_t g_poster_req_seq = 0;
static uint64_t g_poster_frame_id = 0;
static int      g_workers_running = 0;
static int      g_in_player_mode = 0;
static char     g_cache_dir[512] = "";

static int64_t  g_launch_t0_ms = 0;
static long     g_first_poster_ms = 0;
static int      g_tex_count = 0;
static int      g_frost_count = 0;
static int      g_pending_count = 0;   /* state 1, 2, 3 */
static int      g_ready_uploads = 0;   /* state 3 */

static pthread_t g_worker_tids[POSTER_WORKERS];
static int       g_worker_ok[POSTER_WORKERS];

/* Dynamic CPU Decode Semaphore: max(2, cores - 1) so UI thread always has a free core */
static pthread_mutex_t g_dec_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_dec_cond = PTHREAD_COND_INITIALIZER;
static int g_dec_active = 0;
static int g_dec_slots = 2;

static double compute_tex_mb_locked(void) {
    double bytes = (double)g_tex_count * (double)(POSTER_W * POSTER_H * 4) +
                   (double)g_frost_count * (double)(UI_FROST_W * UI_FROST_H * 4);
    return bytes / (1024.0 * 1024.0);
}

/* ============================================================================
 * Fixed-Point 16.16 Cover-Fit Bilinear Downscale (4-6x faster on ARMv7 softfp)
 * ============================================================================ */
unsigned char *poster_downscale_rgba_fp(const unsigned char *src, int sw, int sh, int dw, int dh) {
    if (!src || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || dw > 4096 || dh > 4096) return NULL;
    unsigned char *dst = (unsigned char *)malloc((size_t)dw * (size_t)dh * 4u);
    if (!dst) return NULL;

    /* Cover-fit center crop computed once in float outside the pixel loops */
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
    int32_t sx_step = (int32_t)(sx_ratio * 65536.0f + 0.5f);
    int32_t sy_step = (int32_t)(sy_ratio * 65536.0f + 0.5f);
    int32_t fx_start = (int32_t)((crop_x + 0.5f * sx_ratio - 0.5f) * 65536.0f);
    int32_t fy = (int32_t)((crop_y + 0.5f * sy_ratio - 0.5f) * 65536.0f);

    /* Precompute horizontal lookup table once (eliminates per-pixel shifts & clamps) */
    int stack_x0[512], stack_x1[512];
    uint16_t stack_wx[512];
    int *x0_lut = stack_x0;
    int *x1_lut = stack_x1;
    uint16_t *wx_lut = stack_wx;
    if (dw > 512) {
        x0_lut = (int *)malloc((size_t)dw * sizeof(int));
        x1_lut = (int *)malloc((size_t)dw * sizeof(int));
        wx_lut = (uint16_t *)malloc((size_t)dw * sizeof(uint16_t));
        if (!x0_lut || !x1_lut || !wx_lut) {
            free(x0_lut); free(x1_lut); free(wx_lut); free(dst);
            return NULL;
        }
    }

    int32_t fx = fx_start;
    for (int x = 0; x < dw; x++) {
        if (fx <= 0) {
            x0_lut[x] = 0;
            x1_lut[x] = 0;
            wx_lut[x] = 0;
        } else {
            int ix = fx >> 16;
            if (ix >= sw - 1) {
                x0_lut[x] = (sw - 1) * 4;
                x1_lut[x] = (sw - 1) * 4;
                wx_lut[x] = 0;
            } else {
                x0_lut[x] = ix * 4;
                x1_lut[x] = (ix + 1) * 4;
                wx_lut[x] = (uint16_t)((fx >> 8) & 0xFF);
            }
        }
        fx += sx_step;
    }

    size_t src_stride = (size_t)sw * 4u;
    for (int y = 0; y < dh; y++) {
        int y0, y1;
        uint32_t wy;
        if (fy <= 0) {
            y0 = 0; y1 = 0; wy = 0;
        } else {
            int iy = fy >> 16;
            if (iy >= sh - 1) {
                y0 = sh - 1; y1 = sh - 1; wy = 0;
            } else {
                y0 = iy; y1 = iy + 1; wy = (uint32_t)((fy >> 8) & 0xFF);
            }
        }
        fy += sy_step;

        uint32_t iwy = 256u - wy;
        const unsigned char *row0 = src + (size_t)y0 * src_stride;
        const unsigned char *row1 = src + (size_t)y1 * src_stride;
        unsigned char *out = dst + (size_t)y * (size_t)dw * 4u;

        for (int x = 0; x < dw; x++) {
            const unsigned char *p00 = row0 + x0_lut[x];
            const unsigned char *p10 = row0 + x1_lut[x];
            const unsigned char *p01 = row1 + x0_lut[x];
            const unsigned char *p11 = row1 + x1_lut[x];
            uint32_t wx = wx_lut[x];
            uint32_t iwx = 256u - wx;

            uint32_t r = ((p00[0] * iwx + p10[0] * wx) * iwy + (p01[0] * iwx + p11[0] * wx) * wy + 32768u) >> 16;
            uint32_t g = ((p00[1] * iwx + p10[1] * wx) * iwy + (p01[1] * iwx + p11[1] * wx) * wy + 32768u) >> 16;
            uint32_t b = ((p00[2] * iwx + p10[2] * wx) * iwy + (p01[2] * iwx + p11[2] * wx) * wy + 32768u) >> 16;
            uint32_t a = ((p00[3] * iwx + p10[3] * wx) * iwy + (p01[3] * iwx + p11[3] * wx) * wy + 32768u) >> 16;

            out[0] = (unsigned char)r;
            out[1] = (unsigned char)g;
            out[2] = (unsigned char)b;
            out[3] = (unsigned char)a;
            out += 4;
        }
    }

    if (dw > 512) {
        free(x0_lut);
        free(x1_lut);
        free(wx_lut);
    }
    return dst;
}

/* ============================================================================
 * Anti-Aliased Rounded Corner Alpha Mask (eliminates 5x SDL_RenderSetClipRect)
 * Only touches the 4 small radius x radius corner squares (~1024 pixels total).
 * ============================================================================ */
void poster_bake_rounded_alpha(unsigned char *rgba, int w, int h, int radius) {
    if (!rgba || w <= 2 || h <= 2 || radius <= 0) return;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;

    float rf = (float)radius;
    float outer = rf + 0.5f;
    float outer2 = outer * outer;
    float inner = rf - 0.5f;
    float inner2 = (inner > 0.0f) ? (inner * inner) : 0.0f;

    for (int cy = 0; cy < radius; cy++) {
        float dy = rf - ((float)cy + 0.5f);
        float dy2 = dy * dy;
        for (int cx = 0; cx < radius; cx++) {
            float dx = rf - ((float)cx + 0.5f);
            float d2 = dx * dx + dy2;
            if (d2 <= inner2) continue; /* strictly inside corner arc */

            uint32_t scale = 0;
            if (d2 < outer2) {
                float cov = outer - sqrtf(d2);
                if (cov < 0.0f) cov = 0.0f;
                if (cov > 1.0f) cov = 1.0f;
                scale = (uint32_t)(cov * 256.0f + 0.5f);
            }

            /* Apply symmetrically to all 4 corners */
            int xs[2] = { cx, w - 1 - cx };
            int ys[2] = { cy, h - 1 - cy };
            for (int iy = 0; iy < 2; iy++) {
                size_t row_off = (size_t)ys[iy] * (size_t)w * 4u;
                for (int ix = 0; ix < 2; ix++) {
                    unsigned char *px = rgba + row_off + (size_t)xs[ix] * 4u;
                    px[3] = (unsigned char)(((uint32_t)px[3] * scale) >> 8);
                }
            }
        }
    }
}

/* ============================================================================
 * Pre-cooked Binary Disk Cache (.cimg): Header(16B) + Thumb RGBA + Frost RGBA
 * ============================================================================ */
int poster_cimg_write_file(const char *path, const unsigned char *thumb_rgba, int w, int h,
                           const unsigned char *frost_rgba, uint32_t accent_rgb) {
    if (!path || !path[0] || !thumb_rgba || w <= 0 || h <= 0 || w > 1024 || h > 1024) return 0;

    CimgHeader hdr;
    hdr.magic = CIMG_MAGIC;
    hdr.version = CIMG_VERSION;
    hdr.flags = frost_rgba ? 1u : 0u;
    hdr.accent_rgb = accent_rgb;
    hdr.width = (uint16_t)w;
    hdr.height = (uint16_t)h;

    char tmp[704];
    snprintf(tmp, sizeof(tmp), "%s.tmp.%lu", path, (unsigned long)pthread_self());
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;

    size_t thumb_sz = (size_t)w * (size_t)h * 4u;
    size_t frost_sz = (size_t)UI_FROST_W * (size_t)UI_FROST_H * 4u;

    int ok = (fwrite(&hdr, 1, sizeof(hdr), f) == sizeof(hdr));
    if (ok) ok = (fwrite(thumb_rgba, 1, thumb_sz, f) == thumb_sz);
    if (ok && frost_rgba) ok = (fwrite(frost_rgba, 1, frost_sz, f) == frost_sz);
    if (ok) ok = (fflush(f) == 0);
    fclose(f);

    if (ok) {
        if (rename(tmp, path) != 0) {
            unlink(tmp);
            return 0;
        }
        return 1;
    }
    unlink(tmp);
    return 0;
}

int poster_cimg_read_file(const char *path, unsigned char **out_thumb, int *out_w, int *out_h,
                          unsigned char **out_frost, uint32_t *out_accent) {
    if (out_thumb) *out_thumb = NULL;
    if (out_frost) *out_frost = NULL;
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (out_accent) *out_accent = 0;
    if (!path || !path[0] || !out_thumb) return 0;

    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    if (st.st_size < (off_t)sizeof(CimgHeader)) return 0;
    time_t now_t = time(NULL);
    if (now_t > st.st_mtime && (now_t - st.st_mtime) > (21 * 86400)) return 0;

    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    CimgHeader hdr;
    if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr) ||
        hdr.magic != CIMG_MAGIC || hdr.version != CIMG_VERSION ||
        hdr.width != POSTER_W || hdr.height != POSTER_H) {
        fclose(f);
        return 0;
    }

    size_t thumb_sz = (size_t)hdr.width * (size_t)hdr.height * 4u;
    size_t frost_sz = (hdr.flags & 1u) ? ((size_t)UI_FROST_W * (size_t)UI_FROST_H * 4u) : 0u;
    if ((size_t)st.st_size != sizeof(CimgHeader) + thumb_sz + frost_sz) {
        fclose(f);
        return 0;
    }

    unsigned char *thumb = (unsigned char *)malloc(thumb_sz);
    if (!thumb) {
        fclose(f);
        return 0;
    }
    if (fread(thumb, 1, thumb_sz, f) != thumb_sz) {
        free(thumb);
        fclose(f);
        return 0;
    }

    unsigned char *frost = NULL;
    if (frost_sz > 0) {
        frost = (unsigned char *)malloc(frost_sz);
        if (!frost || fread(frost, 1, frost_sz, f) != frost_sz) {
            free(frost);
            free(thumb);
            fclose(f);
            return 0;
        }
    }
    fclose(f);

    *out_thumb = thumb;
    if (out_w) *out_w = (int)hdr.width;
    if (out_h) *out_h = (int)hdr.height;
    if (out_frost) *out_frost = frost;
    else free(frost);
    if (out_accent) *out_accent = hdr.accent_rgb;
    return 1;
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
    int cap = 1024, cnt = 0;
    DiskImgEntry *list = (DiskImgEntry *)malloc((size_t)cap * sizeof(DiskImgEntry));
    if (!list) {
        closedir(dp);
        return;
    }
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        size_t nl = strlen(de->d_name);
        /* Clean up legacy v1.1.x .img files immediately on upgrade */
        if (nl >= 5 && strcmp(de->d_name + nl - 4, ".img") == 0) {
            char oldp[640];
            snprintf(oldp, sizeof(oldp), "%s/%s", dir, de->d_name);
            unlink(oldp);
            continue;
        }
        if (nl < 6 || nl >= sizeof(list[0].name) || strcmp(de->d_name + nl - 5, ".cimg") != 0) continue;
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
        snprintf(list[cnt].name, sizeof(list[cnt].name), "%.63s", de->d_name);
        list[cnt].mtime = st.st_mtime;
        cnt++;
    }
    closedir(dp);

    if (cnt > DISK_CACHE_PRUNE_HIGH) {
        qsort(list, (size_t)cnt, sizeof(DiskImgEntry), cmp_disk_img_mtime);
        int to_del = cnt - DISK_CACHE_PRUNE_LOW;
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
    char cand[3][512];
    int nc = 0;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0]) snprintf(cand[nc++], sizeof(cand[0]), "%s/cinemana-posters", xdg);
    const char *home = getenv("HOME");
    if (home && home[0]) snprintf(cand[nc++], sizeof(cand[0]), "%s/.cinemana-posters", home);
    snprintf(cand[nc++], sizeof(cand[0]), "/media/developer/cinemana-posters");
    /* Never fall back to /tmp: it is tmpfs (RAM) on webOS and .cimg files are ~358 KB each. */

    for (int i = 0; i < nc; i++) {
        if (util_ensure_writable_dir(cand[i])) {
            snprintf(g_cache_dir, sizeof(g_cache_dir), "%.511s", cand[i]);
            char *dir_copy = strdup(g_cache_dir);
            if (dir_copy) {
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setstacksize(&attr, 512 * 1024);
                pthread_t ptid;
                if (pthread_create(&ptid, &attr, poster_disk_prune_thread, dir_copy) == 0) {
                    pthread_detach(ptid);
                } else {
                    free(dir_copy);
                }
                pthread_attr_destroy(&attr);
            }
            return;
        }
    }
    g_cache_dir[0] = '\0';
}

static void poster_disk_path_for_hash(uint64_t h, char *out, size_t cap) {
    if (!g_cache_dir[0] || !out || cap == 0) {
        if (out && cap > 0) out[0] = '\0';
        return;
    }
    snprintf(out, cap, "%s/%016llx.cimg", g_cache_dir, (unsigned long long)h);
}

/* ============================================================================
 * Runtime dlopen Decoders: libturbojpeg (NEON DCT) + libwebp + stb_image
 * ============================================================================ */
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
    if (p_WebPDecodeRGBA) g_webp_ready = 1;
}

static void poster_free_decoded(unsigned char *buf, int alloc_kind) {
    if (!buf) return;
    if (alloc_kind == 1) stbi_image_free(buf);
    else if (alloc_kind == 2 && p_WebPFree) p_WebPFree(buf);
    else free(buf);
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
    while (g_dec_active >= g_dec_slots) {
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

    /* WebP */
    if (data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' &&
        data[8] == 'W' && data[9] == 'E' && data[10] == 'B' && data[11] == 'P') {
        pthread_once(&g_webp_once, webp_load_once);
        if (g_webp_ready) {
            int ww = 0, hh = 0;
            if (!p_WebPGetInfo ||
                (p_WebPGetInfo(data, sz, &ww, &hh) &&
                 ww > 0 && hh > 0 && ww <= 4096 && hh <= 4096 &&
                 (uint64_t)ww * (uint64_t)hh <= 16000000ULL)) {
                ww = 0; hh = 0;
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

    /* libturbojpeg NEON DCT-scaled JPEG */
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
                    if ((jw + d - 1) / d >= POSTER_W && (jh + d - 1) / d >= POSTER_H) {
                        div = d;
                        break;
                    }
                }
                int dw = (jw + div - 1) / div;
                int dh = (jh + div - 1) / div;
                unsigned char *buf = (unsigned char *)malloc((size_t)dw * (size_t)dh * 4u);
                if (buf) {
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

    /* stb_image fallback (JPEG / PNG) */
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

/* ============================================================================
 * O(1) Open-Addressed Hash Table for Poster Cache Slots
 * ============================================================================ */
static void hash_rebuild_locked(void) {
    for (int i = 0; i < POSTER_HASH_CAP; i++) g_hash[i] = HASH_EMPTY;
    g_hash_tombstones = 0;
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].state == 0 || !g_posters[i].url[0]) continue;
        uint32_t idx = (uint32_t)(g_posters[i].url_hash & POSTER_HASH_MASK);
        while (g_hash[idx] >= 0) idx = (idx + 1u) & POSTER_HASH_MASK;
        g_hash[idx] = (int16_t)i;
    }
}

static int hash_find_locked(const char *url, uint64_t h) {
    uint32_t idx = (uint32_t)(h & POSTER_HASH_MASK);
    for (int step = 0; step < POSTER_HASH_CAP; step++) {
        int16_t v = g_hash[idx];
        if (v == HASH_EMPTY) return -1;
        if (v >= 0 && g_posters[v].state != 0 &&
            g_posters[v].url_hash == h &&
            strcmp(g_posters[v].url, url) == 0) {
            return (int)v;
        }
        idx = (idx + 1u) & POSTER_HASH_MASK;
    }
    return -1;
}

static void hash_remove_locked(int slot) {
    if (slot < 0 || slot >= POSTER_CACHE_MAX || !g_posters[slot].url[0]) return;
    uint32_t idx = (uint32_t)(g_posters[slot].url_hash & POSTER_HASH_MASK);
    for (int step = 0; step < POSTER_HASH_CAP; step++) {
        int16_t v = g_hash[idx];
        if (v == HASH_EMPTY) break;
        if (v == (int16_t)slot) {
            g_hash[idx] = HASH_TOMBSTONE;
            g_hash_tombstones++;
            if (g_hash_tombstones > 256) hash_rebuild_locked();
            return;
        }
        idx = (idx + 1u) & POSTER_HASH_MASK;
    }
}

static void hash_insert_locked(int slot, uint64_t h) {
    if (g_hash_tombstones > 256) hash_rebuild_locked();
    uint32_t idx = (uint32_t)(h & POSTER_HASH_MASK);
    for (int step = 0; step < POSTER_HASH_CAP; step++) {
        int16_t v = g_hash[idx];
        if (v == HASH_EMPTY || v == HASH_TOMBSTONE) {
            if (v == HASH_TOMBSTONE && g_hash_tombstones > 0) g_hash_tombstones--;
            g_hash[idx] = (int16_t)slot;
            return;
        }
        idx = (idx + 1u) & POSTER_HASH_MASK;
    }
}

static void slot_set_state_locked(PosterSlot *ps, int new_state) {
    int old = ps->state;
    if (old == new_state) return;
    if (old == 1 || old == 2 || old == 3) {
        if (g_pending_count > 0) g_pending_count--;
    }
    if (old == 3 && g_ready_uploads > 0) g_ready_uploads--;
    if (new_state == 1 || new_state == 2 || new_state == 3) g_pending_count++;
    if (new_state == 3) g_ready_uploads++;
    ps->state = new_state;
}

static void slot_destroy_gpu_locked(PosterSlot *ps) {
    if (ps->tex) {
        SDL_DestroyTexture(ps->tex);
        ps->tex = NULL;
        if (g_tex_count > 0) g_tex_count--;
    }
    if (ps->frost_tex) {
        SDL_DestroyTexture(ps->frost_tex);
        ps->frost_tex = NULL;
        if (g_frost_count > 0) g_frost_count--;
    }
}

static void slot_evict_locked(int slot) {
    PosterSlot *ps = &g_posters[slot];
    hash_remove_locked(slot);
    slot_destroy_gpu_locked(ps);
    free(ps->rgba_ready);
    free(ps->frost_ready);
    slot_set_state_locked(ps, 0);
    memset(ps, 0, sizeof(*ps));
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
    return util_clamp_u8(a < 1 ? 1 : a);
}

/* ============================================================================
 * Worker Pool Loop (6 threads, 512KB stack, .cimg fast-path -> net+decode)
 * ============================================================================ */
static void slot_mark_failed_locked(PosterSlot *ps) {
    if (ps->state == 2) {
        slot_set_state_locked(ps, -1);
        ps->failed_ms = util_now_mono_ms();
        ps->fail_count++;
    }
}

static void *poster_worker_loop(void *arg) {
    (void)arg;
    for (;;) {
        int slot = -1;
        char url[512] = "";
        uint64_t url_hash = 0;

        pthread_mutex_lock(&g_pc_lock);
        if (!g_workers_running) {
            pthread_mutex_unlock(&g_pc_lock);
            break;
        }

        int best_prio = -1;
        uint64_t best_seq = 0;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state != 1 || !g_posters[i].url[0]) continue;
            /* Console Mode: keep idle prefetch queued longer (~180 frames) instead of dropping fast */
            if (g_posters[i].priority <= 1 && g_poster_frame_id > g_posters[i].last_frame + 180) {
                slot_evict_locked(i);
                continue;
            }
            int p = g_posters[i].priority;
            int take = 0;
            if (slot < 0 || p > best_prio) {
                take = 1;
            } else if (p == best_prio) {
                take = (p >= 2) ? (g_posters[i].req_seq < best_seq)
                                : (g_posters[i].req_seq > best_seq);
            }
            if (take) {
                slot = i;
                best_prio = p;
                best_seq = g_posters[i].req_seq;
            }
        }

        if (slot < 0) {
            pthread_cond_wait(&g_pc_cond, &g_pc_lock);
            pthread_mutex_unlock(&g_pc_lock);
            continue;
        }

        slot_set_state_locked(&g_posters[slot], 2); /* fetching */
        snprintf(url, sizeof(url), "%s", g_posters[slot].url);
        url_hash = g_posters[slot].url_hash;
        pthread_mutex_unlock(&g_pc_lock);

        /* Fast Path: Pre-cooked .cimg disk hit -> zero JPEG/WebP decode, scale, blur, or palette! */
        char cimg_path[640];
        poster_disk_path_for_hash(url_hash, cimg_path, sizeof(cimg_path));
        unsigned char *thumb = NULL;
        unsigned char *frost = NULL;
        uint32_t accent = 0;
        int tw = 0, th = 0;

        if (cimg_path[0] && poster_cimg_read_file(cimg_path, &thumb, &tw, &th, &frost, &accent)) {
            pthread_mutex_lock(&g_pc_lock);
            if (g_posters[slot].state == 2 && g_workers_running) {
                g_posters[slot].rgba_ready = thumb;
                g_posters[slot].frost_ready = frost;
                g_posters[slot].accent_rgb = accent;
                g_posters[slot].tex_w = tw;
                g_posters[slot].tex_h = th;
                slot_set_state_locked(&g_posters[slot], 3);
            } else {
                free(thumb);
                free(frost);
                slot_mark_failed_locked(&g_posters[slot]);
            }
            pthread_mutex_unlock(&g_pc_lock);
            continue;
        }

        /* Cache Miss: Download raw image over pooled HTTP/2/TLS keep-alive */
        HttpResponse res;
        memset(&res, 0, sizeof(res));
        if (!http_get(url, 8000, 5 * 1024 * 1024, &res)) {
            char err_copy[128];
            snprintf(err_copy, sizeof(err_copy), "%s", res.error[0] ? res.error : "http_get_failed");
            http_response_free(&res);
            int log_it = 0;
            pthread_mutex_lock(&g_pc_lock);
            log_it = g_workers_running;
            slot_mark_failed_locked(&g_posters[slot]);
            pthread_mutex_unlock(&g_pc_lock);
            if (log_it) poster_log_failure("fetch", url, err_copy, NULL, 0);
            continue;
        }

        int still_running = 0;
        pthread_mutex_lock(&g_pc_lock);
        still_running = g_workers_running;
        pthread_mutex_unlock(&g_pc_lock);
        if (!still_running) {
            http_response_free(&res);
            break;
        }

        unsigned char magic[4] = { 0, 0, 0, 0 };
        size_t magic_sz = res.size;
        if (res.data && res.size >= 4) memcpy(magic, res.data, 4);

        /* Decode + Fixed-Point 16.16 Downscale + Palette + Frost + Baked AA Rounded Corners */
        dec_sem_acquire();
        int sw = 0, sh = 0, alloc_kind = 0;
        unsigned char *decoded = poster_decode_rgba(res.data, res.size, &sw, &sh, &alloc_kind);
        http_response_free(&res);

        if (!decoded || sw <= 0 || sh <= 0) {
            if (decoded) poster_free_decoded(decoded, alloc_kind);
            dec_sem_release();
            poster_log_failure("decode", url, "net_decode_failed", magic, magic_sz);
            pthread_mutex_lock(&g_pc_lock);
            slot_mark_failed_locked(&g_posters[slot]);
            pthread_mutex_unlock(&g_pc_lock);
            continue;
        }

        thumb = poster_downscale_rgba_fp(decoded, sw, sh, POSTER_W, POSTER_H);
        poster_free_decoded(decoded, alloc_kind);

        if (thumb) {
            /* Compute palette & frost BEFORE baking corner alpha mask so frost has zero dark corners */
            accent = ui_palette_from_rgba(thumb, POSTER_W, POSTER_H);
            frost = ui_fx_make_frost_rgba(thumb, POSTER_W, POSTER_H);
            poster_bake_rounded_alpha(thumb, POSTER_W, POSTER_H, POSTER_CORNER_RAD);
        }
        dec_sem_release();

        /* Persist pre-cooked .cimg asynchronously to disk cache for instant next cold/warm boot */
        if (thumb && cimg_path[0]) {
            poster_cimg_write_file(cimg_path, thumb, POSTER_W, POSTER_H, frost, accent);
        }

        pthread_mutex_lock(&g_pc_lock);
        if (thumb && g_posters[slot].state == 2 && g_workers_running) {
            g_posters[slot].rgba_ready = thumb;
            g_posters[slot].frost_ready = frost;
            g_posters[slot].accent_rgb = accent;
            g_posters[slot].tex_w = POSTER_W;
            g_posters[slot].tex_h = POSTER_H;
            slot_set_state_locked(&g_posters[slot], 3);
        } else {
            free(thumb);
            free(frost);
            slot_mark_failed_locked(&g_posters[slot]);
        }
        pthread_mutex_unlock(&g_pc_lock);
    }
    return NULL;
}

/* ============================================================================
 * Public API: Lifecycle, O(1) Lookup, Adaptive Upload & Safety Valve
 * ============================================================================ */
void poster_cache_init(int64_t launch_t0_ms) {
    pthread_mutex_lock(&g_pc_lock);
    memset(g_posters, 0, sizeof(g_posters));
    for (int i = 0; i < POSTER_HASH_CAP; i++) g_hash[i] = HASH_EMPTY;
    g_hash_tombstones = 0;
    g_poster_clock = 0;
    g_poster_req_seq = 0;
    g_poster_frame_id = 0;
    g_launch_t0_ms = launch_t0_ms;
    g_first_poster_ms = 0;
    g_tex_count = 0;
    g_frost_count = 0;
    g_pending_count = 0;
    g_ready_uploads = 0;
    g_in_player_mode = 0;
    g_workers_running = 1;
    pthread_mutex_unlock(&g_pc_lock);

    /* Dynamic decode concurrency: max(2, cores - 1) */
    int cores = util_cpu_cores();
    int slots = cores - 1;
    if (slots < 2) slots = 2;
    if (slots > POSTER_WORKERS) slots = POSTER_WORKERS;
    pthread_mutex_lock(&g_dec_lock);
    g_dec_slots = slots;
    g_dec_active = 0;
    pthread_mutex_unlock(&g_dec_lock);

    poster_disk_cache_init();

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    for (int i = 0; i < POSTER_WORKERS; i++) {
        g_worker_ok[i] = (pthread_create(&g_worker_tids[i], &attr, poster_worker_loop, NULL) == 0);
    }
    pthread_attr_destroy(&attr);
}

void poster_cache_begin_shutdown(void) {
    pthread_mutex_lock(&g_pc_lock);
    g_workers_running = 0;
    pthread_cond_broadcast(&g_pc_cond);
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_shutdown(void) {
    poster_cache_begin_shutdown();
    for (int i = 0; i < POSTER_WORKERS; i++) {
        if (g_worker_ok[i]) {
            pthread_join(g_worker_tids[i], NULL);
            g_worker_ok[i] = 0;
        }
    }
    pthread_mutex_lock(&g_pc_lock);
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        slot_destroy_gpu_locked(&g_posters[i]);
        free(g_posters[i].rgba_ready);
        free(g_posters[i].frost_ready);
        memset(&g_posters[i], 0, sizeof(g_posters[i]));
    }
    for (int i = 0; i < POSTER_HASH_CAP; i++) g_hash[i] = HASH_EMPTY;
    g_hash_tombstones = 0;
    g_tex_count = 0;
    g_frost_count = 0;
    g_pending_count = 0;
    g_ready_uploads = 0;
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_next_frame(void) {
    pthread_mutex_lock(&g_pc_lock);
    g_poster_frame_id++;
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_get_or_queue(const char *url, int priority, int64_t now_ms,
                               SDL_Texture **out_tex, SDL_Texture **out_frost,
                               uint32_t *out_accent, Uint8 *out_alpha) {
    if (out_tex) *out_tex = NULL;
    if (out_frost) *out_frost = NULL;
    if (out_accent) *out_accent = 0;
    if (out_alpha) *out_alpha = 255;
    if (!url || !url[0]) return;
    if (priority < 1) priority = 1;
    if (priority > 3) priority = 3;

    uint64_t h = util_fnv1a_64(url);

    pthread_mutex_lock(&g_pc_lock);
    g_poster_clock++;
    int hit = hash_find_locked(url, h);
    if (hit >= 0) {
        PosterSlot *ps = &g_posters[hit];
        ps->last_used = g_poster_clock;
        ps->last_frame = g_poster_frame_id;
        if (priority > ps->priority) ps->priority = priority;
        if (ps->state == -1 && ps->fail_count < 3) {
            int64_t wait_ms = (ps->fail_count <= 1) ? 3000 : 8000;
            if (now_ms - ps->failed_ms >= wait_ms) {
                slot_set_state_locked(ps, 1);
                ps->priority = priority;
                ps->req_seq = ++g_poster_req_seq;
                pthread_cond_signal(&g_pc_cond);
            }
        }
        if (out_tex) *out_tex = ps->tex;
        if (out_frost) *out_frost = ps->frost_tex;
        if (out_accent) *out_accent = ps->accent_rgb;
        if (out_alpha && ps->tex) *out_alpha = poster_fade_alpha(ps->uploaded_ms, now_ms);
        pthread_mutex_unlock(&g_pc_lock);
        return;
    }

    /* Cache miss: allocate empty slot or pure LRU eviction at 512 ceiling */
    int empty = -1, lru = -1;
    uint64_t lru_t = UINT64_MAX;
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].state == 0) {
            empty = i;
            break;
        }
        if ((g_posters[i].state == 4 || g_posters[i].state == -1) &&
            g_posters[i].last_frame + 4 < g_poster_frame_id &&
            g_posters[i].last_used < lru_t) {
            lru_t = g_posters[i].last_used;
            lru = i;
        }
    }

    int slot = (empty >= 0) ? empty : lru;
    if (slot < 0) {
        pthread_mutex_unlock(&g_pc_lock);
        return;
    }
    if (g_posters[slot].state != 0) slot_evict_locked(slot);

    PosterSlot *ps = &g_posters[slot];
    snprintf(ps->url, sizeof(ps->url), "%s", url);
    ps->url_hash = h;
    slot_set_state_locked(ps, 1);
    ps->priority = priority;
    ps->req_seq = ++g_poster_req_seq;
    ps->last_used = g_poster_clock;
    ps->last_frame = g_poster_frame_id;
    hash_insert_locked(slot, h);
    pthread_cond_signal(&g_pc_cond);
    pthread_mutex_unlock(&g_pc_lock);
}

int poster_cache_is_failed(const char *url) {
    if (!url || !url[0]) return 0;
    uint64_t h = util_fnv1a_64(url);
    pthread_mutex_lock(&g_pc_lock);
    int hit = hash_find_locked(url, h);
    int failed = (hit >= 0 && g_posters[hit].state == -1);
    pthread_mutex_unlock(&g_pc_lock);
    return failed;
}

int poster_cache_upload_step(SDL_Renderer *ren, int max_uploads) {
    if (!ren || max_uploads <= 0) return 0;
    int uploaded = 0;

    pthread_mutex_lock(&g_pc_lock);
    while (uploaded < max_uploads && g_ready_uploads > 0) {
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
        int want_frost = (!g_in_player_mode && fpx != NULL);
        g_posters[best].rgba_ready = NULL;
        g_posters[best].frost_ready = NULL;
        slot_set_state_locked(&g_posters[best], 4);
        pthread_mutex_unlock(&g_pc_lock);

        SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                             SDL_TEXTUREACCESS_STATIC, pw, ph);
        if (tex) {
            SDL_UpdateTexture(tex, NULL, px, pw * 4);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        }
        free(px);

        SDL_Texture *ftex = NULL;
        if (want_frost) {
            ftex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                     SDL_TEXTUREACCESS_STATIC, UI_FROST_W, UI_FROST_H);
            if (ftex) {
                SDL_UpdateTexture(ftex, NULL, fpx, UI_FROST_W * 4);
                SDL_SetTextureBlendMode(ftex, SDL_BLENDMODE_BLEND);
            }
        }
        free(fpx);

        int64_t up_ms = util_now_mono_ms();
        pthread_mutex_lock(&g_pc_lock);
        if (g_posters[best].state == 4 && tex) {
            g_posters[best].tex = tex;
            g_posters[best].frost_tex = ftex;
            g_posters[best].uploaded_ms = up_ms;
            g_tex_count++;
            if (ftex) g_frost_count++;
            if (g_first_poster_ms == 0 && g_launch_t0_ms > 0) {
                g_first_poster_ms = (long)(up_ms - g_launch_t0_ms);
            }
            uploaded++;
        } else {
            if (tex) SDL_DestroyTexture(tex);
            if (ftex) SDL_DestroyTexture(ftex);
            if (g_posters[best].state == 4) slot_set_state_locked(&g_posters[best], -1);
        }
    }
    pthread_mutex_unlock(&g_pc_lock);
    return uploaded;
}

int poster_cache_has_pending(void) {
    pthread_mutex_lock(&g_pc_lock);
    int v = (g_pending_count > 0);
    pthread_mutex_unlock(&g_pc_lock);
    return v;
}

int poster_cache_has_ready_uploads(void) {
    pthread_mutex_lock(&g_pc_lock);
    int v = (g_ready_uploads > 0);
    pthread_mutex_unlock(&g_pc_lock);
    return v;
}

int poster_cache_has_fading(int64_t now_ms) {
    pthread_mutex_lock(&g_pc_lock);
    int fading = 0;
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].state == 4 && g_posters[i].tex &&
            g_posters[i].uploaded_ms > 0 &&
            (now_ms - g_posters[i].uploaded_ms) < 190 &&
            g_posters[i].last_frame + 4 >= g_poster_frame_id) {
            fading = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_pc_lock);
    return fading;
}

/* ============================================================================
 * Automatic Memory Pressure Safety Valve (uMS Video / Background / VmRSS)
 * ============================================================================ */
static void trim_lru_textures_locked(int target_tex_cap, const char *keep_url, int drop_frost) {
    /* frost_tex is tiny (~20 KB); it is released only together with its slot (LRU eviction),
     * so state==4 slots never lose their frost permanently. */
    (void)drop_frost;

    while (g_tex_count > target_tex_cap) {
        int victim = -1;
        uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state != 4 || !g_posters[i].tex) continue;
            if (keep_url && keep_url[0] && strcmp(g_posters[i].url, keep_url) == 0) continue;
            if (g_posters[i].last_used < oldest) {
                oldest = g_posters[i].last_used;
                victim = i;
            }
        }
        if (victim < 0) break;
        slot_evict_locked(victim);
    }
}

void poster_cache_set_mode_player(int in_player, const char *keep_url) {
    pthread_mutex_lock(&g_pc_lock);
    g_in_player_mode = in_player ? 1 : 0;
    if (g_in_player_mode) {
        /* Leave maximum RAM/VRAM headroom for LG webOS uMS 1080p/4K hardware decoder */
        trim_lru_textures_locked(PLAYER_MODE_TEX_CAP, keep_url, 1);
    }
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_on_background(void) {
    pthread_mutex_lock(&g_pc_lock);
    trim_lru_textures_locked(BACKGROUND_TEX_CAP, NULL, 1);
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_check_memory_pressure(double rss_mb) {
    if (rss_mb <= RSS_GUARD_HIGH_MB) return;
    pthread_mutex_lock(&g_pc_lock);
    /* Estimate how many textures (~0.35MB each) to release to drop from rss_mb to <= 240MB */
    double excess_mb = rss_mb - RSS_GUARD_TARGET_MB;
    int to_drop = (int)(excess_mb / 0.35) + 16;
    int target_cap = g_tex_count - to_drop;
    if (target_cap < 64) target_cap = 64;

    /* Evict oldest off-screen LRU posters until reaching safe headroom */
    while (g_tex_count > target_cap) {
        int victim = -1;
        uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state != 4 || !g_posters[i].tex) continue;
            if (g_posters[i].last_frame + 4 >= g_poster_frame_id) continue;
            if (g_posters[i].last_used < oldest) {
                oldest = g_posters[i].last_used;
                victim = i;
            }
        }
        if (victim < 0) break;
        slot_evict_locked(victim);
    }
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_get_stats(int *out_tex_count, double *out_tex_mb, long *out_first_poster_ms) {
    pthread_mutex_lock(&g_pc_lock);
    if (out_tex_count) *out_tex_count = g_tex_count;
    if (out_tex_mb) *out_tex_mb = compute_tex_mb_locked();
    if (out_first_poster_ms) *out_first_poster_ms = g_first_poster_ms;
    pthread_mutex_unlock(&g_pc_lock);
}
