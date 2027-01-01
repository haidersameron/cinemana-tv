#ifndef CINEMANA_UI_FX_H
#define CINEMANA_UI_FX_H

#include <SDL2/SDL.h>
#include <stdint.h>

/* ============================================================================
 * 1A) Easing (128-entry LUT), Tween & Edge-Bounce Engine (60 FPS TV Tempo)
 * ============================================================================ */
#define UI_ANIM_SPEED          0.83f
#define UI_FROST_W             96
#define UI_FROST_H             54
#define UI_ACCENT_FALLBACK_RGB 0xFF4B33u
#define UI_ACCENT_ALT_RGB      0x8C5CFFu

#define UI_NUDGE_DUR           0.36f
#define UI_NUDGE_MAX_X         14.0f
#define UI_NUDGE_MAX_Y         10.0f

typedef enum {
    UI_EASE_OUT  = 0, /* 1 - (1 - x)^3 */
    UI_EASE_EMPH = 1, /* cubic-bezier(0.2, 0.0, 0.0, 1.0) — 128-entry LUT */
    UI_EASE_ROW  = 2  /* cubic-bezier(0.25, 1.0, 0.5, 1.0) — 128-entry LUT */
} UiEase;

typedef struct {
    float from;
    float to;
    float v;
    float t;
    float dur;
    UiEase ease;
    int on;
} UiTween;

typedef struct {
    float dx;
    float dy;
    float t;
    float dur;
    int on;
} UiNudge;

float ui_ease_eval(UiEase ease, float x);
void  ui_tween_set(UiTween *tw, float val);
void  ui_tween_to(UiTween *tw, float target, float dur, UiEase ease);
int   ui_tween_tick(UiTween *tw, float dt);
void  ui_fx_stretch(const UiTween *tw, float *out_sx, float *out_sy);

void  ui_nudge_trigger(UiNudge *n, float dir_x, float dir_y);
int   ui_nudge_tick(UiNudge *n, float dt);
void  ui_nudge_offset(const UiNudge *n, float *out_x, float *out_y);
float ui_nudge_squish(const UiNudge *n);

/* Zero-jitter Unfold open factor: u(i) = clamp(1 - |i - fc_v|, 0, 1) * uk_v */
float ui_unfold_open_factor(int card_idx, float fc_v, float uk_v);

/* ============================================================================
 * 1B) Dominant Color Extraction (Sin/Cos LUT) & Ambient Glow State
 * ============================================================================ */
typedef struct {
    float r, g, b;
    float tr, tg, tb;
    int init;
} UiAmbient;

uint32_t  ui_palette_from_rgba(const unsigned char *rgba, int w, int h);
void      ui_ambient_set_target(UiAmbient *amb, uint32_t rgb);
int       ui_ambient_tick(UiAmbient *amb, float dt);
SDL_Color ui_ambient_color(const UiAmbient *amb, Uint8 alpha);

/* ============================================================================
 * 1C) 96x54 Fixed-Point Box-Blur Frost, Baked 9-Slice Shadows/Sheen & SDF Icons
 * ============================================================================ */
typedef enum {
    UI_ICON_HOME = 0,
    UI_ICON_SEARCH,
    UI_ICON_SETTINGS,
    UI_ICON_PLAY,
    UI_ICON_PAUSE,
    UI_ICON_CLEAR,
    UI_ICON_BACK,
    UI_ICON_STAR,
    UI_ICON_SEEK_BACK,
    UI_ICON_SEEK_FWD,
    UI_ICON_PREV_EP,
    UI_ICON_NEXT_EP,
    UI_ICON_EPISODES,
    UI_ICON_QUALITY,
    UI_ICON_SUBTITLES,
    UI_ICON_CHECK,
    UI_ICON_MOVIES,
    UI_ICON_SERIES,
    UI_ICON_SORT,
    UI_ICON_COUNT
} UiIconId;

unsigned char *ui_fx_make_frost_rgba(const unsigned char *src_rgba, int sw, int sh);

SDL_Texture *ui_fx_radial_tex(SDL_Renderer *ren);
void ui_fx_draw_ambient(SDL_Renderer *ren, const UiAmbient *amb);
void ui_fx_draw_glass_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           float k_bright, SDL_Color ambient_tint, float squish);
void ui_fx_draw_focus_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           SDL_Color accent, float sx, float sy);
void ui_fx_draw_top_sheen(SDL_Renderer *ren, SDL_Rect r, Uint8 top_alpha);
void ui_fx_draw_melt_ramp(SDL_Renderer *ren, SDL_Rect r, SDL_Color panel_col, int left_to_right);
void ui_fx_draw_vscrim(SDL_Renderer *ren, SDL_Rect r, SDL_Color col, int top_to_bottom);
void ui_fx_draw_rounded_bottom_scrim(SDL_Renderer *ren, SDL_Rect card_r, int radius,
                                     int scrim_h, SDL_Color col);
void ui_fx_draw_icon(SDL_Renderer *ren, UiIconId id, int cx, int cy, int size, SDL_Color col);
void ui_fx_shutdown(void);

/* ============================================================================
 * 1D) Magic Remote Pointer & LG webOS Cursor Visibility Controller
 * ============================================================================ */
#define PTR_ARROW_WIN_MS   350
#define PTR_ARROW_DIST_PX  32
#define PTR_SETTLE_MS      150
#define PTR_DEDUPE_MS      150
#define PTR_IDLE_MS        5000
#define PTR_WHEEL_MS       70

typedef struct {
    int active;
    int tv_visible;
    int64_t last_arrow_ms;
    int64_t last_motion_ms;
    int anchor_armed;
    int anchor_set;
    int anchor_x;
    int anchor_y;
    int last_x;
    int last_y;
    int settle_elem_id;
    int settle_x;
    int settle_y;
    int64_t settle_until_ms;
    int64_t last_btn_ms;
    int64_t last_ok_ms;
    int64_t last_wheel_ms;
} UiPtr;

void ui_ptr_set_tv_visible(int on);
void ui_ptr_init(UiPtr *p);
void ui_ptr_on_arrow_key(UiPtr *p, int64_t now_ms);
int  ui_ptr_on_motion(UiPtr *p, int x, int y, int64_t now_ms, int in_player);
int  ui_ptr_check_settle(UiPtr *p, int elem_id, int elem_x, int elem_y, int64_t now_ms);
int  ui_ptr_dedupe_event(UiPtr *p, int is_mouse_click, int64_t now_ms);
int  ui_ptr_wheel_allow(UiPtr *p, int64_t now_ms);
void ui_ptr_tick(UiPtr *p, int64_t now_ms, int hold_busy);

#endif
