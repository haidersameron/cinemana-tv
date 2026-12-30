#include "ui_fx.h"
#include "player_ui.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef CINEMANA_HOST_TEST
#include <dlfcn.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float clampf01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static float clampf_range(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static Uint8 clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (Uint8)v;
}

/* ============================================================================
 * 1A) Easing, Tween & Edge-Bounce Engine
 * ============================================================================ */
static float cubic_bezier_sample(float p1, float p2, float u) {
    float inv = 1.0f - u;
    return 3.0f * inv * inv * u * p1 + 3.0f * inv * u * u * p2 + u * u * u;
}

static float cubic_bezier_deriv(float p1, float p2, float u) {
    float inv = 1.0f - u;
    return 3.0f * inv * inv * p1 + 6.0f * inv * u * (p2 - p1) + 3.0f * u * u * (1.0f - p2);
}

static float eval_cubic_bezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;

    /* Solve B_x(u) = x using Newton-Raphson with safe bisection fallback */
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
    return clampf01(cubic_bezier_sample(y1, y2, u));
}

float ui_ease_eval(UiEase ease, float x) {
    x = clampf01(x);
    switch (ease) {
        case UI_EASE_EMPH:
            /* cubic-bezier(0.2, 0.0, 0.0, 1.0) */
            return eval_cubic_bezier(0.2f, 0.0f, 0.0f, 1.0f, x);
        case UI_EASE_ROW:
            /* cubic-bezier(0.25, 1.0, 0.5, 1.0) */
            return eval_cubic_bezier(0.25f, 1.0f, 0.5f, 1.0f, x);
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
    /* Adaptive rapid-press rule: mid-flight interruption switches to UI_EASE_OUT
     * so held/rapid D-pad keys stay fluid without stalling. */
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
        /* Peak velocity stretch mid-glide: +22% width, -10% height */
        float env = sinf((float)M_PI * clampf01(tw->t));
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
        float t = clampf01(n->t);
        /* Fast push out, soft damped rebound back to zero */
        float wave = sinf(t * (float)M_PI) * (1.0f - 0.35f * t);
        ox = n->dx * wave;
        oy = n->dy * wave;
    }
    if (out_x) *out_x = ox;
    if (out_y) *out_y = oy;
}

float ui_nudge_squish(const UiNudge *n) {
    if (!n || !n->on) return 0.0f;
    float t = clampf01(n->t);
    return sinf(t * (float)M_PI) * (1.0f - 0.3f * t);
}

float ui_unfold_open_factor(int card_idx, float fc_v, float uk_v) {
    float dist = fabsf((float)card_idx - fc_v);
    float local = clampf01(1.0f - dist);
    return local * clampf01(uk_v);
}

/* ============================================================================
 * 1B) Dominant Color Extraction (Compact HSL Histogram) & Ambient State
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
    *h = hh / 6.0f;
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
    uint32_t ri = (uint32_t)clamp_u8((int)roundf(r * 255.0f));
    uint32_t gi = (uint32_t)clamp_u8((int)roundf(g * 255.0f));
    uint32_t bi = (uint32_t)clamp_u8((int)roundf(b * 255.0f));
    return (ri << 16) | (gi << 8) | bi;
}

uint32_t ui_palette_from_rgba(const unsigned char *rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) return UI_ACCENT_FALLBACK_RGB;

    /* 18 hue buckets + 1 neutral bucket, 6 lightness levels, 2 saturation tiers */
    typedef struct {
        int count;
        float sum_h_cos;
        float sum_h_sin;
        float sum_s;
        float sum_l;
    } HslBin;

    HslBin bins[19 * 6 * 2];
    memset(bins, 0, sizeof(bins));

    int step = 4;
    if (w < 8 || h < 8) step = 1;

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
            float ang = hue * 2.0f * (float)M_PI;
            bins[idx].sum_h_cos += cosf(ang);
            bins[idx].sum_h_sin += sinf(ang);
            bins[idx].sum_s += sat;
            bins[idx].sum_l += lum;
        }
    }

    /* Swatch priority: 0=Vibrant, 1=Light, 2=Dark, 3=Muted */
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
                    tier = 0; /* Vibrant */
                    score = pop * (0.6f + avg_s * 1.4f);
                } else if (lb >= 4) {
                    tier = 1; /* Light */
                    score = pop * (0.5f + avg_s);
                } else if (lb <= 1) {
                    tier = 2; /* Dark */
                    score = pop * (0.5f + avg_s);
                } else {
                    tier = 3; /* Muted */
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
    float avg_ang = atan2f(cb->sum_h_sin, cb->sum_h_cos);
    float avg_h = avg_ang / (2.0f * (float)M_PI);
    if (avg_h < 0.0f) avg_h += 1.0f;
    float avg_s = clampf_range(cb->sum_s / (float)cb->count, 0.38f, 0.92f);
    float avg_l = clampf_range(cb->sum_l / (float)cb->count, 0.48f, 0.64f);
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

void ui_ambient_tick(UiAmbient *amb, float dt) {
    if (!amb) return;
    if (!amb->init) {
        ui_ambient_set_target(amb, UI_ACCENT_FALLBACK_RGB);
        return;
    }
    if (dt < 0.0f) dt = 0.0f;
    float k = clampf01(dt * 3.5f);
    amb->r += (amb->tr - amb->r) * k;
    amb->g += (amb->tg - amb->g) * k;
    amb->b += (amb->tb - amb->b) * k;
}

SDL_Color ui_ambient_color(const UiAmbient *amb, Uint8 alpha) {
    if (!amb || !amb->init) {
        return (SDL_Color){ 255, 75, 51, alpha };
    }
    SDL_Color c = {
        clamp_u8((int)roundf(amb->r)),
        clamp_u8((int)roundf(amb->g)),
        clamp_u8((int)roundf(amb->b)),
        alpha
    };
    return c;
}

/* ============================================================================
 * 1C) 96x54 CPU Separable Box-Blur Frost & SDL_Renderer Visual FX Primitives
 * ============================================================================ */
static void box_blur_h(const unsigned char *src, unsigned char *dst, int w, int h, int rad) {
    int diam = rad * 2 + 1;
    for (int y = 0; y < h; y++) {
        const unsigned char *srow = src + (size_t)y * (size_t)w * 4;
        unsigned char *drow = dst + (size_t)y * (size_t)w * 4;
        int sum[4] = { 0, 0, 0, 0 };
        for (int k = -rad; k <= rad; k++) {
            int cx = k < 0 ? 0 : (k >= w ? w - 1 : k);
            const unsigned char *p = srow + (size_t)cx * 4;
            sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2]; sum[3] += p[3];
        }
        for (int x = 0; x < w; x++) {
            unsigned char *o = drow + (size_t)x * 4;
            o[0] = (unsigned char)(sum[0] / diam);
            o[1] = (unsigned char)(sum[1] / diam);
            o[2] = (unsigned char)(sum[2] / diam);
            o[3] = 255;

            int rm = x - rad;
            if (rm < 0) rm = 0;
            int ad = x + rad + 1;
            if (ad >= w) ad = w - 1;
            const unsigned char *pr = srow + (size_t)rm * 4;
            const unsigned char *pa = srow + (size_t)ad * 4;
            sum[0] += (int)pa[0] - (int)pr[0];
            sum[1] += (int)pa[1] - (int)pr[1];
            sum[2] += (int)pa[2] - (int)pr[2];
            sum[3] += (int)pa[3] - (int)pr[3];
        }
    }
}

static void box_blur_v(const unsigned char *src, unsigned char *dst, int w, int h, int rad) {
    int diam = rad * 2 + 1;
    for (int x = 0; x < w; x++) {
        int sum[4] = { 0, 0, 0, 0 };
        for (int k = -rad; k <= rad; k++) {
            int cy = k < 0 ? 0 : (k >= h ? h - 1 : k);
            const unsigned char *p = src + ((size_t)cy * (size_t)w + (size_t)x) * 4;
            sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2]; sum[3] += p[3];
        }
        for (int y = 0; y < h; y++) {
            unsigned char *o = dst + ((size_t)y * (size_t)w + (size_t)x) * 4;
            o[0] = (unsigned char)(sum[0] / diam);
            o[1] = (unsigned char)(sum[1] / diam);
            o[2] = (unsigned char)(sum[2] / diam);
            o[3] = 255;

            int rm = y - rad;
            if (rm < 0) rm = 0;
            int ad = y + rad + 1;
            if (ad >= h) ad = h - 1;
            const unsigned char *pr = src + ((size_t)rm * (size_t)w + (size_t)x) * 4;
            const unsigned char *pa = src + ((size_t)ad * (size_t)w + (size_t)x) * 4;
            sum[0] += (int)pa[0] - (int)pr[0];
            sum[1] += (int)pa[1] - (int)pr[1];
            sum[2] += (int)pa[2] - (int)pr[2];
            sum[3] += (int)pa[3] - (int)pr[3];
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

    /* Fast bilinear downscale to 96x54 */
    float sx_r = (float)sw / (float)dw;
    float sy_r = (float)sh / (float)dh;
    for (int y = 0; y < dh; y++) {
        float fy = ((float)y + 0.5f) * sy_r - 0.5f;
        int y0 = (int)floorf(fy);
        int y1 = y0 + 1;
        float wy = fy - (float)y0;
        if (y0 < 0) y0 = 0;
        if (y0 >= sh) y0 = sh - 1;
        if (y1 < 0) y1 = 0;
        if (y1 >= sh) y1 = sh - 1;
        for (int x = 0; x < dw; x++) {
            float fx = ((float)x + 0.5f) * sx_r - 0.5f;
            int x0 = (int)floorf(fx);
            int x1 = x0 + 1;
            float wx = fx - (float)x0;
            if (x0 < 0) x0 = 0;
            if (x0 >= sw) x0 = sw - 1;
            if (x1 < 0) x1 = 0;
            if (x1 >= sw) x1 = sw - 1;

            const unsigned char *p00 = src_rgba + ((size_t)y0 * (size_t)sw + (size_t)x0) * 4;
            const unsigned char *p10 = src_rgba + ((size_t)y0 * (size_t)sw + (size_t)x1) * 4;
            const unsigned char *p01 = src_rgba + ((size_t)y1 * (size_t)sw + (size_t)x0) * 4;
            const unsigned char *p11 = src_rgba + ((size_t)y1 * (size_t)sw + (size_t)x1) * 4;
            unsigned char *o = buf + ((size_t)y * (size_t)dw + (size_t)x) * 4;

            for (int c = 0; c < 3; c++) {
                float top = (float)p00[c] * (1.0f - wx) + (float)p10[c] * wx;
                float bot = (float)p01[c] * (1.0f - wx) + (float)p11[c] * wx;
                o[c] = clamp_u8((int)(top * (1.0f - wy) + bot * wy + 0.5f));
            }
            o[3] = 255;
        }
    }

    /* Two fast separable box-blur passes: radius 2, then radius 4 */
    box_blur_h(buf, tmp, dw, dh, 2);
    box_blur_v(tmp, buf, dw, dh, 2);
    box_blur_h(buf, tmp, dw, dh, 4);
    box_blur_v(tmp, buf, dw, dh, 4);

    free(tmp);
    return buf;
}

static struct {
    SDL_Renderer *ren;
    SDL_Texture *radial;
    SDL_Texture *sheen_v;
    SDL_Texture *melt_lr;
    SDL_Texture *melt_rl;
    SDL_Texture *spec_arc;
    SDL_Texture *vscrim_tb;
    SDL_Texture *vscrim_bt;
} g_fx = {0};

void ui_fx_shutdown(void) {
    if (g_fx.radial) SDL_DestroyTexture(g_fx.radial);
    if (g_fx.sheen_v) SDL_DestroyTexture(g_fx.sheen_v);
    if (g_fx.melt_lr) SDL_DestroyTexture(g_fx.melt_lr);
    if (g_fx.melt_rl) SDL_DestroyTexture(g_fx.melt_rl);
    if (g_fx.spec_arc) SDL_DestroyTexture(g_fx.spec_arc);
    if (g_fx.vscrim_tb) SDL_DestroyTexture(g_fx.vscrim_tb);
    if (g_fx.vscrim_bt) SDL_DestroyTexture(g_fx.vscrim_bt);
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
            uint8_t aa = clamp_u8((int)roundf(a * 255.0f));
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
    SDL_SetRenderDrawColor(ren, 14, 15, 20, 255); /* #0E0F14 */
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    SDL_Texture *rad = ui_fx_radial_tex(ren);
    if (!rad) return;

    SDL_Color c = ui_ambient_color(amb, 255);
    SDL_SetTextureColorMod(rad, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(rad, 118); /* ~46% alpha */

    /* Stretched 3400x2000 radial glow centered at x=75% (1440 for Arabic RTL), y=30% (324) */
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
            uint8_t aa = clamp_u8((int)roundf(a * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        g_fx.sheen_v = fx_make_tex(ren, px, 1, 64);
    }
    return g_fx.sheen_v;
}

static SDL_Texture *fx_spec_arc_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (!g_fx.spec_arc) {
        uint32_t px[128];
        for (int i = 0; i < 128; i++) {
            float t = (float)i / 127.0f;
            float s = sinf(t * (float)M_PI);
            uint8_t aa = clamp_u8((int)roundf(s * s * 255.0f));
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

/* Smooth 4-layer concentric feathered drop shadow (eliminates sharp double-pill look) */
static void fx_draw_feathered_shadow(SDL_Renderer *ren, SDL_Rect r, int radius, int tight) {
    static const int k_wide_pad[4] = { 9, 6, 3, 1 };
    static const int k_wide_dy[4]  = { 6, 5, 4, 2 };
    static const Uint8 k_wide_a[4] = { 8, 11, 15, 20 };

    static const int k_tight_pad[4] = { 6, 4, 2, 1 };
    static const int k_tight_dy[4]  = { 4, 3, 2, 1 };
    static const Uint8 k_tight_a[4] = { 6, 9, 12, 16 };

    const int *pads = tight ? k_tight_pad : k_wide_pad;
    const int *dys  = tight ? k_tight_dy  : k_wide_dy;
    const Uint8 *as = tight ? k_tight_a   : k_wide_a;

    for (int i = 0; i < 4; i++) {
        int p = pads[i];
        int dy = dys[i];
        SDL_Rect sh = { r.x - p, r.y + dy - p, r.w + p * 2, r.h + p * 2 };
        ui_fill_rounded_rect(ren, sh, radius + p, (SDL_Color){ 0, 0, 0, as[i] });
    }
}

/* Strictly rounded top-half glass sheen: every scanline stays inside (radius - 1) */
static void fx_draw_rounded_top_sheen(SDL_Renderer *ren, SDL_Rect r, int radius, Uint8 top_alpha) {
    if (!ren || r.w <= 4 || r.h <= 4 || top_alpha == 0) return;
    if (radius > r.h / 2) radius = r.h / 2;
    if (radius > r.w / 2) radius = r.w / 2;

    int sh_h = (int)roundf((float)r.h * 0.45f);
    if (sh_h < 2) sh_h = 2;

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    float inner_r = (float)radius - 1.0f;
    float denom = (sh_h > 2) ? (float)(sh_h - 2) : 1.0f;

    for (int dy = 1; dy < sh_h; dy++) {
        int x0 = 1;
        if (dy < radius && radius > 1) {
            float ry = (float)radius - (float)dy;
            if (ry >= inner_r) {
                x0 = radius;
            } else {
                float chord = sqrtf(inner_r * inner_r - ry * ry);
                x0 = (int)ceilf((float)radius - chord);
                if (x0 < 1) x0 = 1;
            }
        }
        int sw = r.w - x0 * 2;
        if (sw <= 0) continue;

        float t = clampf01((float)(dy - 1) / denom);
        float fade = (1.0f - t) * (1.0f - t);
        Uint8 a = clamp_u8((int)roundf((float)top_alpha * fade));
        if (a == 0) continue;

        SDL_SetRenderDrawColor(ren, 255, 255, 255, a);
        SDL_Rect row = { r.x + x0, r.y + dy, sw, 1 };
        SDL_RenderFillRect(ren, &row);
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

    /* 1. Smooth 4-layer feathered drop shadow */
    fx_draw_feathered_shadow(ren, r, radius, 0);

    /* 2. Translucent dark glass body RGBA(16, 16, 24, 138) + subtle 8% ambient tint */
    float kb = clampf_range(k_bright, 0.5f, 1.4f);
    Uint8 br = clamp_u8((int)roundf((16.0f + (float)ambient_tint.r * 0.08f) * kb));
    Uint8 bg = clamp_u8((int)roundf((16.0f + (float)ambient_tint.g * 0.08f) * kb));
    Uint8 bb = clamp_u8((int)roundf((24.0f + (float)ambient_tint.b * 0.08f) * kb));
    Uint8 ba = clamp_u8((int)roundf(138.0f * (0.90f + 0.14f * kb)));
    ui_fill_rounded_rect(ren, r, radius, (SDL_Color){ br, bg, bb, ba });

    /* 3. Strictly-rounded top sheen gradient (top 45%, zero corner/circle bleed) */
    Uint8 sa = clamp_u8((int)roundf(34.0f * kb));
    fx_draw_rounded_top_sheen(ren, r, radius, sa);

    /* 4. Crisp 1px outer rim WHITE_A(42) */
    Uint8 rim_a = clamp_u8((int)roundf(42.0f * kb));
    ui_stroke_rounded_rect(ren, r, radius, 1, (SDL_Color){ 255, 255, 255, rim_a });

    /* 5. Bright top specular arc WHITE_A(95), confined strictly to flat top span */
    int flat_w = r.w - radius * 2;
    if (flat_w >= 12) {
        SDL_Texture *arc = fx_spec_arc_tex(ren);
        if (arc) {
            SDL_Rect adst = { r.x + radius, r.y + 1, flat_w, 2 };
            SDL_SetTextureColorMod(arc, 255, 255, 255);
            SDL_SetTextureAlphaMod(arc, clamp_u8((int)roundf(95.0f * kb)));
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

    /* 1. Soft tight 4-layer feathered shadow for elevation */
    fx_draw_feathered_shadow(ren, dr, radius, 1);

    /* 2. Base accent glass fill */
    SDL_Color base = {
        clamp_u8((int)accent.r),
        clamp_u8((int)accent.g),
        clamp_u8((int)accent.b),
        226
    };
    ui_fill_rounded_rect(ren, dr, radius, base);

    /* 3. Strictly-rounded top vertical sheen (zero corner/circle protrusion) */
    fx_draw_rounded_top_sheen(ren, dr, radius, 62);

    /* 4. Lighter-accent ~1.5px rim (rendered cleanly as 2px AA stroke) */
    SDL_Color rim = {
        clamp_u8((int)accent.r + 68),
        clamp_u8((int)accent.g + 68),
        clamp_u8((int)accent.b + 68),
        210
    };
    ui_stroke_rounded_rect(ren, dr, radius, 2, rim);
}

static float eval_melt_ramp_4step(float t) {
    /* 4-step eased alpha ramp: 0, 0.156, 0.50, 0.844, 1.0 */
    static const float stops[5] = { 0.0f, 0.156f, 0.50f, 0.844f, 1.0f };
    t = clampf01(t);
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
            uint8_t aa = clamp_u8((int)roundf(a * 255.0f));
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
            uint8_t aa = clamp_u8((int)roundf(s * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        *slot = fx_make_tex(ren, px, 1, 128);
    }
    if (!*slot) return;
    SDL_SetTextureColorMod(*slot, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(*slot, col.a);
    SDL_RenderCopy(ren, *slot, NULL, &r);
}

/* ============================================================================
 * 1D) Magic Remote Pointer & LG webOS Hardware Cursor Visibility Controller
 * ============================================================================ */
#ifndef CINEMANA_HOST_TEST
typedef SDL_bool (*WebOSCursorVisFn)(SDL_bool visible);

static int g_webos_vis_checked = 0;
static WebOSCursorVisFn g_webos_vis_fn = NULL;
#endif

void ui_ptr_set_tv_visible(int on) {
#ifndef CINEMANA_HOST_TEST
    if (!g_webos_vis_checked) {
        g_webos_vis_checked = 1;
        void *handle = dlopen(NULL, RTLD_NOW);
        if (handle) {
            void *sym = dlsym(handle, "SDL_webOSCursorVisibility");
            memcpy(&g_webos_vis_fn, &sym, sizeof(g_webos_vis_fn));
        }
    }
    if (g_webos_vis_fn) {
        g_webos_vis_fn(on ? SDL_TRUE : SDL_FALSE);
    }
#else
    (void)on;
#endif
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
        /* Player exception: never suppress pointer motion during mode_player */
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

    /* Block tremor within PTR_ARROW_WIN_MS (350ms) of any D-pad arrow key */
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
