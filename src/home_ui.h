#ifndef CINEMANA_HOME_UI_H
#define CINEMANA_HOME_UI_H

#include "catalog.h"
#include "text.h"
#include <SDL2/SDL.h>

#define HUI_SIDEBAR_COUNT 3

typedef enum {
    HUI_SCREEN_HOME = 0,
    HUI_SCREEN_SEARCH = 1,
    HUI_SCREEN_SETTINGS = 2,
    HUI_SCREEN_SERIES_DETAIL = 3,
    HUI_SCREEN_COLLECTION_GRID = 4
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
    int kind;             /* 1=movie, 2=series, 3=collection */
    int season_num;
    int episode_num;
    int progress_percent; /* 0..99 */
    SDL_Texture *tex;
} HuiCardView;

typedef struct {
    const char *title;
    const HuiCardView *items;
    int count;
    int show_progress;
    int has_more;         /* 1 -> renders focusable "عرض المزيد" card at index count */
} HuiRowView;

#define HUI_MAX_HOME_ROWS (MAX_HOME_GROUPS + 3) /* CW + dynamic groups + Franchises */

typedef struct {
    /* Sidebar (3 items: Home, Search, Settings) */
    HuiScreen active_screen;
    int sidebar_focused;
    int sidebar_sel;        /* 0..2 */
    float sidebar_expand;   /* 0.0 (104px icons-only) .. 1.0 (320px expanded) */

    /* Home Screen: Hero + dynamic horizontal rows */
    const HuiCardView *hero_items;
    int hero_count;
    int hero_slide_idx;

    HuiRowView home_rows[HUI_MAX_HOME_ROWS];
    int home_row_count;     /* number of horizontal rows below Hero */
    int home_focus_row;     /* 0 = Hero, 1..home_row_count = horizontal rows */
    int home_col[HUI_MAX_HOME_ROWS + 1];
    float home_row_scroll[HUI_MAX_HOME_ROWS + 1];
    float home_scroll_y;
    int home_loading;
    int home_failed;
    const char *home_error;

    /* Infinite-Scroll Browse Grid (Collection/Group/Staff) */
    const char *grid_title;
    const HuiCardView *grid_items;
    int grid_count;
    int grid_sel_idx;
    float grid_scroll_y;
    int grid_loading;
    int grid_has_more;
    int grid_failed;
    const char *grid_error;
    int grid_show_back;     /* 1 for HUI_SCREEN_COLLECTION_GRID */

    /* Search Screen */
    const char *search_query;
    const char *search_editing;
    int search_ime_active;
    HuiSearchFilter search_filter;
    int search_zone;        /* 0=input/clear, 1=filter pills, 2=results grid */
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
    int sd_zone;            /* 0=Back, 1=Play CTA, 2=Staff chips, 3=Seasons, 4=Episodes, 5=Recs */
    int sd_ep_sel;
    float sd_scroll_y;
    int sd_loading;
    int sd_failed;
    const char *sd_error;

    /* Settings Screen */
    int settings_sel;       /* 0..3 */
    int sub_size_level;     /* 0=48, 1=60, 2=72 */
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

/* Safe sidebar index <-> screen mapping helpers */
HuiScreen hui_sidebar_screen_for_index(int idx);
int hui_sidebar_index_for_screen(HuiScreen s);

/* Geometry & hit-testing helpers (1920x1080) */
int hui_sidebar_width(float expand);
SDL_Rect hui_sidebar_item_rect(int idx, float expand);
SDL_Rect hui_hero_banner_rect(float scroll_y);
SDL_Rect hui_hero_play_btn_rect(float scroll_y);
SDL_Rect hui_retry_btn_rect(void);
SDL_Rect hui_grid_back_rect(void);

SDL_Rect hui_search_input_rect(void);
SDL_Rect hui_search_clear_rect(void);
SDL_Rect hui_search_filter_rect(int col);
SDL_Rect hui_settings_row_rect(int idx);
SDL_Rect hui_sd_back_rect(void);
SDL_Rect hui_sd_play_rect(void);
SDL_Rect hui_sd_staff_chip_rect(int idx, float scroll_x);
SDL_Rect hui_sd_season_tab_rect(int idx, float scroll_x);

int hui_hit_test_sidebar(int mx, int my, float expand);
int hui_hit_test_home_row_card(const HuiModel *m, int mx, int my, int *out_row, int *out_col);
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
