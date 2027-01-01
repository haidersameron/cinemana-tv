#include "home_ui.h"
#include "player_ui.h"
#include "arabic.h"
#include "ui_fx.h"
#include "util.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.3.1"
#endif

static const SDL_Color COL_BRAND_RED   = { 199,  21,  11, 255 }; /* #C7150B */
static const SDL_Color COL_ACCENT      = { 255,  75,  51, 255 }; /* #FF4B33 */
static const SDL_Color COL_WHITE       = { 255, 255, 255, 255 };
static const SDL_Color COL_TEXT_SUB    = { 184, 184, 194, 255 };
static const SDL_Color COL_SHADOW      = {   0,   0,   0, 115 };

/* Full horizontal width reclaimed after replacing left sidebar with floating glass top bar */
#define CONTENT_X       48
#define CONTENT_W       (1920 - CONTENT_X * 2) /* 1824 */

/* 3-Capsule Floating Glass Top Bar geometry (1920x1080, RTL, y_center = 50) */
#define TB_BRAND_W      224
#define TB_BRAND_H      68
#define TB_BRAND_X      (CONTENT_X + CONTENT_W - TB_BRAND_W) /* 1648 */
#define TB_BRAND_Y      16

#define TB_TAB_PAD      8
#define TB_TAB_GAP      10
#define TB_TAB_W        240
#define TB_TAB_H        62
#define TB_CENTER_W     (TB_TAB_PAD * 2 + TB_TAB_W * 3 + TB_TAB_GAP * 2) /* 756 */
#define TB_CENTER_H     78
#define TB_CENTER_X     (960 - TB_CENTER_W / 2) /* 582 */
#define TB_CENTER_Y     11

#define TB_SET_X        CONTENT_X /* 48 */
#define TB_SET_Y        16
#define TB_SET_W        TB_BRAND_W /* 224 */
#define TB_SET_H        TB_BRAND_H /* 68 */

/* Unfold Home / Movies / Series row rhythm */
#define UF_STAGE_TITLE_Y 122
#define UF_TITLE_H_MIN   44
#define UF_TITLE_H_MAX   48
#define UF_ROW_BOT_MIN   28
#define UF_ROW_BOT_MAX   34
#define UF_COMPACT_STRIDE (UF_TITLE_H_MIN + UF_CH + UF_ROW_BOT_MIN) /* 297 */

/* 5-Column Browse & Search grids shifted below top bar (y > 112) */
#define GRID_COLS       5
#define GRID_CARD_W     336
#define GRID_CARD_H     448
#define GRID_GAP_X      36
#define GRID_GAP_Y      34
#define BROWSE_TOP_Y    202
#define SRCH_GRID_TOP_Y 314

/* Universal Detail Page geometry */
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

/* Shared Glass Sort Dropdown geometry (7 items) */
#define SORT_DD_W       340
#define SORT_DD_ROW_H   56
#define SORT_DD_PAD     12
#define SORT_DD_GAP     6

void hui_gfx_shutdown(void) {
    ui_fx_shutdown();
}

/* ============================================================================
 * 3-Capsule Floating Glass Top Bar Geometry & Index Mapping (5 RTL items)
 * ============================================================================ */
static const HuiScreen g_sidebar_screens[HUI_SIDEBAR_COUNT] = {
    HUI_SCREEN_HOME,
    HUI_SCREEN_MOVIES,
    HUI_SCREEN_SERIES,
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
    (void)expand;
    return 0;
}

SDL_Rect hui_topbar_brand_rect(void) {
    SDL_Rect r = { TB_BRAND_X, TB_BRAND_Y, TB_BRAND_W, TB_BRAND_H };
    return r;
}

SDL_Rect hui_topbar_center_rect(void) {
    SDL_Rect r = { TB_CENTER_X, TB_CENTER_Y, TB_CENTER_W, TB_CENTER_H };
    return r;
}

SDL_Rect hui_sidebar_item_rect(int idx, float expand) {
    (void)expand;
    if (idx == 0) {
        return hui_topbar_brand_rect();
    }
    if (idx == 1) {
        SDL_Rect r = { TB_CENTER_X + TB_TAB_PAD + 2 * (TB_TAB_W + TB_TAB_GAP),
                       TB_CENTER_Y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
        return r;
    }
    if (idx == 2) {
        SDL_Rect r = { TB_CENTER_X + TB_TAB_PAD + 1 * (TB_TAB_W + TB_TAB_GAP),
                       TB_CENTER_Y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
        return r;
    }
    if (idx == 3) {
        SDL_Rect r = { TB_CENTER_X + TB_TAB_PAD,
                       TB_CENTER_Y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
        return r;
    }
    if (idx == 4) {
        SDL_Rect r = { TB_SET_X, TB_SET_Y, TB_SET_W, TB_SET_H };
        return r;
    }
    SDL_Rect z = { 0, 0, 0, 0 };
    return z;
}

int hui_hit_test_sidebar(int mx, int my, float expand) {
    for (int i = 0; i < HUI_SIDEBAR_COUNT; i++) {
        if (util_pt_in(mx, my, hui_sidebar_item_rect(i, expand))) return i;
    }
    return -1;
}

int hui_hit_test_topbar_brand(int mx, int my) {
    return util_pt_in(mx, my, hui_topbar_brand_rect());
}

/* ============================================================================
 * Unfold Home Screen Geometry (O(C) Running-Cursor Zero-Jitter RTL Carousel)
 * ============================================================================ */
static inline float unfold_row_title_h(float uk) {
    return (float)UF_TITLE_H_MIN + (float)(UF_TITLE_H_MAX - UF_TITLE_H_MIN) * util_clampf01(uk);
}

static inline float unfold_row_card_h(float uk) {
    return (float)UF_CH + (float)(UF_SH - UF_CH) * util_clampf01(uk);
}

static inline float unfold_row_block_h(float uk) {
    uk = util_clampf01(uk);
    float bot = (float)UF_ROW_BOT_MIN + (float)(UF_ROW_BOT_MAX - UF_ROW_BOT_MIN) * uk;
    return unfold_row_title_h(uk) + unfold_row_card_h(uk) + bot;
}

static float unfold_row_top_y(const HuiModel *m, int row) {
    float y = (float)UF_STAGE_TITLE_Y - m->home_scroll_y;
    for (int r = 0; r < row && r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        y += unfold_row_block_h(m->home_row_uk[r]);
    }
    return y;
}

typedef struct {
    float uk;
    float fc;
    float bw;
    float bh;
    float gap;
    float cards_y;
    float right_cursor;
} UnfoldRowGeom;

static void unfold_row_geom_init(const HuiModel *m, int row, float title_y, UnfoldRowGeom *g) {
    g->uk = util_clampf01(m->home_row_uk[row]);
    g->fc = m->home_row_fc[row];
    g->bw = (float)UF_CW + (float)(UF_SW - UF_CW) * g->uk;
    g->bh = unfold_row_card_h(g->uk);
    g->gap = (float)UF_CGAP + (float)(UF_SGAP - UF_CGAP) * g->uk;
    g->cards_y = title_y + unfold_row_title_h(g->uk);
    if (row == m->home_stage_row && fabsf(m->home_nudge_y) > 0.01f) {
        g->cards_y += m->home_nudge_y;
    }
    g->right_cursor = (float)(CONTENT_X + CONTENT_W) + m->home_row_scroll[row];
    if (row == m->home_stage_row && fabsf(m->home_nudge_x) > 0.01f) {
        g->right_cursor += m->home_nudge_x;
    }
}

static inline SDL_Rect unfold_row_next_rect(UnfoldRowGeom *g, int col, float *out_u) {
    float u = ui_unfold_open_factor(col, g->fc, g->uk);
    float wi = g->bw + (float)(UF_UW - UF_SW) * u;
    SDL_Rect r = {
        (int)roundf(g->right_cursor - wi),
        (int)roundf(g->cards_y),
        (int)roundf(wi),
        (int)roundf(g->bh)
    };
    g->right_cursor -= (wi + g->gap);
    if (out_u) *out_u = u;
    return r;
}

static inline int unfold_row_total_cards(const HuiRowView *rv) {
    if (!rv) return 0;
    return rv->count + ((rv->has_more || rv->has_sort) ? 1 : 0);
}

SDL_Rect hui_unfold_merged_viewall_rect(SDL_Rect unit_r) {
    int info_w = (int)roundf((float)unit_r.w * (540.0f / 1180.0f));
    if (info_w < 260 || unit_r.h < 140) {
        SDL_Rect z = { 0, 0, 0, 0 };
        return z;
    }
    int tw = info_w - 48;
    int gap = 16;
    int bw1 = ((tw - gap) * 44) / 100;
    SDL_Rect r = { unit_r.x + info_w - 24 - bw1, unit_r.y + unit_r.h - 84, bw1, 56 };
    return r;
}

SDL_Rect hui_unfold_merged_sort_rect(SDL_Rect unit_r) {
    int info_w = (int)roundf((float)unit_r.w * (540.0f / 1180.0f));
    if (info_w < 260 || unit_r.h < 140) {
        SDL_Rect z = { 0, 0, 0, 0 };
        return z;
    }
    int tw = info_w - 48;
    int gap = 16;
    int bw1 = ((tw - gap) * 44) / 100;
    int bw2 = tw - gap - bw1;
    SDL_Rect r = { unit_r.x + 24, unit_r.y + unit_r.h - 84, bw2, 56 };
    return r;
}

SDL_Rect hui_unfold_card_rect(const HuiModel *m, int row, int col) {
    SDL_Rect zero = { 0, 0, 0, 0 };
    if (!m || row < 0 || row >= m->home_row_count || row >= HUI_MAX_HOME_ROWS) return zero;
    const HuiRowView *rv = &m->home_rows[row];
    int total_c = unfold_row_total_cards(rv);
    if (col < 0 || col >= total_c) return zero;

    UnfoldRowGeom g;
    unfold_row_geom_init(m, row, unfold_row_top_y(m, row), &g);
    for (int i = 0; i < col; i++) {
        float u = ui_unfold_open_factor(i, g.fc, g.uk);
        float wi = g.bw + (float)(UF_UW - UF_SW) * u;
        g.right_cursor -= (wi + g.gap);
    }
    return unfold_row_next_rect(&g, col, NULL);
}

int hui_unfold_carry_col(const HuiModel *m, int from_row, int from_col, int to_row) {
    if (!m || to_row < 0 || to_row >= m->home_row_count || to_row >= HUI_MAX_HOME_ROWS) return 0;
    const HuiRowView *trv = &m->home_rows[to_row];
    int total_to = unfold_row_total_cards(trv);
    if (total_to <= 0) return 0;

    SDL_Rect src_r = hui_unfold_card_rect(m, from_row, from_col);
    int target_cx = (src_r.w > 0) ? (src_r.x + src_r.w / 2) : (CONTENT_X + CONTENT_W - 200);

    UnfoldRowGeom g;
    unfold_row_geom_init(m, to_row, unfold_row_top_y(m, to_row), &g);

    int best_c = 0;
    int best_dist = 10000000;
    for (int c = 0; c < total_to; c++) {
        SDL_Rect cr = unfold_row_next_rect(&g, c, NULL);
        int cx = cr.x + cr.w / 2;
        int d = abs(cx - target_cx);
        if (d < best_dist) {
            best_dist = d;
            best_c = c;
        }
    }
    return best_c;
}

float hui_unfold_target_row_scroll_x(int col, int count, int is_stage) {
    if (count <= 0) return 0.0f;
    if (col < 0) col = 0;
    if (col >= count) col = count - 1;

    if (is_stage) {
        int pitch = UF_SW + UF_SGAP;
        int total_w = (count - 1) * pitch + UF_UW;
        int max_sx = total_w - CONTENT_W;
        if (max_sx <= 0) return 0.0f;
        int pos_c = col * pitch;
        int target = (col > 0) ? (pos_c - 180) : 0;
        if (target < 0) target = 0;
        if (target > max_sx) target = max_sx;
        return (float)target;
    } else {
        int pitch = UF_CW + UF_CGAP;
        int total_w = count * pitch - UF_CGAP;
        int max_sx = total_w - CONTENT_W;
        if (max_sx <= 0) return 0.0f;
        int target = (col > 0) ? (col * pitch - 240) : 0;
        if (target < 0) target = 0;
        if (target > max_sx) target = max_sx;
        return (float)target;
    }
}

float hui_home_target_scroll_y(const HuiModel *m) {
    if (!m || m->home_stage_row <= 0) return 0.0f;
    return (float)(m->home_stage_row * UF_COMPACT_STRIDE);
}

float hui_home_target_row_scroll_x(int col, int count) {
    return hui_unfold_target_row_scroll_x(col, count, 1);
}

int hui_hit_test_home_row_card(const HuiModel *m, int mx, int my, int *out_row, int *out_col) {
    if (!m || my < UF_CLIP_TOP || mx < CONTENT_X || mx > CONTENT_X + CONTENT_W) return 0;
    float row_y = (float)UF_STAGE_TITLE_Y - m->home_scroll_y;
    for (int r = 0; r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        float uk = util_clampf01(m->home_row_uk[r]);
        float block_h = unfold_row_block_h(uk);
        const HuiRowView *rv = &m->home_rows[r];
        int total_c = unfold_row_total_cards(rv);

        if (total_c > 0) {
            UnfoldRowGeom g;
            unfold_row_geom_init(m, r, row_y, &g);
            if ((float)my >= g.cards_y && (float)my <= g.cards_y + g.bh) {
                for (int c = 0; c < total_c; c++) {
                    SDL_Rect cr = unfold_row_next_rect(&g, c, NULL);
                    if (cr.x + cr.w < CONTENT_X) break; /* remaining cards are further left */
                    if (cr.x > CONTENT_X + CONTENT_W) continue;
                    if (util_pt_in(mx, my, cr)) {
                        if (out_row) *out_row = r;
                        if (out_col) *out_col = c;
                        return 1;
                    }
                }
            }
        }
        row_y += block_h;
    }
    return 0;
}

/* ============================================================================
 * Shared Screen Geometry & Hit-Testing (Shifted below y = 112 for Top Bar)
 * ============================================================================ */
SDL_Rect hui_retry_btn_rect(void) {
    SDL_Rect r = { CONTENT_X + (CONTENT_W - 360) / 2, 560, 360, 80 };
    return r;
}

SDL_Rect hui_grid_back_rect(void) {
    /* Right side (RTL): x = 48 + 1824 - 176 = 1696 */
    SDL_Rect r = { CONTENT_X + CONTENT_W - 176, 118, 176, 68 };
    return r;
}

SDL_Rect hui_grid_sort_rect(void) {
    /* Left side (RTL): x = 48 */
    SDL_Rect r = { CONTENT_X, 118, 300, 68 };
    return r;
}

SDL_Rect hui_sort_dropdown_rect(SDL_Rect anchor) {
    int dd_h = SORT_DD_PAD * 2 + SORT_MODE_COUNT * SORT_DD_ROW_H + (SORT_MODE_COUNT - 1) * SORT_DD_GAP;
    int dd_y = anchor.y + anchor.h + 10;
    if (dd_y + dd_h > 1040) {
        dd_y = anchor.y - 10 - dd_h;
        if (dd_y < 104) dd_y = 104;
    }
    int dd_x = anchor.x;
    if (dd_x < CONTENT_X) dd_x = CONTENT_X;
    if (dd_x > 1920 - CONTENT_X - SORT_DD_W) dd_x = 1920 - CONTENT_X - SORT_DD_W;
    SDL_Rect r = { dd_x, dd_y, SORT_DD_W, dd_h };
    return r;
}

int hui_hit_test_sort_dropdown(SDL_Rect anchor, int mx, int my) {
    SDL_Rect dd = hui_sort_dropdown_rect(anchor);
    if (!util_pt_in(mx, my, dd)) return -1;
    for (int i = 0; i < SORT_MODE_COUNT; i++) {
        SDL_Rect rr = {
            dd.x + SORT_DD_PAD,
            dd.y + SORT_DD_PAD + i * (SORT_DD_ROW_H + SORT_DD_GAP),
            dd.w - SORT_DD_PAD * 2,
            SORT_DD_ROW_H
        };
        if (util_pt_in(mx, my, rr)) return i;
    }
    return -1;
}

SDL_Rect hui_search_input_rect(void) {
    SDL_Rect r = { CONTENT_X + 196, 118, CONTENT_W - 196, 84 };
    return r;
}

SDL_Rect hui_search_clear_rect(void) {
    SDL_Rect r = { CONTENT_X, 118, 172, 84 };
    return r;
}

SDL_Rect hui_search_filter_rect(int col) {
    static const int w[3] = { 210, 230, 250 };
    const int gap = 24;
    int total = w[0] + w[1] + w[2] + gap * 2;
    int x = CONTENT_X + CONTENT_W - total;
    for (int i = 0; i < col && i < 3; i++) x += w[i] + gap;
    SDL_Rect r = { x, 222, (col >= 0 && col < 3) ? w[col] : 0, 72 };
    return r;
}

SDL_Rect hui_settings_row_rect(int idx) {
    SDL_Rect r = { CONTENT_X + 222, 212 + idx * 102, 1380, 80 };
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
    SDL_Rect r = { 1920 - 96 - (idx + 1) * tw - idx * gap + (int)roundf(scroll_x), 566, tw, 68 };
    return r;
}

static int hit_test_grid_common(int count, float scroll_y, int top_y, int mx, int my) {
    if (count <= 0 || my < top_y || mx < CONTENT_X || mx > CONTENT_X + CONTENT_W) return -1;
    for (int i = 0; i < count; i++) {
        int col = i % GRID_COLS;
        int row = i / GRID_COLS;
        int x = (CONTENT_X + CONTENT_W) - (col + 1) * GRID_CARD_W - col * GRID_GAP_X;
        int y = top_y + row * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y);
        if (y + GRID_CARD_H < top_y || y > 1080) continue;
        SDL_Rect cr = { x, y, GRID_CARD_W, GRID_CARD_H };
        if (util_pt_in(mx, my, cr)) return i;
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
    for (int i = 0; i < 3; i++) {
        if (util_pt_in(mx, my, hui_settings_row_rect(i))) return i;
    }
    return -1;
}

int hui_hit_test_sd_episodes(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_episode_count <= 0 || my < SD_EP_TOP_Y) return -1;
    for (int i = 0; i < m->sd_episode_count; i++) {
        int col = i % SD_EP_COLS;
        int row = i / SD_EP_COLS;
        int x = (1920 - 96) - (col + 1) * SD_EP_W - col * SD_EP_GAP_X;
        int y = SD_EP_TOP_Y + row * (SD_EP_H + SD_EP_GAP_Y) - (int)roundf(m->sd_scroll_y);
        if (y + SD_EP_H < SD_EP_TOP_Y || y > 1080) continue;
        SDL_Rect r = { x, y, SD_EP_W, SD_EP_H };
        if (util_pt_in(mx, my, r)) return i;
    }
    return -1;
}

static int sd_recs_header_y(const HuiModel *m) {
    if (!m) return 574;
    int is_series = (m->sd_series.kind == 2);
    if (!is_series && m->sd_season_count == 0) {
        return 574;
    }
    int ep_rows = (m->sd_episode_count > 0)
        ? ((m->sd_episode_count + SD_EP_COLS - 1) / SD_EP_COLS) : 1;
    return SD_EP_TOP_Y + ep_rows * (SD_EP_H + SD_EP_GAP_Y) + 28 - (int)roundf(m->sd_scroll_y);
}

int hui_hit_test_sd_staff(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_staff_count <= 0) return -1;
    SDL_Rect clip = { 398, SD_STAFF_Y - 6, 1920 - 112 - 398 + 8, SD_STAFF_H + 12 };
    if (!util_pt_in(mx, my, clip)) return -1;
    for (int i = 0; i < m->sd_staff_count; i++) {
        if (util_pt_in(mx, my, hui_sd_staff_chip_rect(i, m->sd_staff_scroll_x))) return i;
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
        int x = (1920 - 96) - (i + 1) * SD_REC_W - i * SD_REC_GAP + (int)roundf(m->sd_rec_scroll_x);
        if (x + SD_REC_W < 80 || x > 1920) continue;
        SDL_Rect r = { x, cards_y, SD_REC_W, SD_REC_H };
        if (util_pt_in(mx, my, r)) return i;
    }
    return -1;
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
 * Shared Text Wrapping & Reusable Cards
 * ============================================================================ */
static int draw_wrapped_text(TextEngine *te, const char *utf8,
                             int right_x, int start_y, int px_size,
                             TextWeight weight, SDL_Color col,
                             int max_w, int max_lines, int line_step, int shadow) {
    if (!te || !utf8 || !utf8[0] || max_lines <= 0 || col.a == 0) return 0;
    int max_cps = (max_w > 0 && px_size > 0) ? (int)((float)max_w / ((float)px_size * 0.56f)) : 48;
    if (max_cps < 14) max_cps = 14;

    const char *p = utf8;
    int drawn = 0;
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

        const char *rem = end;
        while (*rem == ' ' || *rem == '\t' || *rem == '\n' || *rem == '\r') rem++;
        if (line == max_lines - 1 && *rem && blen + 3 < sizeof(lbuf)) {
            strcat(lbuf, "...");
        }

        text_draw_w(te, lbuf, right_x, start_y + line * line_step, px_size,
                    weight, col, TEXT_ALIGN_RIGHT, max_w, shadow);
        drawn++;
        p = end;
    }
    return drawn;
}

static Uint8 card_tex_alpha(const HuiCardView *item) {
    return (item && item->tex_alpha > 0) ? item->tex_alpha : 255;
}

/* Single SDL_RenderCopy: posters have anti-aliased rounded corners baked into alpha */
static void draw_poster_tex(SDL_Renderer *ren, SDL_Texture *tex, SDL_Rect r, Uint8 alpha) {
    if (!ren || !tex || r.w <= 0 || r.h <= 0 || alpha == 0) return;
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex, alpha);
    SDL_RenderCopy(ren, tex, NULL, &r);
}

/* 16-slice rounded clip used ONLY for the single active expanded Unfold unit backdrop */
static void build_rounded_slices(SDL_Rect r, int rad, SDL_Rect slices[16]) {
    if (rad < 2) rad = 2;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;

    const int n_arc = 7; /* 7 top + 1 middle + 7 bottom (+1 empty slot = 16) */
    int idx = 0;
    for (int i = 0; i < n_arc; i++) {
        int y0 = (rad * i) / n_arc;
        int y1 = (rad * (i + 1)) / n_arc;
        if (y1 <= y0) y1 = y0 + 1;
        float dy = (float)rad - ((float)y0 + (float)y1) * 0.5f;
        float root = (float)(rad * rad) - dy * dy;
        int inset = rad - (int)roundf(root > 0.0f ? sqrtf(root) : 0.0f);
        if (inset < 2) inset = 2;
        int sh = y1 - y0;
        int ty = r.y + y0;
        if (i == 0) { ty += 2; sh = (sh > 2) ? (sh - 2) : 1; }
        slices[idx++] = (SDL_Rect){ r.x + inset, ty, r.w - inset * 2, sh };
    }
    slices[idx++] = (SDL_Rect){ r.x + 2, r.y + rad, r.w - 4, r.h - rad * 2 };
    for (int i = n_arc - 1; i >= 0; i--) {
        int y0 = (rad * i) / n_arc;
        int y1 = (rad * (i + 1)) / n_arc;
        if (y1 <= y0) y1 = y0 + 1;
        float dy = (float)rad - ((float)y0 + (float)y1) * 0.5f;
        float root = (float)(rad * rad) - dy * dy;
        int inset = rad - (int)roundf(root > 0.0f ? sqrtf(root) : 0.0f);
        if (inset < 2) inset = 2;
        int sh = y1 - y0;
        int by = r.y + r.h - y1;
        if (i == 0) { sh = (sh > 2) ? (sh - 2) : 1; }
        slices[idx++] = (SDL_Rect){ r.x + inset, by, r.w - inset * 2, sh };
    }
    while (idx < 16) slices[idx++] = (SDL_Rect){ 0, 0, 0, 0 };
}

static void draw_rating_pill(SDL_Renderer *ren, TextEngine *te, SDL_Rect r,
                             const char *stars, Uint8 alpha) {
    if (!ren || !te || !stars || !stars[0] || alpha == 0) return;
    int rad = r.h / 2;
    Uint8 bg_a = util_clamp_u8((int)roundf(44.0f * ((float)alpha / 255.0f)));
    Uint8 rim_a = util_clamp_u8((int)roundf(115.0f * ((float)alpha / 255.0f)));
    ui_fill_rounded_rect(ren, r, rad, (SDL_Color){ 250, 204, 21, bg_a });
    ui_stroke_rounded_rect(ren, r, rad, 1, (SDL_Color){ 250, 204, 21, rim_a });
    int icon_sz = (r.h >= 38) ? 20 : 17;
    int font_sz = (r.h >= 38) ? 22 : 19;
    ui_fx_draw_icon(ren, UI_ICON_STAR, r.x + r.w - (icon_sz / 2 + 12), r.y + r.h / 2,
                    icon_sz, (SDL_Color){ 250, 204, 21, alpha });
    text_draw_mid_w(te, stars, r.x + (r.w - icon_sz - 14) / 2 + 4, r.y + r.h / 2,
                    font_sz, TEXT_WEIGHT_BOLD, (SDL_Color){ 255, 255, 255, alpha },
                    TEXT_ALIGN_CENTER, r.w - icon_sz - 16, 0);
}

static void draw_poster_card(SDL_Renderer *ren, TextEngine *te,
                             const HuiCardView *item, SDL_Rect base_r,
                             int focused, int show_progress, SDL_Color amb) {
    SDL_Rect r = focused ? util_scale_rect_c(base_r, 1.07f) : base_r;
    const int rad = 16;

    if (focused) {
        SDL_Rect sh = { r.x - 8, r.y + 12, r.w + 16, r.h + 10 };
        ui_fill_rounded_rect(ren, sh, rad + 4, (SDL_Color){ 0, 0, 0, 132 });
    } else {
        SDL_Rect sh = { r.x - 2, r.y + 6, r.w + 4, r.h + 4 };
        ui_fill_rounded_rect(ren, sh, rad + 2, (SDL_Color){ 0, 0, 0, 56 });
    }

    /* Translucent glass skeleton base behind full-bleed rounded poster */
    ui_fill_rounded_rect(ren, r, rad, (SDL_Color){ 255, 255, 255, 16 });

    if (item && item->tex) {
        draw_poster_tex(ren, item->tex, r, card_tex_alpha(item));
    }

    /* Smooth bottom 34% vertical rounded scrim (zero SDL_RenderSetClipRect flushes) */
    int scrim_h = (int)roundf((float)r.h * 0.34f);
    if (scrim_h < 78) scrim_h = 78;
    if (scrim_h > r.h) scrim_h = r.h;
    ui_fx_draw_rounded_bottom_scrim(ren, r, rad, scrim_h, (SDL_Color){ 12, 13, 18, 232 });

    /* Top-right compact dark glass type pill (Collection only) */
    if (item && item->kind == 3) {
        SDL_Rect b = { r.x + r.w - 102, r.y + 12, 90, 32 };
        ui_fill_rounded_rect(ren, b, 10, (SDL_Color){ 14, 15, 22, 196 });
        ui_stroke_rounded_rect(ren, b, 10, 1, (SDL_Color){ 255, 255, 255, 48 });
        text_draw_mid_w(te, "سلسلة",
                        b.x + b.w / 2, b.y + b.h / 2, 22,
                        TEXT_WEIGHT_BOLD, amb, TEXT_ALIGN_CENTER, b.w - 8, 0);
    }

    /* Up to 2 wrapped lines of white title text inside bottom scrim (UTF-8 safe ...) */
    int has_prog = (item && show_progress && item->progress_percent > 0);
    int title_y = r.y + r.h - (has_prog ? 84 : 74);
    if (item && item->title && item->title[0]) {
        draw_wrapped_text(te, item->title, r.x + r.w - 14, title_y, 24,
                          focused ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                          COL_WHITE, r.w - 28, 2, 30, 1);
    }

    /* Slim 6px ambient progress bar along bottom edge */
    if (has_prog) {
        SDL_Rect pbg = { r.x + 14, r.y + r.h - 16, r.w - 28, 6 };
        ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 255, 255, 255, 44 });
        int fw = (pbg.w * item->progress_percent) / 100;
        if (fw < 10) fw = 10;
        if (fw > pbg.w) fw = pbg.w;
        SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
        ui_fill_rounded_rect(ren, pfg, 3, amb);
    }

    /* Unfocused 1px rim; focused crisp 4px pure white rounded focus ring */
    if (focused) {
        ui_stroke_rounded_rect(ren, r, rad, 4, COL_WHITE);
    } else {
        ui_stroke_rounded_rect(ren, r, rad, 1, (SDL_Color){ 255, 255, 255, 36 });
    }
}

static void draw_error_with_retry(SDL_Renderer *ren, TextEngine *te,
                                  const char *msg, int focused, SDL_Color amb) {
    text_draw_mid_w(te, msg ? msg : "تعذر الاتصال بسيرفر شبكتي سينمانا",
                    CONTENT_X + CONTENT_W / 2, 480, 30, TEXT_WEIGHT_BOLD,
                    amb, TEXT_ALIGN_CENTER, CONTENT_W - 80, 0);
    SDL_Rect rb = hui_retry_btn_rect();
    SDL_Rect r = focused ? util_scale_rect_c(rb, 1.06f) : rb;
    if (focused) {
        ui_fx_draw_focus_pill(ren, r, 40, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, r, 40, 0.96f, amb, 0.0f);
    }
    text_draw_mid_w(te, "إعادة المحاولة", r.x + r.w / 2, r.y + r.h / 2, 32,
                    TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, r.w - 32, 0);
}

/* ============================================================================
 * Screen 0/1/2: Unfold Expand-in-Place Home / Movies / Series (Arabic RTL)
 * card_kind: 0 = media poster, 1 = View All / Show More (+ merged Sort when expanded)
 * ============================================================================ */
static void draw_unfold_compact_card(SDL_Renderer *ren, TextEngine *te,
                                     const HuiCardView *item, SDL_Rect r,
                                     int hovered_ring, int show_progress,
                                     int card_kind, int is_cat_row,
                                     SDL_Color amb) {
    if (hovered_ring) {
        SDL_Rect sh = { r.x - 6, r.y + 10, r.w + 12, r.h + 8 };
        ui_fill_rounded_rect(ren, sh, 18, COL_SHADOW);
    }

    if (card_kind == 1) {
        ui_fill_rounded_rect(ren, r, 14, (SDL_Color){ 255, 255, 255, 20 });
        ui_stroke_rounded_rect(ren, r, 14, 1, (SDL_Color){ 255, 255, 255, 42 });
        text_draw_mid_w(te, "+", r.x + r.w / 2, r.y + r.h / 2 - 22, 54,
                        TEXT_WEIGHT_BOLD, amb, TEXT_ALIGN_CENTER, r.w - 16, 0);
        text_draw_mid_w(te, is_cat_row ? "عرض الكل" : "عرض المزيد",
                        r.x + r.w / 2, r.y + r.h / 2 + 34, 24,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, r.w - 16, 0);
    } else if (item && item->tex) {
        ui_fill_rounded_rect(ren, r, 14, (SDL_Color){ 255, 255, 255, 16 });
        draw_poster_tex(ren, item->tex, r, card_tex_alpha(item));
        ui_stroke_rounded_rect(ren, r, 14, 1, (SDL_Color){ 255, 255, 255, 34 });

        if (item->kind == 3) {
            SDL_Rect b = { r.x + r.w - 76, r.y + 8, 68, 26 };
            ui_fill_rounded_rect(ren, b, 8, (SDL_Color){ 14, 15, 22, 204 });
            ui_stroke_rounded_rect(ren, b, 8, 1, (SDL_Color){ 255, 255, 255, 44 });
            text_draw_mid_w(te, "سلسلة",
                            b.x + b.w / 2, b.y + b.h / 2, 18,
                            TEXT_WEIGHT_BOLD, COL_ACCENT, TEXT_ALIGN_CENTER, b.w - 6, 0);
        }
        if (show_progress && item->progress_percent > 0) {
            SDL_Rect pbg = { r.x + 10, r.y + r.h - 14, r.w - 20, 6 };
            ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 0, 0, 0, 195 });
            int fw = (pbg.w * item->progress_percent) / 100;
            if (fw < 8) fw = 8;
            if (fw > pbg.w) fw = pbg.w;
            SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
            ui_fill_rounded_rect(ren, pfg, 3, COL_ACCENT);
        }
    } else {
        /* Translucent glass skeleton tile for unloaded posters */
        ui_fill_rounded_rect(ren, r, 14, (SDL_Color){ 255, 255, 255, 16 });
        ui_stroke_rounded_rect(ren, r, 14, 1, (SDL_Color){ 255, 255, 255, 28 });
        if (item && item->title && item->title[0]) {
            text_draw_mid_w(te, item->title, r.x + r.w - 10, r.y + r.h - 26, 20,
                            TEXT_WEIGHT_MEDIUM, (SDL_Color){ 255, 255, 255, 150 },
                            TEXT_ALIGN_RIGHT, r.w - 20, 0);
        }
    }

    if (hovered_ring) {
        ui_stroke_rounded_rect(ren, r, 14, 5, COL_WHITE);
    }
}

static void draw_unfold_expanded_unit(SDL_Renderer *ren, TextEngine *te,
                                      const HuiModel *m, const HuiCardView *item,
                                      SDL_Rect r, float u, int focused_ring,
                                      int show_progress, int card_kind,
                                      int is_cat_row, const char *sort_label,
                                      SDL_Rect row_clip) {
    int rad = 14 + (int)roundf(10.0f * u); /* 14 -> 24px */
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);

    if (focused_ring) {
        SDL_Rect sh = { r.x - 8, r.y + 14, r.w + 16, r.h + 10 };
        ui_fill_rounded_rect(ren, sh, rad + 4, (SDL_Color){ 0, 0, 0, 128 });
    }

    SDL_Rect unit_clip = util_intersect_rect(r, row_clip);
    if (unit_clip.w <= 0 || unit_clip.h <= 0) return;

    /* Smooth anti-aliased rounded base shell first (eliminates square corner bleed) */
    SDL_Color shell_bg = {
        util_clamp_u8(16 + (int)(amb.r * 0.14f)),
        util_clamp_u8(18 + (int)(amb.g * 0.14f)),
        util_clamp_u8(24 + (int)(amb.b * 0.14f)),
        240
    };
    ui_fill_rounded_rect(ren, r, rad, shell_bg);

    /* Split Arabic RTL Unit: Left Frosted Info Panel (540/1180) + Right Poster Art Side (640/1180) */
    int info_w = (int)roundf((float)r.w * (540.0f / 1180.0f));
    if (info_w < 0) info_w = 0;
    if (info_w > r.w) info_w = r.w;
    int art_w = r.w - info_w;

    Uint8 dim_a = (Uint8)roundf((1.0f - UF_DIM) * 255.0f); /* 153 */
    SDL_Rect info_r = { r.x, r.y, info_w, r.h };
    SDL_Rect art_r  = { r.x + info_w, r.y, art_w, r.h };

    int melt_w = art_w / 2;
    if (melt_w > 190) melt_w = 190;
    SDL_Rect melt_r = { r.x + info_w, r.y, melt_w, r.h };
    SDL_Color melt_col = {
        util_clamp_u8(14 + (int)(amb.r * 0.10f)),
        util_clamp_u8(15 + (int)(amb.g * 0.10f)),
        util_clamp_u8(20 + (int)(amb.b * 0.10f)),
        215
    };

    /* Clip frost_tex, dark/ambient overlays, art tint, and melt ramp for the single active unit */
    SDL_Rect rslices[16];
    build_rounded_slices(r, rad, rslices);
    for (int si = 0; si < 16; si++) {
        SDL_Rect sc = util_intersect_rect(rslices[si], row_clip);
        if (sc.w <= 0 || sc.h <= 0) continue;
        SDL_RenderSetClipRect(ren, &sc);

        if (card_kind == 0 && item && item->frost_tex) {
            SDL_SetTextureColorMod(item->frost_tex, 255, 255, 255);
            SDL_SetTextureAlphaMod(item->frost_tex, card_tex_alpha(item));
            SDL_RenderCopy(ren, item->frost_tex, NULL, &r);
        }

        SDL_SetRenderDrawColor(ren, 14, 15, 20, dim_a);
        SDL_RenderFillRect(ren, &info_r);
        SDL_SetRenderDrawColor(ren, amb.r, amb.g, amb.b, 36);
        SDL_RenderFillRect(ren, &info_r);
        ui_fx_draw_top_sheen(ren, info_r, 10);

        SDL_SetRenderDrawColor(ren, 14, 15, 20, 52);
        SDL_RenderFillRect(ren, &art_r);

        if (melt_w > 8) {
            ui_fx_draw_melt_ramp(ren, melt_r, melt_col, 0);
        }
    }

    /* Inner inset clip for sharp poster & info typography/action badge */
    SDL_Rect inner_clip = util_intersect_rect((SDL_Rect){ r.x + 6, r.y + 6, r.w - 12, r.h - 12 }, row_clip);
    if (inner_clip.w > 0 && inner_clip.h > 0) {
        SDL_RenderSetClipRect(ren, &inner_clip);
    }

    if (card_kind == 0 && item && item->tex && art_w > 60) {
        int ph = r.h - 24;
        int pw = (int)roundf((float)ph * (2.0f / 3.0f)); /* exact 2:3 aspect ratio */
        if (pw > art_w - 28) {
            pw = art_w - 28;
            ph = (int)roundf((float)pw * 1.5f);
        }
        if (pw > 16 && ph > 16) {
            /* Center sharp poster comfortably in the right art area */
            int px = art_r.x + (art_r.w - pw) / 2 + (art_w > 340 ? 44 : 0);
            if (px + pw > r.x + r.w - 18) px = r.x + r.w - pw - 18;
            if (px < art_r.x + 12) px = art_r.x + 12;
            int py = r.y + (r.h - ph) / 2;

            SDL_Rect psh = { px - 6, py + 8, pw + 12, ph + 6 };
            ui_fill_rounded_rect(ren, psh, 16, (SDL_Color){ 0, 0, 0, 120 });
            SDL_Rect pr = { px, py, pw, ph };
            ui_fill_rounded_rect(ren, pr, 14, (SDL_Color){ 255, 255, 255, 16 });
            draw_poster_tex(ren, item->tex, pr, card_tex_alpha(item));
            ui_stroke_rounded_rect(ren, pr, 14, 1, (SDL_Color){ 255, 255, 255, 48 });
        }
    } else if (card_kind == 1 && art_w > 80) {
        if (is_cat_row) {
            SDL_Rect circ = { art_r.x + art_r.w / 2 - 72, art_r.y + art_r.h / 2 - 72, 144, 144 };
            ui_fill_rounded_rect(ren, circ, 72, (SDL_Color){ amb.r, amb.g, amb.b, 38 });
            ui_stroke_rounded_rect(ren, circ, 72, 1, (SDL_Color){ 255, 255, 255, 64 });
        }
        text_draw_mid_w(te, "+", art_r.x + art_r.w / 2, art_r.y + art_r.h / 2, 104,
                        TEXT_WEIGHT_BOLD, amb, TEXT_ALIGN_CENTER, art_w - 32, 0);
    }

    /* 4. Info Panel Typography & Action Badge (fade in smoothly as card unfolds) */
    float info_alpha_f = util_clampf01((u - 0.35f) / 0.50f);
    if (info_alpha_f > 0.02f && info_w >= 260) {
        Uint8 ta = util_clamp_u8((int)roundf(255.0f * info_alpha_f));
        Uint8 sub_a = util_clamp_u8((int)roundf(212.0f * info_alpha_f));
        Uint8 syn_a = util_clamp_u8((int)roundf(196.0f * info_alpha_f));
        int rx = r.x + info_w - 24;
        int tw = info_w - 48;

        if (card_kind == 1 && is_cat_row) {
            text_draw_w(te, "عرض الكل", rx, r.y + 34, 42, TEXT_WEIGHT_BOLD,
                        (SDL_Color){ 255, 255, 255, ta }, TEXT_ALIGN_RIGHT, tw, 1);
            draw_wrapped_text(te, "استعراض كافة الأعمال في هذا القسم أو تغيير الترتيب مباشرة في مكانه",
                              rx, r.y + 98, 24, TEXT_WEIGHT_REGULAR,
                              (SDL_Color){ 224, 226, 236, syn_a }, tw, 2, 34, 0);

            const char *sl = (sort_label && sort_label[0]) ? sort_label : "الأحدث";
            char cur_lbl[96];
            snprintf(cur_lbl, sizeof(cur_lbl), "الترتيب الحالي: %s", sl);
            text_draw_w(te, cur_lbl, rx, r.y + 186, 23, TEXT_WEIGHT_BOLD,
                        (SDL_Color){ amb.r, amb.g, amb.b, ta }, TEXT_ALIGN_RIGHT, tw, 0);

            SDL_Rect btn_all  = hui_unfold_merged_viewall_rect(r);
            SDL_Rect btn_sort = hui_unfold_merged_sort_rect(r);
            int sort_sub_foc = (focused_ring && (m->home_action_sub == 1 || m->sort_dd_open));
            int all_sub_foc  = (focused_ring && !sort_sub_foc);

            if (btn_all.w > 0) {
                if (all_sub_foc && info_alpha_f > 0.75f) {
                    ui_fx_draw_focus_pill(ren, btn_all, 28, amb, 1.0f, 1.0f);
                } else {
                    Uint8 ba = util_clamp_u8((int)roundf((all_sub_foc ? 210.0f : 38.0f) * info_alpha_f));
                    ui_fill_rounded_rect(ren, btn_all, 28,
                                         all_sub_foc ? (SDL_Color){ amb.r, amb.g, amb.b, ba }
                                                     : (SDL_Color){ 255, 255, 255, ba });
                    ui_stroke_rounded_rect(ren, btn_all, 28, 1,
                                           (SDL_Color){ 255, 255, 255, util_clamp_u8((int)roundf(84.0f * info_alpha_f)) });
                }
                text_draw_mid_w(te, "+  عرض الكل", btn_all.x + btn_all.w / 2, btn_all.y + btn_all.h / 2,
                                24, TEXT_WEIGHT_BOLD, (SDL_Color){ 255, 255, 255, ta },
                                TEXT_ALIGN_CENTER, btn_all.w - 20, 0);
            }

            if (btn_sort.w > 0) {
                if (sort_sub_foc && info_alpha_f > 0.75f) {
                    ui_fx_draw_focus_pill(ren, btn_sort, 28, amb, 1.0f, 1.0f);
                } else {
                    Uint8 ba = util_clamp_u8((int)roundf((sort_sub_foc ? 210.0f : 34.0f) * info_alpha_f));
                    ui_fill_rounded_rect(ren, btn_sort, 28,
                                         sort_sub_foc ? (SDL_Color){ amb.r, amb.g, amb.b, ba }
                                                      : (SDL_Color){ 255, 255, 255, ba });
                    ui_stroke_rounded_rect(ren, btn_sort, 28, 1,
                                           (SDL_Color){ 255, 255, 255, util_clamp_u8((int)roundf(84.0f * info_alpha_f)) });
                }
                ui_fx_draw_icon(ren, UI_ICON_SORT, btn_sort.x + btn_sort.w - 28, btn_sort.y + btn_sort.h / 2,
                                22, (SDL_Color){ 255, 255, 255, ta });
                char sbtn[96];
                snprintf(sbtn, sizeof(sbtn), "الترتيب: %s", sl);
                text_draw_mid_w(te, sbtn, btn_sort.x + btn_sort.w - 48, btn_sort.y + btn_sort.h / 2,
                                22, TEXT_WEIGHT_BOLD, (SDL_Color){ 255, 255, 255, ta },
                                TEXT_ALIGN_RIGHT, btn_sort.w - 64, 0);
            }
        } else if (card_kind == 1) {
            text_draw_w(te, "عرض المزيد",
                        rx, r.y + 44, 42, TEXT_WEIGHT_BOLD,
                        (SDL_Color){ 255, 255, 255, ta }, TEXT_ALIGN_RIGHT, tw, 1);
            draw_wrapped_text(te, "استعراض كافة الأعمال في هذا القسم مع التمرير اللانهائي",
                              rx, r.y + 112, 25, TEXT_WEIGHT_REGULAR,
                              (SDL_Color){ 224, 226, 236, syn_a }, tw, 3, 36, 0);
        } else if (item) {
            /* (1) Title: up to 2 lines, Bold 42px */
            int tlines = draw_wrapped_text(te, item->title ? item->title : "",
                                           rx, r.y + 24, 42, TEXT_WEIGHT_BOLD,
                                           (SDL_Color){ 255, 255, 255, ta },
                                           tw, 2, 50, 1);
            if (tlines < 1) tlines = 1;
            int meta_y = r.y + 28 + tlines * 50;

            /* (2) Metadata line (no literal star glyph) + SDF Golden Glass Rating Badge */
            int has_stars = (item->stars && item->stars[0]);
            int meta_max_w = has_stars ? (tw - 102) : tw;
            if (meta_max_w < 120) meta_max_w = tw;

            char meta[192] = "";
            size_t mpos = 0;
            const char *kind_str = (item->kind == 3) ? "سلسلة" : ((item->kind == 2) ? "مسلسل" : "فيلم");
            mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "%s", kind_str);
            if (item->year && item->year[0] && mpos < sizeof(meta)) {
                mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "  ·  %s", item->year);
            }
            if (item->duration_min > 0 && mpos < sizeof(meta)) {
                snprintf(meta + mpos, sizeof(meta) - mpos, "  ·  %d د", item->duration_min);
            }
            text_draw_w(te, meta, rx, meta_y + 2, 24, TEXT_WEIGHT_MEDIUM,
                        (SDL_Color){ 232, 234, 242, sub_a }, TEXT_ALIGN_RIGHT, meta_max_w, 0);

            if (has_stars && tw >= 240) {
                SDL_Rect sr_pill = { r.x + 24, meta_y - 2, 88, 32 };
                draw_rating_pill(ren, te, sr_pill, item->stars, ta);
            }

            /* (3) Short synopsis (3-4 wrapped lines from lazy allVideoInfo cache) */
            int syn_y = meta_y + 40;
            int max_syn_lines = (tlines >= 2) ? 2 : 3;
            if (item->story && item->story[0]) {
                draw_wrapped_text(te, item->story, rx, syn_y, 24, TEXT_WEIGHT_REGULAR,
                                  (SDL_Color){ 218, 222, 234, syn_a },
                                  tw, max_syn_lines, 33, 0);
            }

            /* (4) Primary action badge at bottom + watch progress bar for CW items */
            int badge_y = r.y + r.h - 68;
            char badge_lbl[64];
            if (item->progress_percent > 0) {
                snprintf(badge_lbl, sizeof(badge_lbl), "متابعة %d%%", item->progress_percent);
            } else if (item->kind == 3) {
                snprintf(badge_lbl, sizeof(badge_lbl), "استعراض السلسلة");
            } else if (item->kind == 2) {
                snprintf(badge_lbl, sizeof(badge_lbl), "الحلقات");
            } else {
                snprintf(badge_lbl, sizeof(badge_lbl), "تشغيل الآن");
            }

            int badge_w = 216;
            SDL_Rect br = { rx - badge_w, badge_y, badge_w, 46 };
            SDL_Color bbg = { amb.r, amb.g, amb.b, util_clamp_u8((int)roundf(225.0f * info_alpha_f)) };
            ui_fill_rounded_rect(ren, br, 23, bbg);
            ui_stroke_rounded_rect(ren, br, 23, 1, (SDL_Color){ 255, 255, 255, util_clamp_u8((int)roundf(110.0f * info_alpha_f)) });
            ui_fx_draw_icon(ren, UI_ICON_PLAY, br.x + 28, br.y + br.h / 2, 22,
                            (SDL_Color){ 255, 255, 255, ta });
            text_draw_mid_w(te, badge_lbl, br.x + br.w - 22, br.y + br.h / 2, 24,
                            TEXT_WEIGHT_BOLD, (SDL_Color){ 255, 255, 255, ta },
                            TEXT_ALIGN_RIGHT, br.w - 58, 0);

            if ((show_progress || item->progress_percent > 0) && item->progress_percent > 0) {
                int pbx = r.x + 24;
                int pbw = (br.x - 18) - pbx;
                if (pbw >= 64) {
                    SDL_Rect pbg = { pbx, br.y + br.h / 2 - 4, pbw, 8 };
                    ui_fill_rounded_rect(ren, pbg, 4, (SDL_Color){ 255, 255, 255, util_clamp_u8((int)roundf(44.0f * info_alpha_f)) });
                    int fw = (pbg.w * item->progress_percent) / 100;
                    if (fw < 10) fw = 10;
                    if (fw > pbg.w) fw = pbg.w;
                    SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
                    ui_fill_rounded_rect(ren, pfg, 4, (SDL_Color){ 255, 255, 255, ta });
                }
            }
        }
    }

    /* Restore row clip and draw crisp outer rounded rim + 5px pure white focus ring */
    SDL_RenderSetClipRect(ren, &row_clip);
    ui_stroke_rounded_rect(ren, r, rad, 1, (SDL_Color){ 255, 255, 255, 42 });
    if (focused_ring) {
        ui_stroke_rounded_rect(ren, r, rad, 5, COL_WHITE);
    }
}

static void render_home_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    if (m->home_failed && m->home_row_count == 0) {
        draw_error_with_retry(ren, te, m->home_error, !m->sidebar_focused, amb);
        return;
    }

    SDL_Rect stage_clip = { 0, UF_CLIP_TOP, 1920, 1080 - UF_CLIP_TOP };
    SDL_RenderSetClipRect(ren, &stage_clip);

    if (m->home_row_count == 0 && m->home_loading) {
        const char *load_msg = "جاري تحميل أقسام سينمانا...";
        if (m->active_screen == HUI_SCREEN_MOVIES) load_msg = "جاري تحميل تصنيفات الأفلام...";
        else if (m->active_screen == HUI_SCREEN_SERIES) load_msg = "جاري تحميل تصنيفات المسلسلات...";
        /* Translucent glass skeleton loading layout */
        SDL_Rect sk_unit = { CONTENT_X + CONTENT_W - UF_UW, UF_STAGE_Y, UF_UW, UF_UH };
        ui_fill_rounded_rect(ren, sk_unit, 24, (SDL_Color){ 255, 255, 255, 16 });
        ui_stroke_rounded_rect(ren, sk_unit, 24, 1, (SDL_Color){ 255, 255, 255, 32 });
        text_draw_mid_w(te, load_msg,
                        sk_unit.x + sk_unit.w / 2, sk_unit.y + sk_unit.h / 2, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, sk_unit.w - 80, 0);
        for (int i = 0; i < 3; i++) {
            int sx = sk_unit.x - (i + 1) * (UF_SW + UF_SGAP);
            if (sx + UF_SW < CONTENT_X) break;
            SDL_Rect sn = { sx, UF_STAGE_Y, UF_SW, UF_SH };
            ui_fill_rounded_rect(ren, sn, 14, (SDL_Color){ 255, 255, 255, 14 });
            ui_stroke_rounded_rect(ren, sn, 14, 1, (SDL_Color){ 255, 255, 255, 26 });
        }
        int cy = UF_STAGE_Y + UF_SH + 78;
        for (int i = 0; i < 11; i++) {
            int sx = CONTENT_X + CONTENT_W - (i + 1) * UF_CW - i * UF_CGAP;
            if (sx + UF_CW < CONTENT_X) break;
            SDL_Rect sc = { sx, cy, UF_CW, UF_CH };
            ui_fill_rounded_rect(ren, sc, 14, (SDL_Color){ 255, 255, 255, 12 });
            ui_stroke_rounded_rect(ren, sc, 14, 1, (SDL_Color){ 255, 255, 255, 22 });
        }
        SDL_RenderSetClipRect(ren, NULL);
        return;
    }

    /* Running vertical cursor O(R) + running horizontal cursor O(C) per visible row */
    float row_y = (float)UF_STAGE_TITLE_Y - m->home_scroll_y;
    for (int r = 0; r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        float uk = util_clampf01(m->home_row_uk[r]);
        float block_h = unfold_row_block_h(uk);
        float title_y = row_y;
        row_y += block_h;

        const HuiRowView *rv = &m->home_rows[r];
        int total_c = unfold_row_total_cards(rv);
        if (total_c <= 0 && !rv->row_loading) continue;
        if (title_y + block_h < (float)(UF_CLIP_TOP - 24) || title_y > 1110.0f) continue;

        /* Row Header Title (30px Bold 100% white on stage row; 26px 60% white on compact rows) */
        int is_stage = (r == m->home_stage_row);
        int title_px = 26 + (int)roundf(4.0f * uk);
        Uint8 title_a = util_clamp_u8((int)roundf(153.0f + 102.0f * uk));
        text_draw_w(te, rv->title ? rv->title : "",
                    CONTENT_X + CONTENT_W, (int)roundf(title_y) + 2, title_px,
                    (uk > 0.45f) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                    (SDL_Color){ 255, 255, 255, title_a },
                    TEXT_ALIGN_RIGHT, CONTENT_W - 220, 0);

        /* Active stage row index counter (e.g. "2 / 12") or loading cue at opposite left edge */
        if (rv->row_loading) {
            Uint8 la = util_clamp_u8((int)roundf(140.0f + 80.0f * uk));
            text_draw_w(te, "جاري التحميل...", CONTENT_X, (int)roundf(title_y) + 6, 22,
                        TEXT_WEIGHT_MEDIUM, (SDL_Color){ amb.r, amb.g, amb.b, la },
                        TEXT_ALIGN_LEFT, 200, 0);
        } else if (uk > 0.25f && total_c > 0) {
            int cur_idx = m->home_col[r];
            if (cur_idx < 0) cur_idx = 0;
            if (cur_idx >= total_c) cur_idx = total_c - 1;
            char cnt_buf[32];
            snprintf(cnt_buf, sizeof(cnt_buf), "%d / %d", cur_idx + 1, total_c);
            Uint8 ca = util_clamp_u8((int)roundf(128.0f * uk));
            text_draw_w(te, cnt_buf, CONTENT_X, (int)roundf(title_y) + 6, 24,
                        TEXT_WEIGHT_MEDIUM, (SDL_Color){ 255, 255, 255, ca },
                        TEXT_ALIGN_LEFT, 160, 0);
        }

        /* Translucent skeleton cards while category row is still loading its first 10 items */
        if (total_c <= 0 && rv->row_loading) {
            UnfoldRowGeom skg;
            unfold_row_geom_init(m, r, title_y, &skg);
            int sk_cnt = is_stage ? 6 : 10;
            for (int c = 0; c < sk_cnt; c++) {
                SDL_Rect sr = {
                    (int)roundf(skg.right_cursor - skg.bw),
                    (int)roundf(skg.cards_y),
                    (int)roundf(skg.bw),
                    (int)roundf(skg.bh)
                };
                skg.right_cursor -= (skg.bw + skg.gap);
                if (sr.x + sr.w < CONTENT_X) break;
                ui_fill_rounded_rect(ren, sr, 14, (SDL_Color){ 255, 255, 255, 14 });
                ui_stroke_rounded_rect(ren, sr, 14, 1, (SDL_Color){ 255, 255, 255, 26 });
            }
            continue;
        }

        int foc_c = (!m->sidebar_focused && !m->home_ptr_hold && is_stage) ? m->home_col[r] : -1;
        int ptr_c = (!m->sidebar_focused && m->home_ptr_hold && m->home_ptr_row == r) ? m->home_ptr_col : -1;
        int more_idx = (rv->has_more || rv->has_sort) ? rv->count : -1;

        /* Single O(C) pass; defer focused/hovered cards (at most 2) so they always render on top */
        struct { int c; SDL_Rect cr; float u; } deferred[2];
        int deferred_n = 0;

        UnfoldRowGeom geom;
        unfold_row_geom_init(m, r, title_y, &geom);
        for (int c = 0; c < total_c; c++) {
            float u = 0.0f;
            SDL_Rect cr = unfold_row_next_rect(&geom, c, &u);
            if (cr.x + cr.w < CONTENT_X - 48) break; /* remaining cards are further left */
            if (cr.x > CONTENT_X + CONTENT_W + 48) continue;

            if ((c == foc_c || c == ptr_c) && deferred_n < 2) {
                deferred[deferred_n].c = c;
                deferred[deferred_n].cr = cr;
                deferred[deferred_n].u = u;
                deferred_n++;
                continue;
            }

            int ckind = (c == more_idx) ? 1 : 0;
            const HuiCardView *cv = (ckind == 0 && rv->items && c < rv->count) ? &rv->items[c] : NULL;
            int show_prog = rv->show_progress || (cv && cv->progress_percent > 0);
            if (u >= 0.02f) {
                draw_unfold_expanded_unit(ren, te, m, cv, cr, u, 0,
                                          show_prog, ckind, rv->has_sort, rv->sort_label, stage_clip);
            } else {
                draw_unfold_compact_card(ren, te, cv, cr, 0, show_prog,
                                         ckind, rv->has_sort, amb);
            }
        }

        for (int d = 0; d < deferred_n; d++) {
            int c = deferred[d].c;
            SDL_Rect cr = deferred[d].cr;
            float u = deferred[d].u;
            int ckind = (c == more_idx) ? 1 : 0;
            const HuiCardView *cv = (ckind == 0 && rv->items && c < rv->count) ? &rv->items[c] : NULL;
            int show_prog = rv->show_progress || (cv && cv->progress_percent > 0);
            if (u >= 0.02f) {
                draw_unfold_expanded_unit(ren, te, m, cv, cr, u, (c == foc_c),
                                          show_prog, ckind, rv->has_sort, rv->sort_label, stage_clip);
            } else {
                draw_unfold_compact_card(ren, te, cv, cr, (c == ptr_c || c == foc_c),
                                         show_prog, ckind, rv->has_sort, amb);
            }
        }
    }

    SDL_RenderSetClipRect(ren, NULL);
}

/* ============================================================================
 * Shared Infinite-Scroll 5-Column Grid (Collection / Group / Staff / Search)
 * Full RTL: col 0 on the right, col 4 on the left
 * ============================================================================ */
static void render_infinite_grid(SDL_Renderer *ren, TextEngine *te,
                                 const HuiCardView *items, int count,
                                 int sel_idx, int grid_focused,
                                 float scroll_y, int top_y,
                                 int loading, int has_more, int failed, const char *err,
                                 const char *empty_msg, SDL_Color amb) {
    if (failed && count == 0) {
        draw_error_with_retry(ren, te, err, grid_focused, amb);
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
                int x = (CONTENT_X + CONTENT_W) - (col + 1) * GRID_CARD_W - col * GRID_GAP_X;
                int y = top_y + row * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y);
                if (y + GRID_CARD_H < top_y - 40 || y > 1120) continue;
                SDL_Rect cr = { x, y, GRID_CARD_W, GRID_CARD_H };
                draw_poster_card(ren, te, &items[i], cr, is_foc, items[i].progress_percent > 0, amb);
            }
        }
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
                        CONTENT_X + CONTENT_W / 2, 560, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
    } else if (empty_msg) {
        text_draw_mid_w(te, empty_msg,
                        CONTENT_X + CONTENT_W / 2, 560, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 1200, 0);
    }

    SDL_RenderSetClipRect(ren, NULL);
}

static void render_browse_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    char hdr[160];
    if (m->grid_count > 0) {
        snprintf(hdr, sizeof(hdr), "%.120s   (%d%s)",
                 m->grid_title ? m->grid_title : "",
                 m->grid_count,
                 m->grid_has_more ? "+" : "");
    } else {
        snprintf(hdr, sizeof(hdr), "%.140s", m->grid_title ? m->grid_title : "");
    }

    /* Right Side (RTL): Back button (x=1696, w=176) + Title right-aligned at x=1672 */
    int hdr_x = m->grid_show_back ? (CONTENT_X + CONTENT_W - 176 - 24) : (CONTENT_X + CONTENT_W);
    int hdr_max_w = m->grid_show_back ? 1120 : CONTENT_W;
    text_draw_w(te, hdr, hdr_x, 124, 42, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, hdr_max_w, 0);

    if (m->grid_show_back) {
        SDL_Rect br_base = hui_grid_back_rect();
        int back_foc = (!m->sidebar_focused && !m->sort_dd_open &&
                        m->grid_zone == 1 && m->grid_hdr_col == 0);
        SDL_Rect br = back_foc ? util_scale_rect_c(br_base, 1.06f) : br_base;
        if (back_foc) {
            ui_fx_draw_focus_pill(ren, br, 34, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, br, 34, 0.90f, amb, 0.0f);
        }
        ui_fx_draw_icon(ren, UI_ICON_BACK, br.x + br.w - 36, br.y + br.h / 2, 30, COL_WHITE);
        text_draw_mid_w(te, "رجوع", br.x + br.w - 64, br.y + br.h / 2, 28,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, br.w - 78, 0);
    }

    /* Left Side (RTL): Fixed Sort Button (ONLY for COLLECTION_MODE_CATEGORY) */
    if (m->grid_show_sort) {
        SDL_Rect sr_base = hui_grid_sort_rect();
        int sort_foc = (!m->sidebar_focused &&
                        (m->sort_dd_open || (m->grid_zone == 1 && m->grid_hdr_col == 1)));
        SDL_Rect sr = (sort_foc && !m->sort_dd_open) ? util_scale_rect_c(sr_base, 1.04f) : sr_base;
        if (sort_foc) {
            ui_fx_draw_focus_pill(ren, sr, 34, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, sr, 34, 0.90f, amb, 0.0f);
        }
        ui_fx_draw_icon(ren, UI_ICON_SORT, sr.x + sr.w - 36, sr.y + sr.h / 2, 26, COL_WHITE);
        char sort_btn_lbl[96];
        snprintf(sort_btn_lbl, sizeof(sort_btn_lbl), "الترتيب: %s",
                 (m->grid_sort_label && m->grid_sort_label[0]) ? m->grid_sort_label : "الأحدث");
        text_draw_mid_w(te, sort_btn_lbl, sr.x + sr.w - 64, sr.y + sr.h / 2, 24,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, sr.w - 84, 0);
    }

    if (m->grid_loading && m->grid_count > 0) {
        text_draw_w(te, "جاري تحميل المزيد...",
                    m->grid_show_sort ? (CONTENT_X + 324) : CONTENT_X,
                    136, 26, TEXT_WEIGHT_MEDIUM, amb, TEXT_ALIGN_LEFT, 360, 0);
    }

    render_infinite_grid(ren, te, m->grid_items, m->grid_count, m->grid_sel_idx,
                         !m->sidebar_focused && !m->sort_dd_open && m->grid_zone == 0,
                         m->grid_scroll_y, BROWSE_TOP_Y,
                         m->grid_loading, m->grid_has_more, m->grid_failed, m->grid_error,
                         "لا توجد أعمال متاحة حالياً", amb);
}

static void render_search_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    int in_foc = (!m->sidebar_focused && m->search_zone == 0 && m->search_sub_col == 0);
    int cl_foc = (!m->sidebar_focused && m->search_zone == 0 && m->search_sub_col == 1);

    SDL_Rect in_r = hui_search_input_rect();
    if (in_foc) {
        ui_fx_draw_focus_pill(ren, in_r, 24, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, in_r, 24, 0.90f, amb, 0.0f);
    }
    if (m->search_ime_active) {
        ui_stroke_rounded_rect(ren, in_r, 24, 3, in_foc ? COL_WHITE : amb);
    }

    ui_fx_draw_icon(ren, UI_ICON_SEARCH, in_r.x + in_r.w - 44, in_r.y + in_r.h / 2, 34, COL_WHITE);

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
                        34, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, in_r.w - 110, 0);
    } else {
        const char *ph = m->search_ime_active
            ? "اكتب للبحث عبر لوحة مفاتيح النظام (عربي / English)..."
            : "اضغط OK لفتح لوحة المفاتيح والبحث في كل أعمال شبكتي...";
        text_draw_mid_w(te, ph, in_r.x + in_r.w - 86, in_r.y + in_r.h / 2,
                        30, TEXT_WEIGHT_REGULAR,
                        in_foc ? (SDL_Color){ 255, 255, 255, 224 } : COL_TEXT_SUB,
                        TEXT_ALIGN_RIGHT, in_r.w - 110, 0);
    }

    SDL_Rect cl_base = hui_search_clear_rect();
    SDL_Rect cl_r = cl_foc ? util_scale_rect_c(cl_base, 1.06f) : cl_base;
    if (cl_foc) {
        ui_fx_draw_focus_pill(ren, cl_r, 42, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, cl_r, 42, 0.90f, amb, 0.0f);
    }
    ui_fx_draw_icon(ren, UI_ICON_CLEAR, cl_r.x + cl_r.w - 38, cl_r.y + cl_r.h / 2, 28, COL_WHITE);
    text_draw_mid_w(te, "مسح", cl_r.x + cl_r.w - 72, cl_r.y + cl_r.h / 2,
                    30, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, cl_r.w - 84, 0);

    static const char *const flabels[3] = { "الكل", "أفلام", "مسلسلات" };
    for (int f = 0; f < 3; f++) {
        SDL_Rect fb = hui_search_filter_rect(f);
        int foc = (!m->sidebar_focused && m->search_zone == 1 && m->search_sub_col == f);
        int active = ((int)m->search_filter == f);
        SDL_Rect r = foc ? util_scale_rect_c(fb, 1.06f) : fb;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 36, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 36, active ? 0.96f : 0.88f, amb, 0.0f);
            if (active) {
                ui_fill_rounded_rect(ren, r, 36, (SDL_Color){ amb.r, amb.g, amb.b, 92 });
                ui_stroke_rounded_rect(ren, r, 36, 1, (SDL_Color){ 255, 255, 255, 96 });
            }
        }
        text_draw_mid_w(te, flabels[f], r.x + r.w / 2, r.y + r.h / 2, 30,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, r.w - 24, 0);
    }

    if (m->search_loading && m->search_count > 0) {
        char st[128];
        snprintf(st, sizeof(st), "النتائج: %d  (جاري تحميل المزيد...)", m->search_count);
        text_draw_mid_w(te, st, CONTENT_X, 258, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_LEFT, 560, 0);
    } else if (m->search_query && m->search_query[0] && !m->search_loading) {
        char st[96];
        snprintf(st, sizeof(st), "النتائج: %d%s", m->search_count, m->search_has_more ? "+" : "");
        text_draw_mid_w(te, st, CONTENT_X, 258, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_LEFT, 420, 0);
    }

    const char *empty_msg = (m->search_query && m->search_query[0])
        ? "لا توجد نتائج مطابقة — جرّب كلمة أخرى"
        : "ابحث بالعربية أو الإنجليزية في كل أفلام ومسلسلات شبكتي";
    render_infinite_grid(ren, te, m->search_results, m->search_count, m->search_sel_idx,
                         !m->sidebar_focused && m->search_zone == 2,
                         m->search_scroll_y, SRCH_GRID_TOP_Y,
                         m->search_loading, m->search_has_more, m->search_failed, m->search_error,
                         empty_msg, amb);
}

/* ============================================================================
 * Universal Title Detail Page (Movies + Series — Origin Liquid Glass)
 * ============================================================================ */
static void render_sd_recs_row(SDL_Renderer *ren, TextEngine *te,
                               const HuiModel *m, int hdr_y,
                               SDL_Color amb, const SDL_Rect *outer_clip) {
    if (hdr_y > 1100 || hdr_y + 46 + SD_REC_H < 540) return;
    text_draw_w(te, "أعمال مشابهة", 1920 - 96, hdr_y, 32, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, 1520, 0);
    if (m->sd_zone == 5 && m->sd_rec_count > 0) {
        int cur = m->sd_rec_sel;
        if (cur < 0) cur = 0;
        if (cur >= m->sd_rec_count) cur = m->sd_rec_count - 1;
        char cnt_buf[32];
        snprintf(cnt_buf, sizeof(cnt_buf), "%d / %d", cur + 1, m->sd_rec_count);
        text_draw_w(te, cnt_buf, 96, hdr_y + 8, 22, TEXT_WEIGHT_MEDIUM,
                    (SDL_Color){ 255, 255, 255, 135 }, TEXT_ALIGN_LEFT, 160, 0);
    }
    int cards_y = hdr_y + 46;
    SDL_Rect rec_clip = { 72, cards_y - 24, 1920 - 144, SD_REC_H + 48 };
    SDL_Rect eff_clip = outer_clip ? util_intersect_rect(rec_clip, *outer_clip) : rec_clip;
    if (eff_clip.w <= 0 || eff_clip.h <= 0) return;
    SDL_RenderSetClipRect(ren, &eff_clip);

    int foc_i = (m->sd_zone == 5) ? m->sd_rec_sel : -1;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < m->sd_rec_count; i++) {
            int is_foc = (i == foc_i);
            if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
            int x = (1920 - 96) - (i + 1) * SD_REC_W - i * SD_REC_GAP + (int)roundf(m->sd_rec_scroll_x);
            if (x + SD_REC_W < 72 || x > 1940) continue;
            SDL_Rect cr = { x, cards_y, SD_REC_W, SD_REC_H };
            draw_poster_card(ren, te, &m->sd_recs[i], cr, is_foc,
                             m->sd_recs[i].progress_percent > 0, amb);
        }
    }
    SDL_RenderSetClipRect(ren, outer_clip);
}

static void render_series_detail_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);

    /* Atmospheric Frosted Backdrop melting smoothly into #0E0F14 below y = 600 */
    SDL_Rect bd_r = { 0, 0, 1920, 620 };
    if (m->sd_series.frost_tex) {
        SDL_SetTextureColorMod(m->sd_series.frost_tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(m->sd_series.frost_tex, 72);
        SDL_RenderCopy(ren, m->sd_series.frost_tex, NULL, &bd_r);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 14, 15, 20, 72);
    SDL_RenderFillRect(ren, &bd_r);
    SDL_Rect bd_fade = { 0, 260, 1920, 360 };
    ui_fx_draw_vscrim(ren, bd_fade, (SDL_Color){ 14, 15, 20, 255 }, 0);

    /* Zone 0: Liquid-Glass Back Button (80x80) */
    SDL_Rect back_b = hui_sd_back_rect();
    int back_foc = (m->sd_zone == 0);
    SDL_Rect back_r = back_foc ? util_scale_rect_c(back_b, 1.08f) : back_b;
    if (back_foc) {
        ui_fx_draw_focus_pill(ren, back_r, 44, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, back_b, 40, 0.88f, amb, 0.0f);
    }
    ui_fx_draw_icon(ren, UI_ICON_BACK, back_r.x + back_r.w / 2, back_r.y + back_r.h / 2,
                    38, COL_WHITE);

    /* Frameless Rounded Poster (112, 152, 248x372, r = 16) */
    SDL_Rect pframe = { 112, 152, 248, 372 };
    SDL_Rect psh = { pframe.x - 8, pframe.y + 12, pframe.w + 16, pframe.h + 10 };
    ui_fill_rounded_rect(ren, psh, 20, (SDL_Color){ 0, 0, 0, 132 });
    ui_fill_rounded_rect(ren, pframe, 16, (SDL_Color){ 255, 255, 255, 16 });
    if (m->sd_series.tex) {
        draw_poster_tex(ren, m->sd_series.tex, pframe, card_tex_alpha(&m->sd_series));
    }
    ui_stroke_rounded_rect(ren, pframe, 16, 1, (SDL_Color){ 255, 255, 255, 52 });

    int info_left = pframe.x + pframe.w + 46;
    int info_right = 1920 - 112;
    int info_w = info_right - info_left;

    text_draw_w(te, m->sd_series.title ? m->sd_series.title : "",
                info_right, 58, 52, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, info_w, 1);

    /* Glass Metadata Pills (Golden Star Rating + Language + Maturity) */
    int badge_x = info_left;
    if (m->sd_series.stars && m->sd_series.stars[0]) {
        SDL_Rect rr = { badge_x, 128, 98, 40 };
        draw_rating_pill(ren, te, rr, m->sd_series.stars, 255);
        badge_x += rr.w + 12;
    }
    if (m->sd_age_rating && m->sd_age_rating[0]) {
        SDL_Rect br = { badge_x, 128, 114, 40 };
        ui_fill_rounded_rect(ren, br, 20, (SDL_Color){ amb.r, amb.g, amb.b, 52 });
        ui_stroke_rounded_rect(ren, br, 20, 1, (SDL_Color){ amb.r, amb.g, amb.b, 180 });
        text_draw_mid_w(te, m->sd_age_rating, br.x + br.w / 2, br.y + br.h / 2, 22,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, br.w - 14, 0);
        badge_x += br.w + 12;
    }
    if (m->sd_language && m->sd_language[0]) {
        SDL_Rect lr = { badge_x, 128, 196, 40 };
        ui_fill_rounded_rect(ren, lr, 20, (SDL_Color){ 255, 255, 255, 24 });
        ui_stroke_rounded_rect(ren, lr, 20, 1, (SDL_Color){ 255, 255, 255, 58 });
        text_draw_mid_w(te, m->sd_language, lr.x + lr.w / 2, lr.y + lr.h / 2, 22,
                        TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, lr.w - 16, 0);
        badge_x += lr.w + 12;
    }
    int meta_w = info_right - badge_x;
    if (meta_w < 260) meta_w = 260;

    char meta[256] = "";
    size_t mpos = 0;
    int is_series = (m->sd_series.kind == 2);
    mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "%s", is_series ? "مسلسل" : "فيلم");
    if (m->sd_series.year && m->sd_series.year[0] && mpos < sizeof(meta)) {
        mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "   ·   %s", m->sd_series.year);
    }
    if (m->sd_duration_min > 0 && mpos < sizeof(meta)) {
        mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "   ·   %d دقيقة", m->sd_duration_min);
    }
    if (is_series && m->sd_season_count > 0 && mpos < sizeof(meta)) {
        snprintf(meta + mpos, sizeof(meta) - mpos, "   ·   %d مواسم", m->sd_season_count);
    }
    text_draw_w(te, meta, info_right, 132, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, meta_w, 0);

    if (m->sd_genres && m->sd_genres[0]) {
        SDL_Color genre_col = {
            util_clamp_u8((int)roundf((float)amb.r * 0.55f + 255.0f * 0.45f)),
            util_clamp_u8((int)roundf((float)amb.g * 0.55f + 255.0f * 0.45f)),
            util_clamp_u8((int)roundf((float)amb.b * 0.55f + 255.0f * 0.45f)),
            255
        };
        text_draw_w(te, m->sd_genres, info_right, 186, 26, TEXT_WEIGHT_MEDIUM,
                    genre_col, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    if (m->sd_story && m->sd_story[0]) {
        draw_wrapped_text(te, m->sd_story, info_right, 226, 26, TEXT_WEIGHT_REGULAR,
                          (SDL_Color){ 255, 255, 255, 216 }, info_w, 4, 36, 0);
    } else if (m->sd_info_loading) {
        text_draw_w(te, "جاري تحميل تفاصيل العمل...", info_right, 240, 28,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    } else {
        text_draw_w(te, "لا يتوفر وصف متاح لهذا العمل حالياً.", info_right, 240, 28,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    /* Zone 2: Glass Cast / Staff Capsules (r = 26) + 72px Left-Edge Melt Ramp */
    if (m->sd_staff_count > 0 && m->sd_staff) {
        SDL_Rect st_clip = { info_left - 8, SD_STAFF_Y - 12, info_w + 16, SD_STAFF_H + 24 };
        SDL_RenderSetClipRect(ren, &st_clip);
        for (int i = 0; i < m->sd_staff_count; i++) {
            SDL_Rect base_r = hui_sd_staff_chip_rect(i, m->sd_staff_scroll_x);
            if (base_r.x + base_r.w < info_left - 24 || base_r.x > info_right + 24) continue;
            int foc = (m->sd_zone == 2 && m->sd_staff_sel == i);
            SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.04f) : base_r;
            if (foc) {
                ui_fx_draw_focus_pill(ren, r, 26, amb, 1.0f, 1.0f);
            } else {
                ui_fx_draw_glass_pill(ren, r, 26, 0.88f, amb, 0.0f);
            }
            char chip_lbl[192];
            if (m->sd_staff[i].role[0]) {
                snprintf(chip_lbl, sizeof(chip_lbl), "%.95s  •  %.47s",
                         m->sd_staff[i].name, m->sd_staff[i].role);
            } else {
                snprintf(chip_lbl, sizeof(chip_lbl), "%.95s", m->sd_staff[i].name);
            }
            text_draw_mid_w(te, chip_lbl, r.x + r.w / 2, r.y + r.h / 2, 23,
                            foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                            COL_WHITE, TEXT_ALIGN_CENTER, r.w - 24, 0);
        }
        if (hui_sd_staff_chip_rect(m->sd_staff_count - 1, m->sd_staff_scroll_x).x < info_left) {
            SDL_Rect st_fade = { info_left - 8, SD_STAFF_Y - 10, 72, SD_STAFF_H + 20 };
            ui_fx_draw_melt_ramp(ren, st_fade, (SDL_Color){ 14, 15, 20, 150 }, 0);
        }
        SDL_RenderSetClipRect(ren, NULL);
    } else if (m->sd_actors && m->sd_actors[0]) {
        char cast_line[320];
        snprintf(cast_line, sizeof(cast_line), "البطولة:  %.260s", m->sd_actors);
        text_draw_w(te, cast_line, info_right, 392, 26, TEXT_WEIGHT_REGULAR,
                    COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    /* Zone 1: Liquid-Glass Primary Play CTA (380x80 at y = 456, r = 40) */
    SDL_Rect play_b = hui_sd_play_rect();
    int play_foc = (m->sd_zone == 1);
    SDL_Rect play_r = play_foc ? util_scale_rect_c(play_b, 1.06f) : play_b;
    if (play_foc) {
        ui_fx_draw_focus_pill(ren, play_r, 40, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, play_r, 40, 1.02f, amb, 0.0f);
        ui_fill_rounded_rect(ren, play_r, 40, (SDL_Color){ amb.r, amb.g, amb.b, 86 });
        ui_stroke_rounded_rect(ren, play_r, 40, 1, (SDL_Color){ 255, 255, 255, 96 });
    }
    ui_fx_draw_icon(ren, UI_ICON_PLAY, play_r.x + 48, play_r.y + play_r.h / 2, 34, COL_WHITE);
    const char *plbl = (m->sd_play_label && m->sd_play_label[0])
        ? m->sd_play_label : (is_series ? "تشغيل الحلقة 1" : "تشغيل الآن");
    text_draw_mid_w(te, plbl, play_r.x + play_r.w - 30, play_r.y + play_r.h / 2, 32,
                    TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, play_r.w - 92, 0);

    /* Sleek Glass Progress Capsule (track + ambient fill bar only) */
    if (m->sd_resume_percent > 0 && !is_series) {
        SDL_Rect prog_box = { play_b.x - 270, play_b.y + 26, 240, 28 };
        ui_fx_draw_glass_pill(ren, prog_box, 14, 0.88f, amb, 0.0f);
        SDL_Rect pbg = { prog_box.x + 12, prog_box.y + 10, prog_box.w - 24, 8 };
        ui_fill_rounded_rect(ren, pbg, 4, (SDL_Color){ 255, 255, 255, 44 });
        int fw = (pbg.w * m->sd_resume_percent) / 100;
        if (fw < 10) fw = 10;
        if (fw > pbg.w) fw = pbg.w;
        SDL_Rect pfg_r = { pbg.x, pbg.y, fw, pbg.h };
        ui_fill_rounded_rect(ren, pfg_r, 4, amb);
    }

    if (!is_series && m->sd_season_count == 0 && !m->sd_loading) {
        if (m->sd_rec_count > 0 && m->sd_recs) {
            render_sd_recs_row(ren, te, m, sd_recs_header_y(m), amb, NULL);
        } else if (m->sd_rec_loading) {
            text_draw_mid_w(te, "جاري تحميل أعمال مشابهة...", 960, 740, 28,
                            TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 700, 0);
        }
        return;
    }

    if (m->sd_failed) {
        draw_error_with_retry(ren, te, m->sd_error ? m->sd_error : "تعذر تحميل المواسم والحلقات",
                              m->sd_zone > 2, amb);
        return;
    }
    if (m->sd_loading) {
        text_draw_mid_w(te, "جاري تحميل المواسم والحلقات...",
                        960, 740, 34, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
        return;
    }

    /* Zone 3: Glass Season Tabs (r = 34) */
    SDL_Rect sclip = { 80, 550, 1920 - 160, 102 };
    SDL_RenderSetClipRect(ren, &sclip);
    for (int s = 0; s < m->sd_season_count; s++) {
        SDL_Rect base_r = hui_sd_season_tab_rect(s, m->sd_season_scroll_x);
        if (base_r.x + base_r.w < 60 || base_r.x > 1940) continue;
        int foc = (m->sd_zone == 3 && m->sd_active_season_idx == s);
        int active = (m->sd_active_season_idx == s);
        SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.06f) : base_r;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 34, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 34, active ? 0.96f : 0.88f, amb, 0.0f);
            if (active) {
                ui_fill_rounded_rect(ren, r, 34, (SDL_Color){ amb.r, amb.g, amb.b, 86 });
                ui_stroke_rounded_rect(ren, r, 34, 1, (SDL_Color){ 255, 255, 255, 92 });
            }
        }
        char slbl[48];
        snprintf(slbl, sizeof(slbl), "الموسم %d", m->sd_seasons ? m->sd_seasons[s] : (s + 1));
        text_draw_mid_w(te, slbl, r.x + r.w / 2, r.y + r.h / 2, 28,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, r.w - 18, 0);
    }
    SDL_RenderSetClipRect(ren, NULL);

    /* Zone 4: Glass Episode Cards (396x122, r = 18) */
    SDL_Rect clip = { 72, SD_EP_TOP_Y - 12, 1920 - 144, 1080 - SD_EP_TOP_Y + 12 };
    SDL_RenderSetClipRect(ren, &clip);

    if (m->sd_episode_count > 0 && m->sd_episodes) {
        int foc_i = (m->sd_zone == 4) ? m->sd_ep_sel : -1;
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < m->sd_episode_count; i++) {
                int is_foc = (i == foc_i);
                if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
                int col = i % SD_EP_COLS;
                int row = i / SD_EP_COLS;
                int x = (1920 - 96) - (col + 1) * SD_EP_W - col * SD_EP_GAP_X;
                int y = SD_EP_TOP_Y + row * (SD_EP_H + SD_EP_GAP_Y) - (int)roundf(m->sd_scroll_y);
                if (y + SD_EP_H < SD_EP_TOP_Y - 30 || y > 1100) continue;

                SDL_Rect base_r = { x, y, SD_EP_W, SD_EP_H };
                SDL_Rect r = is_foc ? util_scale_rect_c(base_r, 1.05f) : base_r;
                ui_fx_draw_glass_pill(ren, r, 18, is_foc ? 1.18f : 0.88f, amb, 0.0f);
                if (is_foc) {
                    ui_fill_rounded_rect(ren, r, 18, (SDL_Color){ amb.r, amb.g, amb.b, 56 });
                    ui_stroke_rounded_rect(ren, r, 18, 4, COL_WHITE);
                }

                const HuiCardView *ep = &m->sd_episodes[i];
                SDL_Color sub = is_foc ? (SDL_Color){ 255, 255, 255, 224 } : COL_TEXT_SUB;
                ui_fx_draw_icon(ren, UI_ICON_PLAY, r.x + 42, r.y + r.h / 2, 32,
                                is_foc ? COL_WHITE : amb);

                char ep_lbl[64];
                snprintf(ep_lbl, sizeof(ep_lbl), "الحلقة %d",
                         ep->episode_num > 0 ? ep->episode_num : (i + 1));
                text_draw_w(te, ep_lbl, r.x + r.w - 24, r.y + 20, 32,
                            TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 96, 0);
                if (ep->title && ep->title[0]) {
                    text_draw_w(te, ep->title, r.x + r.w - 24, r.y + 66, 26,
                                TEXT_WEIGHT_REGULAR, sub, TEXT_ALIGN_RIGHT, r.w - 96, 0);
                }
                if (ep->progress_percent > 0) {
                    SDL_Rect pbg = { r.x + 14, r.y + r.h - 12, r.w - 28, 6 };
                    ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 255, 255, 255, 42 });
                    int fw = (pbg.w * ep->progress_percent) / 100;
                    if (fw < 10) fw = 10;
                    if (fw > pbg.w) fw = pbg.w;
                    SDL_Rect pfg_r = { pbg.x, pbg.y, fw, pbg.h };
                    ui_fill_rounded_rect(ren, pfg_r, 3, amb);
                }
            }
        }
    } else {
        text_draw_mid_w(te, "لا توجد حلقات متاحة لهذا الموسم",
                        960, 740, 32, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
    }

    if (m->sd_rec_count > 0 && m->sd_recs) {
        render_sd_recs_row(ren, te, m, sd_recs_header_y(m), amb, &clip);
    }

    SDL_RenderSetClipRect(ren, NULL);
}

/* ============================================================================
 * Settings Screen (Origin Liquid Glass below 3-capsule top bar)
 * ============================================================================ */
static void render_settings_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    text_draw_w(te, "الإعدادات", CONTENT_X + CONTENT_W - 222, 124, 46, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, 1380, 0);

    static const char *const sz_names[3] = { "صغير (48)", "متوسط (60)", "كبير (72)" };
    int sz_idx = (m->sub_size_level >= 0 && m->sub_size_level <= 2) ? m->sub_size_level : 1;

    char rows[3][128];
    snprintf(rows[0], sizeof(rows[0]), "حجم الترجمة الافتراضي:   %s", sz_names[sz_idx]);
    snprintf(rows[1], sizeof(rows[1]), "تفعيل الترجمة تلقائياً:   %s", m->sub_enabled ? "مفعّلة" : "متوقفة");
    snprintf(rows[2], sizeof(rows[2]), "مسح سجل متابعة المشاهدة   (%d)", m->cw_saved_count);

    for (int i = 0; i < 3; i++) {
        SDL_Rect base_r = hui_settings_row_rect(i);
        int foc = (!m->sidebar_focused && m->settings_sel == i);
        SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.03f) : base_r;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 24, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 24, 0.88f, amb, 0.0f);
        }
        text_draw_mid_w(te, rows[i], r.x + r.w - 36, r.y + r.h / 2, 34,
                        foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 72, 0);
    }

    SDL_Rect info_r = { CONTENT_X + 222, 660, 1380, 110 };
    ui_fx_draw_glass_pill(ren, info_r, 24, 0.85f, amb, 0.0f);
    char info[256];
    snprintf(info, sizeof(info),
             "Cinemana C (v" CINEMANA_VERSION " Console Mode)  |  %dx%d->%dx%d  |  RAM: %.1fMB  |  Tex: %d (%.1fMB)  |  %.0f FPS",
             m->win_w, m->win_h, m->out_w, m->out_h, m->rss_mb, m->tex_count, m->tex_mb, m->fps);
    text_draw_mid_w(te, info, info_r.x + info_r.w / 2, info_r.y + info_r.h / 2, 26,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, info_r.w - 48, 0);
}

/* ============================================================================
 * 3-Capsule Floating Glass Top Bar (Right Brand Home + Center 3-Tab + Left Settings)
 * ============================================================================ */
static void render_topbar(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    int nx = (int)roundf(m->topbar_nudge_x);
    int ny = (int)roundf(m->topbar_nudge_y);

    /* 1. Top-Right Capsule: Focusable Cinemana Brand Home Button (idx 0) */
    int brand_foc = (m->sidebar_focused && m->sidebar_sel == 0);
    int brand_act = (m->active_screen == HUI_SCREEN_HOME);
    SDL_Rect br = hui_topbar_brand_rect();
    if (brand_foc) {
        br.x += nx;
        br.y += ny;
        ui_fx_draw_focus_pill(ren, br, 34, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, br, 34, brand_act ? 0.96f : 0.85f, amb, 0.0f);
        if (brand_act) {
            ui_fill_rounded_rect(ren, br, 34, (SDL_Color){ 255, 255, 255, 18 });
            ui_stroke_rounded_rect(ren, br, 34, 1, (SDL_Color){ 255, 255, 255, 58 });
        }
    }
    SDL_Rect emblem = { br.x + br.w - 54, br.y + 12, 44, 44 };
    if (brand_foc) {
        SDL_Rect eb = { emblem.x - 2, emblem.y - 2, emblem.w + 4, emblem.h + 4 };
        ui_fill_rounded_rect(ren, eb, 24, (SDL_Color){ 14, 15, 20, 210 });
    }
    ui_fill_rounded_rect(ren, emblem, 22, COL_BRAND_RED);
    if (brand_foc) {
        ui_stroke_rounded_rect(ren, emblem, 22, 2, COL_WHITE);
    }
    text_draw_mid_w(te, "C", emblem.x + emblem.w / 2, emblem.y + emblem.h / 2,
                    28, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, 38, 0);
    text_draw_mid_w(te, "الرئيسية", br.x + br.w - 64, br.y + br.h / 2,
                    26, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, br.w - 80, 0);

    /* 2. Top-Center Capsule: 3-Tab Navigation (الأفلام idx 1, المسلسلات idx 2, البحث idx 3) */
    int center_foc = (m->sidebar_focused && m->sidebar_sel >= 1 && m->sidebar_sel <= 3);
    SDL_Rect cr = hui_topbar_center_rect();
    if (center_foc) {
        cr.x += nx;
        cr.y += ny;
    }
    ui_fx_draw_glass_pill(ren, cr, 39, center_foc ? 1.15f : 0.85f, amb,
                          center_foc ? m->topbar_squish : 0.0f);

    SDL_Rect t1 = { cr.x + TB_TAB_PAD + 2 * (TB_TAB_W + TB_TAB_GAP), cr.y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
    SDL_Rect t2 = { cr.x + TB_TAB_PAD + 1 * (TB_TAB_W + TB_TAB_GAP), cr.y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
    SDL_Rect t3 = { cr.x + TB_TAB_PAD,                               cr.y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
    SDL_Rect tabs[3] = { t1, t2, t3 };

    /* Active-but-unfocused frosted inner pill */
    if (!center_foc) {
        for (int i = 0; i < 3; i++) {
            if (hui_sidebar_screen_for_index(i + 1) == m->active_screen) {
                ui_fill_rounded_rect(ren, tabs[i], 31, (SDL_Color){ 255, 255, 255, 20 });
                ui_stroke_rounded_rect(ren, tabs[i], 31, 1, (SDL_Color){ 255, 255, 255, 46 });
                break;
            }
        }
    } else {
        /* Gliding Focus Pill with velocity stretch (idx 1..3 only) */
        int px = (m->topbar_pill_x > 1.0f)
            ? ((int)roundf(m->topbar_pill_x) + nx)
            : tabs[m->sidebar_sel - 1].x;
        SDL_Rect pill = { px, cr.y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
        float sx = (m->topbar_pill_sx > 0.1f) ? m->topbar_pill_sx : 1.0f;
        float sy = (m->topbar_pill_sy > 0.1f) ? m->topbar_pill_sy : 1.0f;
        ui_fx_draw_focus_pill(ren, pill, 31, amb, sx, sy);
    }

    static const UiIconId tab_icons[3] = { UI_ICON_MOVIES, UI_ICON_SERIES, UI_ICON_SEARCH };
    static const char *const tab_labels[3] = { "الأفلام", "المسلسلات", "البحث" };

    for (int i = 0; i < 3; i++) {
        int idx = i + 1;
        int foc = (center_foc && m->sidebar_sel == idx);
        int active = (hui_sidebar_screen_for_index(idx) == m->active_screen);
        SDL_Color fg = (foc || active) ? COL_WHITE : (SDL_Color){ 255, 255, 255, 184 };
        int cy = tabs[i].y + tabs[i].h / 2;
        ui_fx_draw_icon(ren, tab_icons[i], tabs[i].x + tabs[i].w - 34, cy, 26, fg);
        text_draw_mid_w(te, tab_labels[i], tabs[i].x + tabs[i].w - 58, cy, 26,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_REGULAR,
                        fg, TEXT_ALIGN_RIGHT, tabs[i].w - 72, 0);
    }

    /* 3. Top-Left Capsule: Focusable Settings Pill (idx 4, matches Brand/Home capsule) */
    int set_foc = (m->sidebar_focused && m->sidebar_sel == 4);
    int set_act = (m->active_screen == HUI_SCREEN_SETTINGS);
    SDL_Rect sr = hui_sidebar_item_rect(4, 0.0f);
    if (set_foc) {
        sr.x += nx;
        sr.y += ny;
        ui_fx_draw_focus_pill(ren, sr, 34, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, sr, 34, set_act ? 0.96f : 0.85f, amb, 0.0f);
        if (set_act) {
            ui_fill_rounded_rect(ren, sr, 34, (SDL_Color){ 255, 255, 255, 18 });
            ui_stroke_rounded_rect(ren, sr, 34, 1, (SDL_Color){ 255, 255, 255, 58 });
        }
    }

    float sk = util_clampf01(m->topbar_settings_k);
    if (set_foc || set_act) {
        if (sk < 0.01f) sk = 1.0f;
    }
    int icon_sz = (int)roundf(30.0f + 4.0f * sk); /* 30px -> 34px */
    SDL_Color set_fg = (set_foc || set_act) ? COL_WHITE : (SDL_Color){ 255, 255, 255, 199 };
    ui_fx_draw_icon(ren, UI_ICON_SETTINGS, sr.x + sr.w - 34, sr.y + sr.h / 2, icon_sz, set_fg);
    text_draw_mid_w(te, "الإعدادات", sr.x + sr.w - 60, sr.y + sr.h / 2,
                    26, (set_foc || set_act) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                    set_fg, TEXT_ALIGN_RIGHT, sr.w - 76, 0);
}

/* ============================================================================
 * Shared Glass Sort Dropdown Overlay (Final Top Layer)
 * ============================================================================ */
static void render_sort_dropdown(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    if (!m || !m->sort_dd_open) return;
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    SDL_Rect dd = hui_sort_dropdown_rect(m->sort_dd_anchor);

    /* Feathered shadow + dark frosted Origin Liquid Glass body */
    SDL_Rect sh = { dd.x - 10, dd.y + 12, dd.w + 20, dd.h + 14 };
    ui_fill_rounded_rect(ren, sh, 28, (SDL_Color){ 0, 0, 0, 152 });
    ui_fx_draw_glass_pill(ren, dd, 24, 0.92f, amb, 0.0f);
    ui_fill_rounded_rect(ren, dd, 24, (SDL_Color){ 14, 15, 22, 236 });
    ui_stroke_rounded_rect(ren, dd, 24, 1, (SDL_Color){ 255, 255, 255, 48 });

    for (int i = 0; i < SORT_MODE_COUNT; i++) {
        SDL_Rect rr = {
            dd.x + SORT_DD_PAD,
            dd.y + SORT_DD_PAD + i * (SORT_DD_ROW_H + SORT_DD_GAP),
            dd.w - SORT_DD_PAD * 2,
            SORT_DD_ROW_H
        };
        int foc = (m->sort_dd_sel == i);
        int act = ((int)m->sort_dd_active == i);
        if (foc) {
            ui_fx_draw_focus_pill(ren, rr, 16, amb, 1.0f, 1.0f);
        } else if (act) {
            ui_fill_rounded_rect(ren, rr, 16, (SDL_Color){ amb.r, amb.g, amb.b, 58 });
            ui_stroke_rounded_rect(ren, rr, 16, 1, (SDL_Color){ amb.r, amb.g, amb.b, 140 });
        }

        const char *lbl = catalog_sort_label_ar((CatalogSortMode)i);
        SDL_Color fg = (foc || act) ? COL_WHITE : (SDL_Color){ 232, 234, 242, 224 };
        text_draw_mid_w(te, lbl, rr.x + rr.w - 18, rr.y + rr.h / 2, 26,
                        (foc || act) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        fg, TEXT_ALIGN_RIGHT, rr.w - 64, 0);

        if (act) {
            ui_fx_draw_icon(ren, UI_ICON_CHECK, rr.x + 28, rr.y + rr.h / 2, 24,
                            foc ? COL_WHITE : amb);
        }
    }
}

void hui_render(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    if (!ren || !te || !m) return;

    /* Ambient dark backdrop (#0E0F14) + radial glow centered at x=75%, y=30% */
    ui_fx_draw_ambient(ren, &m->ambient);

    if (m->active_screen == HUI_SCREEN_SERIES_DETAIL) {
        render_series_detail_screen(ren, te, m);
    } else {
        if (m->active_screen == HUI_SCREEN_HOME ||
            m->active_screen == HUI_SCREEN_MOVIES ||
            m->active_screen == HUI_SCREEN_SERIES) {
            render_home_screen(ren, te, m);
        } else if (m->active_screen == HUI_SCREEN_COLLECTION_GRID) {
            render_browse_screen(ren, te, m);
        } else if (m->active_screen == HUI_SCREEN_SEARCH) {
            render_search_screen(ren, te, m);
        } else {
            render_settings_screen(ren, te, m);
        }
        render_topbar(ren, te, m);
    }

    if (m->show_toast && m->toast_msg && m->toast_msg[0]) {
        SDL_Color amb = ui_ambient_color(&m->ambient, 255);
        SDL_Rect tbox = { 560, 108, 800, 68 };
        ui_fx_draw_glass_pill(ren, tbox, 34, 1.02f, amb, 0.0f);
        text_draw_mid_w(te, m->toast_msg, 960, tbox.y + tbox.h / 2, 30,
                        TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, tbox.w - 48, 0);
    }

    /* Final top layer: Shared Glass Sort Dropdown floats above all posters and clips */
    if (m->sort_dd_open) {
        render_sort_dropdown(ren, te, m);
    }
}
