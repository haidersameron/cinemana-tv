#ifndef CINEMANA_PLAYER_UI_H
#define CINEMANA_PLAYER_UI_H

#include "text.h"
#include "video_webos.h"
#include <SDL2/SDL.h>

#define PUI_MAX_QUALITIES 8
#define PUI_MAX_SUB_TRACKS 32
#define PUI_MAX_DRAWER_EPISODES 256

typedef enum {
    PUI_ZONE_TOP = 0,        /* Back button */
    PUI_ZONE_CENTER = 1,     /* Movies: 0..2 (-step, Play, +step) | Series: 0..4 (Prev, -step, Play, +step, Next) */
    PUI_ZONE_TIMELINE = 2,   /* Seek bar */
    PUI_ZONE_TOOLS = 3,      /* Movies: 0..2 (Quality, Sub, Settings) | Series: 0..3 (Quality, Sub, Episodes, Settings) */
    PUI_ZONE_SKIP_INTRO = 4, /* Floating "تخطي المقدمة" pill */
    PUI_ZONE_NEXT_EP = 5     /* Auto-play countdown card: focus_col 0=Play Now, 1=Cancel */
} PlayerUiZone;

typedef enum {
    PUI_POPUP_NONE = 0,
    PUI_POPUP_QUALITY = 1,
    PUI_POPUP_SUBTITLES = 2,
    PUI_POPUP_SETTINGS = 3,
    PUI_POPUP_EPISODES = 4
} PlayerUiPopup;

typedef struct {
    const char *title;
    const char *episode_subtitle; /* e.g. "الموسم 1 - الحلقة 3" (series only, optional) */
    const char *quality_label;
    const char *sub_label;
    VideoStatus vst;
    int stream_fetching;
    int stream_failed;
    const char *stream_err;
    int sub_fetching;
    int sub_enabled;
    int sub_size_level; /* 0=48, 1=60, 2=72 */
    double sub_offset_sec;
    int sub_cue_count;

    /* Series playback context */
    int is_series_ep;
    int has_prev_ep;
    int has_next_ep;

    /* Intro skip floating pill */
    int show_skip_intro;
    double skip_intro_target_sec;

    /* Auto-play next episode countdown card */
    int show_next_ep_card;
    int next_ep_countdown_sec;
    const char *next_ep_label;

    /* Seek step & cumulative seek feedback */
    int seek_step_sec;  /* 10, 15, or 30 (default 10) */
    int seek_accum_sec; /* signed accumulated delta (e.g. +20, -30) */
    int show_seek_accum;

    /* Persisted player settings displayed in PUI_POPUP_SETTINGS */
    double play_rate;           /* 0.75 .. 2.0 (default 1.0) */
    int auto_play_next_episode; /* 0 or 1 */
    int video_scale_mode;       /* 0=Fit, 1=Zoom */

    const char *quality_labels[PUI_MAX_QUALITIES];
    int quality_count;
    int cur_quality_idx;

    const char *sub_track_labels[PUI_MAX_SUB_TRACKS];
    int sub_track_count;
    int cur_sub_track_idx;

    /* In-player Episodes drawer (pointers avoid inflating stack frame) */
    int drawer_season_num;
    int drawer_season_idx;
    int drawer_season_count;
    const char *const *ep_labels;
    const int *ep_nums;
    const int *ep_progress;
    int ep_count;
    int cur_ep_idx;

    int show_osd;
    int show_dev_hud;
    long total_ttff_ms;
    double rss_mb;
    double fps;
    int win_w;
    int win_h;
    int out_w;
    int out_h;

    PlayerUiZone focus_zone;
    int focus_col;
    PlayerUiPopup popup;
    int popup_sel;
    int popup_scroll_y;

    const char *toast_msg;
    int show_toast;
    uint32_t accent_rgb; /* dominant poster color 0xRRGGBB (0 -> #FF4B33 fallback) */
    int64_t now_ms;
} PlayerUiModel;

/* Geometry helpers shared between input hit-testing and rendering (1920x1080) */
SDL_Rect pui_back_btn_rect(void);
SDL_Rect pui_center_btn_rect(int col);                    /* 3-button movie layout: 0=-step, 1=Play, 2=+step */
SDL_Rect pui_center_btn_rect_ex(int col, int is_series);  /* 3-btn movie or 5-btn series layout */
SDL_Rect pui_timeline_hit_rect(void);
SDL_Rect pui_tool_btn_rect(int col);                      /* 3-button movie layout: Quality, Sub, Settings */
SDL_Rect pui_tool_btn_rect_ex(int col, int is_series);    /* 3-btn movie or 4-btn series layout */
SDL_Rect pui_retry_btn_rect(void);
SDL_Rect pui_skip_intro_btn_rect(int osd_visible);
SDL_Rect pui_next_ep_card_rect(void);
SDL_Rect pui_next_ep_now_rect(void);
SDL_Rect pui_next_ep_cancel_rect(void);

int pui_popup_item_count(const PlayerUiModel *m);
SDL_Rect pui_popup_box(const PlayerUiModel *m);
SDL_Rect pui_popup_item_rect(SDL_Rect box, int item_idx);
SDL_Rect pui_popup_item_rect_scrolled(const PlayerUiModel *m, int item_idx);
int pui_popup_max_scroll(const PlayerUiModel *m);
int pui_popup_ensure_visible(const PlayerUiModel *m, int sel, int scroll_y);

int pui_hit_test_center(int mx, int my);
int pui_hit_test_center_ex(int mx, int my, int is_series);
int pui_hit_test_tools(int mx, int my);
int pui_hit_test_tools_ex(int mx, int my, int is_series);
int pui_hit_test_popup(const PlayerUiModel *m, int mx, int my);

/* Disambiguate duplicate subtitle track labels (e.g. "Arabic" -> "Arabic 1", "Arabic 2") */
void pui_format_sub_labels(const char *const *raw_labels, int count, char out[][64]);

/* Render the full redesigned 1920x1080 Player OSD, 640px side panel, overlays, spinner, error, toast, and Dev HUD */
void pui_render(SDL_Renderer *ren, TextEngine *te, const PlayerUiModel *m);
void pui_gfx_set_scale(float scale);
void pui_gfx_shutdown(void);

/* Anti-aliased 9-slice rounded-rect primitives (zero SDL_RenderDrawLine/Point) */
void ui_fill_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int radius, SDL_Color col);
void ui_stroke_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int radius, int thickness, SDL_Color col);

#endif
