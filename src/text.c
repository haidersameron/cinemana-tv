#include "text.h"
#include "arabic.h"
#include "util.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Console Mode: 512-entry LRU cache backed by 1024-bucket open-addressed O(1) hash table */
#define TEXT_CACHE_SLOTS   512
#define TEXT_HASH_BUCKETS  1024
#define TEXT_HASH_MASK     (TEXT_HASH_BUCKETS - 1)
#define TEXT_KEY_MAX       660

typedef struct {
    unsigned char *data;
    stbtt_fontinfo info;
    int ready;
} FontFace;

typedef struct {
    char utf8[TEXT_KEY_MAX];
    int px_size;
    int weight;
    int shadow;
    uint64_t hash;
    SDL_Texture *tex;
    int w;
    int h;
    int visual_top;
    int visual_mid;
    int line_h;
    int is_rtl;
    uint64_t last_used;
    int in_use;
} TextCacheEntry;

struct TextEngine {
    SDL_Renderer *ren;
    FontFace faces[3]; /* 0=Regular, 1=Medium, 2=Bold */
    TextCacheEntry cache[TEXT_CACHE_SLOTS];
    int16_t buckets[TEXT_HASH_BUCKETS]; /* slot index 0..511, -1=empty, -2=tombstone */
    int bucket_tombstones;
    int cache_count;
    uint64_t clock;

    /* Persistent scratch buffers eliminating per-line & per-glyph malloc/free */
    unsigned char *alpha_buf;
    size_t alpha_cap;
    unsigned char *tmp_buf;
    size_t tmp_cap;
    uint32_t *rgba_buf;
    size_t rgba_cap;
    unsigned char *glyph_buf;
    size_t glyph_cap;
    float dpi_scale;
};

static uint64_t text_key_hash(int px_size, int weight, int shadow, const char *utf8) {
    uint64_t h = UTIL_FNV1A_64_OFFSET;
    uint32_t meta = ((uint32_t)(px_size & 0xFFFF) << 4) |
                    ((uint32_t)(weight & 0x7) << 1) |
                    (uint32_t)(shadow ? 1 : 0);
    h = util_fnv1a_64_bytes(&meta, sizeof(meta), h);
    for (const unsigned char *p = (const unsigned char *)utf8; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= UTIL_FNV1A_64_PRIME;
    }
    return h;
}

static void hash_rebuild(TextEngine *te) {
    for (int i = 0; i < TEXT_HASH_BUCKETS; i++) te->buckets[i] = -1;
    te->bucket_tombstones = 0;
    for (int s = 0; s < TEXT_CACHE_SLOTS; s++) {
        if (!te->cache[s].in_use) continue;
        int pos = (int)(te->cache[s].hash & TEXT_HASH_MASK);
        while (te->buckets[pos] >= 0) pos = (pos + 1) & TEXT_HASH_MASK;
        te->buckets[pos] = (int16_t)s;
    }
}

static int hash_find(const TextEngine *te, uint64_t h, int px_size, int weight, int shadow, const char *utf8) {
    int pos = (int)(h & TEXT_HASH_MASK);
    for (int probe = 0; probe < TEXT_HASH_BUCKETS; probe++) {
        int16_t slot = te->buckets[pos];
        if (slot == -1) return -1;
        if (slot >= 0) {
            const TextCacheEntry *e = &te->cache[slot];
            if (e->in_use && e->hash == h &&
                e->px_size == px_size && e->weight == weight && e->shadow == shadow &&
                strcmp(e->utf8, utf8) == 0) {
                return (int)slot;
            }
        }
        pos = (pos + 1) & TEXT_HASH_MASK;
    }
    return -1;
}

static void hash_remove_slot(TextEngine *te, int slot) {
    if (slot < 0 || slot >= TEXT_CACHE_SLOTS || !te->cache[slot].in_use) return;
    int pos = (int)(te->cache[slot].hash & TEXT_HASH_MASK);
    for (int probe = 0; probe < TEXT_HASH_BUCKETS; probe++) {
        int16_t cur = te->buckets[pos];
        if (cur == -1) break;
        if (cur == (int16_t)slot) {
            te->buckets[pos] = -2; /* tombstone */
            te->bucket_tombstones++;
            break;
        }
        pos = (pos + 1) & TEXT_HASH_MASK;
    }
}

static void hash_insert_slot(TextEngine *te, int slot) {
    if (te->bucket_tombstones > 192) {
        hash_rebuild(te);
        return;
    }
    int pos = (int)(te->cache[slot].hash & TEXT_HASH_MASK);
    while (te->buckets[pos] >= 0) pos = (pos + 1) & TEXT_HASH_MASK;
    if (te->buckets[pos] == -2 && te->bucket_tombstones > 0) te->bucket_tombstones--;
    te->buckets[pos] = (int16_t)slot;
}

static int load_font_face(FontFace *face, const char *path) {
    if (!face || !path || !*path) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "[text] failed to open font: %s\n", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz <= 0 || fsz > 16 * 1024 * 1024) {
        fclose(f);
        return 0;
    }
    face->data = (unsigned char *)malloc((size_t)fsz);
    if (!face->data) {
        fclose(f);
        return 0;
    }
    if ((long)fread(face->data, 1, (size_t)fsz, f) != fsz) {
        fclose(f);
        free(face->data);
        face->data = NULL;
        return 0;
    }
    fclose(f);
    int offset = stbtt_GetFontOffsetForIndex(face->data, 0);
    if (offset >= 0 && stbtt_InitFont(&face->info, face->data, offset)) {
        face->ready = 1;
        fprintf(stderr, "[text] loaded TTF %s (%ld KB)\n", path, fsz / 1024);
        return 1;
    }
    free(face->data);
    face->data = NULL;
    fprintf(stderr, "[text] stbtt_InitFont failed for %s\n", path);
    return 0;
}

TextEngine *text_engine_create_multi(SDL_Renderer *renderer,
                                     const char *reg_path,
                                     const char *med_path,
                                     const char *bold_path) {
    TextEngine *te = (TextEngine *)calloc(1, sizeof(TextEngine));
    if (!te) return NULL;
    te->ren = renderer;
    te->dpi_scale = 1.0f;
    for (int i = 0; i < TEXT_HASH_BUCKETS; i++) te->buckets[i] = -1;

    load_font_face(&te->faces[TEXT_WEIGHT_REGULAR], reg_path);
    if (med_path && (!reg_path || strcmp(med_path, reg_path) != 0)) {
        load_font_face(&te->faces[TEXT_WEIGHT_MEDIUM], med_path);
    }
    if (bold_path && (!med_path || strcmp(bold_path, med_path) != 0) &&
        (!reg_path || strcmp(bold_path, reg_path) != 0)) {
        load_font_face(&te->faces[TEXT_WEIGHT_BOLD], bold_path);
    }
    return te;
}

TextEngine *text_engine_create(SDL_Renderer *renderer, const char *font_path) {
    return text_engine_create_multi(renderer, font_path, font_path, font_path);
}

void text_engine_set_scale(TextEngine *te, float scale) {
    if (!te) return;
    if (scale < 1.0f) scale = 1.0f;
    if (scale > 2.0f) scale = 2.0f;
    if (fabsf(te->dpi_scale - scale) > 0.01f) {
        te->dpi_scale = scale;
        text_engine_clear_cache(te);
    }
}

static const stbtt_fontinfo *pick_font(const TextEngine *te, TextWeight w) {
    int idx = (int)w;
    if (idx < 0 || idx > 2) idx = TEXT_WEIGHT_MEDIUM;
    if (te->faces[idx].ready) return &te->faces[idx].info;
    if (te->faces[TEXT_WEIGHT_MEDIUM].ready) return &te->faces[TEXT_WEIGHT_MEDIUM].info;
    if (te->faces[TEXT_WEIGHT_REGULAR].ready) return &te->faces[TEXT_WEIGHT_REGULAR].info;
    if (te->faces[TEXT_WEIGHT_BOLD].ready) return &te->faces[TEXT_WEIGHT_BOLD].info;
    return NULL;
}

void text_engine_release_scratch(TextEngine *te) {
    if (!te) return;
    free(te->alpha_buf); te->alpha_buf = NULL; te->alpha_cap = 0;
    free(te->tmp_buf);   te->tmp_buf = NULL;   te->tmp_cap = 0;
    free(te->rgba_buf);  te->rgba_buf = NULL;  te->rgba_cap = 0;
    free(te->glyph_buf); te->glyph_buf = NULL; te->glyph_cap = 0;
}

void text_engine_clear_cache(TextEngine *te) {
    if (!te) return;
    for (int i = 0; i < TEXT_CACHE_SLOTS; i++) {
        if (te->cache[i].tex) {
            SDL_DestroyTexture(te->cache[i].tex);
            te->cache[i].tex = NULL;
        }
        te->cache[i].in_use = 0;
    }
    for (int i = 0; i < TEXT_HASH_BUCKETS; i++) te->buckets[i] = -1;
    te->bucket_tombstones = 0;
    te->cache_count = 0;
}

void text_engine_destroy(TextEngine *te) {
    if (!te) return;
    text_engine_clear_cache(te);
    text_engine_release_scratch(te);
    for (int i = 0; i < 3; i++) {
        free(te->faces[i].data);
        te->faces[i].data = NULL;
    }
    free(te);
}

static int text_resolve_glyph(const stbtt_fontinfo *fi, uint32_t cp) {
    cp = text_normalize_space_cp(cp);
    if (text_is_ignorable_cp(cp)) return 0;
    int gid = stbtt_FindGlyphIndex(fi, (int)cp);
    if (gid == 0) {
        uint32_t fb = text_fallback_punct_cp(cp);
        if (fb != 0) {
            gid = stbtt_FindGlyphIndex(fi, (int)fb);
        }
    }
    return gid;
}

typedef struct {
    int glyph;
    int ipen_x;
    int x0;
    int y0;
    int gw;
    int gh;
    float shift_x;
} GlyphRun;

static int ensure_u8_buf(unsigned char **buf, size_t *cap, size_t need) {
    if (*cap >= need && *buf) return 1;
    size_t ncap = (*cap > 0) ? *cap : 32768;
    while (ncap < need) ncap *= 2;
    unsigned char *nb = (unsigned char *)realloc(*buf, ncap);
    if (!nb) return 0;
    *buf = nb;
    *cap = ncap;
    return 1;
}

static int ensure_u32_buf(uint32_t **buf, size_t *cap, size_t need_elems) {
    if (*cap >= need_elems && *buf) return 1;
    size_t ncap = (*cap > 0) ? *cap : 32768;
    while (ncap < need_elems) ncap *= 2;
    uint32_t *nb = (uint32_t *)realloc(*buf, ncap * sizeof(uint32_t));
    if (!nb) return 0;
    *buf = nb;
    *cap = ncap;
    return 1;
}

static SDL_Texture *rasterize_line(TextEngine *te, const char *visual_utf8,
                                   int px_size, TextWeight weight, int shadow,
                                   int *out_w, int *out_h,
                                   int *out_vtop, int *out_vmid, int *out_line_h) {
    const stbtt_fontinfo *fi = te ? pick_font(te, weight) : NULL;
    if (!fi || !visual_utf8 || !*visual_utf8) return NULL;
    float dpi = (te->dpi_scale >= 1.0f) ? te->dpi_scale : 1.0f;
    int rpx = (int)roundf((float)px_size * dpi);
    if (rpx < 10) rpx = 10;
    if (rpx > 280) rpx = 280;
    float max_tex_w = 1900.0f * dpi;
    int max_tex_wi = (int)roundf(max_tex_w);

    /* Map true EM size to pixels so 52px Noto Sans Arabic is genuinely 52px em */
    float scale = stbtt_ScaleForMappingEmToPixels(fi, (float)rpx);
    int ascent = 0, descent = 0, line_gap = 0;
    stbtt_GetFontVMetrics(fi, &ascent, &descent, &line_gap);

    int pad = (int)roundf((shadow ? 5.0f : 2.0f) * dpi);
    int asc_px = (int)ceilf((float)ascent * scale);
    int desc_px = (int)ceilf((float)(-descent) * scale);
    if (asc_px < rpx) asc_px = rpx;
    if (desc_px < rpx / 3) desc_px = rpx / 3;

    int baseline = asc_px + 2;
    int tex_h = asc_px + desc_px + 6 + pad * 2;
    int vtop = (pad + baseline) - (int)ceilf(0.84f * (float)rpx);
    if (vtop < 0) vtop = 0;
    int vmid = (pad + baseline) - (int)roundf(0.32f * (float)rpx);
    int line_h = (int)ceilf(1.28f * (float)rpx);

    /* Single measurement pass storing all glyph metrics & subpixel boxes on stack */
    GlyphRun runs[260];
    int run_count = 0;
    float pen_x = (float)pad;
    float max_x = (float)pad;
    const char *p = visual_utf8;
    int prev_glyph = 0;

    while (*p && run_count < 260) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        int g = text_resolve_glyph(fi, cp);
        if (g == 0) continue;
        if (prev_glyph) {
            int kern = stbtt_GetGlyphKernAdvance(fi, prev_glyph, g);
            pen_x += (float)kern * scale;
        }
        int adv = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(fi, g, &adv, &lsb);

        int ipen_x = (int)floorf(pen_x);
        float shift_x = pen_x - (float)ipen_x;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBoxSubpixel(fi, g, scale, scale, shift_x, 0.0f, &x0, &y0, &x1, &y1);

        runs[run_count].glyph = g;
        runs[run_count].ipen_x = ipen_x;
        runs[run_count].x0 = x0;
        runs[run_count].y0 = y0;
        runs[run_count].gw = x1 - x0;
        runs[run_count].gh = y1 - y0;
        runs[run_count].shift_x = shift_x;
        run_count++;

        float right_edge = (float)(ipen_x + x1);
        if (right_edge > max_x) max_x = right_edge;
        pen_x += (float)adv * scale;
        if (pen_x > max_x) max_x = pen_x;
        prev_glyph = g;
        if (pen_x >= max_tex_w) break;
    }

    int total_w = (int)ceilf(max_x) + pad + 2;
    if (total_w <= pad * 2 + 2) return NULL;
    if (total_w > max_tex_wi) total_w = max_tex_wi;

    size_t pixels = (size_t)total_w * (size_t)tex_h;
    if (!ensure_u8_buf(&te->alpha_buf, &te->alpha_cap, pixels)) return NULL;
    memset(te->alpha_buf, 0, pixels);

    /* Rasterize directly into reusable glyph_buf -> composite into alpha_buf (zero malloc per glyph) */
    for (int i = 0; i < run_count; i++) {
        const GlyphRun *gr = &runs[i];
        if (gr->gw <= 0 || gr->gh <= 0) continue;
        if (gr->ipen_x >= total_w - pad) break;

        size_t gneed = (size_t)gr->gw * (size_t)gr->gh;
        if (!ensure_u8_buf(&te->glyph_buf, &te->glyph_cap, gneed)) continue;
        stbtt_MakeGlyphBitmapSubpixel(fi, te->glyph_buf, gr->gw, gr->gh, gr->gw,
                                      scale, scale, gr->shift_x, 0.0f, gr->glyph);

        int dst_x = gr->ipen_x + gr->x0;
        int dst_y = pad + baseline + gr->y0;
        for (int row = 0; row < gr->gh; row++) {
            int ty = dst_y + row;
            if (ty < 0 || ty >= tex_h) continue;
            unsigned char *drow = te->alpha_buf + (size_t)ty * (size_t)total_w;
            const unsigned char *srow = te->glyph_buf + (size_t)row * (size_t)gr->gw;
            for (int col = 0; col < gr->gw; col++) {
                int tx = dst_x + col;
                if (tx < 0 || tx >= total_w) continue;
                unsigned char v = srow[col];
                if (v > drow[tx]) drow[tx] = v;
            }
        }
    }

    if (!ensure_u32_buf(&te->rgba_buf, &te->rgba_cap, pixels)) return NULL;
    uint32_t *rgba = te->rgba_buf;
    memset(rgba, 0, pixels * sizeof(uint32_t));

    if (shadow) {
        int rad = (int)roundf(((px_size >= 48) ? 3.0f : 2.0f) * dpi);
        if (!ensure_u8_buf(&te->tmp_buf, &te->tmp_cap, pixels)) return NULL;
        unsigned char *tmp_buf = te->tmp_buf;
        /* Separable 2-pass max-filter: horizontal alpha_buf -> tmp_buf */
        for (int y = 0; y < tex_h; y++) {
            const unsigned char *src_row = te->alpha_buf + (size_t)y * (size_t)total_w;
            unsigned char *dst_row = tmp_buf + (size_t)y * (size_t)total_w;
            for (int x = 0; x < total_w; x++) {
                int x0 = x - rad;
                if (x0 < 0) x0 = 0;
                int x1 = x + rad;
                if (x1 >= total_w) x1 = total_w - 1;
                unsigned char m = 0;
                for (int sx = x0; sx <= x1; sx++) {
                    if (src_row[sx] > m) m = src_row[sx];
                }
                dst_row[x] = m;
            }
        }
        /* Vertical tmp_buf -> sh + 1-tap drop shadow at y - (rad + 1) */
        for (int y = 0; y < tex_h; y++) {
            int y0 = y - rad;
            if (y0 < 0) y0 = 0;
            int y1 = y + rad;
            if (y1 >= tex_h) y1 = tex_h - 1;
            const unsigned char *fg_row = te->alpha_buf + (size_t)y * (size_t)total_w;
            const unsigned char *drop_row = (y >= rad + 1)
                ? (te->alpha_buf + (size_t)(y - (rad + 1)) * (size_t)total_w) : NULL;
            uint32_t *out_row = rgba + (size_t)y * (size_t)total_w;
            for (int x = 0; x < total_w; x++) {
                unsigned char fg = fg_row[x];
                unsigned char sh = 0;
                for (int sy = y0; sy <= y1; sy++) {
                    unsigned char v = tmp_buf[(size_t)sy * (size_t)total_w + (size_t)x];
                    if (v > sh) sh = v;
                }
                if (drop_row && drop_row[x] > sh) sh = drop_row[x];
                sh = (unsigned char)((sh * 230U) / 255U);

                unsigned char out_a = fg > sh ? fg : sh;
                if (out_a == 0) continue;
                unsigned char rgb = (unsigned char)((fg * 255U) / out_a);
                out_row[x] = ((uint32_t)out_a << 24) |
                             ((uint32_t)rgb << 16) |
                             ((uint32_t)rgb << 8) |
                             (uint32_t)rgb;
            }
        }
    } else {
        const unsigned char *ab = te->alpha_buf;
        for (size_t i = 0; i < pixels; i++) {
            unsigned char a = ab[i];
            if (a) rgba[i] = ((uint32_t)a << 24) | 0x00FFFFFFU;
        }
    }

    SDL_Texture *tex = SDL_CreateTexture(te->ren, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, total_w, tex_h);
    if (tex) {
        SDL_UpdateTexture(tex, NULL, rgba, total_w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    *out_w = total_w;
    *out_h = tex_h;
    *out_vtop = vtop;
    *out_vmid = vmid;
    *out_line_h = line_h;
    return tex;
}

static int text_draw_internal(TextEngine *te, const char *utf8, int x, int y_or_cy,
                              int px_size, TextWeight weight, SDL_Color color,
                              TextAlign align, int max_width, int shadow, int center_y) {
    if (!te || !utf8 || !*utf8) return 0;

    int sh = shadow ? 1 : 0;
    int wt = (int)weight;
    const char *key_str = utf8;
    char trunc_buf[TEXT_KEY_MAX];
    size_t ulen = strlen(utf8);
    if (ulen >= TEXT_KEY_MAX) {
        utf8_copy_trunc(trunc_buf, sizeof(trunc_buf), utf8, 0);
        key_str = trunc_buf;
    }

    uint64_t h = text_key_hash(px_size, wt, sh, key_str);
    te->clock++;

    int found = hash_find(te, h, px_size, wt, sh, key_str);
    TextCacheEntry *entry = NULL;

    if (found >= 0) {
        entry = &te->cache[found];
    } else {
        char visual[1024];
        arabic_shape_line_utf8(key_str, visual, sizeof(visual));
        if (!visual[0]) return 0;

        int slot = -1;
        if (te->cache_count < TEXT_CACHE_SLOTS) {
            for (int i = 0; i < TEXT_CACHE_SLOTS; i++) {
                if (!te->cache[i].in_use) { slot = i; break; }
            }
        }
        if (slot < 0) {
            uint64_t lru_time = UINT64_MAX;
            slot = 0;
            for (int i = 0; i < TEXT_CACHE_SLOTS; i++) {
                if (te->cache[i].last_used < lru_time) {
                    lru_time = te->cache[i].last_used;
                    slot = i;
                }
            }
            hash_remove_slot(te, slot);
            if (te->cache[slot].tex) {
                SDL_DestroyTexture(te->cache[slot].tex);
                te->cache[slot].tex = NULL;
            }
            te->cache[slot].in_use = 0;
            if (te->cache_count > 0) te->cache_count--;
        }

        entry = &te->cache[slot];
        int tw = 0, th = 0, vtop = 0, vmid = 0, lh = 0;
        entry->tex = rasterize_line(te, visual, px_size, weight, sh,
                                    &tw, &th, &vtop, &vmid, &lh);
        if (!entry->tex) {
            entry->in_use = 0;
            return 0;
        }
        snprintf(entry->utf8, sizeof(entry->utf8), "%s", key_str);
        entry->px_size = px_size;
        entry->weight = wt;
        entry->shadow = sh;
        entry->hash = h;
        entry->w = tw;
        entry->h = th;
        entry->visual_top = vtop;
        entry->visual_mid = vmid;
        entry->line_h = lh;
        entry->is_rtl = arabic_contains(key_str);
        entry->in_use = 1;
        te->cache_count++;
        hash_insert_slot(te, slot);
    }
    entry->last_used = te->clock;

    float dpi = (te->dpi_scale >= 1.0f) ? te->dpi_scale : 1.0f;
    int max_w_px = (max_width > 0) ? (int)roundf((float)max_width * dpi) : 0;
    SDL_Rect src = { 0, 0, entry->w, entry->h };
    if (max_w_px > 0 && entry->w > max_w_px) {
        if (entry->is_rtl) {
            src.x = entry->w - max_w_px;
        }
        src.w = max_w_px;
    }

    int draw_w = (dpi > 1.01f) ? (int)roundf((float)src.w / dpi) : src.w;
    int draw_h = (dpi > 1.01f) ? (int)roundf((float)entry->h / dpi) : entry->h;
    int vtop_l = (dpi > 1.01f) ? (int)roundf((float)entry->visual_top / dpi) : entry->visual_top;
    int vmid_l = (dpi > 1.01f) ? (int)roundf((float)entry->visual_mid / dpi) : entry->visual_mid;
    int lh_l   = (dpi > 1.01f) ? (int)roundf((float)entry->line_h / dpi) : entry->line_h;

    int draw_x = x;
    if (align == TEXT_ALIGN_CENTER) draw_x = x - draw_w / 2;
    else if (align == TEXT_ALIGN_RIGHT) draw_x = x - draw_w;

    int draw_y = center_y ? (y_or_cy - vmid_l) : (y_or_cy - vtop_l);

    SDL_Rect dst = { draw_x, draw_y, draw_w, draw_h };
    SDL_SetTextureColorMod(entry->tex, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(entry->tex, color.a);
    SDL_RenderCopy(te->ren, entry->tex, &src, &dst);
    return lh_l;
}

int text_draw_w(TextEngine *te, const char *utf8, int x, int y,
                int px_size, TextWeight weight, SDL_Color color,
                TextAlign align, int max_width, int shadow) {
    return text_draw_internal(te, utf8, x, y, px_size, weight, color, align, max_width, shadow, 0);
}

int text_draw_mid_w(TextEngine *te, const char *utf8, int x, int cy,
                    int px_size, TextWeight weight, SDL_Color color,
                    TextAlign align, int max_width, int shadow) {
    return text_draw_internal(te, utf8, x, cy, px_size, weight, color, align, max_width, shadow, 1);
}

int text_draw(TextEngine *te, const char *utf8, int x, int y,
              int px_size, SDL_Color color, TextAlign align, int max_width, int shadow) {
    return text_draw_w(te, utf8, x, y, px_size, TEXT_WEIGHT_MEDIUM, color, align, max_width, shadow);
}
