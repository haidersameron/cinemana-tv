#ifndef CINEMANA_TEXT_H
#define CINEMANA_TEXT_H

#include <SDL2/SDL.h>

typedef struct TextEngine TextEngine;

typedef enum {
    TEXT_ALIGN_LEFT = 0,
    TEXT_ALIGN_CENTER = 1,
    TEXT_ALIGN_RIGHT = 2
} TextAlign;

typedef enum {
    TEXT_WEIGHT_REGULAR = 0,
    TEXT_WEIGHT_MEDIUM = 1,
    TEXT_WEIGHT_BOLD = 2
} TextWeight;

TextEngine *text_engine_create(SDL_Renderer *renderer, const char *font_path);
TextEngine *text_engine_create_multi(SDL_Renderer *renderer,
                                     const char *reg_path,
                                     const char *med_path,
                                     const char *bold_path);
void text_engine_destroy(TextEngine *te);
void text_engine_clear_cache(TextEngine *te);
void text_engine_set_scale(TextEngine *te, float scale);

/* Free persistent rasterization scratch buffers (called on background/memory pressure). */
void text_engine_release_scratch(TextEngine *te);

/* Draw a single line of UTF-8 text (auto-shapes Arabic RTL) with explicit weight.
 * If max_width > 0, clips visually to max_width. Returns visual line height in pixels. */
int text_draw_w(TextEngine *te, const char *utf8, int x, int y,
                int px_size, TextWeight weight, SDL_Color color,
                TextAlign align, int max_width, int shadow);

/* Same as text_draw_w, but vertically centers the visual text body on cy. */
int text_draw_mid_w(TextEngine *te, const char *utf8, int x, int cy,
                    int px_size, TextWeight weight, SDL_Color color,
                    TextAlign align, int max_width, int shadow);

int text_draw(TextEngine *te, const char *utf8, int x, int y,
              int px_size, SDL_Color color, TextAlign align, int max_width, int shadow);

#endif
