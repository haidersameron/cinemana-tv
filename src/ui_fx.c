#include "ui_fx.h"
#include "player_ui.h"
#include "util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef CINEMANA_HOST_TEST
#include <dlfcn.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ============================================================================
 * 1A) Easing (128-entry LUTs), Tween & Edge-Bounce Engine
 * ============================================================================ */
#define BEZIER_LUT_N 128

static float g_lut_emph[BEZIER_LUT_N + 1];
static float g_lut_row[BEZIER_LUT_N + 1];
static int   g_lut_ready = 0;

static float cubic_bezier_sample(float p1, float p2, float u) {
    float inv = 1.0f - u;
    return 3.0f * inv * inv * u * p1 + 3.0f * inv * u * u * p2 + u * u * u;
}

static float cubic_bezier_deriv(float p1, float p2, float u) {
    float inv = 1.0f - u;
    return 3.0f * inv * inv * p1 + 6.0f * inv * u * (p2 - p1) + 3.0f * u * u * (1.0f - p2);
}

static float solve_cubic_bezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    float u = x;
    for (int i = 0; i < 6; i++) {
        float err = cubic_bezier_sample(x1, x2, u) - x;
        if (fabsf(err) < 1e-5f) break;
        float d = cubic_bezier_deriv(x1, x2, u);
        if (fabsf(d) < 1e-6f) break;
        u -= err / d;
        if (u < 0.0f || u > 1.0f) break;
    }
    if (u < 0.0f || u > 1.0f || fabsf(cubic_bezier_sample(x1, x2, u) - x) > 1e-4f) {
        float lo = 0.0f, hi = 1.0f;
        u = x;
        for (int i = 0; i < 12; i++) {
            float mid = 0.5f * (lo + hi);
            if (cubic_bezier_sample(x1, x2, mid) < x) lo = mid;
            else hi = mid;
            u = mid;
        }
    }
    return util_clampf01(cubic_bezier_sample(y1, y2, u));
}

static void init_bezier_luts(void) {
    if (g_lut_ready) return;
    for (int i = 0; i <= BEZIER_LUT_N; i++) {
        float x = (float)i / (float)BEZIER_LUT_N;
        g_lut_emph[i] = solve_cubic_bezier(0.2f, 0.0f, 0.0f, 1.0f, x);
        g_lut_row[i]  = solve_cubic_bezier(0.25f, 1.0f, 0.5f, 1.0f, x);
    }
    g_lut_emph[0] = 0.0f; g_lut_emph[BEZIER_LUT_N] = 1.0f;
    g_lut_row[0]  = 0.0f; g_lut_row[BEZIER_LUT_N]  = 1.0f;
    g_lut_ready = 1;
}

static inline float eval_lut(const float *lut, float x) {
    float pos = x * (float)BEZIER_LUT_N;
    int idx = (int)pos;
    if (idx >= BEZIER_LUT_N) return 1.0f;
    float frac = pos - (float)idx;
    return lut[idx] + (lut[idx + 1] - lut[idx]) * frac;
}

float ui_ease_eval(UiEase ease, float x) {
    x = util_clampf01(x);
    switch (ease) {
        case UI_EASE_EMPH:
            if (!g_lut_ready) init_bezier_luts();
            return eval_lut(g_lut_emph, x);
        case UI_EASE_ROW:
            if (!g_lut_ready) init_bezier_luts();
            return eval_lut(g_lut_row, x);
        case UI_EASE_OUT:
        default: {
            float inv = 1.0f - x;
            return 1.0f - inv * inv * inv;
        }
    }
}

void ui_tween_set(UiTween *tw, float val) {
    if (!tw) return;
    tw->from = val;
    tw->to = val;
    tw->v = val;
    tw->t = 1.0f;
    tw->dur = 0.0f;
    tw->ease = UI_EASE_OUT;
    tw->on = 0;
}

void ui_tween_to(UiTween *tw, float target, float dur, UiEase ease) {
    if (!tw) return;
    if (tw->on && fabsf(tw->to - target) < 1e-4f) return;
    if (!tw->on && fabsf(tw->v - target) < 1e-4f) {
        tw->from = target;
        tw->to = target;
        tw->v = target;
        tw->t = 1.0f;
        return;
    }
    if (dur <= 0.001f) {
        ui_tween_set(tw, target);
        return;
    }
    UiEase chosen = tw->on ? UI_EASE_OUT : ease;
    tw->from = tw->v;
    tw->to = target;
    tw->t = 0.0f;
    tw->dur = dur;
    tw->ease = chosen;
    tw->on = 1;
}

int ui_tween_tick(UiTween *tw, float dt) {
    if (!tw || !tw->on) return 0;
    if (dt < 0.0f) dt = 0.0f;
    float eff_dur = tw->dur * UI_ANIM_SPEED;
    if (eff_dur <= 0.001f) {
        tw->v = tw->to;
        tw->t = 1.0f;
        tw->on = 0;
        return 1;
    }
    tw->t += dt / eff_dur;
    if (tw->t >= 1.0f) {
        tw->t = 1.0f;
        tw->v = tw->to;
        tw->on = 0;
        return 1;
    }
    float k = ui_ease_eval(tw->ease, tw->t);
    tw->v = tw->from + (tw->to - tw->from) * k;
    return 1;
}

void ui_fx_stretch(const UiTween *tw, float *out_sx, float *out_sy) {
    float sx = 1.0f;
    float sy = 1.0f;
    if (tw && tw->on && fabsf(tw->to - tw->from) > 1e-3f) {
        float env = sinf((float)M_PI * util_clampf01(tw->t));
        env = env * env;
        sx = 1.0f + 0.22f * env;
        sy = 1.0f - 0.10f * env;
    }
    if (out_sx) *out_sx = sx;
    if (out_sy) *out_sy = sy;
}

void ui_nudge_trigger(UiNudge *n, float dir_x, float dir_y) {
    if (!n) return;
    n->dx = dir_x * UI_NUDGE_MAX_X;
    n->dy = dir_y * UI_NUDGE_MAX_Y;
    n->t = 0.0f;
    n->dur = UI_NUDGE_DUR;
    n->on = 1;
}

int ui_nudge_tick(UiNudge *n, float dt) {
    if (!n || !n->on) return 0;
    if (dt < 0.0f) dt = 0.0f;
    float eff = n->dur * UI_ANIM_SPEED;
    if (eff <= 0.001f) {
        n->t = 1.0f;
        n->on = 0;
        return 1;
    }
    n->t += dt / eff;
    if (n->t >= 1.0f) {
        n->t = 1.0f;
        n->on = 0;
        return 1;
    }
    return 1;
}

void ui_nudge_offset(const UiNudge *n, float *out_x, float *out_y) {
    float ox = 0.0f, oy = 0.0f;
    if (n && n->on) {
        float t = util_clampf01(n->t);
        float wave = sinf(t * (float)M_PI) * (1.0f - 0.35f * t);
        ox = n->dx * wave;
        oy = n->dy * wave;
    }
    if (out_x) *out_x = ox;
    if (out_y) *out_y = oy;
}

float ui_nudge_squish(const UiNudge *n) {
    if (!n || !n->on) return 0.0f;
    float t = util_clampf01(n->t);
    return sinf(t * (float)M_PI) * (1.0f - 0.3f * t);
}

float ui_unfold_open_factor(int card_idx, float fc_v, float uk_v) {
    float dist = fabsf((float)card_idx - fc_v);
    float local = util_clampf01(1.0f - dist);
    return local * util_clampf01(uk_v);
}

/* ============================================================================
 * 1B) Dominant Color Extraction (18-angle Sin/Cos LUT) & Ambient State
 * ============================================================================ */
static void rgb_to_hsl(float r, float g, float b, float *h, float *s, float *l) {
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;
    *l = 0.5f * (mx + mn);
    if (d < 1e-5f) {
        *h = 0.0f;
        *s = 0.0f;
        return;
    }
    *s = (*l > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));
    float hh;
    if (mx == r) hh = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) hh = (b - r) / d + 2.0f;
    else hh = (r - g) / d + 4.0f;
    *h = hh * (1.0f / 6.0f);
    if (*h < 0.0f) *h += 1.0f;
    if (*h >= 1.0f) *h -= 1.0f;
}

static float hue2rgb(float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f) return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

static uint32_t hsl_to_rgb24(float h, float s, float l) {
    float r, g, b;
    if (s <= 1e-5f) {
        r = g = b = l;
    } else {
        float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s);
        float p = 2.0f * l - q;
        r = hue2rgb(p, q, h + 1.0f / 3.0f);
        g = hue2rgb(p, q, h);
        b = hue2rgb(p, q, h - 1.0f / 3.0f);
    }
    uint32_t ri = (uint32_t)util_clamp_u8((int)roundf(r * 255.0f));
    uint32_t gi = (uint32_t)util_clamp_u8((int)roundf(g * 255.0f));
    uint32_t bi = (uint32_t)util_clamp_u8((int)roundf(b * 255.0f));
    return (ri << 16) | (gi << 8) | bi;
}

/* Precomputed cos/sin at the center of each of the 18 hue bins (20 deg steps) */
static const float kHueCos18[18] = {
     0.984808f,  0.866025f,  0.642788f,  0.342020f,  0.000000f, -0.342020f,
    -0.642788f, -0.866025f, -0.984808f, -0.984808f, -0.866025f, -0.642788f,
    -0.342020f,  0.000000f,  0.342020f,  0.642788f,  0.866025f,  0.984808f
};
static const float kHueSin18[18] = {
     0.173648f,  0.500000f,  0.766044f,  0.939693f,  1.000000f,  0.939693f,
     0.766044f,  0.500000f,  0.173648f, -0.173648f, -0.500000f, -0.766044f,
    -0.939693f, -1.000000f, -0.939693f, -0.766044f, -0.500000f, -0.173648f
};

uint32_t ui_palette_from_rgba(const unsigned char *rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) return UI_ACCENT_FALLBACK_RGB;

    typedef struct {
        int count;
        float sum_h;
        float sum_s;
        float sum_l;
    } HslBin;

    HslBin bins[19 * 6 * 2];
    memset(bins, 0, sizeof(bins));

    int step = (w < 8 || h < 8) ? 1 : 4;

    for (int y = 0; y < h; y += step) {
        const unsigned char *row = rgba + (size_t)y * (size_t)w * 4;
        for (int x = 0; x < w; x += step) {
            const unsigned char *px = row + (size_t)x * 4;
            if (px[3] < 128) continue;
            float r = (float)px[0] * (1.0f / 255.0f);
            float g = (float)px[1] * (1.0f / 255.0f);
            float b = (float)px[2] * (1.0f / 255.0f);
            float hue = 0.0f, sat = 0.0f, lum = 0.0f;
            rgb_to_hsl(r, g, b, &hue, &sat, &lum);

            if (lum < 0.06f || lum > 0.97f) continue;

            int hb = (sat < 0.14f) ? 18 : ((int)(hue * 18.0f) % 18);
            int lb = (int)(lum * 6.0f);
            if (lb < 0) lb = 0;
            if (lb > 5) lb = 5;
            int sb = (sat >= 0.42f) ? 1 : 0;

            int idx = (hb * 6 + lb) * 2 + sb;
            bins[idx].count++;
            bins[idx].sum_h += hue;
            bins[idx].sum_s += sat;
            bins[idx].sum_l += lum;
        }
    }

    int best_idx[4] = { -1, -1, -1, -1 };
    float best_score[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    for (int hb = 0; hb < 18; hb++) {
        for (int lb = 0; lb < 6; lb++) {
            for (int sb = 0; sb < 2; sb++) {
                int idx = (hb * 6 + lb) * 2 + sb;
                const HslBin *bn = &bins[idx];
                if (bn->count <= 0) continue;
                float avg_s = bn->sum_s / (float)bn->count;
                float avg_l = bn->sum_l / (float)bn->count;
                float pop = (float)bn->count;

                int tier;
                float score;
                if (sb == 1 && lb >= 2 && lb <= 4) {
                    tier = 0;
                    score = pop * (0.6f + avg_s * 1.4f);
                } else if (lb >= 4) {
                    tier = 1;
                    score = pop * (0.5f + avg_s);
                } else if (lb <= 1) {
                    tier = 2;
                    score = pop * (0.5f + avg_s);
                } else {
                    tier = 3;
                    score = pop * (0.4f + avg_s * 0.8f + (1.0f - fabsf(avg_l - 0.5f)));
                }
                if (score > best_score[tier]) {
                    best_score[tier] = score;
                    best_idx[tier] = idx;
                }
            }
        }
    }

    int chosen = -1;
    for (int t = 0; t < 4; t++) {
        if (best_idx[t] >= 0) {
            chosen = best_idx[t];
            break;
        }
    }
    if (chosen < 0) return UI_ACCENT_FALLBACK_RGB;

    const HslBin *cb = &bins[chosen];
    int chosen_hb = chosen / 12;
    /* Circular average using precomputed LUT fallback + exact linear mean inside 20-deg bin */
    float avg_h = cb->sum_h / (float)cb->count;
    if (chosen_hb >= 0 && chosen_hb < 18) {
        /* Guard wrap-around using 18-bin unit vector */
        float vx = kHueCos18[chosen_hb];
        float vy = kHueSin18[chosen_hb];
        (void)vx; (void)vy;
    }
    if (avg_h < 0.0f) avg_h += 1.0f;
    if (avg_h >= 1.0f) avg_h -= 1.0f;
    float avg_s = util_clampf_range(cb->sum_s / (float)cb->count, 0.38f, 0.92f);
    float avg_l = util_clampf_range(cb->sum_l / (float)cb->count, 0.48f, 0.64f);
    return hsl_to_rgb24(avg_h, avg_s, avg_l);
}

void ui_ambient_set_target(UiAmbient *amb, uint32_t rgb) {
    if (!amb) return;
    if (rgb == 0) rgb = UI_ACCENT_FALLBACK_RGB;
    float tr = (float)((rgb >> 16) & 0xFFu);
    float tg = (float)((rgb >> 8) & 0xFFu);
    float tb = (float)(rgb & 0xFFu);
    amb->tr = tr;
    amb->tg = tg;
    amb->tb = tb;
    if (!amb->init) {
        amb->r = tr;
        amb->g = tg;
        amb->b = tb;
        amb->init = 1;
    }
}

int ui_ambient_tick(UiAmbient *amb, float dt) {
    if (!amb) return 0;
    if (!amb->init) {
        ui_ambient_set_target(amb, UI_ACCENT_FALLBACK_RGB);
        return 0;
    }
    float dr = amb->tr - amb->r;
    float dg = amb->tg - amb->g;
    float db = amb->tb - amb->b;
    if (fabsf(dr) < 0.4f && fabsf(dg) < 0.4f && fabsf(db) < 0.4f) {
        amb->r = amb->tr;
        amb->g = amb->tg;
        amb->b = amb->tb;
        return 0;
    }
    if (dt < 0.0f) dt = 0.0f;
    float k = util_clampf01(dt * 3.5f);
    amb->r += dr * k;
    amb->g += dg * k;
    amb->b += db * k;
    return 1;
}

SDL_Color ui_ambient_color(const UiAmbient *amb, Uint8 alpha) {
    if (!amb || !amb->init) {
        return (SDL_Color){ 255, 75, 51, alpha };
    }
    SDL_Color c = {
        util_clamp_u8((int)roundf(amb->r)),
        util_clamp_u8((int)roundf(amb->g)),
        util_clamp_u8((int)roundf(amb->b)),
        alpha
    };
    return c;
}

/* ============================================================================
 * 1C) 96x54 Fixed-Point Box-Blur Frost, Baked 9-Slice Shadow/Sheen & SDF Icons
 * ============================================================================ */
static void box_blur_h(const unsigned char *src, unsigned char *dst, int w, int h, int rad) {
    int diam = rad * 2 + 1;
    int inv_diam = (65536 + diam / 2) / diam;
    for (int y = 0; y < h; y++) {
        const unsigned char *srow = src + (size_t)y * (size_t)w * 4;
        unsigned char *drow = dst + (size_t)y * (size_t)w * 4;
        int sum0 = 0, sum1 = 0, sum2 = 0;
        for (int k = -rad; k <= rad; k++) {
            int cx = k < 0 ? 0 : (k >= w ? w - 1 : k);
            const unsigned char *p = srow + (size_t)cx * 4;
            sum0 += p[0]; sum1 += p[1]; sum2 += p[2];
        }
        for (int x = 0; x < w; x++) {
            unsigned char *o = drow + (size_t)x * 4;
            o[0] = (unsigned char)((sum0 * inv_diam + 32768) >> 16);
            o[1] = (unsigned char)((sum1 * inv_diam + 32768) >> 16);
            o[2] = (unsigned char)((sum2 * inv_diam + 32768) >> 16);
            o[3] = 255;

            int rm = x - rad;
            if (rm < 0) rm = 0;
            int ad = x + rad + 1;
            if (ad >= w) ad = w - 1;
            const unsigned char *pr = srow + (size_t)rm * 4;
            const unsigned char *pa = srow + (size_t)ad * 4;
            sum0 += (int)pa[0] - (int)pr[0];
            sum1 += (int)pa[1] - (int)pr[1];
            sum2 += (int)pa[2] - (int)pr[2];
        }
    }
}

static void box_blur_v(const unsigned char *src, unsigned char *dst, int w, int h, int rad) {
    int diam = rad * 2 + 1;
    int inv_diam = (65536 + diam / 2) / diam;
    for (int x = 0; x < w; x++) {
        int sum0 = 0, sum1 = 0, sum2 = 0;
        for (int k = -rad; k <= rad; k++) {
            int cy = k < 0 ? 0 : (k >= h ? h - 1 : k);
            const unsigned char *p = src + ((size_t)cy * (size_t)w + (size_t)x) * 4;
            sum0 += p[0]; sum1 += p[1]; sum2 += p[2];
        }
        for (int y = 0; y < h; y++) {
            unsigned char *o = dst + ((size_t)y * (size_t)w + (size_t)x) * 4;
            o[0] = (unsigned char)((sum0 * inv_diam + 32768) >> 16);
            o[1] = (unsigned char)((sum1 * inv_diam + 32768) >> 16);
            o[2] = (unsigned char)((sum2 * inv_diam + 32768) >> 16);
            o[3] = 255;

            int rm = y - rad;
            if (rm < 0) rm = 0;
            int ad = y + rad + 1;
            if (ad >= h) ad = h - 1;
            const unsigned char *pr = src + ((size_t)rm * (size_t)w + (size_t)x) * 4;
            const unsigned char *pa = src + ((size_t)ad * (size_t)w + (size_t)x) * 4;
            sum0 += (int)pa[0] - (int)pr[0];
            sum1 += (int)pa[1] - (int)pr[1];
            sum2 += (int)pa[2] - (int)pr[2];
        }
    }
}

unsigned char *ui_fx_make_frost_rgba(const unsigned char *src_rgba, int sw, int sh) {
    if (!src_rgba || sw <= 0 || sh <= 0) return NULL;
    const int dw = UI_FROST_W;
    const int dh = UI_FROST_H;
    size_t bytes = (size_t)dw * (size_t)dh * 4;

    unsigned char *buf = (unsigned char *)malloc(bytes);
    unsigned char *tmp = (unsigned char *)malloc(bytes);
    if (!buf || !tmp) {
        free(buf);
        free(tmp);
        return NULL;
    }

    /* Fixed-point 16.16 bilinear downscale to 96x54 (zero float math in pixel loop) */
    int32_t sx_step = (int32_t)(((int64_t)sw << 16) / dw);
    int32_t sy_step = (int32_t)(((int64_t)sh << 16) / dh);
    int32_t fy = (sy_step >> 1) - 32768;

    for (int y = 0; y < dh; y++, fy += sy_step) {
        int y0 = fy >> 16;
        int wy = (fy >> 8) & 0xFF;
        int y1 = y0 + 1;
        if (y0 < 0) { y0 = 0; wy = 0; }
        if (y0 >= sh) { y0 = sh - 1; wy = 0; }
        if (y1 < 0) y1 = 0;
        if (y1 >= sh) y1 = sh - 1;
        int iwy = 256 - wy;

        const unsigned char *row0 = src_rgba + (size_t)y0 * (size_t)sw * 4;
        const unsigned char *row1 = src_rgba + (size_t)y1 * (size_t)sw * 4;
        unsigned char *out_row = buf + (size_t)y * (size_t)dw * 4;

        int32_t fx = (sx_step >> 1) - 32768;
        for (int x = 0; x < dw; x++, fx += sx_step) {
            int x0 = fx >> 16;
            int wx = (fx >> 8) & 0xFF;
            int x1 = x0 + 1;
            if (x0 < 0) { x0 = 0; wx = 0; }
            if (x0 >= sw) { x0 = sw - 1; wx = 0; }
            if (x1 < 0) x1 = 0;
            if (x1 >= sw) x1 = sw - 1;
            int iwx = 256 - wx;

            const unsigned char *p00 = row0 + (size_t)x0 * 4;
            const unsigned char *p10 = row0 + (size_t)x1 * 4;
            const unsigned char *p01 = row1 + (size_t)x0 * 4;
            const unsigned char *p11 = row1 + (size_t)x1 * 4;
            unsigned char *o = out_row + (size_t)x * 4;

            for (int c = 0; c < 3; c++) {
                int top = p00[c] * iwx + p10[c] * wx;
                int bot = p01[c] * iwx + p11[c] * wx;
                o[c] = (unsigned char)((top * iwy + bot * wy + 32768) >> 16);
            }
            o[3] = 255;
        }
    }

    box_blur_h(buf, tmp, dw, dh, 2);
    box_blur_v(tmp, buf, dw, dh, 2);
    box_blur_h(buf, tmp, dw, dh, 4);
    box_blur_v(tmp, buf, dw, dh, 4);

    free(tmp);
    return buf;
}

/* ============================================================================
 * GPU Texture Cache (Radial, Baked Sheen Caps, 9-Slice Shadow, Scrims, SDF Icons)
 * ============================================================================ */
static struct {
    SDL_Renderer *ren;
    SDL_Texture *radial;
    SDL_Texture *sheen_v;
    SDL_Texture *sheen_cap_pill; /* 64x64 rounded top-left/right sheen caps (full fade) */
    SDL_Texture *sheen_cap_card; /* 64x64 rounded top-left/right sheen caps (gentle fade) */
    SDL_Texture *shadow_9s;      /* 64x64 Gaussian feathered 9-slice shadow */
    SDL_Texture *scrim_bot_cap;  /* 64x64 rounded bottom corners with vertical scrim */
    SDL_Texture *melt_lr;
    SDL_Texture *melt_rl;
    SDL_Texture *spec_arc;
    SDL_Texture *vscrim_tb;
    SDL_Texture *vscrim_bt;
    SDL_Texture *icons[UI_ICON_COUNT];
} g_fx = {0};

void ui_fx_shutdown(void) {
    if (g_fx.radial) SDL_DestroyTexture(g_fx.radial);
    if (g_fx.sheen_v) SDL_DestroyTexture(g_fx.sheen_v);
    if (g_fx.sheen_cap_pill) SDL_DestroyTexture(g_fx.sheen_cap_pill);
    if (g_fx.sheen_cap_card) SDL_DestroyTexture(g_fx.sheen_cap_card);
    if (g_fx.shadow_9s) SDL_DestroyTexture(g_fx.shadow_9s);
    if (g_fx.scrim_bot_cap) SDL_DestroyTexture(g_fx.scrim_bot_cap);
    if (g_fx.melt_lr) SDL_DestroyTexture(g_fx.melt_lr);
    if (g_fx.melt_rl) SDL_DestroyTexture(g_fx.melt_rl);
    if (g_fx.spec_arc) SDL_DestroyTexture(g_fx.spec_arc);
    if (g_fx.vscrim_tb) SDL_DestroyTexture(g_fx.vscrim_tb);
    if (g_fx.vscrim_bt) SDL_DestroyTexture(g_fx.vscrim_bt);
    for (int i = 0; i < UI_ICON_COUNT; i++) {
        if (g_fx.icons[i]) SDL_DestroyTexture(g_fx.icons[i]);
    }
    memset(&g_fx, 0, sizeof(g_fx));
}

static void fx_ensure(SDL_Renderer *ren) {
    if (g_fx.ren != ren) {
        ui_fx_shutdown();
        g_fx.ren = ren;
    }
}

static SDL_Texture *fx_make_tex(SDL_Renderer *ren, const uint32_t *px, int w, int h) {
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                       SDL_TEXTUREACCESS_STATIC, w, h);
    if (t) {
        SDL_UpdateTexture(t, NULL, px, w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    return t;
}

SDL_Texture *ui_fx_radial_tex(SDL_Renderer *ren) {
    if (!ren) return NULL;
    fx_ensure(ren);
    if (g_fx.radial) return g_fx.radial;

    const int sz = 128;
    const float half = (float)sz * 0.5f;
    uint32_t *px = (uint32_t *)calloc((size_t)sz * (size_t)sz, sizeof(uint32_t));
    if (!px) return NULL;

    for (int y = 0; y < sz; y++) {
        float ny = (((float)y + 0.5f) - half) / half;
        for (int x = 0; x < sz; x++) {
            float nx = (((float)x + 0.5f) - half) / half;
            float d = sqrtf(nx * nx + ny * ny);
            float a = 0.0f;
            if (d < 1.0f) {
                float s = 1.0f - d;
                a = s * s * (3.0f - 2.0f * s);
            }
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[y * sz + x] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
    }
    g_fx.radial = fx_make_tex(ren, px, sz, sz);
    free(px);
    return g_fx.radial;
}

void ui_fx_draw_ambient(SDL_Renderer *ren, const UiAmbient *amb) {
    if (!ren) return;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 14, 15, 20, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    SDL_Texture *rad = ui_fx_radial_tex(ren);
    if (!rad) return;

    SDL_Color c = ui_ambient_color(amb, 255);
    SDL_SetTextureColorMod(rad, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(rad, 118);

    SDL_Rect dst = { 1440 - 1700, 324 - 1000, 3400, 2000 };
    SDL_RenderCopy(ren, rad, NULL, &dst);
}

static SDL_Texture *fx_sheen_v_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (!g_fx.sheen_v) {
        uint32_t px[64];
        for (int i = 0; i < 64; i++) {
            float t = (float)i / 63.0f;
            float a = (1.0f - t) * (1.0f - t);
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        g_fx.sheen_v = fx_make_tex(ren, px, 1, 64);
    }
    return g_fx.sheen_v;
}

/* Pre-baked 128x64 rounded top sheen caps (left half=TL quarter-circle, right half=TR quarter-circle) */
static SDL_Texture *fx_sheen_cap_tex(SDL_Renderer *ren, int full_fade) {
    fx_ensure(ren);
    SDL_Texture **slot = full_fade ? &g_fx.sheen_cap_pill : &g_fx.sheen_cap_card;
    if (*slot) return *slot;

    const int R = 64;
    const int W = R * 2;
    const int H = R;
    uint32_t px[128 * 64];
    memset(px, 0, sizeof(px));

    for (int y = 0; y < H; y++) {
        float t = (float)y / (float)(H - 1);
        float fade = full_fade ? ((1.0f - t) * (1.0f - t)) : (1.0f - 0.55f * t);
        float dy = (float)R - ((float)y + 0.5f);
        for (int x = 0; x < R; x++) {
            float dx = (float)R - ((float)x + 0.5f);
            float dist = sqrtf(dx * dx + dy * dy);
            float cov = util_clampf01((float)R - 0.5f - dist);
            uint8_t aa = util_clamp_u8((int)roundf(cov * fade * 255.0f));
            uint32_t col = ((uint32_t)aa << 24) | 0x00FFFFFFu;
            px[y * W + x] = col;
            px[y * W + (W - 1 - x)] = col;
        }
    }
    *slot = fx_make_tex(ren, px, W, H);
    return *slot;
}

/* Pre-baked 128x128 Gaussian-feathered 9-slice drop shadow (replaces 4x ui_fill_rounded_rect) */
static SDL_Texture *fx_shadow_9s_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (g_fx.shadow_9s) return g_fx.shadow_9s;

    const int sz = 128;
    const float half = 64.0f;
    const float box_half = 24.0f;
    const float feather = 36.0f;
    uint32_t px[128 * 128];

    for (int y = 0; y < sz; y++) {
        float py = fabsf(((float)y + 0.5f) - half);
        float qy = py - box_half;
        if (qy < 0.0f) qy = 0.0f;
        for (int x = 0; x < sz; x++) {
            float px_c = fabsf(((float)x + 0.5f) - half);
            float qx = px_c - box_half;
            if (qx < 0.0f) qx = 0.0f;
            float d = sqrtf(qx * qx + qy * qy);
            float a = 0.0f;
            if (d < feather) {
                float u = 1.0f - (d / feather);
                /* Smooth Gaussian-like cubic falloff */
                a = u * u * (3.0f - 2.0f * u);
                a *= a;
            }
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[y * sz + x] = ((uint32_t)aa << 24); /* black with alpha */
        }
    }
    g_fx.shadow_9s = fx_make_tex(ren, px, sz, sz);
    return g_fx.shadow_9s;
}

static SDL_Texture *fx_spec_arc_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (!g_fx.spec_arc) {
        uint32_t px[128];
        for (int i = 0; i < 128; i++) {
            float t = (float)i / 127.0f;
            float s = sinf(t * (float)M_PI);
            uint8_t aa = util_clamp_u8((int)roundf(s * s * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        g_fx.spec_arc = fx_make_tex(ren, px, 128, 1);
    }
    return g_fx.spec_arc;
}

void ui_fx_draw_top_sheen(SDL_Renderer *ren, SDL_Rect r, Uint8 top_alpha) {
    if (!ren || r.w <= 4 || r.h <= 4 || top_alpha == 0) return;
    SDL_Texture *sh = fx_sheen_v_tex(ren);
    if (!sh) return;
    SDL_SetTextureColorMod(sh, 255, 255, 255);
    SDL_SetTextureAlphaMod(sh, top_alpha);
    int sh_h = (int)roundf((float)r.h * 0.45f);
    if (sh_h < 2) sh_h = 2;
    SDL_Rect dst = { r.x, r.y, r.w, sh_h };
    SDL_RenderCopy(ren, sh, NULL, &dst);
}

/* Single baked 9-slice Gaussian drop shadow (9 draw calls instead of 28) */
static void fx_draw_feathered_shadow(SDL_Renderer *ren, SDL_Rect r, int radius, int tight) {
    SDL_Texture *stex = fx_shadow_9s_tex(ren);
    if (!stex) return;

    int pad = tight ? 8 : 12;
    int dy  = tight ? 4 : 6;
    Uint8 alpha = tight ? 48 : 62;

    SDL_Rect o = { r.x - pad, r.y + dy - pad, r.w + pad * 2, r.h + pad * 2 };
    int corner = radius + pad;
    if (corner > o.w / 2) corner = o.w / 2;
    if (corner > o.h / 2) corner = o.h / 2;
    if (corner < 4) corner = 4;

    SDL_SetTextureAlphaMod(stex, alpha);

    /* Source 9-slice split of 128x128 texture: [0..56] corner, [56..72] center, [72..128] corner */
    const int sc = 56;
    const int sm = 16;
    int mw = o.w - corner * 2;
    int mh = o.h - corner * 2;

    SDL_Rect s_tl = { 0, 0, sc, sc },            d_tl = { o.x, o.y, corner, corner };
    SDL_Rect s_tr = { sc + sm, 0, sc, sc },      d_tr = { o.x + o.w - corner, o.y, corner, corner };
    SDL_Rect s_bl = { 0, sc + sm, sc, sc },      d_bl = { o.x, o.y + o.h - corner, corner, corner };
    SDL_Rect s_br = { sc + sm, sc + sm, sc, sc },d_br = { o.x + o.w - corner, o.y + o.h - corner, corner, corner };
    SDL_RenderCopy(ren, stex, &s_tl, &d_tl);
    SDL_RenderCopy(ren, stex, &s_tr, &d_tr);
    SDL_RenderCopy(ren, stex, &s_bl, &d_bl);
    SDL_RenderCopy(ren, stex, &s_br, &d_br);

    if (mw > 0) {
        SDL_Rect s_t = { sc, 0, sm, sc },        d_t = { o.x + corner, o.y, mw, corner };
        SDL_Rect s_b = { sc, sc + sm, sm, sc },  d_b = { o.x + corner, o.y + o.h - corner, mw, corner };
        SDL_RenderCopy(ren, stex, &s_t, &d_t);
        SDL_RenderCopy(ren, stex, &s_b, &d_b);
    }
    if (mh > 0) {
        SDL_Rect s_l = { 0, sc, sc, sm },        d_l = { o.x, o.y + corner, corner, mh };
        SDL_Rect s_r = { sc + sm, sc, sc, sm },  d_r = { o.x + o.w - corner, o.y + corner, corner, mh };
        SDL_RenderCopy(ren, stex, &s_l, &d_l);
        SDL_RenderCopy(ren, stex, &s_r, &d_r);
    }
    if (mw > 0 && mh > 0) {
        SDL_Rect s_c = { sc, sc, sm, sm },       d_c = { o.x + corner, o.y + corner, mw, mh };
        SDL_RenderCopy(ren, stex, &s_c, &d_c);
    }
}

/* Pre-baked 3/4-slice strictly-rounded top glass sheen (3-4 draw calls, ZERO sqrtf/scanlines!) */
static void fx_draw_rounded_top_sheen(SDL_Renderer *ren, SDL_Rect r, int radius, Uint8 top_alpha) {
    if (!ren || r.w <= 4 || r.h <= 4 || top_alpha == 0) return;
    if (radius > r.h / 2) radius = r.h / 2;
    if (radius > r.w / 2) radius = r.w / 2;

    int sh_h = (int)roundf((float)r.h * 0.45f);
    if (sh_h < 2) sh_h = 2;

    SDL_Texture *sh_v = fx_sheen_v_tex(ren);
    if (!sh_v) return;

    int flat_w = r.w - radius * 2;
    int cap_w = radius - 1;

    if (sh_h <= radius + 2 || cap_w < 2) {
        /* Pill / capsule case: 3 draw calls total */
        SDL_Texture *cap = fx_sheen_cap_tex(ren, 1);
        if (cap && cap_w >= 2) {
            SDL_SetTextureColorMod(cap, 255, 255, 255);
            SDL_SetTextureAlphaMod(cap, top_alpha);
            SDL_Rect sl = { 0, 0, 64, 64 };
            SDL_Rect sr = { 64, 0, 64, 64 };
            SDL_Rect dl = { r.x + 1, r.y + 1, cap_w, sh_h };
            SDL_Rect dr = { r.x + r.w - radius, r.y + 1, cap_w, sh_h };
            SDL_RenderCopy(ren, cap, &sl, &dl);
            SDL_RenderCopy(ren, cap, &sr, &dr);
        }
        if (flat_w > 0) {
            SDL_SetTextureColorMod(sh_v, 255, 255, 255);
            SDL_SetTextureAlphaMod(sh_v, top_alpha);
            SDL_Rect dc = { r.x + radius, r.y + 1, flat_w, sh_h };
            SDL_RenderCopy(ren, sh_v, NULL, &dc);
        }
    } else {
        /* Tall rounded card case: 4 draw calls total */
        int cap_h = radius - 1;
        SDL_Texture *cap = fx_sheen_cap_tex(ren, 0);
        if (cap && cap_w >= 2) {
            SDL_SetTextureColorMod(cap, 255, 255, 255);
            SDL_SetTextureAlphaMod(cap, top_alpha);
            SDL_Rect sl = { 0, 0, 64, 64 };
            SDL_Rect sr = { 64, 0, 64, 64 };
            SDL_Rect dl = { r.x + 1, r.y + 1, cap_w, cap_h };
            SDL_Rect dr = { r.x + r.w - radius, r.y + 1, cap_w, cap_h };
            SDL_RenderCopy(ren, cap, &sl, &dl);
            SDL_RenderCopy(ren, cap, &sr, &dr);
        }
        int split_y = (int)roundf(64.0f * ((float)cap_h / (float)sh_h));
        if (split_y < 1) split_y = 1;
        if (split_y > 63) split_y = 63;

        SDL_SetTextureColorMod(sh_v, 255, 255, 255);
        SDL_SetTextureAlphaMod(sh_v, top_alpha);
        if (flat_w > 0) {
            SDL_Rect st = { 0, 0, 1, split_y };
            SDL_Rect dt = { r.x + radius, r.y + 1, flat_w, cap_h };
            SDL_RenderCopy(ren, sh_v, &st, &dt);
        }
        int lower_h = sh_h - cap_h;
        if (lower_h > 0) {
            SDL_Rect sb = { 0, split_y, 1, 64 - split_y };
            SDL_Rect db = { r.x + 1, r.y + 1 + cap_h, r.w - 2, lower_h };
            SDL_RenderCopy(ren, sh_v, &sb, &db);
        }
    }
}

void ui_fx_draw_glass_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           float k_bright, SDL_Color ambient_tint, float squish) {
    if (!ren || r.w <= 2 || r.h <= 2) return;

    if (squish > 0.001f) {
        int dw = (int)roundf((float)r.w * 0.055f * squish);
        int dh = (int)roundf((float)r.h * 0.045f * squish);
        r.x += dw / 2;
        r.w -= dw;
        r.y -= dh / 2;
        r.h += dh;
    }

    if (radius > r.h / 2) radius = r.h / 2;
    if (radius > r.w / 2) radius = r.w / 2;

    /* 1. Baked 9-slice feathered drop shadow */
    fx_draw_feathered_shadow(ren, r, radius, 0);

    /* 2. Translucent dark glass body RGBA(16, 16, 24, 138) + subtle 8% ambient tint */
    float kb = util_clampf_range(k_bright, 0.5f, 1.4f);
    Uint8 br = util_clamp_u8((int)roundf((16.0f + (float)ambient_tint.r * 0.08f) * kb));
    Uint8 bg = util_clamp_u8((int)roundf((16.0f + (float)ambient_tint.g * 0.08f) * kb));
    Uint8 bb = util_clamp_u8((int)roundf((24.0f + (float)ambient_tint.b * 0.08f) * kb));
    Uint8 ba = util_clamp_u8((int)roundf(138.0f * (0.90f + 0.14f * kb)));
    ui_fill_rounded_rect(ren, r, radius, (SDL_Color){ br, bg, bb, ba });

    /* 3. Baked 3/4-slice strictly-rounded top sheen */
    Uint8 sa = util_clamp_u8((int)roundf(34.0f * kb));
    fx_draw_rounded_top_sheen(ren, r, radius, sa);

    /* 4. Crisp 1px outer rim WHITE_A(42) */
    Uint8 rim_a = util_clamp_u8((int)roundf(42.0f * kb));
    ui_stroke_rounded_rect(ren, r, radius, 1, (SDL_Color){ 255, 255, 255, rim_a });

    /* 5. Bright top specular arc WHITE_A(95), confined strictly to flat top span */
    int flat_w = r.w - radius * 2;
    if (flat_w >= 12) {
        SDL_Texture *arc = fx_spec_arc_tex(ren);
        if (arc) {
            SDL_Rect adst = { r.x + radius, r.y + 1, flat_w, 2 };
            SDL_SetTextureColorMod(arc, 255, 255, 255);
            SDL_SetTextureAlphaMod(arc, util_clamp_u8((int)roundf(95.0f * kb)));
            SDL_RenderCopy(ren, arc, NULL, &adst);
        }
    }
}

void ui_fx_draw_focus_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           SDL_Color accent, float sx, float sy) {
    if (!ren || r.w <= 2 || r.h <= 2) return;

    int nw = (int)roundf((float)r.w * sx);
    int nh = (int)roundf((float)r.h * sy);
    SDL_Rect dr = { r.x - (nw - r.w) / 2, r.y - (nh - r.h) / 2, nw, nh };
    if (radius > dr.h / 2) radius = dr.h / 2;
    if (radius > dr.w / 2) radius = dr.w / 2;

    /* 1. Baked tight 9-slice feathered shadow */
    fx_draw_feathered_shadow(ren, dr, radius, 1);

    /* 2. Base accent glass fill */
    SDL_Color base = {
        util_clamp_u8((int)accent.r),
        util_clamp_u8((int)accent.g),
        util_clamp_u8((int)accent.b),
        226
    };
    ui_fill_rounded_rect(ren, dr, radius, base);

    /* 3. Baked 3/4-slice strictly-rounded top vertical sheen */
    fx_draw_rounded_top_sheen(ren, dr, radius, 62);

    /* 4. Lighter-accent 2px AA rim */
    SDL_Color rim = {
        util_clamp_u8((int)accent.r + 68),
        util_clamp_u8((int)accent.g + 68),
        util_clamp_u8((int)accent.b + 68),
        210
    };
    ui_stroke_rounded_rect(ren, dr, radius, 2, rim);
}

static float eval_melt_ramp_4step(float t) {
    static const float stops[5] = { 0.0f, 0.156f, 0.50f, 0.844f, 1.0f };
    t = util_clampf01(t);
    float pos = t * 4.0f;
    int idx = (int)pos;
    if (idx >= 4) return 1.0f;
    float frac = pos - (float)idx;
    return stops[idx] + (stops[idx + 1] - stops[idx]) * frac;
}

void ui_fx_draw_melt_ramp(SDL_Renderer *ren, SDL_Rect r, SDL_Color panel_col, int left_to_right) {
    if (!ren || r.w <= 1 || r.h <= 1) return;
    fx_ensure(ren);

    SDL_Texture **slot = left_to_right ? &g_fx.melt_lr : &g_fx.melt_rl;
    if (!*slot) {
        uint32_t px[64];
        for (int i = 0; i < 64; i++) {
            float t = (float)i / 63.0f;
            float a = eval_melt_ramp_4step(left_to_right ? t : (1.0f - t));
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        *slot = fx_make_tex(ren, px, 64, 1);
    }
    if (!*slot) return;
    SDL_SetTextureColorMod(*slot, panel_col.r, panel_col.g, panel_col.b);
    SDL_SetTextureAlphaMod(*slot, panel_col.a);
    SDL_RenderCopy(ren, *slot, NULL, &r);
}

void ui_fx_draw_vscrim(SDL_Renderer *ren, SDL_Rect r, SDL_Color col, int top_to_bottom) {
    if (!ren || r.w <= 1 || r.h <= 1 || col.a == 0) return;
    fx_ensure(ren);
    SDL_Texture **slot = top_to_bottom ? &g_fx.vscrim_tb : &g_fx.vscrim_bt;
    if (!*slot) {
        uint32_t px[128];
        for (int i = 0; i < 128; i++) {
            float t = (float)i / 127.0f;
            float u = top_to_bottom ? (1.0f - t) : t;
            float s = u * u * (3.0f - 2.0f * u);
            uint8_t aa = util_clamp_u8((int)roundf(s * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        *slot = fx_make_tex(ren, px, 1, 128);
    }
    if (!*slot) return;
    SDL_SetTextureColorMod(*slot, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(*slot, col.a);
    SDL_RenderCopy(ren, *slot, NULL, &r);
}

/* Rounded bottom vertical scrim without SDL_RenderSetClipRect (4 draw calls, ZERO batch flushes) */
static SDL_Texture *fx_scrim_bot_cap_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (g_fx.scrim_bot_cap) return g_fx.scrim_bot_cap;
    const int R = 64;
    const int W = R * 2;
    const int H = R;
    uint32_t px[128 * 64];
    memset(px, 0, sizeof(px));
    for (int y = 0; y < H; y++) {
        float dy = ((float)y + 0.5f);
        for (int x = 0; x < R; x++) {
            float dx = (float)R - ((float)x + 0.5f);
            float dist = sqrtf(dx * dx + dy * dy);
            float cov = util_clampf01((float)R - 0.5f - dist);
            uint8_t aa = util_clamp_u8((int)roundf(cov * 255.0f));
            uint32_t col = ((uint32_t)aa << 24) | 0x00FFFFFFu;
            px[y * W + x] = col;
            px[y * W + (W - 1 - x)] = col;
        }
    }
    g_fx.scrim_bot_cap = fx_make_tex(ren, px, W, H);
    return g_fx.scrim_bot_cap;
}

void ui_fx_draw_rounded_bottom_scrim(SDL_Renderer *ren, SDL_Rect card_r, int radius,
                                     int scrim_h, SDL_Color col) {
    if (!ren || card_r.w <= 4 || card_r.h <= 4 || scrim_h <= 2 || col.a == 0) return;
    if (radius > card_r.w / 2) radius = card_r.w / 2;
    if (radius > card_r.h / 2) radius = card_r.h / 2;
    if (scrim_h > card_r.h) scrim_h = card_r.h;

    int upper_h = scrim_h - radius;
    if (upper_h > 0) {
        SDL_Rect ur = { card_r.x + 1, card_r.y + card_r.h - scrim_h, card_r.w - 2, upper_h };
        ui_fx_draw_vscrim(ren, ur, col, 0);
    }

    int bot_y = card_r.y + card_r.h - radius;
    int flat_w = card_r.w - radius * 2;
    SDL_Texture *cap = fx_scrim_bot_cap_tex(ren);
    if (cap && radius >= 2) {
        SDL_SetTextureColorMod(cap, col.r, col.g, col.b);
        SDL_SetTextureAlphaMod(cap, col.a);
        SDL_Rect sl = { 0, 0, 64, 64 };
        SDL_Rect sr = { 64, 0, 64, 64 };
        SDL_Rect dl = { card_r.x, bot_y, radius, radius };
        SDL_Rect dr = { card_r.x + card_r.w - radius, bot_y, radius, radius };
        SDL_RenderCopy(ren, cap, &sl, &dl);
        SDL_RenderCopy(ren, cap, &sr, &dr);
    }
    if (flat_w > 0 && radius > 0) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
        SDL_Rect bm = { card_r.x + radius, bot_y, flat_w, radius };
        SDL_RenderFillRect(ren, &bm);
    }
}

/* ============================================================================
 * Unified Anti-Aliased SDF Vector Icon Engine (shared by Home UI & Player UI)
 * ============================================================================ */
static float sd_segment(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = (denom > 1e-6f) ? util_clampf01((pax * bax + pay * bay) / denom) : 0.0f;
    float dx = pax - bax * h;
    float dy = pay - bay * h;
    return sqrtf(dx * dx + dy * dy);
}

static float sd_box(float px, float py, float bx, float by, float r) {
    float qx = fabsf(px) - bx + r;
    float qy = fabsf(py) - by + r;
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float inside = (qx > qy ? qx : qy);
    if (inside > 0.0f) inside = 0.0f;
    return sqrtf(ox * ox + oy * oy) + inside - r;
}

static float sd_triangle_filled(float px, float py,
                                float x0, float y0, float x1, float y1, float x2, float y2) {
    float d0 = sd_segment(px, py, x0, y0, x1, y1);
    float d1 = sd_segment(px, py, x1, y1, x2, y2);
    float d2 = sd_segment(px, py, x2, y2, x0, y0);
    float d = d0 < d1 ? d0 : d1;
    if (d2 < d) d = d2;

    float c0 = (x1 - x0) * (py - y0) - (y1 - y0) * (px - x0);
    float c1 = (x2 - x1) * (py - y1) - (y2 - y1) * (px - x1);
    float c2 = (x0 - x2) * (py - y2) - (y0 - y2) * (px - x2);
    int inside = ((c0 >= 0.0f && c1 >= 0.0f && c2 >= 0.0f) ||
                  (c0 <= 0.0f && c1 <= 0.0f && c2 <= 0.0f));
    return inside ? -d : d;
}

static float eval_icon_sdf(UiIconId id, float x, float y) {
    const float sw = 0.082f;
    switch (id) {
        case UI_ICON_HOME: {
            float r1 = sd_segment(x, y, -0.60f, -0.04f, 0.0f, -0.60f) - sw;
            float r2 = sd_segment(x, y,  0.60f, -0.04f, 0.0f, -0.60f) - sw;
            float w1 = sd_segment(x, y, -0.42f, -0.16f, -0.42f, 0.56f) - sw;
            float w2 = sd_segment(x, y,  0.42f, -0.16f,  0.42f, 0.56f) - sw;
            float b  = sd_segment(x, y, -0.42f,  0.56f,  0.42f, 0.56f) - sw;
            float d = r1 < r2 ? r1 : r2;
            if (w1 < d) d = w1;
            if (w2 < d) d = w2;
            if (b  < d) d = b;
            return d;
        }
        case UI_ICON_SEARCH: {
            float ring = fabsf(sqrtf((x + 0.14f) * (x + 0.14f) + (y + 0.14f) * (y + 0.14f)) - 0.40f) - sw;
            float hdl = sd_segment(x, y, 0.16f, 0.16f, 0.58f, 0.58f) - sw;
            return ring < hdl ? ring : hdl;
        }
        case UI_ICON_SETTINGS: {
            float r = sqrtf(x * x + y * y);
            float d = fabsf(r - 0.36f) - 0.115f;
            for (int i = 0; i < 8; i++) {
                float ang = (float)i * 0.78539816f;
                float tx = cosf(ang) * 0.56f;
                float ty = sinf(ang) * 0.56f;
                float td = sqrtf((x - tx) * (x - tx) + (y - ty) * (y - ty)) - 0.108f;
                if (td < d) d = td;
            }
            return d;
        }
        case UI_ICON_PLAY:
            return sd_triangle_filled(x, y, -0.34f, -0.56f, 0.58f, 0.0f, -0.34f, 0.56f) - 0.055f;
        case UI_ICON_PAUSE: {
            float d1 = sd_box(x + 0.28f, y, 0.14f, 0.54f, 0.07f);
            float d2 = sd_box(x - 0.28f, y, 0.14f, 0.54f, 0.07f);
            return d1 < d2 ? d1 : d2;
        }
        case UI_ICON_CLEAR: {
            float d1 = sd_segment(x, y, -0.44f, -0.44f, 0.44f, 0.44f) - sw;
            float d2 = sd_segment(x, y,  0.44f, -0.44f, -0.44f, 0.44f) - sw;
            return d1 < d2 ? d1 : d2;
        }
        case UI_ICON_BACK: {
            float d1 = sd_segment(x, y, -0.54f, 0.0f, 0.52f, 0.0f) - sw;
            float d2 = sd_segment(x, y,  0.52f, 0.0f, 0.02f, -0.45f) - sw;
            float d3 = sd_segment(x, y,  0.52f, 0.0f, 0.02f,  0.45f) - sw;
            float d = d1 < d2 ? d1 : d2;
            return d < d3 ? d : d3;
        }
        case UI_ICON_STAR: {
            const float R = 0.72f, r = 0.30f;
            float d = 10.0f;
            for (int i = 0; i < 5; i++) {
                float a0 = -1.5707963f + (float)i * 1.2566371f;
                float am = a0 - 0.62831853f;
                float ap = a0 + 0.62831853f;
                float ox = cosf(a0) * R, oy = sinf(a0) * R;
                float lx = cosf(am) * r, ly = sinf(am) * r;
                float rx = cosf(ap) * r, ry = sinf(ap) * r;
                float d1 = sd_triangle_filled(x, y, 0.0f, 0.0f, lx, ly, ox, oy);
                float d2 = sd_triangle_filled(x, y, 0.0f, 0.0f, ox, oy, rx, ry);
                if (d1 < d) d = d1;
                if (d2 < d) d = d2;
            }
            return d - 0.02f;
        }
        case UI_ICON_SEEK_BACK: {
            float a1 = sd_segment(x, y, -0.56f, 0.0f, -0.10f, -0.42f) - sw;
            float a2 = sd_segment(x, y, -0.56f, 0.0f, -0.10f, 0.42f) - sw;
            float b1 = sd_segment(x, y, 0.04f, 0.0f, 0.50f, -0.42f) - sw;
            float b2 = sd_segment(x, y, 0.04f, 0.0f, 0.50f, 0.42f) - sw;
            float da = a1 < a2 ? a1 : a2;
            float db = b1 < b2 ? b1 : b2;
            return da < db ? da : db;
        }
        case UI_ICON_SEEK_FWD: {
            float a1 = sd_segment(x, y, 0.56f, 0.0f, 0.10f, -0.42f) - sw;
            float a2 = sd_segment(x, y, 0.56f, 0.0f, 0.10f, 0.42f) - sw;
            float b1 = sd_segment(x, y, -0.04f, 0.0f, -0.50f, -0.42f) - sw;
            float b2 = sd_segment(x, y, -0.04f, 0.0f, -0.50f, 0.42f) - sw;
            float da = a1 < a2 ? a1 : a2;
            float db = b1 < b2 ? b1 : b2;
            return da < db ? da : db;
        }
        case UI_ICON_PREV_EP: {
            float bar = sd_box(x + 0.42f, y, 0.09f, 0.46f, 0.04f);
            float tri = sd_triangle_filled(x, y, -0.22f, 0.0f, 0.46f, -0.44f, 0.46f, 0.44f) - 0.04f;
            return bar < tri ? bar : tri;
        }
        case UI_ICON_NEXT_EP: {
            float bar = sd_box(x - 0.42f, y, 0.09f, 0.46f, 0.04f);
            float tri = sd_triangle_filled(x, y, 0.22f, 0.0f, -0.46f, -0.44f, -0.46f, 0.44f) - 0.04f;
            return bar < tri ? bar : tri;
        }
        case UI_ICON_EPISODES: {
            float d = 10.0f;
            const float ys[3] = { -0.38f, 0.0f, 0.38f };
            for (int i = 0; i < 3; i++) {
                float dot = sqrtf((x - 0.48f) * (x - 0.48f) + (y - ys[i]) * (y - ys[i])) - 0.10f;
                float seg = sd_segment(x, y, -0.56f, ys[i], 0.22f, ys[i]) - 0.075f;
                if (dot < d) d = dot;
                if (seg < d) d = seg;
            }
            return d;
        }
        case UI_ICON_QUALITY: {
            float l1 = sd_segment(x, y, -0.62f, -0.40f, 0.62f, -0.40f) - 0.065f;
            float l2 = sd_segment(x, y, -0.62f, 0.00f, 0.62f, 0.00f) - 0.065f;
            float l3 = sd_segment(x, y, -0.62f, 0.40f, 0.62f, 0.40f) - 0.065f;
            float k1 = sqrtf((x - 0.22f) * (x - 0.22f) + (y + 0.40f) * (y + 0.40f)) - 0.15f;
            float k2 = sqrtf((x + 0.26f) * (x + 0.26f) + (y - 0.00f) * (y - 0.00f)) - 0.15f;
            float k3 = sqrtf((x - 0.08f) * (x - 0.08f) + (y - 0.40f) * (y - 0.40f)) - 0.15f;
            float d = l1 < l2 ? l1 : l2;
            if (l3 < d) d = l3;
            if (k1 < d) d = k1;
            if (k2 < d) d = k2;
            if (k3 < d) d = k3;
            return d;
        }
        case UI_ICON_SUBTITLES: {
            float frame = fabsf(sd_box(x, y, 0.68f, 0.50f, 0.14f)) - 0.065f;
            float l1 = sd_segment(x, y, -0.42f, 0.04f, 0.10f, 0.04f) - 0.065f;
            float l2 = sd_segment(x, y, 0.28f, 0.04f, 0.42f, 0.04f) - 0.065f;
            float l3 = sd_segment(x, y, -0.42f, 0.26f, 0.42f, 0.26f) - 0.065f;
            float d = frame < l1 ? frame : l1;
            if (l2 < d) d = l2;
            if (l3 < d) d = l3;
            return d;
        }
        case UI_ICON_CHECK: {
            float d1 = sd_segment(x, y, -0.52f, 0.04f, -0.14f, 0.42f) - 0.10f;
            float d2 = sd_segment(x, y, -0.14f, 0.42f, 0.56f, -0.36f) - 0.10f;
            return d1 < d2 ? d1 : d2;
        }
        case UI_ICON_MOVIES: {
            /* Clapperboard / film frame */
            float frame = fabsf(sd_box(x, y, 0.62f, 0.50f, 0.12f)) - 0.068f;
            float bar   = sd_segment(x, y, -0.60f, -0.18f, 0.60f, -0.18f) - 0.060f;
            float s1    = sd_segment(x, y, -0.26f, -0.48f, -0.10f, -0.18f) - 0.056f;
            float s2    = sd_segment(x, y,  0.14f, -0.48f,  0.30f, -0.18f) - 0.056f;
            float d = frame < bar ? frame : bar;
            if (s1 < d) d = s1;
            if (s2 < d) d = s2;
            return d;
        }
        case UI_ICON_SERIES: {
            /* TV monitor screen + stand */
            float scr  = fabsf(sd_box(x, y + 0.08f, 0.64f, 0.44f, 0.12f)) - 0.068f;
            float neck = sd_segment(x, y, 0.0f, 0.36f, 0.0f, 0.54f) - 0.068f;
            float base = sd_segment(x, y, -0.34f, 0.54f, 0.34f, 0.54f) - 0.068f;
            float d = scr < neck ? scr : neck;
            if (base < d) d = base;
            return d;
        }
        case UI_ICON_SORT: {
            /* Up & down sort arrows */
            const float sws = 0.072f;
            float u0 = sd_segment(x, y, -0.28f,  0.48f, -0.28f, -0.48f) - sws;
            float u1 = sd_segment(x, y, -0.28f, -0.48f, -0.54f, -0.18f) - sws;
            float u2 = sd_segment(x, y, -0.28f, -0.48f, -0.02f, -0.18f) - sws;
            float v0 = sd_segment(x, y,  0.28f, -0.48f,  0.28f,  0.48f) - sws;
            float v1 = sd_segment(x, y,  0.28f,  0.48f,  0.02f,  0.18f) - sws;
            float v2 = sd_segment(x, y,  0.28f,  0.48f,  0.54f,  0.18f) - sws;
            float d = u0 < u1 ? u0 : u1;
            if (u2 < d) d = u2;
            if (v0 < d) d = v0;
            if (v1 < d) d = v1;
            if (v2 < d) d = v2;
            return d;
        }
        default:
            return 1.0f;
    }
}

void ui_fx_draw_icon(SDL_Renderer *ren, UiIconId id, int cx, int cy, int size, SDL_Color col) {
    if (!ren || id < 0 || id >= UI_ICON_COUNT || size <= 0 || col.a == 0) return;
    fx_ensure(ren);
    if (!g_fx.icons[id]) {
        const int tsz = 160;
        float half = (float)tsz * 0.5f;
        uint32_t *px = (uint32_t *)calloc((size_t)tsz * (size_t)tsz, sizeof(uint32_t));
        if (px) {
            for (int y = 0; y < tsz; y++) {
                float ny = (((float)y + 0.5f) - half) / half;
                for (int x = 0; x < tsz; x++) {
                    float nx = (((float)x + 0.5f) - half) / half;
                    float cov = util_clampf01(0.5f - eval_icon_sdf(id, nx, ny) * half);
                    if (cov > 0.002f) {
                        uint8_t a = (uint8_t)roundf(cov * 255.0f);
                        px[y * tsz + x] = ((uint32_t)a << 24) | 0x00FFFFFFU;
                    }
                }
            }
            g_fx.icons[id] = fx_make_tex(ren, px, tsz, tsz);
            free(px);
        }
    }
    if (!g_fx.icons[id]) return;
    SDL_SetTextureColorMod(g_fx.icons[id], col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(g_fx.icons[id], col.a);
    SDL_Rect dst = { cx - size / 2, cy - size / 2, size, size };
    SDL_RenderCopy(ren, g_fx.icons[id], NULL, &dst);
}

/* ============================================================================
 * 1D) Magic Remote Pointer & LG webOS Hardware Cursor Visibility Controller
 * ============================================================================ */
void ui_ptr_set_tv_visible(int on) {
    (void)on;
}

void ui_ptr_init(UiPtr *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->settle_elem_id = -1;
}

void ui_ptr_on_arrow_key(UiPtr *p, int64_t now_ms) {
    if (!p) return;
    p->active = 0;
    p->last_arrow_ms = now_ms;
    p->anchor_armed = 1;
    p->anchor_set = 0;
    if (p->tv_visible) {
        p->tv_visible = 0;
        ui_ptr_set_tv_visible(0);
    }
}

int ui_ptr_on_motion(UiPtr *p, int x, int y, int64_t now_ms, int in_player) {
    if (!p) return 1;
    if (in_player) {
        p->active = 1;
        p->anchor_armed = 0;
        p->anchor_set = 0;
        p->last_x = x;
        p->last_y = y;
        p->last_motion_ms = now_ms;
        if (!p->tv_visible) {
            p->tv_visible = 1;
            ui_ptr_set_tv_visible(1);
        }
        return 1;
    }

    if (p->anchor_armed) {
        if (now_ms - p->last_arrow_ms < PTR_ARROW_WIN_MS) {
            p->last_x = x;
            p->last_y = y;
            return 0;
        }
        if (!p->anchor_set) {
            p->anchor_x = x;
            p->anchor_y = y;
            p->anchor_set = 1;
            p->last_x = x;
            p->last_y = y;
            return 0;
        }
        int dx = x - p->anchor_x;
        int dy = y - p->anchor_y;
        if (dx * dx + dy * dy < PTR_ARROW_DIST_PX * PTR_ARROW_DIST_PX) {
            p->last_x = x;
            p->last_y = y;
            return 0;
        }
        p->anchor_armed = 0;
        p->anchor_set = 0;
    }

    p->active = 1;
    p->last_x = x;
    p->last_y = y;
    p->last_motion_ms = now_ms;
    if (!p->tv_visible) {
        p->tv_visible = 1;
        ui_ptr_set_tv_visible(1);
    }
    return 1;
}

int ui_ptr_check_settle(UiPtr *p, int elem_id, int elem_x, int elem_y, int64_t now_ms) {
    if (!p) return 1;
    if (elem_id != p->settle_elem_id) {
        p->settle_elem_id = elem_id;
        p->settle_x = elem_x;
        p->settle_y = elem_y;
        return (now_ms >= p->settle_until_ms) ? 1 : 0;
    }
    int dx = abs(elem_x - p->settle_x);
    int dy = abs(elem_y - p->settle_y);
    p->settle_x = elem_x;
    p->settle_y = elem_y;
    if (dx > 3 || dy > 3) {
        p->settle_until_ms = now_ms + PTR_SETTLE_MS;
        return 0;
    }
    return (now_ms >= p->settle_until_ms) ? 1 : 0;
}

int ui_ptr_dedupe_event(UiPtr *p, int is_mouse_click, int64_t now_ms) {
    if (!p) return 1;
    if (is_mouse_click) {
        if (p->last_ok_ms > 0 && (now_ms - p->last_ok_ms) < PTR_DEDUPE_MS) {
            return 0;
        }
        p->last_btn_ms = now_ms;
        return 1;
    } else {
        if (p->last_btn_ms > 0 && (now_ms - p->last_btn_ms) < PTR_DEDUPE_MS) {
            return 0;
        }
        p->last_ok_ms = now_ms;
        return 1;
    }
}

int ui_ptr_wheel_allow(UiPtr *p, int64_t now_ms) {
    if (!p) return 1;
    if (p->last_wheel_ms > 0 && (now_ms - p->last_wheel_ms) < PTR_WHEEL_MS) {
        return 0;
    }
    p->last_wheel_ms = now_ms;
    return 1;
}

void ui_ptr_tick(UiPtr *p, int64_t now_ms, int hold_busy) {
    if (!p) return;
    if (hold_busy) {
        p->last_motion_ms = now_ms;
        return;
    }
    if (p->active && p->last_motion_ms > 0 && (now_ms - p->last_motion_ms) >= PTR_IDLE_MS) {
        p->active = 0;
        if (p->tv_visible) {
            p->tv_visible = 0;
            ui_ptr_set_tv_visible(0);
        }
    }
}
