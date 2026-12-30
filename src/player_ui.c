#include "player_ui.h"
#include "arabic.h"
#include "ui_fx.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Palette (Origin Liquid Glass + Dynamic Poster Accent Fallback #FF4B33)
 * ============================================================================ */
static const SDL_Color COL_WHITE        = { 255, 255, 255, 255 };
static const SDL_Color COL_TEXT_SUB     = { 184, 184, 194, 255 }; /* #B8B8C2 */
static const SDL_Color COL_FG_DIM       = { 255, 255, 255,  72 };
static const SDL_Color COL_SHADOW       = {   0,   0,   0, 110 };

static SDL_Color pui_accent_color(const PlayerUiModel *m) {
    uint32_t rgb = (m && m->accent_rgb != 0) ? m->accent_rgb : UI_ACCENT_FALLBACK_RGB;
    SDL_Color c = {
        (Uint8)((rgb >> 16) & 0xFFu),
        (Uint8)((rgb >> 8) & 0xFFu),
        (Uint8)(rgb & 0xFFu),
        255
    };
    return c;
}

/* Safe margins & geometry constants (1920x1080) */
#define SAFE_X          96
#define SAFE_Y          54
#define SAFE_W          (1920 - SAFE_X * 2) /* 1728 */
#define SCRIM_TOP_H     240
#define SCRIM_BOT_H     420
#define TIMELINE_Y      880
#define BOTTOM_BTN_Y    934
#define BOTTOM_BTN_H    80
#define PANEL_W         640
#define PANEL_PAD_X     48
#define PANEL_LIST_TOP  128
#define PANEL_LIST_BOT  (1080 - SAFE_Y)
#define PANEL_LIST_H    (PANEL_LIST_BOT - PANEL_LIST_TOP) /* 898 */
#define PANEL_ROW_H     80
#define PANEL_ROW_GAP   12
#define PANEL_SEC_H     48

static void format_mmss(double sec, char *out, size_t cap) {
    if (sec < 0.0) sec = 0.0;
    int s = (int)sec;
    int h = s / 3600;
    int m = (s % 3600) / 60;
    int r = s % 60;
    if (h > 0) snprintf(out, cap, "%d:%02d:%02d", h, m, r);
    else snprintf(out, cap, "%02d:%02d", m, r);
}

/* ============================================================================
 * Anti-Aliased Circle Cache (9-slice Rounded Rects & Circles)
 * ============================================================================ */
#define CIRCLE_CACHE_MAX 128

typedef struct {
    int radius;
    int thickness; /* 0 = filled, >0 = stroked ring */
    int tex_size;
    uint64_t last_used;
    SDL_Texture *tex;
} CircleTexEntry;

static struct {
    SDL_Renderer *ren;
    CircleTexEntry circles[CIRCLE_CACHE_MAX];
    int circle_count;
    uint64_t circle_clock;
} g_gfx = {0};

void pui_gfx_shutdown(void) {
    for (int i = 0; i < g_gfx.circle_count; i++) {
        if (g_gfx.circles[i].tex) SDL_DestroyTexture(g_gfx.circles[i].tex);
    }
    memset(&g_gfx, 0, sizeof(g_gfx));
}

static void gfx_ensure_renderer(SDL_Renderer *ren) {
    if (g_gfx.ren != ren) {
        pui_gfx_shutdown();
        g_gfx.ren = ren;
    }
}

static SDL_Texture *make_rgba_tex(SDL_Renderer *ren, const uint32_t *rgba, int w, int h) {
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (tex) {
        SDL_UpdateTexture(tex, NULL, rgba, w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    return tex;
}

static const CircleTexEntry *get_circle_tex(SDL_Renderer *ren, int radius, int thickness) {
    if (radius < 1) radius = 1;
    if (thickness < 0) thickness = 0;
    gfx_ensure_renderer(ren);

    g_gfx.circle_clock++;
    for (int i = 0; i < g_gfx.circle_count; i++) {
        if (g_gfx.circles[i].radius == radius && g_gfx.circles[i].thickness == thickness) {
            g_gfx.circles[i].last_used = g_gfx.circle_clock;
            return &g_gfx.circles[i];
        }
    }

    int slot = g_gfx.circle_count;
    if (slot >= CIRCLE_CACHE_MAX) {
        slot = 0;
        uint64_t lru = g_gfx.circles[0].last_used;
        for (int i = 1; i < CIRCLE_CACHE_MAX; i++) {
            if (g_gfx.circles[i].last_used < lru) {
                lru = g_gfx.circles[i].last_used;
                slot = i;
            }
        }
        if (g_gfx.circles[slot].tex) {
            SDL_DestroyTexture(g_gfx.circles[slot].tex);
            g_gfx.circles[slot].tex = NULL;
        }
    } else {
        g_gfx.circle_count++;
    }

    int sz = radius * 2 + 2;
    float center = (float)sz * 0.5f;
    uint32_t *px = (uint32_t *)calloc((size_t)sz * (size_t)sz, sizeof(uint32_t));
    if (!px) return NULL;

    for (int y = 0; y < sz; y++) {
        float dy = ((float)y + 0.5f) - center;
        for (int x = 0; x < sz; x++) {
            float dx = ((float)x + 0.5f) - center;
            float dist = sqrtf(dx * dx + dy * dy);
            float cov;
            if (thickness == 0) {
                float sd = dist - (float)radius;
                cov = util_clampf01(0.5f - sd);
            } else {
                float r_mid = (float)radius - (float)thickness * 0.5f;
                float sd = fabsf(dist - r_mid) - (float)thickness * 0.5f;
                cov = util_clampf01(0.5f - sd);
            }
            if (cov > 0.002f) {
                uint8_t a = (uint8_t)roundf(cov * 255.0f);
                px[y * sz + x] = ((uint32_t)a << 24) | 0x00FFFFFFU;
            }
        }
    }

    CircleTexEntry *e = &g_gfx.circles[slot];
    e->radius = radius;
    e->thickness = thickness;
    e->tex_size = sz;
    e->last_used = g_gfx.circle_clock;
    e->tex = make_rgba_tex(ren, px, sz, sz);
    free(px);
    return e->tex ? e : NULL;
}

static void draw_aa_circle_fill(SDL_Renderer *ren, int cx, int cy, int radius, SDL_Color col) {
    if (radius <= 0 || col.a == 0) return;
    const CircleTexEntry *e = get_circle_tex(ren, radius, 0);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);
    SDL_Rect dst = { cx - e->tex_size / 2, cy - e->tex_size / 2, e->tex_size, e->tex_size };
    SDL_RenderCopy(ren, e->tex, NULL, &dst);
}

static void draw_aa_circle_stroke(SDL_Renderer *ren, int cx, int cy, int radius, int thickness, SDL_Color col) {
    if (radius <= 0 || thickness <= 0 || col.a == 0) return;
    const CircleTexEntry *e = get_circle_tex(ren, radius, thickness);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);
    SDL_Rect dst = { cx - e->tex_size / 2, cy - e->tex_size / 2, e->tex_size, e->tex_size };
    SDL_RenderCopy(ren, e->tex, NULL, &dst);
}

/* 9-slice Anti-Aliased Rounded Rect Fill */
void ui_fill_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int rad, SDL_Color col) {
    if (!ren || r.w <= 0 || r.h <= 0 || col.a == 0) return;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad <= 1) {
        SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
        SDL_RenderFillRect(ren, &r);
        return;
    }

    const CircleTexEntry *e = get_circle_tex(ren, rad, 0);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);

    int c = e->tex_size / 2;
    int inner_w = r.w - rad * 2;
    int inner_h = r.h - rad * 2;

    SDL_Rect s_tl = { 0, 0, c, c }, d_tl = { r.x - 1, r.y - 1, c, c };
    SDL_Rect s_tr = { c, 0, c, c }, d_tr = { r.x + r.w - rad, r.y - 1, c, c };
    SDL_Rect s_bl = { 0, c, c, c }, d_bl = { r.x - 1, r.y + r.h - rad, c, c };
    SDL_Rect s_br = { c, c, c, c }, d_br = { r.x + r.w - rad, r.y + r.h - rad, c, c };
    SDL_RenderCopy(ren, e->tex, &s_tl, &d_tl);
    SDL_RenderCopy(ren, e->tex, &s_tr, &d_tr);
    SDL_RenderCopy(ren, e->tex, &s_bl, &d_bl);
    SDL_RenderCopy(ren, e->tex, &s_br, &d_br);

    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    if (inner_w > 0) {
        SDL_Rect top_s = { r.x + rad, r.y, inner_w, rad };
        SDL_Rect bot_s = { r.x + rad, r.y + r.h - rad, inner_w, rad };
        SDL_RenderFillRect(ren, &top_s);
        SDL_RenderFillRect(ren, &bot_s);
    }
    if (inner_h > 0) {
        SDL_Rect mid_s = { r.x, r.y + rad, r.w, inner_h };
        SDL_RenderFillRect(ren, &mid_s);
    }
}

/* 9-slice Anti-Aliased Rounded Rect Stroke */
void ui_stroke_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int rad, int thickness, SDL_Color col) {
    if (!ren || r.w <= 0 || r.h <= 0 || thickness <= 0 || col.a == 0) return;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad <= thickness) rad = thickness + 1;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;

    const CircleTexEntry *e = get_circle_tex(ren, rad, thickness);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);

    int c = e->tex_size / 2;
    int inner_w = r.w - rad * 2;
    int inner_h = r.h - rad * 2;

    SDL_Rect s_tl = { 0, 0, c, c }, d_tl = { r.x - 1, r.y - 1, c, c };
    SDL_Rect s_tr = { c, 0, c, c }, d_tr = { r.x + r.w - rad, r.y - 1, c, c };
    SDL_Rect s_bl = { 0, c, c, c }, d_bl = { r.x - 1, r.y + r.h - rad, c, c };
    SDL_Rect s_br = { c, c, c, c }, d_br = { r.x + r.w - rad, r.y + r.h - rad, c, c };
    SDL_RenderCopy(ren, e->tex, &s_tl, &d_tl);
    SDL_RenderCopy(ren, e->tex, &s_tr, &d_tr);
    SDL_RenderCopy(ren, e->tex, &s_bl, &d_bl);
    SDL_RenderCopy(ren, e->tex, &s_br, &d_br);

    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    if (inner_w > 0) {
        SDL_Rect top_e = { r.x + rad, r.y, inner_w, thickness };
        SDL_Rect bot_e = { r.x + rad, r.y + r.h - thickness, inner_w, thickness };
        SDL_RenderFillRect(ren, &top_e);
        SDL_RenderFillRect(ren, &bot_e);
    }
    if (inner_h > 0) {
        SDL_Rect left_e = { r.x, r.y + rad, thickness, inner_h };
        SDL_Rect right_e = { r.x + r.w - thickness, r.y + rad, thickness, inner_h };
        SDL_RenderFillRect(ren, &left_e);
        SDL_RenderFillRect(ren, &right_e);
    }
}

static void draw_buffering_spinner(SDL_Renderer *ren, int cx, int cy, int64_t now_ms, SDL_Color accent) {
    static const float kDotCos[10] = {
         1.000000f,  0.809017f,  0.309017f, -0.309017f, -0.809017f,
        -1.000000f, -0.809017f, -0.309017f,  0.309017f,  0.809017f
    };
    static const float kDotSin[10] = {
         0.000000f,  0.587785f,  0.951057f,  0.951057f,  0.587785f,
         0.000000f, -0.587785f, -0.951057f, -0.951057f, -0.587785f
    };
    const int dots = 10;
    const float orbit_r = 34.0f;
    int phase = (int)((now_ms / 85) % dots);
    for (int i = 0; i < dots; i++) {
        int dx = cx + (int)roundf(kDotCos[i] * orbit_r);
        int dy = cy + (int)roundf(kDotSin[i] * orbit_r);
        int dist = (i - phase + dots) % dots;
        int alpha = 255 - dist * 24;
        if (alpha < 40) alpha = 40;
        int rad = (dist == 0) ? 7 : 5;
        SDL_Color c = (dist == 0) ? accent : (SDL_Color){ 245, 247, 252, (Uint8)alpha };
        draw_aa_circle_fill(ren, dx, dy, rad, c);
    }
}

/* ============================================================================
 * Duplicate Subtitle Track Disambiguation ("Arabic 1", "Arabic 2" / "العربية 1")
 * ============================================================================ */
static void normalize_label_key(const char *src, char *out, size_t cap) {
    size_t n = 0;
    if (!src) src = "";
    while (*src == ' ') src++;
    while (*src && n + 1 < cap) {
        unsigned char ch = (unsigned char)*src++;
        if (ch < 128) out[n++] = (char)tolower(ch);
        else out[n++] = (char)ch;
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = '\0';
}

void pui_format_sub_labels(const char *const *raw_labels, int count, char out[][64]) {
    if (!out || count <= 0) return;
    if (count > PUI_MAX_SUB_TRACKS) count = PUI_MAX_SUB_TRACKS;

    char keys[PUI_MAX_SUB_TRACKS][64];
    int totals[PUI_MAX_SUB_TRACKS];
    memset(totals, 0, sizeof(totals));

    for (int i = 0; i < count; i++) {
        const char *lbl = (raw_labels && raw_labels[i] && raw_labels[i][0])
            ? raw_labels[i] : "Subtitle";
        normalize_label_key(lbl, keys[i], sizeof(keys[i]));
    }
    for (int i = 0; i < count; i++) {
        int cnt = 0;
        for (int j = 0; j < count; j++) {
            if (strcmp(keys[i], keys[j]) == 0) cnt++;
        }
        totals[i] = cnt;
    }
    for (int i = 0; i < count; i++) {
        const char *lbl = (raw_labels && raw_labels[i] && raw_labels[i][0])
            ? raw_labels[i] : "Subtitle";
        if (totals[i] > 1) {
            int ord = 1;
            for (int j = 0; j < i; j++) {
                if (strcmp(keys[i], keys[j]) == 0) ord++;
            }
            char base[52];
            utf8_copy_trunc(base, sizeof(base), lbl, 50);
            snprintf(out[i], 64, "%s %d", base, ord);
        } else {
            utf8_copy_trunc(out[i], 64, lbl, 0);
        }
    }
}

/* ============================================================================
 * Shared Geometry Helpers (1920x1080, Safe Margins 96 / 54)
 * ============================================================================ */
SDL_Rect pui_back_btn_rect(void) {
    SDL_Rect r = { SAFE_X, SAFE_Y, 80, 80 };
    return r;
}

SDL_Rect pui_center_btn_rect(int col) {
    /* 3-button movie layout: -step (112), Play/Pause (160), +step (112), 80px apart */
    const int cy = 516;
    if (col == 0) {
        SDL_Rect r = { 960 - 80 - 80 - 112, cy - 56, 112, 112 }; /* x = 688 */
        return r;
    }
    if (col == 1) {
        SDL_Rect r = { 960 - 80, cy - 80, 160, 160 };            /* x = 880 */
        return r;
    }
    SDL_Rect r = { 960 + 80 + 80, cy - 56, 112, 112 };           /* x = 1120 */
    return r;
}

SDL_Rect pui_center_btn_rect_ex(int col, int is_series) {
    if (!is_series) return pui_center_btn_rect(col);
    /* 5-button series layout: Prev (96) -64- -step (112) -80- Play (160) -80- +step (112) -64- Next (96) */
    const int cy = 516;
    if (col == 0) {
        SDL_Rect r = { 688 - 64 - 96, cy - 48, 96, 96 };         /* x = 528 */
        return r;
    }
    if (col == 1) return pui_center_btn_rect(0);                 /* x = 688 */
    if (col == 2) return pui_center_btn_rect(1);                 /* x = 880 */
    if (col == 3) return pui_center_btn_rect(2);                 /* x = 1120 */
    SDL_Rect r = { 1120 + 112 + 64, cy - 48, 96, 96 };           /* x = 1296 */
    return r;
}

SDL_Rect pui_timeline_hit_rect(void) {
    SDL_Rect r = { SAFE_X, TIMELINE_Y - 32, SAFE_W, 64 };
    return r;
}

SDL_Rect pui_tool_btn_rect(int col) {
    /* 3 wide 80px-high buttons at y=934 */
    static const int w[3] = { 340, 390, 300 };
    const int gap = 32;
    int total = w[0] + w[1] + w[2] + gap * 2; /* 1094 */
    int x = (1920 - total) / 2;               /* 413 */
    for (int i = 0; i < col && i < 3; i++) x += w[i] + gap;
    SDL_Rect r = { x, BOTTOM_BTN_Y, (col >= 0 && col < 3) ? w[col] : 0, BOTTOM_BTN_H };
    return r;
}

SDL_Rect pui_tool_btn_rect_ex(int col, int is_series) {
    if (!is_series) return pui_tool_btn_rect(col);
    /* 4 wide 80px-high buttons: Quality, Subtitles, Episodes, Settings (total 1304px inside 1728px safe width) */
    static const int w[4] = { 310, 350, 280, 280 };
    const int gap = 28;
    int total = w[0] + w[1] + w[2] + w[3] + gap * 3; /* 1304 */
    int x = (1920 - total) / 2;                      /* 308 */
    for (int i = 0; i < col && i < 4; i++) x += w[i] + gap;
    SDL_Rect r = { x, BOTTOM_BTN_Y, (col >= 0 && col < 4) ? w[col] : 0, BOTTOM_BTN_H };
    return r;
}

SDL_Rect pui_retry_btn_rect(void) {
    SDL_Rect r = { 760, 566, 400, 80 };
    return r;
}

SDL_Rect pui_skip_intro_btn_rect(int osd_visible) {
    const int w = 292;
    const int h = 74;
    SDL_Rect r = { 1920 - SAFE_X - w, osd_visible ? 736 : 816, w, h };
    return r;
}

SDL_Rect pui_next_ep_card_rect(void) {
    const int w = 480;
    const int h = 176;
    SDL_Rect r = { 1920 - SAFE_X - w, 624, w, h };
    return r;
}

SDL_Rect pui_next_ep_now_rect(void) {
    SDL_Rect c = pui_next_ep_card_rect();
    SDL_Rect r = { c.x + c.w - 24 - 216, c.y + 98, 216, 58 };
    return r;
}

SDL_Rect pui_next_ep_cancel_rect(void) {
    SDL_Rect c = pui_next_ep_card_rect();
    SDL_Rect r = { c.x + 24, c.y + 98, 192, 58 };
    return r;
}

/* ============================================================================
 * Scrollable 640px Side Panel Layout Engine
 * ============================================================================ */
typedef struct {
    int is_header;
    int item_idx; /* >= 0 for selectable rows, -1 for section header */
    int y;        /* content-space Y (relative to list top) */
    int h;
    char label[96];
    int checked;
    int progress_pct; /* 0..99 optional mini progress bar (episodes drawer) */
} PanelEntry;

#define PANEL_MAX_ENTRIES (PUI_MAX_DRAWER_EPISODES + 24)
static PanelEntry g_panel_entries[PANEL_MAX_ENTRIES];
static int g_panel_entry_count = 0;
static int g_panel_total_h = 0;
static uint64_t g_panel_cache_sig = 0;
static int g_panel_cache_valid = 0;

static uint64_t compute_panel_sig(const PlayerUiModel *m) {
    if (!m || m->popup == PUI_POPUP_NONE) return 0;
    uint64_t h = UTIL_FNV1A_64_OFFSET;
    int32_t header[14] = {
        (int32_t)m->popup,
        m->quality_count, m->cur_quality_idx,
        m->sub_enabled, m->sub_track_count, m->cur_sub_track_idx,
        m->sub_size_level, (int32_t)llround(m->sub_offset_sec * 10.0),
        m->drawer_season_num, m->drawer_season_idx, m->drawer_season_count,
        m->ep_count, m->cur_ep_idx,
        (int32_t)llround(m->play_rate * 100.0)
    };
    h = util_fnv1a_64_bytes(header, sizeof(header), h);
    int32_t flags[4] = { m->seek_step_sec, m->auto_play_next_episode, m->video_scale_mode, m->show_dev_hud };
    h = util_fnv1a_64_bytes(flags, sizeof(flags), h);

    if (m->popup == PUI_POPUP_QUALITY) {
        int qc = m->quality_count < PUI_MAX_QUALITIES ? m->quality_count : PUI_MAX_QUALITIES;
        for (int i = 0; i < qc; i++) {
            const char *s = m->quality_labels[i] ? m->quality_labels[i] : "";
            h = util_fnv1a_64_bytes(s, strlen(s) + 1, h);
        }
    } else if (m->popup == PUI_POPUP_SUBTITLES) {
        int tc = m->sub_track_count < PUI_MAX_SUB_TRACKS ? m->sub_track_count : PUI_MAX_SUB_TRACKS;
        for (int i = 0; i < tc; i++) {
            const char *s = m->sub_track_labels[i] ? m->sub_track_labels[i] : "";
            h = util_fnv1a_64_bytes(s, strlen(s) + 1, h);
        }
    } else if (m->popup == PUI_POPUP_EPISODES) {
        int ec = m->ep_count < PUI_MAX_DRAWER_EPISODES ? m->ep_count : PUI_MAX_DRAWER_EPISODES;
        if (m->ep_nums && ec > 0) h = util_fnv1a_64_bytes(m->ep_nums, (size_t)ec * sizeof(int), h);
        if (m->ep_progress && ec > 0) h = util_fnv1a_64_bytes(m->ep_progress, (size_t)ec * sizeof(int), h);
        if (m->ep_labels) {
            for (int i = 0; i < ec; i++) {
                const char *s = m->ep_labels[i] ? m->ep_labels[i] : "";
                h = util_fnv1a_64_bytes(s, strlen(s) + 1, h);
            }
        }
    }
    return h ? h : 1;
}

static int get_panel_entries_cached(const PlayerUiModel *m, int *out_total_h) {
    if (!m || m->popup == PUI_POPUP_NONE) {
        if (out_total_h) *out_total_h = 0;
        return 0;
    }
    uint64_t sig = compute_panel_sig(m);
    if (g_panel_cache_valid && g_panel_cache_sig == sig) {
        if (out_total_h) *out_total_h = g_panel_total_h;
        return g_panel_entry_count;
    }

    PanelEntry *entries = g_panel_entries;
    const int max_e = PANEL_MAX_ENTRIES;
    int n = 0;
    int y = 8;

    if (m->popup == PUI_POPUP_QUALITY) {
        for (int i = 0; i < m->quality_count && n < max_e; i++) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = i;
            e->y = y;
            e->h = PANEL_ROW_H;
            utf8_copy_trunc(e->label, sizeof(e->label),
                            m->quality_labels[i] ? m->quality_labels[i] : "", 80);
            e->checked = (i == m->cur_quality_idx);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    } else if (m->popup == PUI_POPUP_SUBTITLES) {
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            snprintf(h->label, sizeof(h->label), "اللغة");
            y += PANEL_SEC_H;
        }
        int sel_idx = 0;
        if (n < max_e) {
            PanelEntry *off = &entries[n++];
            memset(off, 0, sizeof(*off));
            off->item_idx = sel_idx++; off->y = y; off->h = PANEL_ROW_H;
            snprintf(off->label, sizeof(off->label), "إيقاف الترجمة");
            off->checked = !m->sub_enabled;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }

        char fmt_labels[PUI_MAX_SUB_TRACKS][64];
        int tc = m->sub_track_count;
        if (tc > PUI_MAX_SUB_TRACKS) tc = PUI_MAX_SUB_TRACKS;
        if (tc > 0) pui_format_sub_labels(m->sub_track_labels, tc, fmt_labels);

        for (int t = 0; t < tc && n < max_e; t++) {
            PanelEntry *tr = &entries[n++];
            memset(tr, 0, sizeof(*tr));
            tr->item_idx = sel_idx++; tr->y = y; tr->h = PANEL_ROW_H;
            utf8_copy_trunc(tr->label, sizeof(tr->label), fmt_labels[t], 63);
            tr->checked = (m->sub_enabled && t == m->cur_sub_track_idx);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }

        y += 12;
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            snprintf(h->label, sizeof(h->label), "الحجم");
            y += PANEL_SEC_H;
        }
        static const char *const sz_names[3] = { "صغير (48)", "متوسط (60)", "كبير (72)" };
        for (int s = 0; s < 3 && n < max_e; s++) {
            PanelEntry *sr = &entries[n++];
            memset(sr, 0, sizeof(*sr));
            sr->item_idx = sel_idx++; sr->y = y; sr->h = PANEL_ROW_H;
            snprintf(sr->label, sizeof(sr->label), "%s", sz_names[s]);
            sr->checked = (m->sub_size_level == s);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }

        y += 12;
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            snprintf(h->label, sizeof(h->label), "التزامن  (◀ / ▶)");
            y += PANEL_SEC_H;
        }
        if (n < max_e) {
            PanelEntry *sy = &entries[n++];
            memset(sy, 0, sizeof(*sy));
            sy->item_idx = sel_idx++; sy->y = y; sy->h = PANEL_ROW_H;
            if (fabs(m->sub_offset_sec) < 0.05) {
                snprintf(sy->label, sizeof(sy->label), "مزامنة الترجمة:  0.0 ث");
            } else {
                snprintf(sy->label, sizeof(sy->label), "مزامنة الترجمة:  %+.1f ث", m->sub_offset_sec);
            }
            sy->checked = (fabs(m->sub_offset_sec) >= 0.05);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    } else if (m->popup == PUI_POPUP_EPISODES) {
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            int snum = m->drawer_season_num > 0 ? m->drawer_season_num : 1;
            if (m->drawer_season_count > 1) {
                snprintf(h->label, sizeof(h->label), "الموسم %d  (%d/%d)  ◀ / ▶",
                         snum, m->drawer_season_idx + 1, m->drawer_season_count);
            } else {
                snprintf(h->label, sizeof(h->label), "الموسم %d", snum);
            }
            y += PANEL_SEC_H;
        }

        int ec = m->ep_count;
        if (ec > PUI_MAX_DRAWER_EPISODES) ec = PUI_MAX_DRAWER_EPISODES;
        for (int i = 0; i < ec && n < max_e; i++) {
            PanelEntry *ep = &entries[n++];
            memset(ep, 0, sizeof(*ep));
            ep->item_idx = i; ep->y = y; ep->h = PANEL_ROW_H;
            int enum_v = (m->ep_nums && m->ep_nums[i] > 0) ? m->ep_nums[i] : (i + 1);
            const char *lbl = (m->ep_labels && m->ep_labels[i] && m->ep_labels[i][0])
                ? m->ep_labels[i] : NULL;
            if (lbl) {
                char ep_short[56];
                utf8_copy_trunc(ep_short, sizeof(ep_short), lbl, 52);
                snprintf(ep->label, sizeof(ep->label), "الحلقة %d - %s", enum_v, ep_short);
            } else {
                snprintf(ep->label, sizeof(ep->label), "الحلقة %d", enum_v);
            }
            ep->checked = (i == m->cur_ep_idx);
            ep->progress_pct = (m->ep_progress && m->ep_progress[i] > 0) ? m->ep_progress[i] : 0;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    } else if (m->popup == PUI_POPUP_SETTINGS) {
        double pr = (m->play_rate > 0.05) ? m->play_rate : 1.0;
        int step = (m->seek_step_sec == 15 || m->seek_step_sec == 30) ? m->seek_step_sec : 10;

        const char *rate_str = "1.0x";
        if (fabs(pr - 0.75) < 0.05) rate_str = "0.75x";
        else if (fabs(pr - 1.25) < 0.05) rate_str = "1.25x";
        else if (fabs(pr - 1.50) < 0.05) rate_str = "1.5x";
        else if (fabs(pr - 2.00) < 0.05) rate_str = "2.0x";

        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 0; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "سرعة التشغيل:  %s", rate_str);
            e->checked = (fabs(pr - 1.0) >= 0.05);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 1; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "خطوة التقديم:  %d ثانية", step);
            e->checked = (step != 10);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 2; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "الحلقة التالية تلقائياً:  %s",
                     m->auto_play_next_episode ? "مفعّل" : "متوقف");
            e->checked = m->auto_play_next_episode ? 1 : 0;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 3; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "عرض الفيديو:  %s",
                     m->video_scale_mode == 1 ? "ملء الشاشة (تكبير)" : "ملاءمة طبيعية");
            e->checked = (m->video_scale_mode == 1);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 4; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "معلومات المطور:  %s",
                     m->show_dev_hud ? "مفعّل" : "مخفي");
            e->checked = m->show_dev_hud ? 1 : 0;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    }

    g_panel_entry_count = n;
    g_panel_total_h = y + 16;
    g_panel_cache_sig = sig;
    g_panel_cache_valid = 1;
    if (out_total_h) *out_total_h = g_panel_total_h;
    return n;
}

int pui_popup_item_count(const PlayerUiModel *m) {
    if (!m) return 0;
    if (m->popup == PUI_POPUP_QUALITY) return m->quality_count;
    if (m->popup == PUI_POPUP_SUBTITLES) {
        int tc = m->sub_track_count;
        if (tc > PUI_MAX_SUB_TRACKS) tc = PUI_MAX_SUB_TRACKS;
        return 5 + tc;
    }
    if (m->popup == PUI_POPUP_EPISODES) {
        int ec = m->ep_count;
        if (ec > PUI_MAX_DRAWER_EPISODES) ec = PUI_MAX_DRAWER_EPISODES;
        return ec > 0 ? ec : 0;
    }
    if (m->popup == PUI_POPUP_SETTINGS) return 5;
    return 0;
}

SDL_Rect pui_popup_box(const PlayerUiModel *m) {
    (void)m;
    SDL_Rect r = { 0, 0, PANEL_W, 1080 };
    return r;
}

SDL_Rect pui_popup_item_rect(SDL_Rect box, int item_idx) {
    SDL_Rect r = {
        box.x + PANEL_PAD_X,
        PANEL_LIST_TOP + 8 + item_idx * (PANEL_ROW_H + PANEL_ROW_GAP),
        box.w - PANEL_PAD_X * 2,
        PANEL_ROW_H
    };
    return r;
}

SDL_Rect pui_popup_item_rect_scrolled(const PlayerUiModel *m, int item_idx) {
    int total_h = 0;
    int n = get_panel_entries_cached(m, &total_h);
    for (int i = 0; i < n; i++) {
        if (!g_panel_entries[i].is_header && g_panel_entries[i].item_idx == item_idx) {
            SDL_Rect r = {
                PANEL_PAD_X,
                PANEL_LIST_TOP + g_panel_entries[i].y - m->popup_scroll_y,
                PANEL_W - PANEL_PAD_X * 2,
                g_panel_entries[i].h
            };
            return r;
        }
    }
    SDL_Rect empty = { 0, 0, 0, 0 };
    return empty;
}

int pui_popup_max_scroll(const PlayerUiModel *m) {
    int total_h = 0;
    get_panel_entries_cached(m, &total_h);
    int max_s = total_h - PANEL_LIST_H;
    return max_s > 0 ? max_s : 0;
}

int pui_popup_ensure_visible(const PlayerUiModel *m, int sel, int scroll_y) {
    int total_h = 0;
    int n = get_panel_entries_cached(m, &total_h);
    int max_s = total_h - PANEL_LIST_H;
    if (max_s < 0) max_s = 0;

    for (int i = 0; i < n; i++) {
        if (!g_panel_entries[i].is_header && g_panel_entries[i].item_idx == sel) {
            int top = g_panel_entries[i].y - 16;
            int bot = g_panel_entries[i].y + g_panel_entries[i].h + 20;
            if (top < scroll_y) scroll_y = top;
            if (bot > scroll_y + PANEL_LIST_H) scroll_y = bot - PANEL_LIST_H;
            break;
        }
    }
    if (scroll_y < 0) scroll_y = 0;
    if (scroll_y > max_s) scroll_y = max_s;
    return scroll_y;
}

int pui_hit_test_center(int mx, int my) {
    for (int i = 0; i < 3; i++) {
        if (util_pt_in(mx, my, pui_center_btn_rect(i))) return i;
    }
    return -1;
}

int pui_hit_test_center_ex(int mx, int my, int is_series) {
    int cnt = is_series ? 5 : 3;
    for (int i = 0; i < cnt; i++) {
        if (util_pt_in(mx, my, pui_center_btn_rect_ex(i, is_series))) return i;
    }
    return -1;
}

int pui_hit_test_tools(int mx, int my) {
    for (int i = 0; i < 3; i++) {
        if (util_pt_in(mx, my, pui_tool_btn_rect(i))) return i;
    }
    return -1;
}

int pui_hit_test_tools_ex(int mx, int my, int is_series) {
    int cnt = is_series ? 4 : 3;
    for (int i = 0; i < cnt; i++) {
        if (util_pt_in(mx, my, pui_tool_btn_rect_ex(i, is_series))) return i;
    }
    return -1;
}

int pui_hit_test_popup(const PlayerUiModel *m, int mx, int my) {
    if (!m || m->popup == PUI_POPUP_NONE) return -1;
    if (mx < 0 || mx > PANEL_W || my < PANEL_LIST_TOP || my > PANEL_LIST_BOT) return -1;

    int total_h = 0;
    int n = get_panel_entries_cached(m, &total_h);
    for (int i = 0; i < n; i++) {
        if (g_panel_entries[i].is_header) continue;
        SDL_Rect r = {
            PANEL_PAD_X,
            PANEL_LIST_TOP + g_panel_entries[i].y - m->popup_scroll_y,
            PANEL_W - PANEL_PAD_X * 2,
            g_panel_entries[i].h
        };
        if (util_pt_in(mx, my, r)) return g_panel_entries[i].item_idx;
    }
    return -1;
}

/* ============================================================================
 * Main Player UI Render Pass
 * ============================================================================ */
void pui_render(SDL_Renderer *ren, TextEngine *te, const PlayerUiModel *m) {
    if (!ren || !te || !m) return;
    SDL_Color accent = pui_accent_color(m);

    /* Optional Developer HUD */
    if (m->show_dev_hud) {
        SDL_Rect hbox = { 210, SAFE_Y + 6, 1280, 56 };
        ui_fx_draw_glass_pill(ren, hbox, 20, 0.85f, accent, 0.0f);
        char hud[256];
        double pr = (m->play_rate > 0.05) ? m->play_rate : 1.0;
        snprintf(hud, sizeof(hud),
                 "DEV | %s | %.2fx | %dx%d->%dx%d | TTFF:%ldms | RAM:%.1fMB | %.0f FPS",
                 video_state_name(m->vst.state), pr,
                 m->win_w, m->win_h, m->out_w, m->out_h,
                 m->total_ttff_ms, m->rss_mb, m->fps);
        text_draw_mid_w(te, hud, hbox.x + 20, hbox.y + hbox.h / 2, 26, TEXT_WEIGHT_REGULAR,
                        (SDL_Color){ 145, 225, 250, 240 }, TEXT_ALIGN_LEFT, hbox.w - 40, 0);
    }

    /* Toast feedback pill (r = 36) */
    if (m->show_toast && m->toast_msg && m->toast_msg[0]) {
        SDL_Rect tbox = { 560, 140, 800, 72 };
        ui_fx_draw_glass_pill(ren, tbox, 36, 1.02f, accent, 0.0f);
        text_draw_mid_w(te, m->toast_msg, 960, tbox.y + tbox.h / 2, 32, TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, tbox.w - 48, 0);
    }

    /* Cumulative Seek Feedback Pill (r = 37) */
    if (m->show_seek_accum && m->seek_accum_sec != 0 && m->popup == PUI_POPUP_NONE) {
        SDL_Rect sbox = { 820, 344, 280, 74 };
        ui_fx_draw_glass_pill(ren, sbox, 37, 1.02f, accent, 0.0f);
        ui_stroke_rounded_rect(ren, sbox, 37, 2, accent);
        char slbl[48];
        snprintf(slbl, sizeof(slbl), "%+d ث", m->seek_accum_sec);
        text_draw_mid_w(te, slbl, sbox.x + sbox.w / 2, sbox.y + sbox.h / 2,
                        36, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, sbox.w - 28, 0);
    }

    /* Buffering / Switching / Loading spinner disc (116x116, r = 58) */
    int is_busy = m->stream_fetching ||
                  m->vst.state == VIDEO_STATE_LOADING ||
                  m->vst.state == VIDEO_STATE_BUFFERING ||
                  m->vst.state == VIDEO_STATE_SWITCHING_QUALITY ||
                  m->vst.state == VIDEO_STATE_RECOVERING;
    if (is_busy && !m->vst.has_error && !m->stream_failed) {
        SDL_Rect disc = { 960 - 58, 516 - 58, 116, 116 };
        ui_fx_draw_glass_pill(ren, disc, 58, 0.96f, accent, 0.0f);
        draw_buffering_spinner(ren, 960, 516, m->now_ms, accent);
    }

    /* Error overlay (r = 24, Retry pill r = 40) */
    if (m->vst.has_error || m->stream_failed) {
        SDL_Rect ebox = { 480, 360, 960, 326 };
        ui_fx_draw_glass_pill(ren, ebox, 24, 0.96f, accent, 0.0f);
        ui_stroke_rounded_rect(ren, ebox, 24, 2, accent);
        text_draw_w(te, "تعذر تشغيل البث", 960, 398, 44, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_CENTER, 880, 0);
        const char *emsg = m->stream_failed ? m->stream_err : m->vst.error_msg;
        text_draw_w(te, emsg ? emsg : "حدث خطأ غير متوقع", 960, 476, 30, TEXT_WEIGHT_REGULAR,
                    COL_TEXT_SUB, TEXT_ALIGN_CENTER, 880, 0);
        SDL_Rect rbtn = pui_retry_btn_rect();
        SDL_Rect rscaled = util_scale_rect_c(rbtn, 1.06f);
        ui_fx_draw_focus_pill(ren, rscaled, 40, accent, 1.0f, 1.0f);
        text_draw_mid_w(te, "إعادة المحاولة", rscaled.x + rscaled.w / 2, rscaled.y + rscaled.h / 2,
                        32, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, rscaled.w - 32, 0);
    }

    /* Floating Skip Intro pill (r = 37) */
    if (m->show_skip_intro && !m->show_next_ep_card &&
        m->popup == PUI_POPUP_NONE && !m->vst.has_error && !m->stream_failed) {
        SDL_Rect base_r = pui_skip_intro_btn_rect(m->show_osd);
        int foc = (m->focus_zone == PUI_ZONE_SKIP_INTRO);
        SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.06f) : base_r;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 37, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 37, 0.96f, accent, 0.0f);
            ui_stroke_rounded_rect(ren, r, 37, 2, accent);
        }
        ui_fx_draw_icon(ren, UI_ICON_NEXT_EP, r.x + 42, r.y + r.h / 2, 30, foc ? COL_WHITE : accent);
        text_draw_mid_w(te, "تخطي المقدمة", r.x + r.w - 28, r.y + r.h / 2, 30,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 86, 0);
    }

    /* Floating Auto-Play Next Episode countdown card (r = 24, buttons r = 29) */
    if (m->show_next_ep_card && m->popup == PUI_POPUP_NONE && !m->vst.has_error && !m->stream_failed) {
        SDL_Rect card = pui_next_ep_card_rect();
        ui_fx_draw_glass_pill(ren, card, 24, 0.96f, accent, 0.0f);
        ui_stroke_rounded_rect(ren, card, 24, 2, accent);

        int secs = m->next_ep_countdown_sec > 0 ? m->next_ep_countdown_sec : 0;
        char hdr[96];
        snprintf(hdr, sizeof(hdr), "الحلقة التالية خلال %d ث", secs);
        text_draw_w(te, hdr, card.x + card.w - 26, card.y + 18, 30, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_RIGHT, card.w - 52, 0);
        if (m->next_ep_label && m->next_ep_label[0]) {
            text_draw_w(te, m->next_ep_label, card.x + card.w - 26, card.y + 56, 26,
                        TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, card.w - 52, 0);
        }

        SDL_Rect now_b = pui_next_ep_now_rect();
        SDL_Rect can_b = pui_next_ep_cancel_rect();
        int now_foc = (m->focus_zone == PUI_ZONE_NEXT_EP && m->focus_col == 0);
        int can_foc = (m->focus_zone == PUI_ZONE_NEXT_EP && m->focus_col == 1);
        SDL_Rect now_r = now_foc ? util_scale_rect_c(now_b, 1.06f) : now_b;
        SDL_Rect can_r = can_foc ? util_scale_rect_c(can_b, 1.06f) : can_b;

        if (now_foc) {
            ui_fx_draw_focus_pill(ren, now_r, 29, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, now_r, 29, 1.02f, accent, 0.0f);
            ui_fill_rounded_rect(ren, now_r, 29, (SDL_Color){ accent.r, accent.g, accent.b, 92 });
            ui_stroke_rounded_rect(ren, now_r, 29, 1, (SDL_Color){ 255, 255, 255, 96 });
        }
        text_draw_mid_w(te, "تشغيل الآن", now_r.x + now_r.w / 2, now_r.y + now_r.h / 2,
                        28, TEXT_WEIGHT_BOLD, COL_WHITE,
                        TEXT_ALIGN_CENTER, now_r.w - 16, 0);

        if (can_foc) {
            ui_fx_draw_focus_pill(ren, can_r, 29, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, can_r, 29, 0.88f, accent, 0.0f);
        }
        text_draw_mid_w(te, "إلغاء", can_r.x + can_r.w / 2, can_r.y + can_r.h / 2,
                        28, can_foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, can_r.w - 16, 0);
    }

    if (!m->show_osd) return;

    /* 1. Smooth alpha gradient scrims via unified ui_fx_draw_vscrim */
    ui_fx_draw_vscrim(ren, (SDL_Rect){ 0, 0, 1920, SCRIM_TOP_H }, (SDL_Color){ 0, 0, 0, 217 }, 1);
    ui_fx_draw_vscrim(ren, (SDL_Rect){ 0, 1080 - SCRIM_BOT_H, 1920, SCRIM_BOT_H }, (SDL_Color){ 0, 0, 0, 217 }, 0);

    /* 2. Top Zone: Liquid-Glass Back Button (80x80, r = 40) + Title + Header Badges (r = 24) */
    if (m->popup == PUI_POPUP_NONE) {
        SDL_Rect back_b = pui_back_btn_rect();
        int back_foc = (m->focus_zone == PUI_ZONE_TOP);
        SDL_Rect back_r = back_foc ? util_scale_rect_c(back_b, 1.1f) : back_b;
        if (back_foc) {
            ui_fx_draw_focus_pill(ren, back_r, 44, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, back_b, 40, 0.88f, accent, 0.0f);
        }
        ui_fx_draw_icon(ren, UI_ICON_BACK, back_r.x + back_r.w / 2, back_r.y + back_r.h / 2,
                        back_foc ? 42 : 38, COL_WHITE);
    }

    if (m->title && m->title[0]) {
        int title_max_w = (m->popup != PUI_POPUP_NONE) ? 1140 : 1560;
        text_draw_w(te, m->title, 1920 - SAFE_X, SAFE_Y, 52, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_RIGHT, title_max_w, 1);
    }

    int badge_x = 1920 - SAFE_X;
    int badge_y = SAFE_Y + 72;
    if (m->quality_label && m->quality_label[0]) {
        SDL_Rect qpill = { badge_x - 144, badge_y, 144, 48 };
        ui_fx_draw_glass_pill(ren, qpill, 24, 0.90f, accent, 0.0f);
        text_draw_mid_w(te, m->quality_label, qpill.x + qpill.w / 2, qpill.y + qpill.h / 2,
                        30, TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, qpill.w - 16, 0);
        badge_x -= 160;
    }
    if (m->play_rate > 0.05 && fabs(m->play_rate - 1.0) >= 0.05) {
        SDL_Rect rpill = { badge_x - 116, badge_y, 116, 48 };
        ui_fx_draw_focus_pill(ren, rpill, 24, accent, 1.0f, 1.0f);
        char rtxt[16];
        snprintf(rtxt, sizeof(rtxt), "%.2gx", m->play_rate);
        text_draw_mid_w(te, rtxt, rpill.x + rpill.w / 2, rpill.y + rpill.h / 2,
                        28, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, rpill.w - 12, 0);
        badge_x -= 132;
    }
    if (m->episode_subtitle && m->episode_subtitle[0]) {
        int sub_max_w = (m->popup != PUI_POPUP_NONE) ? 720 : 1120;
        text_draw_mid_w(te, m->episode_subtitle, badge_x, badge_y + 24, 30,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, sub_max_w, 0);
    }

    /* 3. Center Zone: Liquid-Glass Transport Buttons (3 Movies / 5 Series) */
    if (!is_busy && !m->vst.has_error && !m->stream_failed && m->popup == PUI_POPUP_NONE) {
        int is_ser = m->is_series_ep ? 1 : 0;
        int cnt = is_ser ? 5 : 3;
        int play_col = is_ser ? 2 : 1;
        int step = (m->seek_step_sec == 15 || m->seek_step_sec == 30) ? m->seek_step_sec : 10;
        char step_lbl[8];
        snprintf(step_lbl, sizeof(step_lbl), "%d", step);

        for (int c = 0; c < cnt; c++) {
            SDL_Rect base_r = pui_center_btn_rect_ex(c, is_ser);
            int is_prev = (is_ser && c == 0);
            int is_next = (is_ser && c == 4);
            int is_primary = (c == play_col);
            int is_seek_back = (c == play_col - 1);
            int disabled = (is_prev && !m->has_prev_ep) || (is_next && !m->has_next_ep);
            int foc = (!disabled && m->focus_zone == PUI_ZONE_CENTER && m->focus_col == c);

            SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.1f) : base_r;
            int cx = r.x + r.w / 2;
            int cy = r.y + r.h / 2;
            int rad = r.w / 2;

            if (foc) {
                ui_fx_draw_focus_pill(ren, r, rad, accent, 1.0f, 1.0f);
            } else {
                ui_fx_draw_glass_pill(ren, r, rad, disabled ? 0.55f : 0.90f, accent, 0.0f);
            }

            SDL_Color fg = disabled ? COL_FG_DIM : COL_WHITE;
            if (is_primary) {
                int isz = foc ? 74 : 66;
                ui_fx_draw_icon(ren, m->vst.paused ? UI_ICON_PLAY : UI_ICON_PAUSE, cx, cy, isz, fg);
            } else if (is_prev || is_next) {
                int isz = foc ? 44 : 40;
                ui_fx_draw_icon(ren, is_prev ? UI_ICON_PREV_EP : UI_ICON_NEXT_EP, cx, cy, isz, fg);
            } else {
                int isz = foc ? 44 : 40;
                ui_fx_draw_icon(ren, is_seek_back ? UI_ICON_SEEK_BACK : UI_ICON_SEEK_FWD,
                                cx, cy - 12, isz, fg);
                text_draw_mid_w(te, step_lbl, cx, cy + 26, 26, TEXT_WEIGHT_BOLD,
                                fg, TEXT_ALIGN_CENTER, 72, 0);
            }
        }
    }

    /* 4. Liquid-Glass Timeline Zone (TIMELINE_Y = 880) */
    if (m->popup == PUI_POPUP_NONE) {
        int tl_foc = (m->focus_zone == PUI_ZONE_TIMELINE);
        int bar_h = tl_foc ? 16 : 10;
        int bar_y = TIMELINE_Y - bar_h / 2;
        SDL_Rect track = { SAFE_X, bar_y, SAFE_W, bar_h };
        ui_fill_rounded_rect(ren, track, bar_h / 2, (SDL_Color){ 255, 255, 255, 42 });
        ui_stroke_rounded_rect(ren, track, bar_h / 2, 1, (SDL_Color){ 255, 255, 255, 36 });

        double ratio = (m->vst.duration_sec > 1.0) ? (m->vst.current_sec / m->vst.duration_sec) : 0.0;
        if (ratio < 0.0) ratio = 0.0;
        if (ratio > 1.0) ratio = 1.0;
        int fill_w = (int)round((double)SAFE_W * ratio);
        if (fill_w > 0) {
            SDL_Rect fill = { SAFE_X, bar_y, fill_w, bar_h };
            ui_fill_rounded_rect(ren, fill, bar_h / 2, accent);
            if (fill_w > bar_h + 2) {
                SDL_Rect hi = { SAFE_X + bar_h / 2, bar_y + 1, fill_w - bar_h, 3 };
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ren, 255, 255, 255, 65);
                SDL_RenderFillRect(ren, &hi);
            }
        }
        int knob_x = SAFE_X + fill_w;
        int knob_r = tl_foc ? 22 : 16;
        if (tl_foc) {
            draw_aa_circle_fill(ren, knob_x, TIMELINE_Y, knob_r + 10,
                                (SDL_Color){ accent.r, accent.g, accent.b, 72 });
        }
        draw_aa_circle_fill(ren, knob_x, TIMELINE_Y + 3, knob_r + 3, COL_SHADOW);
        draw_aa_circle_fill(ren, knob_x, TIMELINE_Y, knob_r, COL_WHITE);
        if (tl_foc) {
            draw_aa_circle_stroke(ren, knob_x, TIMELINE_Y, knob_r, 4, accent);
        }

        char tcur[24], tdur[24];
        format_mmss(m->vst.current_sec, tcur, sizeof(tcur));
        format_mmss(m->vst.duration_sec, tdur, sizeof(tdur));
        text_draw_w(te, tcur, SAFE_X, TIMELINE_Y - 56, 32, TEXT_WEIGHT_MEDIUM,
                    COL_WHITE, TEXT_ALIGN_LEFT, 260, 0);
        text_draw_w(te, tdur, 1920 - SAFE_X, TIMELINE_Y - 56, 32, TEXT_WEIGHT_REGULAR,
                    COL_TEXT_SUB, TEXT_ALIGN_RIGHT, 260, 0);

        /* 5. Bottom Tool Capsules (h = 80, r = 40) */
        int is_ser = m->is_series_ep ? 1 : 0;
        int tool_cnt = is_ser ? 4 : 3;
        char tlbl[4][72];
        UiIconId ticons[4];

        char qshort[28];
        utf8_copy_trunc(qshort, sizeof(qshort),
                        (m->quality_label && m->quality_label[0]) ? m->quality_label : "", 24);
        snprintf(tlbl[0], sizeof(tlbl[0]), "الجودة  %s", qshort);
        ticons[0] = UI_ICON_QUALITY;

        snprintf(tlbl[1], sizeof(tlbl[1]), "الترجمة  %s",
                 m->sub_enabled ? (m->sub_cue_count > 0 ? "مفعّلة" : "...") : "متوقفة");
        ticons[1] = UI_ICON_SUBTITLES;

        if (is_ser) {
            snprintf(tlbl[2], sizeof(tlbl[2]), "الحلقات");
            ticons[2] = UI_ICON_EPISODES;
            snprintf(tlbl[3], sizeof(tlbl[3]), "الإعدادات");
            ticons[3] = UI_ICON_SETTINGS;
        } else {
            snprintf(tlbl[2], sizeof(tlbl[2]), "الإعدادات");
            ticons[2] = UI_ICON_SETTINGS;
        }

        for (int i = 0; i < tool_cnt; i++) {
            SDL_Rect base_r = pui_tool_btn_rect_ex(i, is_ser);
            int foc = (m->focus_zone == PUI_ZONE_TOOLS && m->focus_col == i);
            SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.07f) : base_r;

            if (foc) {
                ui_fx_draw_focus_pill(ren, r, 40, accent, 1.0f, 1.0f);
            } else {
                ui_fx_draw_glass_pill(ren, r, 40, 0.88f, accent, 0.0f);
            }

            int icon_sz = foc ? 36 : 34;
            int icon_cx = r.x + r.w - 40;
            int cy = r.y + r.h / 2;
            ui_fx_draw_icon(ren, ticons[i], icon_cx, cy, icon_sz, COL_WHITE);
            text_draw_mid_w(te, tlbl[i], icon_cx - 32, cy, 32,
                            foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                            COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 86, 0);
        }
    }

    /* 6. Full-Height 640px Frosted Glass Side Panel */
    if (m->popup != PUI_POPUP_NONE) {
        SDL_Rect box = pui_popup_box(m);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 14, 15, 22, 226);
        SDL_RenderFillRect(ren, &box);

        SDL_Rect band_r = { PANEL_W - 180, 0, 180, 1080 };
        ui_fx_draw_melt_ramp(ren, band_r, (SDL_Color){ accent.r, accent.g, accent.b, 16 }, 1);

        SDL_Rect sheen_r = { 0, 0, PANEL_W, 488 };
        ui_fx_draw_top_sheen(ren, sheen_r, 24);

        SDL_Rect border_r = { PANEL_W - 2, 0, 2, 1080 };
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 48);
        SDL_RenderFillRect(ren, &border_r);

        const char *ptitle = "الإعدادات";
        if (m->popup == PUI_POPUP_QUALITY) ptitle = "الجودة";
        else if (m->popup == PUI_POPUP_SUBTITLES) ptitle = "الترجمة";
        else if (m->popup == PUI_POPUP_EPISODES) ptitle = "الحلقات";

        text_draw_w(te, ptitle, PANEL_W - PANEL_PAD_X, SAFE_Y, 40, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_RIGHT, PANEL_W - PANEL_PAD_X * 2, 0);

        int total_h = 0;
        int n = get_panel_entries_cached(m, &total_h);

        SDL_Rect clip = { 0, PANEL_LIST_TOP, PANEL_W, PANEL_LIST_H };
        SDL_RenderSetClipRect(ren, &clip);

        for (int i = 0; i < n; i++) {
            const PanelEntry *e = &g_panel_entries[i];
            int sy = PANEL_LIST_TOP + e->y - m->popup_scroll_y;
            if (sy + e->h < PANEL_LIST_TOP - 20 || sy > PANEL_LIST_BOT + 20) continue;

            if (e->is_header) {
                text_draw_mid_w(te, e->label, PANEL_W - PANEL_PAD_X, sy + e->h / 2,
                                28, TEXT_WEIGHT_BOLD, COL_TEXT_SUB, TEXT_ALIGN_RIGHT,
                                PANEL_W - PANEL_PAD_X * 2, 0);
            } else {
                int sel = (e->item_idx == m->popup_sel);
                SDL_Rect base_r = { PANEL_PAD_X, sy, PANEL_W - PANEL_PAD_X * 2, e->h };
                SDL_Rect r = sel ? util_scale_rect_c(base_r, 1.05f) : base_r;

                if (sel) {
                    ui_fx_draw_focus_pill(ren, r, 22, accent, 1.0f, 1.0f);
                } else {
                    ui_fx_draw_glass_pill(ren, r, 22, 0.88f, accent, 0.0f);
                }

                int rcy = r.y + r.h / 2;
                if (e->checked) {
                    ui_fx_draw_icon(ren, UI_ICON_CHECK, r.x + 34, rcy, 34,
                                    sel ? COL_WHITE : accent);
                }
                text_draw_mid_w(te, e->label, r.x + r.w - 24, rcy, 32,
                                sel ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                                COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 86, 0);

                if (e->progress_pct > 0) {
                    SDL_Rect pbg = { r.x + 16, r.y + r.h - 10, r.w - 32, 5 };
                    ui_fill_rounded_rect(ren, pbg, 2, (SDL_Color){ 255, 255, 255, 38 });
                    int fw = (pbg.w * e->progress_pct) / 100;
                    if (fw < 10) fw = 10;
                    if (fw > pbg.w) fw = pbg.w;
                    SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
                    ui_fill_rounded_rect(ren, pfg, 2, sel ? COL_WHITE : accent);
                }
            }
        }

        SDL_RenderSetClipRect(ren, NULL);

        if (total_h > PANEL_LIST_H) {
            int track_x = 14;
            int track_y = PANEL_LIST_TOP + 8;
            int track_h = PANEL_LIST_H - 16;
            SDL_Rect sb_track = { track_x, track_y, 6, track_h };
            ui_fill_rounded_rect(ren, sb_track, 3, (SDL_Color){ 255, 255, 255, 28 });

            float ratio_h = (float)PANEL_LIST_H / (float)total_h;
            int thumb_h = (int)roundf((float)track_h * ratio_h);
            if (thumb_h < 48) thumb_h = 48;
            int max_s = total_h - PANEL_LIST_H;
            float ratio_pos = (max_s > 0) ? ((float)m->popup_scroll_y / (float)max_s) : 0.0f;
            int thumb_y = track_y + (int)roundf((float)(track_h - thumb_h) * ratio_pos);
            SDL_Rect sb_thumb = { track_x, thumb_y, 6, thumb_h };
            ui_fill_rounded_rect(ren, sb_thumb, 3, accent);
        }
    }
}
