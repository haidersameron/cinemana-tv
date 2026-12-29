#include "home_ui.h"
#include "player_ui.h"
#include "arabic.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.0.1"
#endif

static const SDL_Color COL_BG          = {  10,  11,  15, 255 };
static const SDL_Color COL_SIDEBAR_BG  = {  13,  14,  20, 245 };
static const SDL_Color COL_SIDEBAR_DIV = { 255, 255, 255,  28 };
static const SDL_Color COL_ACCENT      = { 255,  75,  51, 255 }; /* #FF4B33 */
static const SDL_Color COL_WHITE       = { 255, 255, 255, 255 };
static const SDL_Color COL_DARK_FG     = {  16,  18,  24, 255 };
static const SDL_Color COL_TEXT_SUB    = { 184, 184, 194, 255 };
static const SDL_Color COL_SURFACE     = { 255, 255, 255,  26 };
static const SDL_Color COL_CARD_BG     = {  22,  24,  34, 255 };
static const SDL_Color COL_HERO_BG     = {  18,  21,  32, 255 };
static const SDL_Color COL_SHADOW      = {   0,   0,   0, 120 };
static const SDL_Color COL_PANEL_BG    = {  14,  15,  21, 245 };

#define SB_W_COLLAPSED  104
#define SB_W_EXPANDED   320
#define CONTENT_X       144
#define CONTENT_W       (1920 - CONTENT_X - 72) /* 1704 */

#define HERO_Y          44
#define HERO_H          456

#define ROW_HEADER_H    52
#define CARD_W          244
#define CARD_H          394
#define CARD_GAP        30
#define ROW_BLOCK_H     (ROW_HEADER_H + CARD_H + 34) /* 480 */

#define GRID_COLS       5
#define GRID_CARD_W     316
#define GRID_CARD_H     424
#define GRID_GAP_X      31
#define GRID_GAP_Y      34
#define BROWSE_TOP_Y    136
#define SRCH_GRID_TOP_Y 268

#define SD_EP_COLS      4
#define SD_EP_W         396
#define SD_EP_H         122
#define SD_EP_GAP_X     28
#define SD_EP_GAP_Y     20
#define SD_EP_TOP_Y     656
#define SD_REC_W        232
#define SD_REC_H        356
#define SD_REC_GAP      24
#define SD_STAFF_W      286
#define SD_STAFF_GAP    14
#define SD_STAFF_Y      382
#define SD_STAFF_H      52

static float clampf01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static int pt_in(int x, int y, SDL_Rect r) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

static SDL_Rect scale_rect_c(SDL_Rect r, float scale) {
    int nw = (int)roundf((float)r.w * scale);
    int nh = (int)roundf((float)r.h * scale);
    SDL_Rect out = { r.x - (nw - r.w) / 2, r.y - (nh - r.h) / 2, nw, nh };
    return out;
}

/* ============================================================================
 * Anti-Aliased SDF Icons & Smooth Hero Gradients (Zero DrawLine/DrawPoint)
 * ============================================================================ */
typedef enum {
    HUI_ICON_HOME = 0,
    HUI_ICON_SEARCH,
    HUI_ICON_SETTINGS,
    HUI_ICON_PLAY,
    HUI_ICON_CLEAR,
    HUI_ICON_BACK,
    HUI_ICON_COUNT
} HuiIconId;

static struct {
    SDL_Renderer *ren;
    SDL_Texture *icons[HUI_ICON_COUNT];
    SDL_Texture *hero_scrim_h;
    SDL_Texture *hero_scrim_v;
} g_hgfx = {0};

void hui_gfx_shutdown(void) {
    for (int i = 0; i < HUI_ICON_COUNT; i++) {
        if (g_hgfx.icons[i]) SDL_DestroyTexture(g_hgfx.icons[i]);
    }
    if (g_hgfx.hero_scrim_h) SDL_DestroyTexture(g_hgfx.hero_scrim_h);
    if (g_hgfx.hero_scrim_v) SDL_DestroyTexture(g_hgfx.hero_scrim_v);
    memset(&g_hgfx, 0, sizeof(g_hgfx));
}

static void hgfx_ensure(SDL_Renderer *ren) {
    if (g_hgfx.ren != ren) {
        hui_gfx_shutdown();
        g_hgfx.ren = ren;
    }
}

static SDL_Texture *make_tex_rgba(SDL_Renderer *ren, const uint32_t *px, int w, int h) {
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                       SDL_TEXTUREACCESS_STATIC, w, h);
    if (t) {
        SDL_UpdateTexture(t, NULL, px, w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    return t;
}

static float h_sd_seg(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = (denom > 1e-6f) ? clampf01((pax * bax + pay * bay) / denom) : 0.0f;
    float dx = pax - bax * h;
    float dy = pay - bay * h;
    return sqrtf(dx * dx + dy * dy);
}

static float h_sd_box(float px, float py, float bx, float by, float r) {
    float qx = fabsf(px) - bx + r;
    float qy = fabsf(py) - by + r;
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float in = (qx > qy ? qx : qy);
    if (in > 0.0f) in = 0.0f;
    return sqrtf(ox * ox + oy * oy) + in - r;
}

static float h_sd_tri(float px, float py,
                      float x0, float y0, float x1, float y1, float x2, float y2) {
    float d0 = h_sd_seg(px, py, x0, y0, x1, y1);
    float d1 = h_sd_seg(px, py, x1, y1, x2, y2);
    float d2 = h_sd_seg(px, py, x2, y2, x0, y0);
    float d = d0 < d1 ? d0 : d1;
    if (d2 < d) d = d2;
    float c0 = (x1 - x0) * (py - y0) - (y1 - y0) * (px - x0);
    float c1 = (x2 - x1) * (py - y1) - (y2 - y1) * (px - x1);
    float c2 = (x0 - x2) * (py - y2) - (y0 - y2) * (px - x2);
    int inside = ((c0 >= 0.0f && c1 >= 0.0f && c2 >= 0.0f) ||
                  (c0 <= 0.0f && c1 <= 0.0f && c2 <= 0.0f));
    return inside ? -d : d;
}

static float eval_hui_icon(HuiIconId id, float x, float y) {
    const float sw = 0.08f;
    switch (id) {
        case HUI_ICON_HOME: {
            float r1 = h_sd_seg(x, y, -0.60f, -0.04f, 0.0f, -0.60f) - sw;
            float r2 = h_sd_seg(x, y,  0.60f, -0.04f, 0.0f, -0.60f) - sw;
            float w1 = h_sd_seg(x, y, -0.42f, -0.16f, -0.42f, 0.56f) - sw;
            float w2 = h_sd_seg(x, y,  0.42f, -0.16f,  0.42f, 0.56f) - sw;
            float b  = h_sd_seg(x, y, -0.42f,  0.56f,  0.42f, 0.56f) - sw;
            float d = r1 < r2 ? r1 : r2;
            if (w1 < d) d = w1;
            if (w2 < d) d = w2;
            if (b  < d) d = b;
            return d;
        }
        case HUI_ICON_SEARCH: {
            float ring = fabsf(sqrtf((x + 0.14f) * (x + 0.14f) + (y + 0.14f) * (y + 0.14f)) - 0.40f) - sw;
            float hdl = h_sd_seg(x, y, 0.16f, 0.16f, 0.58f, 0.58f) - sw;
            return ring < hdl ? ring : hdl;
        }
        case HUI_ICON_SETTINGS: {
            float r = sqrtf(x * x + y * y);
            float d = fabsf(r - 0.36f) - 0.11f;
            for (int i = 0; i < 8; i++) {
                float a = (float)i * 0.78539816f;
                float tx = cosf(a) * 0.56f;
                float ty = sinf(a) * 0.56f;
                float td = sqrtf((x - tx) * (x - tx) + (y - ty) * (y - ty)) - 0.105f;
                if (td < d) d = td;
            }
            return d;
        }
        case HUI_ICON_PLAY:
            return h_sd_tri(x, y, -0.34f, -0.56f, 0.58f, 0.0f, -0.34f, 0.56f) - 0.05f;
        case HUI_ICON_CLEAR: {
            float d1 = h_sd_seg(x, y, -0.44f, -0.44f, 0.44f, 0.44f) - sw;
            float d2 = h_sd_seg(x, y,  0.44f, -0.44f, -0.44f, 0.44f) - sw;
            return d1 < d2 ? d1 : d2;
        }
        case HUI_ICON_BACK: {
            float d1 = h_sd_seg(x, y, -0.50f, 0.0f, 0.52f, 0.0f) - sw;
            float d2 = h_sd_seg(x, y, -0.50f, 0.0f, 0.0f, -0.44f) - sw;
            float d3 = h_sd_seg(x, y, -0.50f, 0.0f, 0.0f,  0.44f) - sw;
            float d = d1 < d2 ? d1 : d2;
            return d < d3 ? d : d3;
        }
        default:
            return 1.0f;
    }
}

static void draw_hui_icon(SDL_Renderer *ren, HuiIconId id, int cx, int cy, int sz, SDL_Color col) {
    hgfx_ensure(ren);
    if (!g_hgfx.icons[id]) {
        const int tsz = 88;
        float half = (float)tsz * 0.5f;
        uint32_t *px = (uint32_t *)calloc((size_t)tsz * (size_t)tsz, sizeof(uint32_t));
        if (px) {
            for (int y = 0; y < tsz; y++) {
                float ny = (((float)y + 0.5f) - half) / half;
                for (int x = 0; x < tsz; x++) {
                    float nx = (((float)x + 0.5f) - half) / half;
                    float cov = clampf01(0.5f - eval_hui_icon(id, nx, ny) * half);
                    if (cov > 0.002f) {
                        uint8_t a = (uint8_t)roundf(cov * 255.0f);
                        px[y * tsz + x] = ((uint32_t)a << 24) | 0x00FFFFFFU;
                    }
                }
            }
            g_hgfx.icons[id] = make_tex_rgba(ren, px, tsz, tsz);
            free(px);
        }
    }
    if (!g_hgfx.icons[id]) return;
    SDL_SetTextureColorMod(g_hgfx.icons[id], col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(g_hgfx.icons[id], col.a);
    SDL_Rect dst = { cx - sz / 2, cy - sz / 2, sz, sz };
    SDL_RenderCopy(ren, g_hgfx.icons[id], NULL, &dst);
}

static void draw_hero_scrims(SDL_Renderer *ren, SDL_Rect hero_r) {
    hgfx_ensure(ren);
    if (!g_hgfx.hero_scrim_h) {
        uint32_t px[256];
        for (int i = 0; i < 256; i++) {
            float t = (float)i / 255.0f;
            float a = 235.0f * (0.20f + 0.80f * t * t);
            if (a > 240.0f) a = 240.0f;
            px[i] = ((uint32_t)(uint8_t)roundf(a) << 24) | 0x00140E0AU;
        }
        g_hgfx.hero_scrim_h = make_tex_rgba(ren, px, 256, 1);
    }
    if (!g_hgfx.hero_scrim_v) {
        uint32_t px[256];
        for (int i = 0; i < 256; i++) {
            float t = (float)i / 255.0f;
            float a = 210.0f * t * t;
            px[i] = ((uint32_t)(uint8_t)roundf(a) << 24) | 0x00100C0AU;
        }
        g_hgfx.hero_scrim_v = make_tex_rgba(ren, px, 1, 256);
    }
    if (g_hgfx.hero_scrim_h) SDL_RenderCopy(ren, g_hgfx.hero_scrim_h, NULL, &hero_r);
    if (g_hgfx.hero_scrim_v) SDL_RenderCopy(ren, g_hgfx.hero_scrim_v, NULL, &hero_r);
}

/* ============================================================================
 * Geometry & Hit-Testing Helpers
 * ============================================================================ */
static const HuiScreen g_sidebar_screens[HUI_SIDEBAR_COUNT] = {
    HUI_SCREEN_HOME,
    HUI_SCREEN_SEARCH,
    HUI_SCREEN_SETTINGS
};

HuiScreen hui_sidebar_screen_for_index(int idx) {
    if (idx < 0) idx = 0;
    if (idx >= HUI_SIDEBAR_COUNT) idx = HUI_SIDEBAR_COUNT - 1;
    return g_sidebar_screens[idx];
}

int hui_sidebar_index_for_screen(HuiScreen s) {
    for (int i = 0; i < HUI_SIDEBAR_COUNT; i++) {
        if (g_sidebar_screens[i] == s) return i;
    }
    return 0;
}

int hui_sidebar_width(float expand) {
    float t = clampf01(expand);
    return (int)roundf((float)SB_W_COLLAPSED + t * (float)(SB_W_EXPANDED - SB_W_COLLAPSED));
}

SDL_Rect hui_sidebar_item_rect(int idx, float expand) {
    int sb_w = hui_sidebar_width(expand);
    int y0 = 290 + idx * 104;
    SDL_Rect r = { 16, y0, sb_w - 32, 78 };
    return r;
}

SDL_Rect hui_hero_banner_rect(float scroll_y) {
    SDL_Rect r = { CONTENT_X, HERO_Y - (int)roundf(scroll_y), CONTENT_W, HERO_H };
    return r;
}

SDL_Rect hui_hero_play_btn_rect(float scroll_y) {
    SDL_Rect hero = hui_hero_banner_rect(scroll_y);
    SDL_Rect r = { hero.x + hero.w - 340, hero.y + hero.h - 134, 286, 80 };
    return r;
}

SDL_Rect hui_retry_btn_rect(void) {
    SDL_Rect r = { CONTENT_X + (CONTENT_W - 360) / 2, 560, 360, 80 };
    return r;
}

static int home_row_base_y(int row_1based) {
    if (row_1based <= 0) return HERO_Y;
    return HERO_Y + HERO_H + 34 + (row_1based - 1) * ROW_BLOCK_H;
}

SDL_Rect hui_search_input_rect(void) {
    SDL_Rect r = { CONTENT_X + 196, 48, CONTENT_W - 196, 84 };
    return r;
}

SDL_Rect hui_search_clear_rect(void) {
    SDL_Rect r = { CONTENT_X, 48, 172, 84 };
    return r;
}

SDL_Rect hui_search_filter_rect(int col) {
    static const int w[3] = { 210, 230, 250 };
    const int gap = 24;
    int total = w[0] + w[1] + w[2] + gap * 2;
    int x = CONTENT_X + CONTENT_W - total;
    for (int i = 0; i < col && i < 3; i++) x += w[i] + gap;
    SDL_Rect r = { x, 156, (col >= 0 && col < 3) ? w[col] : 0, 72 };
    return r;
}

SDL_Rect hui_grid_back_rect(void) {
    SDL_Rect r = { CONTENT_X, 46, 176, 68 };
    return r;
}

SDL_Rect hui_settings_row_rect(int idx) {
    SDL_Rect r = { CONTENT_X + 160, 172 + idx * 102, 1380, 80 };
    return r;
}

SDL_Rect hui_sd_back_rect(void) {
    SDL_Rect r = { 96, 54, 80, 80 };
    return r;
}

SDL_Rect hui_sd_play_rect(void) {
    SDL_Rect r = { 1920 - 96 - 380, 456, 380, 80 };
    return r;
}

SDL_Rect hui_sd_staff_chip_rect(int idx, float scroll_x) {
    int right_edge = 1920 - 112;
    SDL_Rect r = {
        right_edge - (idx + 1) * SD_STAFF_W - idx * SD_STAFF_GAP + (int)roundf(scroll_x),
        SD_STAFF_Y, SD_STAFF_W, SD_STAFF_H
    };
    return r;
}

SDL_Rect hui_sd_season_tab_rect(int idx, float scroll_x) {
    const int tw = 196;
    const int gap = 18;
    /* Right-align season tabs with smooth horizontal scrolling for 8+ seasons */
    SDL_Rect r = { 1920 - 96 - (idx + 1) * tw - idx * gap + (int)roundf(scroll_x), 566, tw, 68 };
    return r;
}

int hui_hit_test_sidebar(int mx, int my, float expand) {
    int sb_w = hui_sidebar_width(expand);
    if (mx < 0 || mx > sb_w) return -1;
    for (int i = 0; i < HUI_SIDEBAR_COUNT; i++) {
        if (pt_in(mx, my, hui_sidebar_item_rect(i, expand))) return i;
    }
    return -1;
}

int hui_hit_test_home_row_card(const HuiModel *m, int mx, int my, int *out_row, int *out_col) {
    if (!m || mx < CONTENT_X) return 0;
    if (pt_in(mx, my, hui_hero_banner_rect(m->home_scroll_y))) {
        if (out_row) *out_row = 0;
        if (out_col) *out_col = m->hero_slide_idx;
        return 1;
    }
    for (int r = 0; r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        if (m->home_rows[r].count <= 0) continue;
        int row_1 = r + 1;
        int ry = home_row_base_y(row_1) + ROW_HEADER_H - (int)roundf(m->home_scroll_y);
        if (my < ry || my > ry + CARD_H) continue;
        float sx = m->home_row_scroll[row_1];
        int total_c = m->home_rows[r].count + (m->home_rows[r].has_more ? 1 : 0);
        for (int c = 0; c < total_c; c++) {
            int cx = CONTENT_X + c * (CARD_W + CARD_GAP) - (int)roundf(sx);
            SDL_Rect cr = { cx, ry, CARD_W, CARD_H };
            if (pt_in(mx, my, cr)) {
                if (out_row) *out_row = row_1;
                if (out_col) *out_col = c;
                return 1;
            }
        }
    }
    return 0;
}

static int hit_test_grid_common(int count, float scroll_y, int top_y, int mx, int my) {
    if (count <= 0 || my < top_y || mx < CONTENT_X) return -1;
    for (int i = 0; i < count; i++) {
        int col = i % GRID_COLS;
        int row = i / GRID_COLS;
        int x = CONTENT_X + col * (GRID_CARD_W + GRID_GAP_X);
        int y = top_y + row * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y);
        if (y + GRID_CARD_H < top_y || y > 1080) continue;
        SDL_Rect cr = { x, y, GRID_CARD_W, GRID_CARD_H };
        if (pt_in(mx, my, cr)) return i;
    }
    return -1;
}

int hui_hit_test_browse_grid(const HuiModel *m, int mx, int my) {
    if (!m) return -1;
    return hit_test_grid_common(m->grid_count, m->grid_scroll_y, BROWSE_TOP_Y, mx, my);
}

int hui_hit_test_search_grid(const HuiModel *m, int mx, int my) {
    if (!m) return -1;
    return hit_test_grid_common(m->search_count, m->search_scroll_y, SRCH_GRID_TOP_Y, mx, my);
}

int hui_hit_test_settings(int mx, int my) {
    for (int i = 0; i < 4; i++) {
        if (pt_in(mx, my, hui_settings_row_rect(i))) return i;
    }
    return -1;
}

int hui_hit_test_sd_episodes(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_episode_count <= 0 || my < SD_EP_TOP_Y) return -1;
    for (int i = 0; i < m->sd_episode_count; i++) {
        int col = i % SD_EP_COLS;
        int row = i / SD_EP_COLS;
        int x = 96 + col * (SD_EP_W + SD_EP_GAP_X);
        int y = SD_EP_TOP_Y + row * (SD_EP_H + SD_EP_GAP_Y) - (int)roundf(m->sd_scroll_y);
        if (y + SD_EP_H < SD_EP_TOP_Y || y > 1080) continue;
        SDL_Rect r = { x, y, SD_EP_W, SD_EP_H };
        if (pt_in(mx, my, r)) return i;
    }
    return -1;
}

static int sd_recs_header_y(const HuiModel *m) {
    if (!m) return 632;
    int is_series = (m->sd_series.kind == 2);
    if (!is_series && m->sd_season_count == 0) {
        return 632;
    }
    int ep_rows = (m->sd_episode_count > 0)
        ? ((m->sd_episode_count + SD_EP_COLS - 1) / SD_EP_COLS) : 1;
    return SD_EP_TOP_Y + ep_rows * (SD_EP_H + SD_EP_GAP_Y) + 28 - (int)roundf(m->sd_scroll_y);
}

int hui_hit_test_sd_staff(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_staff_count <= 0) return -1;
    SDL_Rect clip = { 398, SD_STAFF_Y - 6, 1920 - 112 - 398 + 8, SD_STAFF_H + 12 };
    if (!pt_in(mx, my, clip)) return -1;
    for (int i = 0; i < m->sd_staff_count; i++) {
        if (pt_in(mx, my, hui_sd_staff_chip_rect(i, m->sd_staff_scroll_x))) return i;
    }
    return -1;
}

int hui_hit_test_sd_recs(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_rec_count <= 0) return -1;
    int is_series = (m->sd_series.kind == 2);
    if ((is_series || m->sd_season_count > 0) && my < SD_EP_TOP_Y) return -1;
    int cards_y = sd_recs_header_y(m) + 46;
    if (my < cards_y || my > cards_y + SD_REC_H) return -1;
    for (int i = 0; i < m->sd_rec_count; i++) {
        int x = 96 + i * (SD_REC_W + SD_REC_GAP) - (int)roundf(m->sd_rec_scroll_x);
        if (x + SD_REC_W < 80 || x > 1920) continue;
        SDL_Rect r = { x, cards_y, SD_REC_W, SD_REC_H };
        if (pt_in(mx, my, r)) return i;
    }
    return -1;
}

float hui_home_target_scroll_y(const HuiModel *m) {
    if (!m || m->home_focus_row <= 0) return 0.0f;
    int ry = home_row_base_y(m->home_focus_row);
    int target = ry - 240;
    if (target < 0) target = 0;
    int last_y = home_row_base_y(m->home_row_count) + ROW_BLOCK_H - 1020;
    if (last_y < 0) last_y = 0;
    if (target > last_y) target = last_y;
    return (float)target;
}

float hui_home_target_row_scroll_x(int col, int count) {
    if (count <= 0 || col <= 0) return 0.0f;
    int pitch = CARD_W + CARD_GAP;
    int total_w = count * pitch - CARD_GAP;
    int max_x = total_w - CONTENT_W + 40;
    if (max_x <= 0) return 0.0f;
    int target = col * pitch - 220;
    if (target < 0) target = 0;
    if (target > max_x) target = max_x;
    return (float)target;
}

float hui_browse_target_scroll_y(int sel_idx, int top_y) {
    (void)top_y;
    if (sel_idx < 0) return 0.0f;
    int row = sel_idx / GRID_COLS;
    int target = row * (GRID_CARD_H + GRID_GAP_Y) - 48;
    if (target < 0) target = 0;
    return (float)target;
}

float hui_search_target_scroll_y(int sel_idx) {
    return hui_browse_target_scroll_y(sel_idx, SRCH_GRID_TOP_Y);
}

float hui_sd_target_season_scroll_x(int active_idx, int count) {
    if (count <= 0 || active_idx <= 0) return 0.0f;
    const int pitch = 196 + 18;
    const int vis_w = 1920 - 192;
    int max_x = count * pitch - vis_w;
    if (max_x <= 0) return 0.0f;
    int target = active_idx * pitch - 320;
    if (target < 0) target = 0;
    if (target > max_x) target = max_x;
    return (float)target;
}

float hui_sd_target_staff_scroll_x(int active_idx, int count) {
    if (count <= 0 || active_idx <= 0) return 0.0f;
    const int pitch = SD_STAFF_W + SD_STAFF_GAP;
    const int vis_w = (1920 - 112) - 406;
    int max_x = count * pitch - vis_w;
    if (max_x <= 0) return 0.0f;
    int target = active_idx * pitch - 260;
    if (target < 0) target = 0;
    if (target > max_x) target = max_x;
    return (float)target;
}

float hui_sd_target_rec_scroll_x(int sel, int count) {
    if (count <= 0 || sel <= 0) return 0.0f;
    const int pitch = SD_REC_W + SD_REC_GAP;
    const int vis_w = 1920 - 192;
    int max_x = count * pitch - SD_REC_GAP - vis_w + 24;
    if (max_x <= 0) return 0.0f;
    int target = sel * pitch - 220;
    if (target < 0) target = 0;
    if (target > max_x) target = max_x;
    return (float)target;
}

float hui_sd_target_scroll_y(int ep_sel) {
    if (ep_sel < 0) return 0.0f;
    int row = ep_sel / SD_EP_COLS;
    int target = row * (SD_EP_H + SD_EP_GAP_Y) - 24;
    if (target < 0) target = 0;
    return (float)target;
}

float hui_sd_target_scroll_y_ex(int zone, int ep_sel, int ep_count) {
    if (zone == 5) {
        if (ep_count <= 0) return 0.0f;
        int ep_rows = (ep_count + SD_EP_COLS - 1) / SD_EP_COLS;
        return (float)(ep_rows * (SD_EP_H + SD_EP_GAP_Y) + 16);
    }
    if (zone == 4) return hui_sd_target_scroll_y(ep_sel);
    return 0.0f;
}

/* ============================================================================
 * Reusable Poster Card & Retry State
 * ============================================================================ */
static void draw_poster_card(SDL_Renderer *ren, TextEngine *te,
                             const HuiCardView *item, SDL_Rect base_r,
                             int focused, int show_progress) {
    SDL_Rect r = focused ? scale_rect_c(base_r, 1.07f) : base_r;
    if (focused) {
        SDL_Rect sh = { r.x - 6, r.y + 8, r.w + 12, r.h + 8 };
        ui_fill_rounded_rect(ren, sh, 18, COL_SHADOW);
    }

    ui_fill_rounded_rect(ren, r, 14, focused ? COL_WHITE : COL_CARD_BG);

    int pad = focused ? 5 : 0;
    int poster_h = (int)roundf((float)r.h * 0.80f);
    SDL_Rect pr = { r.x + pad, r.y + pad, r.w - pad * 2, poster_h - pad };
    if (item->tex) {
        SDL_RenderCopy(ren, item->tex, NULL, &pr);
    } else {
        ui_fill_rounded_rect(ren, pr, 10, (SDL_Color){ 32, 36, 50, 255 });
    }

    if (item->kind == 2 || item->kind == 3) {
        SDL_Rect b = { pr.x + pr.w - 104, pr.y + 10, 94, 34 };
        ui_fill_rounded_rect(ren, b, 8, (SDL_Color){ 14, 15, 22, 220 });
        text_draw_mid_w(te, item->kind == 3 ? "سلسلة" : "مسلسل",
                        b.x + b.w / 2, b.y + b.h / 2, 26,
                        TEXT_WEIGHT_BOLD, COL_ACCENT, TEXT_ALIGN_CENTER, b.w - 8, 0);
    }

    if (show_progress && item->progress_percent > 0) {
        SDL_Rect pbg = { pr.x + 8, pr.y + pr.h - 14, pr.w - 16, 8 };
        ui_fill_rounded_rect(ren, pbg, 4, (SDL_Color){ 0, 0, 0, 190 });
        int fw = (pbg.w * item->progress_percent) / 100;
        if (fw < 10) fw = 10;
        if (fw > pbg.w) fw = pbg.w;
        SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
        ui_fill_rounded_rect(ren, pfg, 4, COL_ACCENT);
    }

    int ty = r.y + poster_h + (r.h - poster_h) / 2;
    SDL_Color tcol = focused ? COL_DARK_FG : COL_WHITE;
    text_draw_mid_w(te, item->title ? item->title : "",
                    r.x + r.w - 14, ty, 26,
                    focused ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                    tcol, TEXT_ALIGN_RIGHT, r.w - 28, 0);
}

static void draw_show_more_card(SDL_Renderer *ren, TextEngine *te,
                                SDL_Rect base_r, int focused) {
    SDL_Rect r = focused ? scale_rect_c(base_r, 1.07f) : base_r;
    if (focused) {
        SDL_Rect sh = { r.x - 6, r.y + 8, r.w + 12, r.h + 8 };
        ui_fill_rounded_rect(ren, sh, 18, COL_SHADOW);
    }
    ui_fill_rounded_rect(ren, r, 14, focused ? COL_WHITE : (SDL_Color){ 28, 31, 44, 255 });
    if (!focused) {
        ui_stroke_rounded_rect(ren, r, 14, 2, (SDL_Color){ 255, 255, 255, 42 });
    }
    SDL_Color fg = focused ? COL_DARK_FG : COL_WHITE;
    text_draw_mid_w(te, "+", r.x + r.w / 2, r.y + r.h / 2 - 28, 68,
                    TEXT_WEIGHT_BOLD, COL_ACCENT, TEXT_ALIGN_CENTER, r.w - 32, 0);
    text_draw_mid_w(te, "عرض المزيد", r.x + r.w / 2, r.y + r.h / 2 + 40, 30,
                    TEXT_WEIGHT_BOLD, fg, TEXT_ALIGN_CENTER, r.w - 28, 0);
}

static void draw_error_with_retry(SDL_Renderer *ren, TextEngine *te,
                                  const char *msg, int focused) {
    text_draw_mid_w(te, msg ? msg : "تعذر الاتصال بسيرفر شبكتي سينمانا",
                    CONTENT_X + CONTENT_W / 2, 480, 30, TEXT_WEIGHT_BOLD,
                    COL_ACCENT, TEXT_ALIGN_CENTER, CONTENT_W - 80, 0);
    SDL_Rect rb = hui_retry_btn_rect();
    SDL_Rect r = focused ? scale_rect_c(rb, 1.08f) : rb;
    ui_fill_rounded_rect(ren, r, 16, focused ? COL_WHITE : COL_ACCENT);
    text_draw_mid_w(te, "إعادة المحاولة", r.x + r.w / 2, r.y + r.h / 2, 32,
                    TEXT_WEIGHT_BOLD, focused ? COL_DARK_FG : COL_WHITE,
                    TEXT_ALIGN_CENTER, r.w - 32, 0);
}

/* ============================================================================
 * Screen 0: Home (Hero Slideshow + Continue Watching + Android videoGroups)
 * ============================================================================ */
static void render_home_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    if (m->home_failed && m->hero_count == 0 && m->home_row_count == 0) {
        draw_error_with_retry(ren, te, m->home_error, !m->sidebar_focused);
        return;
    }

    SDL_Rect hero = hui_hero_banner_rect(m->home_scroll_y);
    if (hero.y + hero.h > -40 && hero.y < 1080) {
        ui_fill_rounded_rect(ren, hero, 20, COL_HERO_BG);

        if (m->hero_count > 0 && m->hero_items) {
            int hi = m->hero_slide_idx % m->hero_count;
            if (hi < 0) hi = 0;
            const HuiCardView *h = &m->hero_items[hi];

            if (h->tex) {
                SDL_Rect img_r = { hero.x + 28, hero.y + 24, 290, hero.h - 48 };
                SDL_RenderCopy(ren, h->tex, NULL, &img_r);
            }
            draw_hero_scrims(ren, hero);

            SDL_Rect tag = { hero.x + hero.w - 246, hero.y + 38, 192, 42 };
            ui_fill_rounded_rect(ren, tag, 10, COL_ACCENT);
            text_draw_mid_w(te, "أحدث الأعمال", tag.x + tag.w / 2, tag.y + tag.h / 2,
                            26, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, tag.w - 16, 0);

            text_draw_w(te, h->title ? h->title : "",
                        hero.x + hero.w - 54, hero.y + 100, 52, TEXT_WEIGHT_BOLD,
                        COL_WHITE, TEXT_ALIGN_RIGHT, hero.w - 420, 1);

            char meta[128] = "";
            snprintf(meta, sizeof(meta), "%s%s%s%s%s",
                     h->kind == 2 ? "مسلسل" : "فيلم",
                     (h->year && h->year[0]) ? "  •  " : "",
                     (h->year && h->year[0]) ? h->year : "",
                     (h->stars && h->stars[0]) ? "  •  ★ " : "",
                     (h->stars && h->stars[0]) ? h->stars : "");
            text_draw_w(te, meta, hero.x + hero.w - 54, hero.y + 180, 30,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, hero.w - 420, 0);

            int hero_foc = (!m->sidebar_focused && m->home_focus_row == 0);
            SDL_Rect base_cta = hui_hero_play_btn_rect(m->home_scroll_y);
            SDL_Rect cta = hero_foc ? scale_rect_c(base_cta, 1.1f) : base_cta;
            if (hero_foc) {
                SDL_Rect sh = { cta.x - 4, cta.y + 6, cta.w + 8, cta.h + 4 };
                ui_fill_rounded_rect(ren, sh, 18, COL_SHADOW);
            }
            ui_fill_rounded_rect(ren, cta, 16, hero_foc ? COL_WHITE : COL_ACCENT);
            SDL_Color cta_fg = hero_foc ? COL_DARK_FG : COL_WHITE;
            draw_hui_icon(ren, HUI_ICON_PLAY, cta.x + cta.w - 44, cta.y + cta.h / 2, 34, cta_fg);
            text_draw_mid_w(te, h->kind == 2 ? "الحلقات" : "تشغيل الآن",
                            cta.x + cta.w - 80, cta.y + cta.h / 2,
                            32, TEXT_WEIGHT_BOLD, cta_fg, TEXT_ALIGN_RIGHT, cta.w - 96, 0);

            int dots_w = m->hero_count * 28;
            int dx0 = hero.x + (hero.w - dots_w) / 2;
            int dy = hero.y + hero.h - 26;
            for (int d = 0; d < m->hero_count; d++) {
                int active = (d == hi);
                SDL_Rect pill = { dx0 + d * 28, dy, active ? 22 : 10, 10 };
                ui_fill_rounded_rect(ren, pill, 5,
                                     active ? COL_ACCENT : (SDL_Color){ 255, 255, 255, 95 });
            }
        } else if (m->home_loading) {
            text_draw_mid_w(te, "جاري تحميل أقسام سينمانا...",
                            hero.x + hero.w / 2, hero.y + hero.h / 2, 34,
                            TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, hero.w - 80, 0);
        }
    }

    for (int r = 0; r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        const HuiRowView *rv = &m->home_rows[r];
        if (rv->count <= 0 || !rv->items) continue;
        int row_1 = r + 1;
        int base_y = home_row_base_y(row_1) - (int)roundf(m->home_scroll_y);
        if (base_y + ROW_BLOCK_H < -40 || base_y > 1120) continue;

        text_draw_w(te, rv->title ? rv->title : "", CONTENT_X + CONTENT_W, base_y, 34,
                    TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, CONTENT_W, 0);

        int cards_y = base_y + ROW_HEADER_H;
        float sx = m->home_row_scroll[row_1];
        int foc_c = (!m->sidebar_focused && m->home_focus_row == row_1) ? m->home_col[row_1] : -1;

        int total_c = rv->count + (rv->has_more ? 1 : 0);
        for (int pass = 0; pass < 2; pass++) {
            for (int c = 0; c < total_c; c++) {
                int is_foc = (c == foc_c);
                if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
                int cx = CONTENT_X + c * (CARD_W + CARD_GAP) - (int)roundf(sx);
                if (cx + CARD_W < CONTENT_X - 40 || cx > 1940) continue;
                SDL_Rect cr = { cx, cards_y, CARD_W, CARD_H };
                if (c == rv->count) {
                    draw_show_more_card(ren, te, cr, is_foc);
                } else {
                    draw_poster_card(ren, te, &rv->items[c], cr, is_foc,
                                     rv->show_progress || rv->items[c].progress_percent > 0);
                }
            }
        }
    }
}

/* ============================================================================
 * Shared Infinite-Scroll 5-Column Grid (Movies, Series, Collection, Search)
 * ============================================================================ */
static void render_infinite_grid(SDL_Renderer *ren, TextEngine *te,
                                 const HuiCardView *items, int count,
                                 int sel_idx, int grid_focused,
                                 float scroll_y, int top_y,
                                 int loading, int has_more, int failed, const char *err,
                                 const char *empty_msg) {
    if (failed && count == 0) {
        draw_error_with_retry(ren, te, err, grid_focused);
        return;
    }

    SDL_Rect clip = { CONTENT_X - 24, top_y - 16, CONTENT_W + 48, 1080 - top_y + 16 };
    SDL_RenderSetClipRect(ren, &clip);

    if (count > 0 && items) {
        int foc_i = grid_focused ? sel_idx : -1;
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < count; i++) {
                int is_foc = (i == foc_i);
                if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
                int col = i % GRID_COLS;
                int row = i / GRID_COLS;
                int x = CONTENT_X + col * (GRID_CARD_W + GRID_GAP_X);
                int y = top_y + row * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y);
                if (y + GRID_CARD_H < top_y - 40 || y > 1120) continue;
                SDL_Rect cr = { x, y, GRID_CARD_W, GRID_CARD_H };
                draw_poster_card(ren, te, &items[i], cr, is_foc, items[i].progress_percent > 0);
            }
        }
        /* Footer status row below last grid row */
        int total_rows = (count + GRID_COLS - 1) / GRID_COLS;
        int foot_y = top_y + total_rows * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y) + 12;
        if (foot_y < 1060) {
            if (loading) {
                text_draw_mid_w(te, "جاري تحميل الصفحة التالية...",
                                CONTENT_X + CONTENT_W / 2, foot_y + 24, 30,
                                TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 700, 0);
            } else if (!has_more) {
                text_draw_mid_w(te, "نهاية القائمة",
                                CONTENT_X + CONTENT_W / 2, foot_y + 24, 26,
                                TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 500, 0);
            }
        }
    } else if (loading) {
        text_draw_mid_w(te, "جاري التحميل من سيرفر شبكتي...",
                        CONTENT_X + CONTENT_W / 2, 540, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
    } else if (empty_msg) {
        text_draw_mid_w(te, empty_msg,
                        CONTENT_X + CONTENT_W / 2, 540, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 1200, 0);
    }

    SDL_RenderSetClipRect(ren, NULL);
}

static void render_browse_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    char hdr[160];
    if (m->grid_count > 0) {
        snprintf(hdr, sizeof(hdr), "%.120s   (%d%s)",
                 m->grid_title ? m->grid_title : "",
                 m->grid_count,
                 m->grid_has_more ? "+" : "");
    } else {
        snprintf(hdr, sizeof(hdr), "%.140s", m->grid_title ? m->grid_title : "");
    }
    int hdr_max_w = m->grid_show_back ? (CONTENT_W - 210) : CONTENT_W;
    text_draw_w(te, hdr, CONTENT_X + CONTENT_W, 48, 44, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, hdr_max_w, 0);

    if (m->grid_show_back) {
        SDL_Rect br = hui_grid_back_rect();
        ui_fill_rounded_rect(ren, br, 14, COL_SURFACE);
        draw_hui_icon(ren, HUI_ICON_BACK, br.x + 38, br.y + br.h / 2, 30, COL_WHITE);
        text_draw_mid_w(te, "رجوع", br.x + br.w - 28, br.y + br.h / 2, 28,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, br.w - 72, 0);
    }

    if (m->grid_loading && m->grid_count > 0) {
        text_draw_w(te, "جاري تحميل المزيد...",
                    m->grid_show_back ? (CONTENT_X + 200) : CONTENT_X,
                    60, 28, TEXT_WEIGHT_MEDIUM, COL_ACCENT, TEXT_ALIGN_LEFT, 420, 0);
    }

    render_infinite_grid(ren, te, m->grid_items, m->grid_count, m->grid_sel_idx,
                         !m->sidebar_focused, m->grid_scroll_y, BROWSE_TOP_Y,
                         m->grid_loading, m->grid_has_more, m->grid_failed, m->grid_error,
                         "لا توجد أعمال متاحة حالياً");
}

static void render_search_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    int in_foc = (!m->sidebar_focused && m->search_zone == 0 && m->search_sub_col == 0);
    int cl_foc = (!m->sidebar_focused && m->search_zone == 0 && m->search_sub_col == 1);

    SDL_Rect in_r = hui_search_input_rect();
    ui_fill_rounded_rect(ren, in_r, 16, in_foc ? COL_WHITE : COL_SURFACE);
    if (m->search_ime_active) ui_stroke_rounded_rect(ren, in_r, 16, 3, COL_ACCENT);

    SDL_Color in_fg = in_foc ? COL_DARK_FG : COL_WHITE;
    draw_hui_icon(ren, HUI_ICON_SEARCH, in_r.x + in_r.w - 44, in_r.y + in_r.h / 2, 34, in_fg);

    char display_q[320] = "";
    int has_q = (m->search_query && m->search_query[0]) ||
                (m->search_editing && m->search_editing[0]);
    if (has_q) {
        int blink = m->search_ime_active && (((m->now_ms / 500) % 2) == 0);
        snprintf(display_q, sizeof(display_q), "%s%s%s",
                 m->search_query ? m->search_query : "",
                 m->search_editing ? m->search_editing : "",
                 blink ? "|" : "");
        text_draw_mid_w(te, display_q, in_r.x + in_r.w - 86, in_r.y + in_r.h / 2,
                        34, TEXT_WEIGHT_BOLD, in_fg, TEXT_ALIGN_RIGHT, in_r.w - 110, 0);
    } else {
        const char *ph = m->search_ime_active
            ? "اكتب للبحث عبر لوحة مفاتيح النظام (عربي / English)..."
            : "اضغط OK لفتح لوحة المفاتيح والبحث في كل أعمال شبكتي...";
        text_draw_mid_w(te, ph, in_r.x + in_r.w - 86, in_r.y + in_r.h / 2,
                        30, TEXT_WEIGHT_REGULAR,
                        in_foc ? (SDL_Color){ 60, 64, 76, 255 } : COL_TEXT_SUB,
                        TEXT_ALIGN_RIGHT, in_r.w - 110, 0);
    }

    SDL_Rect cl_base = hui_search_clear_rect();
    SDL_Rect cl_r = cl_foc ? scale_rect_c(cl_base, 1.08f) : cl_base;
    ui_fill_rounded_rect(ren, cl_r, 16, cl_foc ? COL_WHITE : COL_SURFACE);
    SDL_Color cl_fg = cl_foc ? COL_DARK_FG : COL_WHITE;
    draw_hui_icon(ren, HUI_ICON_CLEAR, cl_r.x + cl_r.w - 38, cl_r.y + cl_r.h / 2, 28, cl_fg);
    text_draw_mid_w(te, "مسح", cl_r.x + cl_r.w - 72, cl_r.y + cl_r.h / 2,
                    30, TEXT_WEIGHT_BOLD, cl_fg, TEXT_ALIGN_RIGHT, cl_r.w - 84, 0);

    static const char *const flabels[3] = { "الكل", "أفلام", "مسلسلات" };
    for (int f = 0; f < 3; f++) {
        SDL_Rect fb = hui_search_filter_rect(f);
        int foc = (!m->sidebar_focused && m->search_zone == 1 && m->search_sub_col == f);
        int active = ((int)m->search_filter == f);
        SDL_Rect r = foc ? scale_rect_c(fb, 1.1f) : fb;
        SDL_Color bg = foc ? COL_WHITE : (active ? COL_ACCENT : COL_SURFACE);
        SDL_Color fg = foc ? COL_DARK_FG : COL_WHITE;
        ui_fill_rounded_rect(ren, r, 14, bg);
        text_draw_mid_w(te, flabels[f], r.x + r.w / 2, r.y + r.h / 2, 30,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        fg, TEXT_ALIGN_CENTER, r.w - 24, 0);
    }

    if (m->search_loading && m->search_count > 0) {
        char st[128];
        snprintf(st, sizeof(st), "النتائج: %d  (جاري تحميل المزيد...)", m->search_count);
        text_draw_mid_w(te, st, CONTENT_X, 192, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_LEFT, 560, 0);
    } else if (m->search_query && m->search_query[0] && !m->search_loading) {
        char st[96];
        snprintf(st, sizeof(st), "النتائج: %d%s", m->search_count, m->search_has_more ? "+" : "");
        text_draw_mid_w(te, st, CONTENT_X, 192, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_LEFT, 420, 0);
    }

    const char *empty_msg = (m->search_query && m->search_query[0])
        ? "لا توجد نتائج مطابقة — جرّب كلمة أخرى"
        : "ابحث بالعربية أو الإنجليزية في كل أفلام ومسلسلات شبكتي";
    render_infinite_grid(ren, te, m->search_results, m->search_count, m->search_sel_idx,
                         !m->sidebar_focused && m->search_zone == 2,
                         m->search_scroll_y, SRCH_GRID_TOP_Y,
                         m->search_loading, m->search_has_more, m->search_failed, m->search_error,
                         empty_msg);
}

/* ============================================================================
 * Universal Title Detail Page (Movies + Series: Info, Synopsis, Cast, Play CTA, Seasons & Episodes)
 * ============================================================================ */
static void draw_wrapped_story(TextEngine *te, const char *utf8,
                               int right_x, int start_y, int px_size,
                               SDL_Color col, int max_w, int max_lines, int line_step) {
    if (!te || !utf8 || !utf8[0] || max_lines <= 0) return;
    /* Conservative char-per-line budget tuned for 28px Noto Sans Arabic at ~1360px width */
    int max_cps = (max_w > 0 && px_size > 0) ? (int)((float)max_w / ((float)px_size * 0.56f)) : 64;
    if (max_cps < 24) max_cps = 24;

    const char *p = utf8;
    for (int line = 0; line < max_lines && *p; line++) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (!*p) break;

        const char *scan = p;
        const char *last_space = NULL;
        int cps = 0;
        while (*scan && cps < max_cps) {
            if (*scan == '\n' || *scan == '\r') break;
            if (*scan == ' ') last_space = scan;
            unsigned char c = (unsigned char)*scan;
            size_t step = (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4));
            for (size_t k = 0; k < step && *scan; k++) scan++;
            cps++;
        }

        const char *end = scan;
        if (*scan && *scan != '\n' && *scan != '\r' && last_space && last_space > p) {
            end = last_space;
        }

        size_t blen = (size_t)(end - p);
        char lbuf[320];
        utf8_copy_trunc(lbuf, sizeof(lbuf), p, (blen < sizeof(lbuf) - 4) ? blen : (sizeof(lbuf) - 4));
        blen = strlen(lbuf);

        /* Add ellipsis on the last line if story continues */
        const char *rem = end;
        while (*rem == ' ' || *rem == '\t' || *rem == '\n' || *rem == '\r') rem++;
        if (line == max_lines - 1 && *rem && blen + 3 < sizeof(lbuf)) {
            strcat(lbuf, "...");
        }

        text_draw_w(te, lbuf, right_x, start_y + line * line_step, px_size,
                    TEXT_WEIGHT_REGULAR, col, TEXT_ALIGN_RIGHT, max_w, 0);
        p = end;
    }
}

static void render_sd_recs_row(SDL_Renderer *ren, TextEngine *te,
                               const HuiModel *m, int hdr_y) {
    if (hdr_y > 1100 || hdr_y + 46 + SD_REC_H < 540) return;
    text_draw_w(te, "أعمال مشابهة", 1920 - 96, hdr_y, 32, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, 1728, 0);
    int cards_y = hdr_y + 46;
    int foc_i = (m->sd_zone == 5) ? m->sd_rec_sel : -1;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < m->sd_rec_count; i++) {
            int is_foc = (i == foc_i);
            if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
            int x = 96 + i * (SD_REC_W + SD_REC_GAP) - (int)roundf(m->sd_rec_scroll_x);
            if (x + SD_REC_W < 72 || x > 1940) continue;
            SDL_Rect cr = { x, cards_y, SD_REC_W, SD_REC_H };
            draw_poster_card(ren, te, &m->sd_recs[i], cr, is_foc, m->sd_recs[i].progress_percent > 0);
        }
    }
}

static void render_series_detail_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Rect hdr_panel = { 80, 38, 1920 - 160, 512 };
    ui_fill_rounded_rect(ren, hdr_panel, 24, (SDL_Color){ 17, 19, 28, 235 });
    ui_stroke_rounded_rect(ren, hdr_panel, 24, 2, (SDL_Color){ 255, 255, 255, 22 });

    /* Zone 0: Back button (80x80) */
    SDL_Rect back_b = hui_sd_back_rect();
    int back_foc = (m->sd_zone == 0);
    SDL_Rect back_r = back_foc ? scale_rect_c(back_b, 1.1f) : back_b;
    if (back_foc) {
        SDL_Rect sh = { back_r.x - 4, back_r.y + 6, back_r.w + 8, back_r.h + 4 };
        ui_fill_rounded_rect(ren, sh, back_r.w / 2, COL_SHADOW);
    }
    ui_fill_rounded_rect(ren, back_r, back_r.w / 2, back_foc ? COL_WHITE : COL_SURFACE);
    draw_hui_icon(ren, HUI_ICON_BACK, back_r.x + back_r.w / 2, back_r.y + back_r.h / 2,
                  38, back_foc ? COL_DARK_FG : COL_WHITE);

    /* Large sharp Poster card on the left */
    SDL_Rect pframe = { 112, 152, 248, 372 };
    SDL_Rect psh = { pframe.x - 6, pframe.y + 10, pframe.w + 12, pframe.h + 8 };
    ui_fill_rounded_rect(ren, psh, 18, COL_SHADOW);
    ui_fill_rounded_rect(ren, pframe, 14, COL_CARD_BG);
    if (m->sd_series.tex) {
        SDL_Rect pr = { pframe.x + 4, pframe.y + 4, pframe.w - 8, pframe.h - 8 };
        SDL_RenderCopy(ren, m->sd_series.tex, NULL, &pr);
    }

    int info_left = pframe.x + pframe.w + 46;
    int info_right = 1920 - 112;
    int info_w = info_right - info_left;

    /* Title */
    text_draw_w(te, m->sd_series.title ? m->sd_series.title : "",
                info_right, 62, 50, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, info_w, 1);

    /* Rating & Language rounded badges on left side of metadata bar */
    int badge_x = info_left;
    if (m->sd_age_rating && m->sd_age_rating[0]) {
        SDL_Rect br = { badge_x, 128, 132, 42 };
        ui_fill_rounded_rect(ren, br, 10, (SDL_Color){ 255, 75, 51, 52 });
        ui_stroke_rounded_rect(ren, br, 10, 2, COL_ACCENT);
        text_draw_mid_w(te, m->sd_age_rating, br.x + br.w / 2, br.y + br.h / 2, 24,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, br.w - 14, 0);
        badge_x += br.w + 14;
    }
    if (m->sd_language && m->sd_language[0]) {
        SDL_Rect lr = { badge_x, 128, 210, 42 };
        ui_fill_rounded_rect(ren, lr, 10, (SDL_Color){ 255, 255, 255, 28 });
        ui_stroke_rounded_rect(ren, lr, 10, 1, (SDL_Color){ 255, 255, 255, 70 });
        text_draw_mid_w(te, m->sd_language, lr.x + lr.w / 2, lr.y + lr.h / 2, 24,
                        TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, lr.w - 16, 0);
        badge_x += lr.w + 14;
    }
    int meta_w = info_right - badge_x;
    if (meta_w < 300) meta_w = 300;

    /* Metadata row */
    char meta[256] = "";
    size_t mpos = 0;
    int is_series = (m->sd_series.kind == 2);
    mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "%s", is_series ? "مسلسل" : "فيلم");
    if (m->sd_series.year && m->sd_series.year[0] && mpos < sizeof(meta)) {
        mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "   •   %s", m->sd_series.year);
    }
    if (m->sd_series.stars && m->sd_series.stars[0] && mpos < sizeof(meta)) {
        mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "   •   ★ %s", m->sd_series.stars);
    }
    if (m->sd_duration_min > 0 && mpos < sizeof(meta)) {
        mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "   •   %d دقيقة", m->sd_duration_min);
    }
    if (is_series && m->sd_season_count > 0 && mpos < sizeof(meta)) {
        snprintf(meta + mpos, sizeof(meta) - mpos, "   •   %d مواسم", m->sd_season_count);
    }
    text_draw_w(te, meta, info_right, 134, 30, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, meta_w, 0);

    /* Genres */
    if (m->sd_genres && m->sd_genres[0]) {
        text_draw_w(te, m->sd_genres, info_right, 180, 28, TEXT_WEIGHT_MEDIUM,
                    (SDL_Color){ 255, 138, 120, 255 }, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    /* Story (up to 4 wrapped lines) */
    if (m->sd_story && m->sd_story[0]) {
        draw_wrapped_story(te, m->sd_story, info_right, 220, 26,
                           (SDL_Color){ 226, 228, 236, 255 }, info_w, 4, 36);
    } else if (m->sd_info_loading) {
        text_draw_w(te, "جاري تحميل تفاصيل العمل...", info_right, 240, 28,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    } else {
        text_draw_w(te, "لا يتوفر وصف متاح لهذا العمل حالياً.", info_right, 240, 28,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    /* Zone 2: Focusable Cast & Crew rounded chips */
    if (m->sd_staff_count > 0 && m->sd_staff) {
        SDL_Rect st_clip = { info_left - 8, SD_STAFF_Y - 8, info_w + 16, SD_STAFF_H + 16 };
        SDL_RenderSetClipRect(ren, &st_clip);
        for (int i = 0; i < m->sd_staff_count; i++) {
            SDL_Rect base_r = hui_sd_staff_chip_rect(i, m->sd_staff_scroll_x);
            if (base_r.x + base_r.w < info_left - 24 || base_r.x > info_right + 24) continue;
            int foc = (m->sd_zone == 2 && m->sd_staff_sel == i);
            SDL_Rect r = foc ? scale_rect_c(base_r, 1.05f) : base_r;
            ui_fill_rounded_rect(ren, r, 14, foc ? COL_WHITE : (SDL_Color){ 255, 255, 255, 24 });
            if (!foc) ui_stroke_rounded_rect(ren, r, 14, 1, (SDL_Color){ 255, 255, 255, 50 });
            char chip_lbl[192];
            if (m->sd_staff[i].role[0]) {
                snprintf(chip_lbl, sizeof(chip_lbl), "%.95s  •  %.47s",
                         m->sd_staff[i].name, m->sd_staff[i].role);
            } else {
                snprintf(chip_lbl, sizeof(chip_lbl), "%.95s", m->sd_staff[i].name);
            }
            text_draw_mid_w(te, chip_lbl, r.x + r.w / 2, r.y + r.h / 2, 23,
                            foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                            foc ? COL_DARK_FG : COL_WHITE,
                            TEXT_ALIGN_CENTER, r.w - 20, 0);
        }
        SDL_RenderSetClipRect(ren, NULL);
    } else if (m->sd_actors && m->sd_actors[0]) {
        char cast_line[320];
        snprintf(cast_line, sizeof(cast_line), "البطولة:  %.260s", m->sd_actors);
        text_draw_w(te, cast_line, info_right, 392, 26, TEXT_WEIGHT_REGULAR,
                    COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    /* Zone 1: Play / Resume CTA button */
    SDL_Rect play_b = hui_sd_play_rect();
    int play_foc = (m->sd_zone == 1);
    SDL_Rect play_r = play_foc ? scale_rect_c(play_b, 1.08f) : play_b;
    if (play_foc) {
        SDL_Rect sh = { play_r.x - 6, play_r.y + 8, play_r.w + 12, play_r.h + 8 };
        ui_fill_rounded_rect(ren, sh, 18, COL_SHADOW);
    }
    ui_fill_rounded_rect(ren, play_r, 16, play_foc ? COL_WHITE : COL_ACCENT);
    SDL_Color pfg = play_foc ? COL_DARK_FG : COL_WHITE;
    draw_hui_icon(ren, HUI_ICON_PLAY, play_r.x + 48, play_r.y + play_r.h / 2, 34, pfg);
    const char *plbl = (m->sd_play_label && m->sd_play_label[0])
        ? m->sd_play_label : (is_series ? "تشغيل الحلقة 1" : "تشغيل الآن");
    text_draw_mid_w(te, plbl, play_r.x + play_r.w - 30, play_r.y + play_r.h / 2, 32,
                    TEXT_WEIGHT_BOLD, pfg, TEXT_ALIGN_RIGHT, play_r.w - 92, 0);

    if (m->sd_resume_percent > 0 && !is_series) {
        SDL_Rect prog_box = { play_b.x - 360, play_b.y + 18, 328, 44 };
        ui_fill_rounded_rect(ren, prog_box, 12, (SDL_Color){ 255, 255, 255, 18 });
        char pl[64];
        snprintf(pl, sizeof(pl), "تمت مشاهدة %d%%", m->sd_resume_percent);
        text_draw_mid_w(te, pl, prog_box.x + prog_box.w / 2, prog_box.y + 16, 26,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, prog_box.w - 20, 0);
        SDL_Rect pbg = { prog_box.x + 16, prog_box.y + 34, prog_box.w - 32, 6 };
        ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 255, 255, 255, 40 });
        int fw = (pbg.w * m->sd_resume_percent) / 100;
        if (fw < 10) fw = 10;
        if (fw > pbg.w) fw = pbg.w;
        SDL_Rect pfg_r = { pbg.x, pbg.y, fw, pbg.h };
        ui_fill_rounded_rect(ren, pfg_r, 3, COL_ACCENT);
    }

    /* Movies: compact hint + Recommendations row (Zone 5) */
    if (!is_series && m->sd_season_count == 0 && !m->sd_loading) {
        SDL_Rect hint_r = { 80, 566, 1920 - 160, 48 };
        ui_fill_rounded_rect(ren, hint_r, 12, (SDL_Color){ 16, 18, 26, 180 });
        text_draw_mid_w(te, "اضغط OK على زر التشغيل لبدء الفيلم فوراً مع الترجمة العربية وخيارات الجودة",
                        hint_r.x + hint_r.w / 2, hint_r.y + hint_r.h / 2, 24,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, hint_r.w - 48, 0);
        if (m->sd_rec_count > 0 && m->sd_recs) {
            render_sd_recs_row(ren, te, m, sd_recs_header_y(m));
        } else if (m->sd_rec_loading) {
            text_draw_mid_w(te, "جاري تحميل أعمال مشابهة...", 960, 760, 28,
                            TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 700, 0);
        }
        return;
    }

    if (m->sd_failed) {
        draw_error_with_retry(ren, te, m->sd_error ? m->sd_error : "تعذر تحميل المواسم والحلقات",
                              m->sd_zone > 2);
        return;
    }
    if (m->sd_loading) {
        text_draw_mid_w(te, "جاري تحميل المواسم والحلقات...",
                        960, 740, 34, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
        return;
    }

    /* Zone 3: Scrollable Season Tabs */
    SDL_Rect sclip = { 80, 554, 1920 - 160, 92 };
    SDL_RenderSetClipRect(ren, &sclip);
    for (int s = 0; s < m->sd_season_count; s++) {
        SDL_Rect base_r = hui_sd_season_tab_rect(s, m->sd_season_scroll_x);
        if (base_r.x + base_r.w < 60 || base_r.x > 1940) continue;
        int foc = (m->sd_zone == 3 && m->sd_active_season_idx == s);
        int active = (m->sd_active_season_idx == s);
        SDL_Rect r = foc ? scale_rect_c(base_r, 1.07f) : base_r;
        SDL_Color bg = foc ? COL_WHITE : (active ? COL_ACCENT : COL_SURFACE);
        SDL_Color fg = foc ? COL_DARK_FG : COL_WHITE;
        ui_fill_rounded_rect(ren, r, 14, bg);
        char slbl[48];
        snprintf(slbl, sizeof(slbl), "الموسم %d", m->sd_seasons ? m->sd_seasons[s] : (s + 1));
        text_draw_mid_w(te, slbl, r.x + r.w / 2, r.y + r.h / 2, 28,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        fg, TEXT_ALIGN_CENTER, r.w - 18, 0);
    }
    SDL_RenderSetClipRect(ren, NULL);

    /* Zone 4: Episodes Grid + Zone 5: Recommendations row (below episodes) */
    SDL_Rect clip = { 72, SD_EP_TOP_Y - 10, 1920 - 144, 1080 - SD_EP_TOP_Y + 10 };
    SDL_RenderSetClipRect(ren, &clip);

    if (m->sd_episode_count > 0 && m->sd_episodes) {
        int foc_i = (m->sd_zone == 4) ? m->sd_ep_sel : -1;
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < m->sd_episode_count; i++) {
                int is_foc = (i == foc_i);
                if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
                int col = i % SD_EP_COLS;
                int row = i / SD_EP_COLS;
                int x = 96 + col * (SD_EP_W + SD_EP_GAP_X);
                int y = SD_EP_TOP_Y + row * (SD_EP_H + SD_EP_GAP_Y) - (int)roundf(m->sd_scroll_y);
                if (y + SD_EP_H < SD_EP_TOP_Y - 30 || y > 1100) continue;

                SDL_Rect base_r = { x, y, SD_EP_W, SD_EP_H };
                SDL_Rect r = is_foc ? scale_rect_c(base_r, 1.06f) : base_r;
                if (is_foc) {
                    SDL_Rect sh = { r.x - 4, r.y + 6, r.w + 8, r.h + 4 };
                    ui_fill_rounded_rect(ren, sh, 16, COL_SHADOW);
                }
                ui_fill_rounded_rect(ren, r, 14, is_foc ? COL_WHITE : COL_CARD_BG);

                const HuiCardView *ep = &m->sd_episodes[i];
                SDL_Color fg = is_foc ? COL_DARK_FG : COL_WHITE;
                SDL_Color sub = is_foc ? (SDL_Color){ 60, 64, 76, 255 } : COL_TEXT_SUB;
                draw_hui_icon(ren, HUI_ICON_PLAY, r.x + 42, r.y + r.h / 2, 32,
                              is_foc ? COL_DARK_FG : COL_ACCENT);

                char ep_lbl[64];
                snprintf(ep_lbl, sizeof(ep_lbl), "الحلقة %d",
                         ep->episode_num > 0 ? ep->episode_num : (i + 1));
                text_draw_w(te, ep_lbl, r.x + r.w - 24, r.y + 20, 32,
                            TEXT_WEIGHT_BOLD, fg, TEXT_ALIGN_RIGHT, r.w - 96, 0);
                if (ep->title && ep->title[0]) {
                    text_draw_w(te, ep->title, r.x + r.w - 24, r.y + 66, 26,
                                TEXT_WEIGHT_REGULAR, sub, TEXT_ALIGN_RIGHT, r.w - 96, 0);
                }
                if (ep->progress_percent > 0) {
                    SDL_Rect pbg = { r.x + 14, r.y + r.h - 12, r.w - 28, 6 };
                    ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 0, 0, 0, 120 });
                    int fw = (pbg.w * ep->progress_percent) / 100;
                    if (fw < 10) fw = 10;
                    if (fw > pbg.w) fw = pbg.w;
                    SDL_Rect pfg_r = { pbg.x, pbg.y, fw, pbg.h };
                    ui_fill_rounded_rect(ren, pfg_r, 3, COL_ACCENT);
                }
            }
        }
    } else {
        text_draw_mid_w(te, "لا توجد حلقات متاحة لهذا الموسم",
                        960, 740, 32, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
    }

    if (m->sd_rec_count > 0 && m->sd_recs) {
        render_sd_recs_row(ren, te, m, sd_recs_header_y(m));
    }

    SDL_RenderSetClipRect(ren, NULL);
}

static void render_settings_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    text_draw_w(te, "الإعدادات", CONTENT_X + CONTENT_W, 54, 48, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, CONTENT_W, 0);

    static const char *const sz_names[3] = { "صغير (48)", "متوسط (60)", "كبير (72)" };
    int sz_idx = (m->sub_size_level >= 0 && m->sub_size_level <= 2) ? m->sub_size_level : 1;

    char rows[4][128];
    snprintf(rows[0], sizeof(rows[0]), "حجم الترجمة الافتراضي:   %s", sz_names[sz_idx]);
    snprintf(rows[1], sizeof(rows[1]), "تفعيل الترجمة تلقائياً:   %s", m->sub_enabled ? "مفعّلة" : "متوقفة");
    snprintf(rows[2], sizeof(rows[2]), "معلومات المطور (HUD):   %s", m->show_dev_hud ? "مفعّل" : "مخفي");
    snprintf(rows[3], sizeof(rows[3]), "مسح سجل متابعة المشاهدة   (%d)", m->cw_saved_count);

    for (int i = 0; i < 4; i++) {
        SDL_Rect base_r = hui_settings_row_rect(i);
        int foc = (!m->sidebar_focused && m->settings_sel == i);
        SDL_Rect r = foc ? scale_rect_c(base_r, 1.04f) : base_r;
        if (foc) {
            SDL_Rect sh = { r.x - 4, r.y + 6, r.w + 8, r.h + 4 };
            ui_fill_rounded_rect(ren, sh, 18, COL_SHADOW);
        }
        ui_fill_rounded_rect(ren, r, 16, foc ? COL_WHITE : COL_SURFACE);
        text_draw_mid_w(te, rows[i], r.x + r.w - 36, r.y + r.h / 2, 34,
                        foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        foc ? COL_DARK_FG : COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 72, 0);
    }

    SDL_Rect info_r = { CONTENT_X + 160, 620, 1380, 110 };
    ui_fill_rounded_rect(ren, info_r, 16, (SDL_Color){ 16, 18, 26, 220 });
    char info[256];
    snprintf(info, sizeof(info),
             "Cinemana C (v" CINEMANA_VERSION ")  |  %dx%d->%dx%d  |  RAM: %.1fMB  |  Tex: %d (%.1fMB)  |  %.0f FPS",
             m->win_w, m->win_h, m->out_w, m->out_h, m->rss_mb, m->tex_count, m->tex_mb, m->fps);
    text_draw_mid_w(te, info, info_r.x + info_r.w / 2, info_r.y + info_r.h / 2, 26,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, info_r.w - 48, 0);
}

/* ============================================================================
 * Left Vertical Collapsible Sidebar (3 items: Home, Search, Settings)
 * ============================================================================ */
static void render_sidebar(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    int sb_w = hui_sidebar_width(m->sidebar_expand);
    SDL_Rect sb = { 0, 0, sb_w, 1080 };
    SDL_SetRenderDrawColor(ren, COL_SIDEBAR_BG.r, COL_SIDEBAR_BG.g, COL_SIDEBAR_BG.b, COL_SIDEBAR_BG.a);
    SDL_RenderFillRect(ren, &sb);

    SDL_Rect div = { sb_w - 2, 0, 2, 1080 };
    SDL_SetRenderDrawColor(ren, COL_SIDEBAR_DIV.r, COL_SIDEBAR_DIV.g, COL_SIDEBAR_DIV.b, COL_SIDEBAR_DIV.a);
    SDL_RenderFillRect(ren, &div);

    SDL_Rect brand = { 24, 54, 56, 56 };
    ui_fill_rounded_rect(ren, brand, 14, COL_ACCENT);
    text_draw_mid_w(te, "C", brand.x + brand.w / 2, brand.y + brand.h / 2,
                    34, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, 48, 0);
    if (m->sidebar_expand > 0.45f) {
        Uint8 ta = (Uint8)roundf(clampf01((m->sidebar_expand - 0.45f) / 0.55f) * 255.0f);
        text_draw_mid_w(te, "سينمانا", sb_w - 28, brand.y + brand.h / 2, 34,
                        TEXT_WEIGHT_BOLD, (SDL_Color){ 255, 255, 255, ta },
                        TEXT_ALIGN_RIGHT, sb_w - 110, 0);
    }

    static const HuiIconId sicons[HUI_SIDEBAR_COUNT] = {
        HUI_ICON_HOME, HUI_ICON_SEARCH, HUI_ICON_SETTINGS
    };
    static const char *const slabels[HUI_SIDEBAR_COUNT] = {
        "الرئيسية", "البحث", "الإعدادات"
    };

    for (int i = 0; i < HUI_SIDEBAR_COUNT; i++) {
        SDL_Rect base_r = hui_sidebar_item_rect(i, m->sidebar_expand);
        int foc = (m->sidebar_focused && m->sidebar_sel == i);
        int active = (hui_sidebar_screen_for_index(i) == m->active_screen);
        SDL_Rect r = foc ? scale_rect_c(base_r, 1.06f) : base_r;

        if (foc) {
            ui_fill_rounded_rect(ren, r, 16, COL_WHITE);
        } else if (active) {
            ui_fill_rounded_rect(ren, r, 16, (SDL_Color){ 255, 75, 51, 42 });
        }
        if (active) {
            SDL_Rect ind = { 4, r.y + 16, 6, r.h - 32 };
            ui_fill_rounded_rect(ren, ind, 3, COL_ACCENT);
        }

        SDL_Color fg = foc ? COL_DARK_FG : (active ? COL_WHITE : COL_TEXT_SUB);
        int icon_cx = r.x + 36;
        int cy = r.y + r.h / 2;
        draw_hui_icon(ren, sicons[i], icon_cx, cy, 34, fg);

        if (m->sidebar_expand > 0.35f) {
            Uint8 la = (Uint8)roundf(clampf01((m->sidebar_expand - 0.35f) / 0.65f) * 255.0f);
            SDL_Color lcol = { fg.r, fg.g, fg.b, la };
            text_draw_mid_w(te, slabels[i], r.x + r.w - 22, cy, 30,
                            (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                            lcol, TEXT_ALIGN_RIGHT, r.w - 86, 0);
        }
    }
}

void hui_render(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    if (!ren || !te || !m) return;

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, COL_BG.r, COL_BG.g, COL_BG.b, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    if (m->active_screen == HUI_SCREEN_SERIES_DETAIL) {
        render_series_detail_screen(ren, te, m);
    } else {
        if (m->active_screen == HUI_SCREEN_HOME) {
            render_home_screen(ren, te, m);
        } else if (m->active_screen == HUI_SCREEN_COLLECTION_GRID) {
            render_browse_screen(ren, te, m);
        } else if (m->active_screen == HUI_SCREEN_SEARCH) {
            render_search_screen(ren, te, m);
        } else {
            render_settings_screen(ren, te, m);
        }
        render_sidebar(ren, te, m);
    }

    if (m->show_toast && m->toast_msg && m->toast_msg[0]) {
        SDL_Rect tbox = { 560, 44, 800, 72 };
        ui_fill_rounded_rect(ren, tbox, 16, COL_PANEL_BG);
        ui_stroke_rounded_rect(ren, tbox, 16, 2, COL_SIDEBAR_DIV);
        text_draw_mid_w(te, m->toast_msg, 960, tbox.y + tbox.h / 2, 32,
                        TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, tbox.w - 48, 0);
    }
}
