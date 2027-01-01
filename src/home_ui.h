#ifndef CINEMANA_HOME_UI_H
#define CINEMANA_HOME_UI_H

#include "catalog.h"
#include "text.h"
#include "ui_fx.h"
#include <SDL2/SDL.h>
#include <stdint.h>

#define HUI_SIDEBAR_COUNT 5

typedef enum {
    HUI_SCREEN_HOME = 0,
    HUI_SCREEN_MOVIES = 1,
    HUI_SCREEN_SERIES = 2,
    HUI_SCREEN_SEARCH = 3,
    HUI_SCREEN_SETTINGS = 4,
    HUI_SCREEN_SERIES_DETAIL = 5,
    HUI_SCREEN_COLLECTION_GRID = 6
} HuiScreen;

typedef enum {
    HUI_SEARCH_ALL = 0,
    HUI_SEARCH_MOVIES = 1,
    HUI_SEARCH_SERIES = 2
} HuiSearchFilter;

/* Lightweight card view passed to home_ui renderer */
typedef struct {
    const char *id;
    const char *title;
    const char *year;
    const char *stars;
    int kind;                /* 1=movie, 2=series, 3=collection */
    int season_num;
    int episode_num;
    int progress_percent;    /* 0..99 */
    SDL_Texture *tex;
    SDL_Texture *frost_tex;  /* 96x54 blurred frosted texture */
    uint32_t accent_rgb;     /* dominant color 0xRRGGBB (0 -> fallback) */
    Uint8 tex_alpha;         /* 0 treated as 255 for backwards compatibility */
    const char *story;       /* optional lazy-fetched short synopsis */
    int duration_min;        /* optional duration in minutes */
} HuiCardView;

typedef struct {
    const char *title;
    const HuiCardView *items;
    int count;
    int show_progress;
    int has_more;            /* 1 -> renders focusable "عرض الكل" / "عرض المزيد" card at index count */
    int has_sort;            /* 1 -> merged tile at index count reveals View All + Sort when expanded */
    const char *sort_label;  /* short Arabic sort label shown on expanded merged tile */
    int row_loading;         /* 1 -> renders translucent glass skeleton cards while row fetches */
} HuiRowView;

#define HUI_MAX_HOME_ROWS 32

/* Unfold Home Screen constants */
#define UF_CLIP_TOP   104
#define UF_STAGE_Y    170
#define UF_CW         150
#define UF_CH         225
#define UF_CGAP       16
#define UF_SW         240
#define UF_SH         360
#define UF_SGAP       22
#define UF_UW         1180
#define UF_UH         360
#define UF_T_ROW      0.41f
#define UF_T_COL      0.33f
#define UF_DIM        0.40f

typedef struct {
    /* 3-Capsule Floating Glass Top Bar (0=Home/Brand, 1=Movies, 2=Series, 3=Search, 4=Settings) */
    HuiScreen active_screen;
    int sidebar_focused;
    int sidebar_sel;          /* 0..4 */
    float sidebar_expand;     /* legacy field kept for compatibility */
    float topbar_pill_x;      /* gliding focus pill X in center capsule (idx 1..3) */
    float topbar_pill_sx;     /* velocity stretch X */
    float topbar_pill_sy;     /* velocity stretch Y */
    float topbar_nudge_x;     /* edge-bounce X */
    float topbar_nudge_y;     /* edge-bounce Y */
    float topbar_squish;      /* edge-bounce capsule squish 0..1 */
    float topbar_settings_k;  /* 0..1 focus/active scale factor for Settings icon */

    /* Ambient palette glow */
    UiAmbient ambient;

    /* Home / Movies / Series Screen: Unfold Expand-in-Place Carousel (0-indexed rows) */
    HuiRowView home_rows[HUI_MAX_HOME_ROWS];
    int home_row_count;
    int home_stage_row;       /* active stage row pinned at top stage (0..home_row_count-1) */
    int home_focus_row;       /* logical focused row */
    int home_ptr_hold;        /* 1 when Magic Remote hovers a compact row without jumping */
    int home_ptr_row;         /* hovered compact row */
    int home_ptr_col;         /* hovered compact column */
    int home_action_sub;      /* merged category tile sub-focus: 0=View All, 1=Sort */
    int home_col[HUI_MAX_HOME_ROWS];
    float home_row_uk[HUI_MAX_HOME_ROWS];     /* 0..1 row open factor */
    float home_row_fc[HUI_MAX_HOME_ROWS];     /* floating column index */
    float home_row_scroll[HUI_MAX_HOME_ROWS]; /* smooth horizontal scroll X */
    float home_scroll_y;
    float home_nudge_x;
    float home_nudge_y;
    int home_loading;
    int home_failed;
    const char *home_error;

    /* Infinite-Scroll Browse Grid (Collection/Group/Staff/Category View All) */
    const char *grid_title;
    const HuiCardView *grid_items;
    int grid_count;
    int grid_sel_idx;
    float grid_scroll_y;
    int grid_loading;
    int grid_has_more;
    int grid_failed;
    const char *grid_error;
    int grid_show_back;       /* 1 for HUI_SCREEN_COLLECTION_GRID */
    int grid_show_sort;       /* 1 ONLY for COLLECTION_MODE_CATEGORY */
    const char *grid_sort_label; /* short Arabic sort label for top-left Sort button */
    int grid_zone;            /* 0=grid cards, 1=header bar */
    int grid_hdr_col;         /* 0=Back (right), 1=Sort (left) */

    /* Shared Glass Sort Dropdown Overlay (rendered as final top layer) */
    int sort_dd_open;
    int sort_dd_sel;          /* 0 .. SORT_MODE_COUNT-1 */
    CatalogSortMode sort_dd_active;
    SDL_Rect sort_dd_anchor;

    /* Search Screen */
    const char *search_query;
    const char *search_editing;
    int search_ime_active;
    HuiSearchFilter search_filter;
    int search_zone;          /* 0=input/clear, 1=filter pills, 2=results grid */
    int search_sub_col;
    int search_sel_idx;
    float search_scroll_y;
    const HuiCardView *search_results;
    int search_count;
    int search_loading;
    int search_has_more;
    int search_failed;
    const char *search_error;

    /* Universal Title Detail Page */
    HuiCardView sd_series;
    const char *sd_story;
    const char *sd_genres;
    const char *sd_actors;
    const char *sd_age_rating;
    const char *sd_language;
    int sd_duration_min;
    int sd_info_loading;
    int sd_resume_percent;
    const char *sd_play_label;
    const StaffMember *sd_staff;
    int sd_staff_count;
    int sd_staff_sel;
    float sd_staff_scroll_x;
    const int *sd_seasons;
    int sd_season_count;
    int sd_active_season_idx;
    float sd_season_scroll_x;
    const HuiCardView *sd_episodes;
    int sd_episode_count;
    const HuiCardView *sd_recs;
    int sd_rec_count;
    int sd_rec_sel;
    float sd_rec_scroll_x;
    int sd_rec_loading;
    int sd_zone;              /* 0=Back, 1=Play CTA, 2=Staff chips, 3=Seasons, 4=Episodes, 5=Recs */
    int sd_ep_sel;
    float sd_scroll_y;
    int sd_loading;
    int sd_failed;
    const char *sd_error;

    /* Settings Screen */
    int settings_sel;         /* 0..3 */
    int sub_size_level;       /* 0=48, 1=60, 2=72 */
    int sub_enabled;
    int show_dev_hud;
    int cw_saved_count;

    /* System telemetry & toast */
    int win_w;
    int win_h;
    int out_w;
    int out_h;
    double rss_mb;
    double tex_mb;
    int tex_count;
    double fps;
    const char *toast_msg;
    int show_toast;
    int64_t now_ms;
} HuiModel;

/* Safe top-bar index <-> screen mapping helpers */
HuiScreen hui_sidebar_screen_for_index(int idx);
int hui_sidebar_index_for_screen(HuiScreen s);

/* 3-Capsule Floating Glass Top Bar geometry & hit-testing (1920x1080) */
int hui_sidebar_width(float expand);
SDL_Rect hui_topbar_brand_rect(void);
SDL_Rect hui_topbar_center_rect(void);
SDL_Rect hui_sidebar_item_rect(int idx, float expand);
int hui_hit_test_sidebar(int mx, int my, float expand);
int hui_hit_test_topbar_brand(int mx, int my);

/* Unfold Home / Movies / Series Screen geometry & hit-testing */
SDL_Rect hui_unfold_card_rect(const HuiModel *m, int row, int col);
SDL_Rect hui_unfold_merged_viewall_rect(SDL_Rect unit_r);
SDL_Rect hui_unfold_merged_sort_rect(SDL_Rect unit_r);
int hui_unfold_carry_col(const HuiModel *m, int from_row, int from_col, int to_row);
float hui_unfold_target_row_scroll_x(int col, int count, int is_stage);
int hui_hit_test_home_row_card(const HuiModel *m, int mx, int my, int *out_row, int *out_col);

/* Shared screen geometry & hit-testing helpers */
SDL_Rect hui_retry_btn_rect(void);
SDL_Rect hui_grid_back_rect(void);
SDL_Rect hui_grid_sort_rect(void);
SDL_Rect hui_sort_dropdown_rect(SDL_Rect anchor);
int hui_hit_test_sort_dropdown(SDL_Rect anchor, int mx, int my);
SDL_Rect hui_search_input_rect(void);
SDL_Rect hui_search_clear_rect(void);
SDL_Rect hui_search_filter_rect(int col);
SDL_Rect hui_settings_row_rect(int idx);
SDL_Rect hui_sd_back_rect(void);
SDL_Rect hui_sd_play_rect(void);
SDL_Rect hui_sd_staff_chip_rect(int idx, float scroll_x);
SDL_Rect hui_sd_season_tab_rect(int idx, float scroll_x);

int hui_hit_test_browse_grid(const HuiModel *m, int mx, int my);
int hui_hit_test_search_grid(const HuiModel *m, int mx, int my);
int hui_hit_test_settings(int mx, int my);
int hui_hit_test_sd_staff(const HuiModel *m, int mx, int my);
int hui_hit_test_sd_episodes(const HuiModel *m, int mx, int my);
int hui_hit_test_sd_recs(const HuiModel *m, int mx, int my);

/* Smooth scroll target calculators */
float hui_home_target_scroll_y(const HuiModel *m);
float hui_home_target_row_scroll_x(int col, int count);
float hui_browse_target_scroll_y(int sel_idx, int top_y);
float hui_search_target_scroll_y(int sel_idx);
float hui_sd_target_staff_scroll_x(int active_idx, int count);
float hui_sd_target_season_scroll_x(int active_idx, int count);
float hui_sd_target_rec_scroll_x(int sel, int count);
float hui_sd_target_scroll_y(int ep_sel);
float hui_sd_target_scroll_y_ex(int zone, int ep_sel, int ep_count);

void hui_render(SDL_Renderer *ren, TextEngine *te, const HuiModel *m);
void hui_gfx_shutdown(void);

#endif
