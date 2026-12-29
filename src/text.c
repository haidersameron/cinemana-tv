#include "text.h"
#include "arabic.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_CACHE_SLOTS 256
#define TEXT_KEY_MAX 680

typedef struct {
    unsigned char *data;
    stbtt_fontinfo info;
    int ready;
} FontFace;

typedef struct {
    char key[TEXT_KEY_MAX];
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
    uint64_t clock;
};

static uint64_t fnv1a_hash(const char *s) {
    uint64_t h = 1469598103934665603ULL;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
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

static const stbtt_fontinfo *pick_font(const TextEngine *te, TextWeight w) {
    int idx = (int)w;
    if (idx < 0 || idx > 2) idx = TEXT_WEIGHT_MEDIUM;
    if (te->faces[idx].ready) return &te->faces[idx].info;
    if (te->faces[TEXT_WEIGHT_MEDIUM].ready) return &te->faces[TEXT_WEIGHT_MEDIUM].info;
    if (te->faces[TEXT_WEIGHT_REGULAR].ready) return &te->faces[TEXT_WEIGHT_REGULAR].info;
    if (te->faces[TEXT_WEIGHT_BOLD].ready) return &te->faces[TEXT_WEIGHT_BOLD].info;
    return NULL;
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
}

void text_engine_destroy(TextEngine *te) {
    if (!te) return;
    text_engine_clear_cache(te);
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

static SDL_Texture *rasterize_line(TextEngine *te, const char *visual_utf8,
                                   int px_size, TextWeight weight, int shadow,
                                   int *out_w, int *out_h,
                                   int *out_vtop, int *out_vmid, int *out_line_h) {
    const stbtt_fontinfo *fi = te ? pick_font(te, weight) : NULL;
    if (!fi || !visual_utf8 || !*visual_utf8) return NULL;
    if (px_size < 10) px_size = 10;
    if (px_size > 140) px_size = 140;

    /* Map true EM size to pixels so 52px Noto Sans Arabic is genuinely 52px em */
    float scale = stbtt_ScaleForMappingEmToPixels(fi, (float)px_size);
    int ascent = 0, descent = 0, line_gap = 0;
    stbtt_GetFontVMetrics(fi, &ascent, &descent, &line_gap);

    int pad = shadow ? 5 : 2;
    int asc_px = (int)ceilf((float)ascent * scale);
    int desc_px = (int)ceilf((float)(-descent) * scale);
    if (asc_px < px_size) asc_px = px_size;
    if (desc_px < px_size / 3) desc_px = px_size / 3;

    int baseline = asc_px + 2;
    int tex_h = asc_px + desc_px + 6 + pad * 2;
    int vtop = (pad + baseline) - (int)ceilf(0.84f * (float)px_size);
    if (vtop < 0) vtop = 0;
    int vmid = (pad + baseline) - (int)roundf(0.32f * (float)px_size);
    int line_h = (int)ceilf(1.28f * (float)px_size);

    /* Pass 1: measure exact float width (no integer rounding between Arabic glyphs) */
    float pen_x = (float)pad;
    float max_x = (float)pad;
    const char *p = visual_utf8;
    int prev_glyph = 0;
    int glyph_count = 0;
    while (*p && glyph_count < 260) {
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
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBox(fi, g, scale, scale, &x0, &y0, &x1, &y1);
        float right_edge = pen_x + (float)x1;
        if (right_edge > max_x) max_x = right_edge;
        pen_x += (float)adv * scale;
        if (pen_x > max_x) max_x = pen_x;
        prev_glyph = g;
        glyph_count++;
    }

    int total_w = (int)ceilf(max_x) + pad + 2;
    if (total_w <= pad * 2 + 2) return NULL;
    if (total_w > 1900) total_w = 1900;

    unsigned char *alpha_buf = (unsigned char *)calloc((size_t)total_w * (size_t)tex_h, 1);
    if (!alpha_buf) return NULL;

    /* Pass 2: rasterize glyphs with float pen_x + subpixel X shift to prevent Arabic letter gaps */
    pen_x = (float)pad;
    p = visual_utf8;
    prev_glyph = 0;
    glyph_count = 0;
    while (*p && glyph_count < 260) {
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

        int gw = 0, gh = 0, gx0 = 0, gy0 = 0;
        unsigned char *bmp = stbtt_GetGlyphBitmapSubpixel(
            fi, scale, scale, shift_x, 0.0f, g, &gw, &gh, &gx0, &gy0);
        if (bmp && gw > 0 && gh > 0) {
            int dst_x = ipen_x + gx0;
            int dst_y = pad + baseline + gy0;
            for (int row = 0; row < gh; row++) {
                int ty = dst_y + row;
                if (ty < 0 || ty >= tex_h) continue;
                for (int col = 0; col < gw; col++) {
                    int tx = dst_x + col;
                    if (tx < 0 || tx >= total_w) continue;
                    unsigned char v = bmp[row * gw + col];
                    unsigned char *dst = &alpha_buf[ty * total_w + tx];
                    if (v > *dst) *dst = v;
                }
            }
            stbtt_FreeBitmap(bmp, NULL);
        }

        pen_x += (float)adv * scale;
        prev_glyph = g;
        glyph_count++;
        if ((int)pen_x >= total_w - pad) break;
    }

    /* Convert alpha mask to RGBA8888 (white glyphs, optionally with crisp cinema outline+shadow) */
    uint32_t *rgba = (uint32_t *)calloc((size_t)total_w * (size_t)tex_h, sizeof(uint32_t));
    if (!rgba) {
        free(alpha_buf);
        return NULL;
    }

    if (shadow) {
        int rad = (px_size >= 48) ? 3 : 2;
        unsigned char *tmp_buf = (unsigned char *)calloc((size_t)total_w * (size_t)tex_h, 1);
        if (!tmp_buf) {
            free(rgba);
            free(alpha_buf);
            return NULL;
        }
        /* Separable 2-pass max-filter: horizontal alpha_buf -> tmp_buf */
        for (int y = 0; y < tex_h; y++) {
            const unsigned char *src_row = alpha_buf + (size_t)y * (size_t)total_w;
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
            for (int x = 0; x < total_w; x++) {
                unsigned char fg = alpha_buf[(size_t)y * (size_t)total_w + (size_t)x];
                unsigned char sh = 0;
                for (int sy = y0; sy <= y1; sy++) {
                    unsigned char v = tmp_buf[(size_t)sy * (size_t)total_w + (size_t)x];
                    if (v > sh) sh = v;
                }
                if (y >= rad + 1) {
                    unsigned char v = alpha_buf[(size_t)(y - (rad + 1)) * (size_t)total_w + (size_t)x];
                    if (v > sh) sh = v;
                }
                sh = (unsigned char)((sh * 230U) / 255U);

                unsigned char out_a = fg > sh ? fg : sh;
                if (out_a == 0) continue;
                unsigned char rgb = (unsigned char)((fg * 255U) / out_a);
                rgba[(size_t)y * (size_t)total_w + (size_t)x] = ((uint32_t)out_a << 24) |
                                                                ((uint32_t)rgb << 16) |
                                                                ((uint32_t)rgb << 8) |
                                                                (uint32_t)rgb;
            }
        }
        free(tmp_buf);
    } else {
        for (int i = 0; i < total_w * tex_h; i++) {
            unsigned char a = alpha_buf[i];
            if (a) {
                rgba[i] = ((uint32_t)a << 24) | 0x00FFFFFFU;
            }
        }
    }
    free(alpha_buf);

    SDL_Texture *tex = SDL_CreateTexture(te->ren, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, total_w, tex_h);
    if (tex) {
        SDL_UpdateTexture(tex, NULL, rgba, total_w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    free(rgba);
    *out_w = total_w;
    *out_h = tex_h;
    *out_vtop = vtop;
    *out_vmid = vmid;
    *out_line_h = line_h;
    return tex;
}

static void utf8_snap_truncated(char *buf, size_t buf_size) {
    if (!buf || buf_size < 2) return;
    size_t len = buf_size - 1;
    size_t i = len;
    while (i > 0 && ((unsigned char)buf[i - 1] & 0xC0) == 0x80) {
        i--;
    }
    if (i == 0) {
        buf[0] = '\0';
        return;
    }
    unsigned char lead = (unsigned char)buf[i - 1];
    size_t seq_len = len - (i - 1);
    size_t expected = 1;
    if ((lead & 0x80) == 0) expected = 1;
    else if ((lead & 0xE0) == 0xC0) expected = 2;
    else if ((lead & 0xF0) == 0xE0) expected = 3;
    else if ((lead & 0xF8) == 0xF0) expected = 4;
    else {
        buf[i - 1] = '\0';
        return;
    }
    if (seq_len < expected) {
        buf[i - 1] = '\0';
    }
}

static int text_draw_internal(TextEngine *te, const char *utf8, int x, int y_or_cy,
                              int px_size, TextWeight weight, SDL_Color color,
                              TextAlign align, int max_width, int shadow, int center_y) {
    if (!te || !utf8 || !*utf8) return 0;

    char key[TEXT_KEY_MAX];
    int klen = snprintf(key, sizeof(key), "%d|%d|%d|%s", px_size, (int)weight, shadow ? 1 : 0, utf8);
    if (klen >= (int)sizeof(key)) {
        utf8_snap_truncated(key, sizeof(key));
    }
    uint64_t h = fnv1a_hash(key);

    te->clock++;
    int found = -1;
    int empty_slot = -1;
    int lru_slot = 0;
    uint64_t lru_time = UINT64_MAX;

    for (int i = 0; i < TEXT_CACHE_SLOTS; i++) {
        TextCacheEntry *e = &te->cache[i];
        if (e->in_use && e->hash == h && strcmp(e->key, key) == 0) {
            found = i;
            break;
        }
        if (!e->in_use && empty_slot < 0) empty_slot = i;
        if (e->in_use && e->last_used < lru_time) {
            lru_time = e->last_used;
            lru_slot = i;
        }
    }

    TextCacheEntry *entry = NULL;
    if (found >= 0) {
        entry = &te->cache[found];
    } else {
        char visual[640];
        arabic_shape_line_utf8(utf8, visual, sizeof(visual));
        if (!visual[0]) return 0;

        int slot = (empty_slot >= 0) ? empty_slot : lru_slot;
        entry = &te->cache[slot];
        if (entry->tex) {
            SDL_DestroyTexture(entry->tex);
            entry->tex = NULL;
        }
        int tw = 0, th = 0, vtop = 0, vmid = 0, lh = 0;
        entry->tex = rasterize_line(te, visual, px_size, weight, shadow,
                                    &tw, &th, &vtop, &vmid, &lh);
        if (!entry->tex) {
            entry->in_use = 0;
            return 0;
        }
        snprintf(entry->key, sizeof(entry->key), "%s", key);
        entry->hash = h;
        entry->w = tw;
        entry->h = th;
        entry->visual_top = vtop;
        entry->visual_mid = vmid;
        entry->line_h = lh;
        entry->is_rtl = arabic_contains(utf8);
        entry->in_use = 1;
    }
    entry->last_used = te->clock;

    int draw_w = entry->w;
    SDL_Rect src = { 0, 0, entry->w, entry->h };
    if (max_width > 0 && draw_w > max_width) {
        if (entry->is_rtl) {
            src.x = entry->w - max_width;
        }
        src.w = max_width;
        draw_w = max_width;
    }

    int draw_x = x;
    if (align == TEXT_ALIGN_CENTER) draw_x = x - draw_w / 2;
    else if (align == TEXT_ALIGN_RIGHT) draw_x = x - draw_w;

    int draw_y = center_y ? (y_or_cy - entry->visual_mid) : (y_or_cy - entry->visual_top);

    SDL_Rect dst = { draw_x, draw_y, draw_w, entry->h };
    SDL_SetTextureColorMod(entry->tex, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(entry->tex, color.a);
    SDL_RenderCopy(te->ren, entry->tex, &src, &dst);
    return entry->line_h;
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
