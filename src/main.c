#include "api.h"
#include "app_state.h"
#include "arabic.h"
#include "catalog.h"
#include "home_ui.h"
#include "http.h"
#include "player_ui.h"
#include "poster_cache.h"
#include "progress.h"
#include "search_fuzzy.h"
#include "settings.h"
#include "subtitles.h"
#include "text.h"
#include "ui_fx.h"
#include "util.h"
#include "video_webos.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.2.0"
#endif

#define APP_ID_STR                 "com.cinemana.c"
#define PUI_OSD_TIMEOUT_MS         4000
#define IDLE_PREFETCH_DELAY_MS     320

/* LG webOS remote scancodes */
#define WEBOS_SCANCODE_BACK        482
#define WEBOS_SCANCODE_CURSOR_SHOW 484
#define WEBOS_SCANCODE_CURSOR_HIDE 485
#define WEBOS_SCANCODE_RED         486
#define WEBOS_SCANCODE_GREEN       487
#define WEBOS_SCANCODE_YELLOW      488
#define WEBOS_SCANCODE_EXIT        505

/* ============================================================================
 * Runtime Metrics & Shared App Data
 * ============================================================================ */
static AppDataState  g_data;
static SubtitleTrack g_subs;

static int64_t g_t0_launch_ms = 0;
static long    g_first_frame_ms = 0;
static int64_t g_play_pressed_ms = 0;
static long    g_stream_api_ms = 0;
static long    g_sub_api_ms = 0;
static long    g_total_ttff_ms = 0;

static int64_t g_last_input_us = 0;
static int     g_input_pending = 0;
static double  g_fps = 0.0;
static double  g_rss_mb = 0.0;
static double  g_peak_mb = 0.0;
static int     g_app_background = 0;
static FILE   *g_bench_log = NULL;

static void bench_log(const char *msg) {
    long long rel = (long long)(util_now_mono_ms() - g_t0_launch_ms);
    fprintf(stderr, "[bench @%lldms] %s\n", rel, msg);
    if (g_bench_log) {
        fprintf(g_bench_log, "[%lldms] %s\n", rel, msg);
        fflush(g_bench_log);
    }
}

/* ============================================================================
 * Small Main-Thread Helpers
 * ============================================================================ */
static void resolve_exe_dir(char *out, size_t cap) {
    ssize_t len = readlink("/proc/self/exe", out, cap - 1);
    if (len <= 0) { snprintf(out, cap, "."); return; }
    out[len] = '\0';
    char *slash = strrchr(out, '/');
    if (slash) *slash = '\0';
}

static void resolve_asset_path(const char *exe_dir, const char *rel, char *out, size_t cap) {
    snprintf(out, cap, "%s/assets/%s", exe_dir, rel);
    if (access(out, R_OK) != 0) snprintf(out, cap, "assets/%s", rel);
}

static void save_active_progress_meta(const char *playing_id, const char *title,
                                      const char *poster_url, const char *year, int kind) {
    if (!playing_id || !playing_id[0]) return;
    VideoStatus vst;
    video_get_status(&vst);
    if (vst.active && vst.duration_sec >= 10.0) {
        progress_save_meta(playing_id, title, poster_url, year, kind,
                           vst.current_sec, vst.duration_sec);
    }
}

static double timeline_sec_for_x(int mx, double duration_sec) {
    SDL_Rect tl = pui_timeline_hit_rect();
    double ratio = (tl.w > 0) ? ((double)(mx - tl.x) / (double)tl.w) : 0.0;
    if (ratio < 0.0) ratio = 0.0;
    if (ratio > 1.0) ratio = 1.0;
    return ratio * duration_sec;
}

static int is_ok_key(int sc, SDL_Keycode kc) {
    return (kc == SDLK_RETURN || kc == SDLK_KP_ENTER || kc == SDLK_SPACE ||
            kc == SDLK_SELECT || kc == SDLK_RETURN2 ||
            sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
            sc == SDL_SCANCODE_SELECT || sc == SDL_SCANCODE_RETURN2 ||
            (int)kc == 13);
}

static const char *sub_size_label_ar(int level) {
    if (level == 0) return "صغير";
    if (level == 2) return "كبير";
    return "متوسط";
}

static double cycle_play_rate(double cur) {
    static const double rates[5] = { 0.75, 1.0, 1.25, 1.5, 2.0 };
    for (int i = 0; i < 5; i++) {
        if (fabs(cur - rates[i]) < 0.05) return rates[(i + 1) % 5];
    }
    return 1.25;
}

static int cycle_seek_step(int cur) {
    if (cur == 10) return 15;
    if (cur == 15) return 30;
    return 10;
}

static int find_active_intro_skip(double cur_sec, double dismissed_end, double *out_end) {
    int found = 0;
    double target_end = 0.0;
    pthread_mutex_lock(&g_data.lock);
    if (g_data.active_has_intro_skipping && g_data.active_intro_skip_count > 0) {
        for (int i = 0; i < g_data.active_intro_skip_count && i < MAX_INTRO_SKIPS; i++) {
            double st = g_data.active_intro_skips[i].start_sec;
            double en = g_data.active_intro_skips[i].end_sec;
            if (cur_sec >= st && cur_sec < en) {
                if (dismissed_end < 0.0 || fabs(en - dismissed_end) > 0.25) {
                    found = 1;
                    target_end = en;
                }
                break;
            }
        }
    }
    pthread_mutex_unlock(&g_data.lock);
    if (found && out_end) *out_end = target_end;
    return found;
}

/* ============================================================================
 * Snapshot & ViewBuf Sync Helpers (Zero Redundant Copies / Zero Lock Contention)
 * ============================================================================ */
typedef struct {
    ViewBuf vb;
    uint32_t data_ver;
    uint32_t prog_gen;
    int valid;
} CachedView;

static void cached_view_free(CachedView *cv) {
    viewbuf_free(&cv->vb);
    cv->data_ver = 0;
    cv->prog_gen = 0;
    cv->valid = 0;
}

static int sync_cached_view_locked(CachedView *cv, const CatalogList *src,
                                   uint32_t cur_ver, uint32_t cur_pgen, int is_cw) {
    int n = src->count;
    if (n <= 0) {
        cv->vb.count = 0;
        cv->data_ver = cur_ver;
        cv->prog_gen = cur_pgen;
        cv->valid = 1;
        return 0;
    }
    int need_items = (!cv->valid || cv->data_ver != cur_ver || cv->vb.count != n);
    int need_prog  = (need_items || cv->prog_gen != cur_pgen);
    if (!viewbuf_ensure(&cv->vb, n)) return 0;

    if (need_items) {
        memcpy(cv->vb.items, src->items, (size_t)n * sizeof(CatalogItem));
        for (int i = 0; i < n; i++) {
            const CatalogItem *it = &cv->vb.items[i];
            int dur_min = 0;
            api_summary_lookup_locked(&g_data, it->id, NULL, &dur_min);
            cv->vb.views[i] = (HuiCardView){
                .id = it->id,
                .title = it->title,
                .year = it->year,
                .stars = it->stars,
                .kind = it->kind,
                .season_num = it->season_num,
                .episode_num = it->episode_num,
                .progress_percent = is_cw ? it->progress_percent : 0,
                .tex = NULL,
                .frost_tex = NULL,
                .accent_rgb = 0,
                .tex_alpha = 255,
                .story = NULL,
                .duration_min = dur_min
            };
        }
        cv->vb.count = n;
        cv->data_ver = cur_ver;
    }
    if (need_prog && !is_cw) {
        for (int i = 0; i < n; i++) {
            ProgressEntry pe;
            cv->vb.views[i].progress_percent = progress_get(cv->vb.items[i].id, &pe) ? pe.percent : 0;
        }
    }
    cv->prog_gen = cur_pgen;
    cv->valid = 1;
    return n;
}

static void bind_viewbuf_posters(ViewBuf *vb, int vis_lo, int vis_hi,
                                 int focus_idx, int row_prio, int64_t now_ms) {
    if (!vb || vb->count <= 0) return;
    int lo = vis_lo < 0 ? 0 : vis_lo;
    int hi = vis_hi >= vb->count ? (vb->count - 1) : vis_hi;
    /* Clear stale texture pointers outside the visible window (may have been evicted/destroyed). */
    for (int i = 0; i < vb->count; i++) {
        if (i >= lo && i <= hi) continue;
        vb->views[i].tex = NULL;
        vb->views[i].frost_tex = NULL;
    }
    for (int i = lo; i <= hi; i++) {
        int prio = (i == focus_idx) ? 3 : row_prio;
        poster_cache_get_or_queue(vb->items[i].poster_url, prio, now_ms,
                                  &vb->views[i].tex, &vb->views[i].frost_tex,
                                  &vb->views[i].accent_rgb, &vb->views[i].tex_alpha);
    }
}

static void calc_home_row_vis_range(int vis_row, int is_stage, float scroll_x,
                                    int col, int count, int *out_vlo, int *out_vhi) {
    if (!vis_row || count <= 0) {
        *out_vlo = 999999;
        *out_vhi = -1;
        return;
    }
    if (scroll_x < 0.0f) scroll_x = 0.0f;
    int pitch = is_stage ? (UF_SW + UF_SGAP) : (UF_CW + UF_CGAP);
    int vlo = (int)floorf(scroll_x / (float)pitch) - 1;
    int vhi = (int)ceilf((scroll_x + 1824.0f) / (float)pitch) + 1;
    if (col >= 0 && col < count) {
        if (col - 1 < vlo) vlo = col - 1;
        if (col + (is_stage ? 3 : 2) > vhi) vhi = col + (is_stage ? 3 : 2);
    }
    if (vlo < 0) vlo = 0;
    if (vhi >= count) vhi = count - 1;
    if (vlo > vhi) { vlo = 0; vhi = count - 1; }
    *out_vlo = vlo;
    *out_vhi = vhi;
}

static void pick_detail_play_target_locked(CatalogItem *out_target,
                                           char *label_out, size_t label_cap,
                                           int *out_resume_pct) {
    if (out_resume_pct) *out_resume_pct = 0;
    if (label_out && label_cap > 0) label_out[0] = '\0';
    SeriesDetailState *sd = &g_data.series_detail;
    CatalogItem target = sd->series;

    if (sd->series.kind == 2) {
        int best_idx = -1, best_pct = 0;
        long long best_ts = -1;
        for (int i = 0; i < sd->episodes.count; i++) {
            ProgressEntry pe;
            if (progress_get(sd->episodes.items[i].id, &pe) && pe.updated_at > best_ts) {
                best_ts = pe.updated_at;
                best_idx = i;
                best_pct = pe.percent;
            }
        }
        if (best_idx >= 0) {
            target = sd->episodes.items[best_idx];
            if (target.episode_num <= 0) target.episode_num = best_idx + 1;
            if (out_resume_pct) *out_resume_pct = best_pct;
            if (label_out && label_cap > 0) snprintf(label_out, label_cap, "متابعة الحلقة %d", target.episode_num);
        } else {
            const int *idx_ptr = NULL;
            int n = series_detail_get_cached_episodes(sd, &idx_ptr);
            if (n > 0 && idx_ptr) {
                target = sd->episodes.items[idx_ptr[0]];
                if (target.episode_num <= 0) target.episode_num = 1;
                if (label_out && label_cap > 0) snprintf(label_out, label_cap, "تشغيل الحلقة %d", target.episode_num);
            } else if (label_out && label_cap > 0) {
                snprintf(label_out, label_cap, "تشغيل الحلقة 1");
            }
        }
    } else {
        ProgressEntry pe;
        if (progress_get(target.id, &pe)) {
            if (out_resume_pct) *out_resume_pct = pe.percent;
            if (label_out && label_cap > 0) snprintf(label_out, label_cap, "متابعة (%d%%)", pe.percent);
        } else if (label_out && label_cap > 0) {
            snprintf(label_out, label_cap, "تشغيل الفيلم");
        }
    }
    if (out_target) *out_target = target;
}

typedef struct {
    int stage_row;
    int ptr_hold;
    int ptr_row;
    int ptr_col;
    int action_sub; /* merged category tile sub-focus: 0=View All, 1=Sort */
    int col[MAX_BROWSE_CATS];
    UiTween uk[MAX_BROWSE_CATS];
    UiTween fc[MAX_BROWSE_CATS];
    UiTween sx[MAX_BROWSE_CATS];
    UiTween sy;
    UiNudge nudge;
    CachedView cv_rows[MAX_BROWSE_CATS];
} BrowseTabUi;

static void browse_tab_ui_init(BrowseTabUi *ui) {
    memset(ui, 0, sizeof(*ui));
    ui->ptr_row = -1;
    ui->ptr_col = -1;
    for (int i = 0; i < MAX_BROWSE_CATS; i++) {
        ui_tween_set(&ui->uk[i], (i == 0) ? 1.0f : 0.0f);
        ui_tween_set(&ui->fc[i], 0.0f);
        ui_tween_set(&ui->sx[i], 0.0f);
    }
    ui_tween_set(&ui->sy, 0.0f);
}

static void browse_tab_ui_free(BrowseTabUi *ui) {
    for (int i = 0; i < MAX_BROWSE_CATS; i++) {
        cached_view_free(&ui->cv_rows[i]);
    }
}

static void ensure_browse_tab_loaded(HuiScreen screen, int stage_row) {
    if (screen != HUI_SCREEN_MOVIES && screen != HUI_SCREEN_SERIES) return;
    int vk = (screen == HUI_SCREEN_SERIES) ? 2 : 1;
    int want_cats = 0;
    struct { int idx; CatalogSortMode sort; } to_load[8];
    int to_load_n = 0;

    pthread_mutex_lock(&g_data.lock);
    if (g_data.cats_state == 0 && !g_data.cats_loading) {
        want_cats = 1;
    } else if (g_data.cats_state == 1) {
        BrowseTabData *tab = (vk == 2) ? &g_data.series_tab : &g_data.movies_tab;
        /* Map visual stage_row -> underlying tab row index (accounting for any hidden empty rows) */
        int vis_idx = 0;
        int target_cat_row = 0;
        for (int i = 0; i < tab->row_count; i++) {
            const CategoryRowData *cr = &tab->rows[i];
            if (cr->loaded && !cr->loading && cr->list.count == 0) continue;
            if (vis_idx == stage_row) { target_cat_row = i; break; }
            target_cat_row = i;
            vis_idx++;
        }
        int lo = target_cat_row - 2;
        int hi = target_cat_row + 2;
        if (lo < 0) lo = 0;
        if (hi >= tab->row_count) hi = tab->row_count - 1;
        for (int r = lo; r <= hi && to_load_n < 8; r++) {
            if (!tab->rows[r].loaded && !tab->rows[r].loading) {
                to_load[to_load_n].idx = r;
                to_load[to_load_n].sort = tab->rows[r].sort;
                to_load_n++;
            }
        }
    }
    pthread_mutex_unlock(&g_data.lock);

    if (want_cats) api_trigger_categories_load();
    for (int i = 0; i < to_load_n; i++) {
        api_trigger_category_row_load(vk, to_load[i].idx, to_load[i].sort);
    }
}

static void activate_home_row_card_locked(const HomeRowMeta *rm, int col,
                                          CatalogItem *act_target, int *want_activate,
                                          int *want_open_col, CollectionMode *req_col_mode,
                                          int *req_franchise_idx,
                                          char *req_col_id, size_t id_cap,
                                          char *req_col_title, size_t title_cap) {
    if (!rm || col < 0) return;
    if (rm->kind == 0 && col < g_data.cw.count) {
        *act_target = g_data.cw.items[col];
        *want_activate = 1;
    } else if (rm->kind == 3 && col < g_data.hero.count) {
        *act_target = g_data.hero.items[col];
        *want_activate = 1;
    } else if (rm->kind == 4 && col < g_data.newly_added.count) {
        *act_target = g_data.newly_added.items[col];
        *want_activate = 1;
    } else if (rm->kind == 1 && rm->group_idx >= 0 && rm->group_idx < g_data.home_group_count) {
        const CatalogGroup *grp = &g_data.home_groups[rm->group_idx];
        if (rm->has_more && col == rm->count && grp->id[0]) {
            *want_open_col = 1;
            *req_col_mode = COLLECTION_MODE_GROUP;
            snprintf(req_col_id, id_cap, "%s", grp->id);
            snprintf(req_col_title, title_cap, "%s", grp->title);
        } else if (col < grp->list.count) {
            *act_target = grp->list.items[col];
            *want_activate = 1;
        }
    } else if (rm->kind == 2 && col < g_data.collection_count) {
        *want_open_col = 1;
        *req_col_mode = COLLECTION_MODE_FRANCHISE;
        *req_franchise_idx = col;
        snprintf(req_col_id, id_cap, "%s", g_data.collections[col].id);
        snprintf(req_col_title, title_cap, "%s", g_data.collections[col].title);
    }
}

/* Lightweight Navigation Snapshot taken ONCE before SDL_PollEvent loop (avoids per-motion lock) */
typedef struct {
    int cw_count;
    int home_rows;
    HomeRowMeta home_rmeta[HUI_MAX_HOME_ROWS];
    int browse_rows;
    HomeRowMeta browse_rmeta[MAX_BROWSE_CATS];
    int browse_has_sort[MAX_BROWSE_CATS];
    CatalogSortMode browse_sort[MAX_BROWSE_CATS];
    int col_count;
    int srch_count;
    int sd_kind;
    int sd_season_cnt;
    int sd_ep_cnt;
    int sd_ep_indices[512];
    int sd_staff_cnt;
    int sd_rec_cnt;
    int screen_failed;
    int stream_fetching;
    int stream_failed;
    int has_prev_ep;
    int has_next_ep;
    CatalogItem prev_ep;
    CatalogItem next_ep;
} NavSnap;

static void take_nav_snap(NavSnap *sn, HuiScreen active_screen, int mode_player,
                          int playing_is_series_ep, const char *playing_series_id,
                          int playing_season_num, int playing_episode_num) {
    memset(sn, 0, sizeof(*sn));
    pthread_mutex_lock(&g_data.lock);
    sn->cw_count = g_data.cw.count;
    if (sn->cw_count > 0 && sn->home_rows < HUI_MAX_HOME_ROWS)
        sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 0, -1, sn->cw_count, 0 };
    if (g_data.hero.count > 0 && sn->home_rows < HUI_MAX_HOME_ROWS)
        sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 3, -1, g_data.hero.count, 0 };
    if (g_data.newly_added.count > 0 && sn->home_rows < HUI_MAX_HOME_ROWS)
        sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 4, -1, g_data.newly_added.count, 0 };
    for (int gi = 0; gi < g_data.home_group_count && sn->home_rows < HUI_MAX_HOME_ROWS; gi++) {
        if (g_data.home_groups[gi].list.count > 0) {
            int hm_flag = (g_data.home_groups[gi].has_pagination && g_data.home_groups[gi].id[0]) ? 1 : 0;
            sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 1, gi, g_data.home_groups[gi].list.count, hm_flag };
        }
    }
    if (g_data.collection_count > 0 && sn->home_rows < HUI_MAX_HOME_ROWS)
        sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 2, -1, g_data.collection_count, 0 };

    if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
        const BrowseTabData *tab = (active_screen == HUI_SCREEN_SERIES) ? &g_data.series_tab : &g_data.movies_tab;
        for (int ci = 0; ci < tab->row_count && sn->browse_rows < MAX_BROWSE_CATS; ci++) {
            const CategoryRowData *cr = &tab->rows[ci];
            if (cr->loaded && !cr->loading && cr->list.count == 0) continue;
            int cnt = cr->list.count;
            int has_actions = (cnt > 0) ? 1 : 0;
            int idx = sn->browse_rows++;
            sn->browse_rmeta[idx] = (HomeRowMeta){ 5, ci, cnt, has_actions };
            sn->browse_has_sort[idx] = has_actions;
            sn->browse_sort[idx] = cr->sort;
        }
    }

    sn->col_count = g_data.col_videos.count;
    sn->srch_count = g_data.search_list.count;
    sn->sd_kind = g_data.series_detail.series.kind;
    sn->sd_season_cnt = g_data.series_detail.season_count;
    const int *cached_eps = NULL;
    sn->sd_ep_cnt = series_detail_get_cached_episodes(&g_data.series_detail, &cached_eps);
    if (sn->sd_ep_cnt > 512) sn->sd_ep_cnt = 512;
    if (sn->sd_ep_cnt > 0 && cached_eps) {
        memcpy(sn->sd_ep_indices, cached_eps, (size_t)sn->sd_ep_cnt * sizeof(int));
    }
    sn->sd_staff_cnt = g_data.series_detail.staff_count;
    sn->sd_rec_cnt = g_data.series_detail.recommendations.count;

    if (active_screen == HUI_SCREEN_HOME) sn->screen_failed = (g_data.home_state < 0);
    else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES)
        sn->screen_failed = (g_data.cats_state < 0);
    else if (active_screen == HUI_SCREEN_COLLECTION_GRID) sn->screen_failed = (g_data.col_videos.failed && sn->col_count == 0);
    else if (active_screen == HUI_SCREEN_SEARCH) sn->screen_failed = (g_data.search_list.failed && sn->srch_count == 0);
    else if (active_screen == HUI_SCREEN_SERIES_DETAIL) sn->screen_failed = (g_data.series_detail.episodes.failed && sn->sd_ep_cnt == 0);

    sn->stream_fetching = g_data.stream_fetching;
    sn->stream_failed = g_data.stream_res.failed;
    if (mode_player && playing_is_series_ep && playing_series_id[0] &&
        strcmp(g_data.series_detail.series.id, playing_series_id) == 0) {
        sn->has_prev_ep = series_detail_find_adjacent_episode(
            &g_data.series_detail, playing_season_num, playing_episode_num, -1, &sn->prev_ep);
        sn->has_next_ep = series_detail_find_adjacent_episode(
            &g_data.series_detail, playing_season_num, playing_episode_num, +1, &sn->next_ep);
    }
    pthread_mutex_unlock(&g_data.lock);
}

/* Console Mode: Aggressive Idle Prefetching after >320ms user stillness */
static void run_idle_prefetch(HuiScreen active_screen, int home_stage_row,
                              const int home_col[HUI_MAX_HOME_ROWS],
                              const BrowseTabUi *movies_ui, const BrowseTabUi *series_ui,
                              const NavSnap *sn, float col_scroll_y, float search_scroll_y,
                              int64_t now_ms) {
    char sum_ids[4][32];
    int sum_cnt = 0;

    if (active_screen == HUI_SCREEN_HOME && sn->home_rows > 0) {
        char urls[64][512];
        int ucnt = 0;
        pthread_mutex_lock(&g_data.lock);
        /* 1. Prefetch posters for 2 rows above & 3 rows below active stage row (priority 1) */
        int r_lo = home_stage_row - 2;
        int r_hi = home_stage_row + 3;
        if (r_lo < 0) r_lo = 0;
        if (r_hi >= sn->home_rows) r_hi = sn->home_rows - 1;
        for (int r = r_lo; r <= r_hi && ucnt < 64; r++) {
            const HomeRowMeta *rm = &sn->home_rmeta[r];
            const CatalogList *src = NULL;
            if (rm->kind == 0) src = &g_data.cw;
            else if (rm->kind == 3) src = &g_data.hero;
            else if (rm->kind == 4) src = &g_data.newly_added;
            else if (rm->kind == 1 && rm->group_idx >= 0 && rm->group_idx < g_data.home_group_count)
                src = &g_data.home_groups[rm->group_idx].list;

            if (src) {
                int lim = src->count < 10 ? src->count : 10;
                for (int c = 0; c < lim && ucnt < 64; c++) {
                    if (src->items[c].poster_url[0]) {
                        snprintf(urls[ucnt++], sizeof(urls[0]), "%s", src->items[c].poster_url);
                    }
                }
            } else if (rm->kind == 2) {
                int lim = g_data.collection_count < 10 ? g_data.collection_count : 10;
                for (int c = 0; c < lim && ucnt < 64; c++) {
                    if (g_data.collections[c].poster_url[0]) {
                        snprintf(urls[ucnt++], sizeof(urls[0]), "%s", g_data.collections[c].poster_url);
                    }
                }
            }
        }

        /* 2. Prefetch allVideoInfo summaries for +-2 neighbor cards on active stage row */
        if (home_stage_row >= 0 && home_stage_row < sn->home_rows) {
            const HomeRowMeta *rm = &sn->home_rmeta[home_stage_row];
            const CatalogList *src = NULL;
            if (rm->kind == 0) src = &g_data.cw;
            else if (rm->kind == 3) src = &g_data.hero;
            else if (rm->kind == 4) src = &g_data.newly_added;
            else if (rm->kind == 1 && rm->group_idx >= 0 && rm->group_idx < g_data.home_group_count)
                src = &g_data.home_groups[rm->group_idx].list;
            if (src && src->count > 0) {
                int cur_c = home_col[home_stage_row];
                static const int offsets[4] = { 1, -1, 2, -2 };
                for (int oi = 0; oi < 4; oi++) {
                    int nc = cur_c + offsets[oi];
                    if (nc >= 0 && nc < src->count && src->items[nc].kind != 3 && src->items[nc].id[0]) {
                        if (!api_summary_lookup_locked(&g_data, src->items[nc].id, NULL, NULL)) {
                            snprintf(sum_ids[sum_cnt++], sizeof(sum_ids[0]), "%s", src->items[nc].id);
                        }
                    }
                }
            }
        }
        pthread_mutex_unlock(&g_data.lock);

        for (int i = 0; i < ucnt; i++) {
            poster_cache_get_or_queue(urls[i], 1, now_ms, NULL, NULL, NULL, NULL);
        }
        for (int i = 0; i < sum_cnt; i++) {
            api_trigger_summary_fetch(sum_ids[i]);
        }
    } else if ((active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) &&
               sn->browse_rows > 0) {
        const BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? series_ui : movies_ui;
        char urls[64][512];
        int ucnt = 0;
        pthread_mutex_lock(&g_data.lock);
        const BrowseTabData *tab = (active_screen == HUI_SCREEN_SERIES) ? &g_data.series_tab : &g_data.movies_tab;
        int r_lo = bui->stage_row - 2;
        int r_hi = bui->stage_row + 2;
        if (r_lo < 0) r_lo = 0;
        if (r_hi >= sn->browse_rows) r_hi = sn->browse_rows - 1;
        for (int r = r_lo; r <= r_hi && ucnt < 64; r++) {
            int ci = sn->browse_rmeta[r].group_idx;
            if (ci < 0 || ci >= tab->row_count) continue;
            const CatalogList *src = &tab->rows[ci].list;
            int lim = src->count < 10 ? src->count : 10;
            for (int c = 0; c < lim && ucnt < 64; c++) {
                if (src->items[c].poster_url[0]) {
                    snprintf(urls[ucnt++], sizeof(urls[0]), "%s", src->items[c].poster_url);
                }
            }
        }
        if (bui->stage_row >= 0 && bui->stage_row < sn->browse_rows) {
            int ci = sn->browse_rmeta[bui->stage_row].group_idx;
            if (ci >= 0 && ci < tab->row_count) {
                const CatalogList *src = &tab->rows[ci].list;
                int cur_c = bui->col[bui->stage_row];
                static const int offsets[4] = { 1, -1, 2, -2 };
                for (int oi = 0; oi < 4; oi++) {
                    int nc = cur_c + offsets[oi];
                    if (nc >= 0 && nc < src->count && src->items[nc].id[0]) {
                        if (!api_summary_lookup_locked(&g_data, src->items[nc].id, NULL, NULL)) {
                            snprintf(sum_ids[sum_cnt++], sizeof(sum_ids[0]), "%s", src->items[nc].id);
                        }
                    }
                }
            }
        }
        pthread_mutex_unlock(&g_data.lock);
        for (int i = 0; i < ucnt; i++) {
            poster_cache_get_or_queue(urls[i], 1, now_ms, NULL, NULL, NULL, NULL);
        }
        for (int i = 0; i < sum_cnt; i++) {
            api_trigger_summary_fetch(sum_ids[i]);
        }
    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID || active_screen == HUI_SCREEN_SEARCH) {
        char urls[20][512];
        int ucnt = 0;
        float sy = (active_screen == HUI_SCREEN_SEARCH) ? search_scroll_y : col_scroll_y;
        int vis_row = (int)(sy / 482.0f);
        if (vis_row < 0) vis_row = 0;
        int plo = (vis_row + 4) * 5;
        int phi = (vis_row + 7) * 5 - 1;
        pthread_mutex_lock(&g_data.lock);
        const CatalogList *src = (active_screen == HUI_SCREEN_SEARCH) ? &g_data.search_list : &g_data.col_videos;
        for (int i = plo; i <= phi && i < src->count && ucnt < 20; i++) {
            if (src->items[i].poster_url[0]) {
                snprintf(urls[ucnt++], sizeof(urls[0]), "%s", src->items[i].poster_url);
            }
        }
        pthread_mutex_unlock(&g_data.lock);
        for (int i = 0; i < ucnt; i++) {
            poster_cache_get_or_queue(urls[i], 1, now_ms, NULL, NULL, NULL, NULL);
        }
    }
}

/* ============================================================================
 * Main Entry Point
 * ============================================================================ */
int main(int argc, char *argv[]) {
    g_t0_launch_ms = util_now_mono_ms();
    int smoke_frames = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '{') continue;
        if (strcmp(argv[i], "--smoke-frames") == 0 && i + 1 < argc) {
            smoke_frames = atoi(argv[++i]);
        }
    }

    g_bench_log = fopen("/tmp/cinemana-native-bench.log", "w");
    bench_log("Process started (Cinemana C v" CINEMANA_VERSION " Console Mode)");

    setenv("EGL_PLATFORM", "wayland", 0);
    setenv("XDG_RUNTIME_DIR", "/tmp/xdg", 0);

    if (SDL_Init(0) != 0) {
        fprintf(stderr, "SDL_Init(0) failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true");
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_EXIT", "true");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_INIT_VIDEO failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

    int disp_w = 1920, disp_h = 1080;
    SDL_DisplayMode mode;
    if (SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.w > 0 && mode.h > 0) {
        disp_w = mode.w;
        disp_h = mode.h;
    }

    Uint32 win_flags = smoke_frames > 0 ? SDL_WINDOW_HIDDEN : (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_ALLOW_HIGHDPI);
#ifndef CINEMANA_WEBOS
    if (smoke_frames == 0) {
        win_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
        disp_w = 1280;
        disp_h = 720;
    }
#endif

    SDL_Window *win = SDL_CreateWindow("Cinemana C v" CINEMANA_VERSION,
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       disp_w, disp_h, win_flags);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    Uint32 ren_flags = SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC;
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, ren_flags);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    SDL_RenderSetLogicalSize(ren, 1920, 1080);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    int win_w = 0, win_h = 0, out_w = 0, out_h = 0;
    SDL_GetWindowSize(win, &win_w, &win_h);
    SDL_GetRendererOutputSize(ren, &out_w, &out_h);
    float dpi = (out_w > 1920) ? ((float)out_w / 1920.0f) : 1.0f;
    if (dpi > 2.0f) dpi = 2.0f;
    {
        char dmsg[160];
        snprintf(dmsg, sizeof(dmsg),
                 "Display: window=%dx%d renderer_output=%dx%d logical=1920x1080 dpi=%.2f",
                 win_w, win_h, out_w, out_h, dpi);
        fprintf(stderr, "[display] %s\n", dmsg);
        bench_log(dmsg);
    }

    char exe_dir[512];
    resolve_exe_dir(exe_dir, sizeof(exe_dir));

    char font_reg[640], font_med[640], font_bold[640], ca_path[640];
    resolve_asset_path(exe_dir, "NotoSansArabic-Regular.ttf", font_reg, sizeof(font_reg));
    resolve_asset_path(exe_dir, "NotoSansArabic-Medium.ttf", font_med, sizeof(font_med));
    resolve_asset_path(exe_dir, "NotoSansArabic-Bold.ttf", font_bold, sizeof(font_bold));
    resolve_asset_path(exe_dir, "cacert.pem", ca_path, sizeof(ca_path));

    TextEngine *te = text_engine_create_multi(ren, font_reg, font_med, font_bold);
    text_engine_set_scale(te, dpi);
    pui_gfx_set_scale(dpi);
    http_global_init(ca_path);
    progress_init(NULL);
    settings_init(NULL);
    subs_init(&g_subs);
    {
        AppSettings boot_cfg;
        settings_get(&boot_cfg);
        g_subs.enabled = boot_cfg.sub_enabled;
        g_subs.font_size_level = boot_cfg.sub_size_level;
    }

    api_data_init(&g_data);
    pthread_mutex_lock(&g_data.lock);
    api_refresh_continue_watching_locked(&g_data);
    pthread_mutex_unlock(&g_data.lock);

    const char *env_appid = getenv("APPID");
    video_init(disp_w, disp_h, (env_appid && *env_appid) ? env_appid : APP_ID_STR);
    {
        AppSettings boot_vid_cfg;
        settings_get(&boot_vid_cfg);
        video_set_scale_mode(boot_vid_cfg.video_scale_mode);
    }

    poster_cache_init(g_t0_launch_ms);
    api_pool_init(&g_data, bench_log);
    api_trigger_home_load();

    /* UI & Navigation State */
    int running = 1;
    int mode_player = 0;
    int cursor_visible = 0;
    int player_timeline_dragging = 0;
    double player_scrub_sec = 0.0;

    HuiScreen active_screen = HUI_SCREEN_HOME;
    NavStack nav_stack;
    nav_stack_init(&nav_stack);
    int sidebar_focused = 0, sidebar_sel = 0;
    int tb_pending_screen = -1;
    int64_t tb_switch_at_ms = 0;
    int64_t exit_prompt_until_ms = 0;

    UiTween tb_pill_x, tb_set_k;
    UiNudge tb_nudge = {0}, home_nudge = {0};
    ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(1, 0.0f).x);
    ui_tween_set(&tb_set_k, 0.0f);

    UiAmbient ui_ambient = {0};
    ui_ambient_set_target(&ui_ambient, UI_ACCENT_FALLBACK_RGB);

    UiPtr ptr_ctrl;
    ui_ptr_init(&ptr_ctrl);

    int home_stage_row = 0, home_ptr_hold = 0, home_ptr_row = -1, home_ptr_col = -1;
    int home_col[HUI_MAX_HOME_ROWS];
    UiTween home_uk[HUI_MAX_HOME_ROWS], home_fc[HUI_MAX_HOME_ROWS], home_sx[HUI_MAX_HOME_ROWS];
    UiTween home_sy;
    memset(home_col, 0, sizeof(home_col));
    for (int ri = 0; ri < HUI_MAX_HOME_ROWS; ri++) {
        ui_tween_set(&home_uk[ri], (ri == 0) ? 1.0f : 0.0f);
        ui_tween_set(&home_fc[ri], 0.0f);
        ui_tween_set(&home_sx[ri], 0.0f);
    }
    ui_tween_set(&home_sy, 0.0f);

    BrowseTabUi movies_ui, series_ui;
    browse_tab_ui_init(&movies_ui);
    browse_tab_ui_init(&series_ui);

    char pending_summary_id[32] = "";
    int64_t pending_summary_at_ms = 0;

    char search_query[192] = "", search_editing[64] = "";
    int search_ime_active = 0;
    HuiSearchFilter search_filter = HUI_SEARCH_ALL;
    int search_zone = 0, search_sub_col = 0, search_sel_idx = 0;
    float search_scroll_y = 0.0f;
    int64_t search_debounce_ms = 0;

    int sd_zone = 1, sd_ep_sel = 0, sd_staff_sel = 0, sd_rec_sel = 0;
    float sd_season_scroll_x = 0.0f, sd_staff_scroll_x = 0.0f, sd_rec_scroll_x = 0.0f, sd_scroll_y = 0.0f;
    CollectionMode col_mode = COLLECTION_MODE_NONE;
    char col_id[32] = "", col_title[128] = "";
    int col_video_kind = 1;
    CatalogSortMode col_sort_mode = SORT_ADDED_DESC;
    int col_sel = 0;
    float col_scroll_y = 0.0f;
    int grid_zone = 0;    /* 0=grid cards, 1=header bar */
    int grid_hdr_col = 0; /* 0=Back (right), 1=Sort (left) */
    int settings_sel = 0;

    /* Shared Glass Sort Dropdown State */
    int sort_dd_open = 0;
    int sort_dd_sel = 0;
    int sort_dd_context = 0; /* 0=View All Grid, 1=Movies/Series Row */
    int sort_dd_row_idx = -1;
    int sort_dd_video_kind = 1;
    CatalogSortMode sort_dd_active = SORT_ADDED_DESC;
    SDL_Rect sort_dd_anchor = { 48, 118, 300, 68 };

    /* Cached ViewBufs (only re-copy items when data_version changes) */
    CachedView cv_hero = {0}, cv_cw = {0}, cv_newly = {0}, cv_grid = {0}, cv_search = {0}, cv_sd_recs = {0};
    CachedView cv_groups[MAX_HOME_GROUPS];
    memset(cv_groups, 0, sizeof(cv_groups));
    ViewBuf vb_franchises = {0}, vb_sd_eps = {0};

    /* Active Playback State */
    char playing_id[32] = "", playing_title[192] = "", playing_poster[512] = "";
    uint32_t playing_accent_rgb = 0;
    char playing_year[16] = "", playing_series_id[32] = "", playing_ep_subtitle[96] = "";
    char playing_quality[32] = "", playing_sub_lbl[64] = "";
    int playing_kind = 1, playing_is_series_ep = 0, playing_season_num = 0, playing_episode_num = 0;
    double pending_resume_sec = 0.0;
    int64_t osd_until_ms = 0, last_prog_save_ms = 0;

    double intro_dismissed_end = -1.0, cur_play_rate = 1.0, switch_resume_sec = 0.0;
    int next_ep_cancelled = 0, next_ep_auto_fired = 0, seek_accum_sec = 0;
    int64_t seek_accum_until_ms = 0, stable_playing_since_ms = 0;
    unsigned last_play_rate_err_seq = 0;
    int auto_recover_attempts = 0, pending_stream_recovering = 0;

    int drawer_season_idx = 0, drawer_season_num = 1, drawer_season_count = 0;
    int drawer_ep_count = 0, drawer_cur_ep_idx = -1;
    static CatalogItem drawer_ep_items[PUI_MAX_DRAWER_EPISODES];
    const char *drawer_ep_labels[PUI_MAX_DRAWER_EPISODES];
    int drawer_ep_nums[PUI_MAX_DRAWER_EPISODES];
    int drawer_ep_progress[PUI_MAX_DRAWER_EPISODES];
    memset(drawer_ep_items, 0, sizeof(drawer_ep_items));

    StreamQuality active_qualities[MAX_QUALITIES];
    int quality_count = 0, cur_quality_idx = 0, prev_quality_idx = -1;
    SubTrackOption active_sub_tracks[MAX_SUB_TRACKS];
    int sub_track_count = 0, cur_sub_track_idx = -1;

    PlayerUiZone pui_zone = PUI_ZONE_CENTER;
    int pui_col = 1;
    PlayerUiPopup pui_popup = PUI_POPUP_NONE;
    int pui_popup_sel = 0, pui_popup_scroll_y = 0;

    char toast_msg[160] = "";
    int64_t toast_until_ms = 0;

    int pending_start_play = 0;
    CatalogItem pending_play_item;
    memset(&pending_play_item, 0, sizeof(pending_play_item));

    /* Demand Rendering & Console Mode Scheduling State */
    int needs_redraw = 1;
    int has_active_anim = 0;
    uint32_t last_data_ver = app_data_get_version(&g_data);
    uint32_t last_prog_gen = progress_generation();
    int64_t last_input_ms = util_now_mono_ms();
    int64_t last_idle_prefetch_ms = 0;
    int64_t mem_t0 = 0;
    int64_t fps_t0 = last_input_ms, last_frame_ms = last_input_ms;
    int fps_frames = 0, total_frames = 0;
    int last_ime_blink = -1;

    /* Player Demand-Rendering delta trackers */
    uint64_t last_sub_hash = UINT64_MAX;
    int last_p_show_osd = -1, last_p_skip = -1, last_p_next = -1, last_p_state = -1;
    int last_p_toast = 0, last_p_seek_acc = 0, last_p_sec = -1;

    while (running) {
        int64_t now_ms = util_now_mono_ms();
        float dt = (float)(now_ms - last_frame_ms) * 0.001f;
        last_frame_ms = now_ms;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.05f) dt = 0.05f;

        /* Detect background API / progress updates */
        uint32_t cur_data_ver = app_data_get_version(&g_data);
        if (cur_data_ver != last_data_ver) {
            last_data_ver = cur_data_ver;
            needs_redraw = 1;
        }
        uint32_t cur_prog_gen = progress_generation();
        if (cur_prog_gen != last_prog_gen) {
            last_prog_gen = cur_prog_gen;
            needs_redraw = 1;
        }

        /* Auto-hide TV pointer after 5s stillness */
        int btn_held = (player_timeline_dragging || search_ime_active || ((SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0));
        int prev_ptr_act = ptr_ctrl.active;
        ui_ptr_tick(&ptr_ctrl, now_ms, btn_held);
        cursor_visible = ptr_ctrl.active;
        if (cursor_visible != prev_ptr_act) needs_redraw = 1;

        /* Fire debounced timers */
        if (!mode_player && tb_pending_screen >= 0 && now_ms >= tb_switch_at_ms) {
            HuiScreen next_scr = (HuiScreen)tb_pending_screen;
            tb_pending_screen = -1;
            if (active_screen != next_scr) {
                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                sort_dd_open = 0;
                nav_stack_clear(&nav_stack);
                active_screen = next_scr;
                needs_redraw = 1;
            }
        }
        if (!mode_player &&
            (active_screen == HUI_SCREEN_HOME || active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) &&
            pending_summary_at_ms > 0 && now_ms >= pending_summary_at_ms) {
            pending_summary_at_ms = 0;
            if (pending_summary_id[0]) api_trigger_summary_fetch(pending_summary_id);
        }
        if (search_debounce_ms > 0 && now_ms >= search_debounce_ms) {
            search_debounce_ms = 0;
            api_trigger_search_page(search_query, search_filter, 1);
            needs_redraw = 1;
        }
        if (toast_until_ms > 0 && now_ms >= toast_until_ms) {
            toast_until_ms = 0;
            toast_msg[0] = '\0';
            needs_redraw = 1;
        }
        if (seek_accum_until_ms > 0 && now_ms >= seek_accum_until_ms) {
            seek_accum_until_ms = 0;
            seek_accum_sec = 0;
            needs_redraw = 1;
        }
        if (!mode_player && active_screen == HUI_SCREEN_SEARCH && search_ime_active) {
            int blink = (int)((now_ms / 500) % 2);
            if (blink != last_ime_blink) {
                last_ime_blink = blink;
                needs_redraw = 1;
            }
        }

        /* Lazy-load Categories & +-2 visible category rows for Movies/Series tabs */
        if (!mode_player && (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES)) {
            int cur_sr = (active_screen == HUI_SCREEN_SERIES) ? series_ui.stage_row : movies_ui.stage_row;
            ensure_browse_tab_loaded(active_screen, cur_sr);
        }

        /* Auto-load next infinite-scroll page when within 3 rows of end (Console Mode prefetch) */
        if (!mode_player) {
            int need_srch = 0, need_col = 0;
            pthread_mutex_lock(&g_data.lock);
            if (active_screen == HUI_SCREEN_COLLECTION_GRID &&
                (col_mode == COLLECTION_MODE_GROUP || col_mode == COLLECTION_MODE_CATEGORY)) {
                if (g_data.col_videos.count > 0 && !g_data.col_videos.loading &&
                    !g_data.col_videos.failed && g_data.col_videos.has_more) {
                    int total_rows = (g_data.col_videos.count + 4) / 5;
                    if (col_sel / 5 >= total_rows - 3) need_col = 1;
                }
            } else if (active_screen == HUI_SCREEN_SEARCH && search_query[0]) {
                if (g_data.search_list.count > 0 && !g_data.search_list.loading &&
                    !g_data.search_list.failed && g_data.search_list.has_more) {
                    int total_rows = (g_data.search_list.count + 4) / 5;
                    if (search_zone == 2 && search_sel_idx / 5 >= total_rows - 3) need_srch = 1;
                }
            }
            pthread_mutex_unlock(&g_data.lock);
            if (need_col && col_id[0]) {
                if (col_mode == COLLECTION_MODE_CATEGORY) {
                    api_trigger_category_grid_page(0, col_id, col_video_kind, col_sort_mode);
                } else {
                    api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 0, col_mode, col_id);
                }
            }
            if (need_srch) api_trigger_search_page(search_query, search_filter, 0);
        }

        /* Snapshot navigation metadata ONCE before polling events (eliminates per-MOUSEMOTION lock) */
        NavSnap nav;
        take_nav_snap(&nav, active_screen, mode_player,
                      playing_is_series_ep, playing_series_id,
                      playing_season_num, playing_episode_num);

        AppSettings ev_cfg;
        settings_get(&ev_cfg);

        /* 1. Pump SDL Events (using WaitEventTimeout when completely idle -> CPU < 2%) */
        SDL_Event ev;
        int have_ev = SDL_PollEvent(&ev);
        if (!have_ev && !needs_redraw && !has_active_anim && smoke_frames == 0 &&
            !poster_cache_has_ready_uploads() && !poster_cache_has_fading(now_ms)) {
            int wait_ms = mode_player ? 40 : (poster_cache_has_pending() ? 20 : 80);
            if (g_app_background) wait_ms = 120;
            if (SDL_WaitEventTimeout(&ev, wait_ms)) {
                have_ev = 1;
                now_ms = util_now_mono_ms();
                last_frame_ms = now_ms;
            }
        }

        while (have_ev) {
            if (g_app_background && (ev.type == SDL_MOUSEMOTION || ev.type == SDL_MOUSEBUTTONDOWN ||
                                     ev.type == SDL_MOUSEWHEEL || ev.type == SDL_KEYDOWN ||
                                     ev.type == SDL_TEXTINPUT)) {
                g_app_background = 0;
                needs_redraw = 1;
            }
            if (ev.type == SDL_QUIT) {
                if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                running = 0;
                break;
            }
            if (ev.type == SDL_APP_WILLENTERBACKGROUND || ev.type == SDL_APP_DIDENTERBACKGROUND ||
                (ev.type == SDL_WINDOWEVENT && (ev.window.event == SDL_WINDOWEVENT_HIDDEN ||
                                                ev.window.event == SDL_WINDOWEVENT_MINIMIZED))) {
                if (!g_app_background) {
                    g_app_background = 1;
                    if (mode_player) {
                        player_timeline_dragging = 0;
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_pause_for_background();
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    }
                    /* Safety Valve: release distant posters, frost textures, and text scratch on background */
                    poster_cache_on_background();
                    text_engine_release_scratch(te);
                    bench_log("App entered background (video paused + memory trimmed)");
                }
                have_ev = SDL_PollEvent(&ev);
                continue;
            }
            if (ev.type == SDL_APP_WILLENTERFOREGROUND || ev.type == SDL_APP_DIDENTERFOREGROUND ||
                (ev.type == SDL_WINDOWEVENT && (ev.window.event == SDL_WINDOWEVENT_SHOWN ||
                                                ev.window.event == SDL_WINDOWEVENT_RESTORED ||
                                                ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED))) {
                if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED &&
                    search_ime_active) {
                    search_ime_active = 0;
                    search_editing[0] = '\0';
                    needs_redraw = 1;
                }
                if (g_app_background) {
                    g_app_background = 0;
                    needs_redraw = 1;
                    if (mode_player) {
                        video_notify_foreground();
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    }
                    bench_log("App returned to foreground");
                }
                have_ev = SDL_PollEvent(&ev);
                continue;
            }
            if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_EXPOSED) {
                needs_redraw = 1;
            }

            if (ev.type == SDL_TEXTINPUT && !mode_player && active_screen == HUI_SCREEN_SEARCH) {
                ptr_ctrl.last_motion_ms = now_ms;
                search_ime_active = 1;
                size_t cur_len = strlen(search_query), add_len = strlen(ev.text.text);
                if (cur_len + add_len + 1 < sizeof(search_query)) {
                    memcpy(search_query + cur_len, ev.text.text, add_len + 1);
                    search_editing[0] = '\0';
                    search_sel_idx = 0;
                    search_scroll_y = 0.0f;
                    search_debounce_ms = now_ms + 280;
                    last_input_ms = now_ms;
                    needs_redraw = 1;
                }
                have_ev = SDL_PollEvent(&ev);
                continue;
            }
            if (ev.type == SDL_TEXTEDITING && !mode_player && active_screen == HUI_SCREEN_SEARCH) {
                ptr_ctrl.last_motion_ms = now_ms;
                search_ime_active = 1;
                snprintf(search_editing, sizeof(search_editing), "%s", ev.edit.text);
                last_input_ms = now_ms;
                needs_redraw = 1;
                have_ev = SDL_PollEvent(&ev);
                continue;
            }

            int want_activate = 0, want_nav_back = 0, want_open_rec_detail = 0, want_open_col = 0;
            CollectionMode req_col_mode = COLLECTION_MODE_NONE;
            char req_col_id[32] = "", req_col_title[128] = "";
            int req_col_vk = 1;
            CatalogSortMode req_col_sort = SORT_ADDED_DESC;
            int req_franchise_idx = -1;
            int want_apply_sort = 0;
            CatalogSortMode req_apply_sort_mode = SORT_ADDED_DESC;
            CatalogItem act_target;
            memset(&act_target, 0, sizeof(act_target));
            int want_ui_retry = 0, want_retry = 0, want_exit_player = 0;
            int activate_tool = -1, activate_center = -1, activate_popup_item = -1;
            int want_skip_intro = 0, want_switch_ep = 0, do_seek_delta = 0;
            CatalogItem switch_ep_target;
            memset(&switch_ep_target, 0, sizeof(switch_ep_target));

            HuiModel hui_hit;
            memset(&hui_hit, 0, sizeof(hui_hit));
            hui_hit.active_screen = active_screen;
            if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                hui_hit.home_row_count = nav.browse_rows;
                hui_hit.home_stage_row = bui->stage_row;
                for (int ri = 0; ri < nav.browse_rows && ri < HUI_MAX_HOME_ROWS; ri++) {
                    hui_hit.home_rows[ri].count = nav.browse_rmeta[ri].count;
                    hui_hit.home_rows[ri].has_more = nav.browse_rmeta[ri].has_more;
                    hui_hit.home_rows[ri].has_sort = nav.browse_has_sort[ri];
                    hui_hit.home_row_uk[ri] = bui->uk[ri].v;
                    hui_hit.home_row_fc[ri] = bui->fc[ri].v;
                    hui_hit.home_row_scroll[ri] = bui->sx[ri].v;
                    hui_hit.home_col[ri] = bui->col[ri];
                }
                hui_hit.home_scroll_y = bui->sy.v;
            } else {
                hui_hit.home_row_count = nav.home_rows;
                hui_hit.home_stage_row = home_stage_row;
                for (int ri = 0; ri < nav.home_rows && ri < HUI_MAX_HOME_ROWS; ri++) {
                    hui_hit.home_rows[ri].count = nav.home_rmeta[ri].count;
                    hui_hit.home_rows[ri].has_more = nav.home_rmeta[ri].has_more;
                    hui_hit.home_row_uk[ri] = home_uk[ri].v;
                    hui_hit.home_row_fc[ri] = home_fc[ri].v;
                    hui_hit.home_row_scroll[ri] = home_sx[ri].v;
                    hui_hit.home_col[ri] = home_col[ri];
                }
                hui_hit.home_scroll_y = home_sy.v;
            }
            if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                hui_hit.grid_count = nav.col_count;
                hui_hit.grid_scroll_y = col_scroll_y;
            }
            hui_hit.search_count = nav.srch_count;
            hui_hit.search_scroll_y = search_scroll_y;
            hui_hit.sd_series.kind = nav.sd_kind;
            hui_hit.sd_season_count = nav.sd_season_cnt;
            hui_hit.sd_episode_count = nav.sd_ep_cnt;
            hui_hit.sd_staff_count = nav.sd_staff_cnt;
            hui_hit.sd_staff_scroll_x = sd_staff_scroll_x;
            hui_hit.sd_rec_count = nav.sd_rec_cnt;
            hui_hit.sd_rec_scroll_x = sd_rec_scroll_x;
            hui_hit.sd_scroll_y = sd_scroll_y;

            VideoStatus vst_ev;
            memset(&vst_ev, 0, sizeof(vst_ev));
            if (mode_player) video_get_status(&vst_ev);
            int player_has_err = mode_player && (vst_ev.has_error || nav.stream_failed);
            int osd_is_open = mode_player && ((now_ms < osd_until_ms) || nav.stream_fetching ||
                                              vst_ev.paused || player_has_err || !vst_ev.playing ||
                                              pui_popup != PUI_POPUP_NONE || player_timeline_dragging);
            int ev_show_next_ep = mode_player && playing_is_series_ep &&
                                  ev_cfg.auto_play_next_episode && nav.has_next_ep &&
                                  !next_ep_cancelled && !vst_ev.paused &&
                                  pui_popup == PUI_POPUP_NONE && !player_has_err &&
                                  ((vst_ev.playing && vst_ev.duration_sec > 30.0 &&
                                    (vst_ev.duration_sec - vst_ev.current_sec) <= 20.0) ||
                                   vst_ev.state == VIDEO_STATE_COMPLETED);
            double ev_skip_intro_end = 0.0;
            int ev_show_skip_intro = mode_player && !ev_show_next_ep && vst_ev.playing && !player_has_err &&
                                     pui_popup == PUI_POPUP_NONE &&
                                     find_active_intro_skip(vst_ev.current_sec, intro_dismissed_end, &ev_skip_intro_end);

            PlayerUiModel pui_hit;
            memset(&pui_hit, 0, sizeof(pui_hit));
            pui_hit.popup = pui_popup;
            pui_hit.quality_count = quality_count;
            pui_hit.sub_track_count = sub_track_count;
            pui_hit.ep_count = drawer_ep_count;
            pui_hit.popup_scroll_y = pui_popup_scroll_y;
            int popup_items = pui_popup_item_count(&pui_hit);

            if (ev.type == SDL_MOUSEMOTION) {
                if (!ui_ptr_on_motion(&ptr_ctrl, ev.motion.x, ev.motion.y, now_ms, (mode_player || search_ime_active))) {
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                cursor_visible = ptr_ctrl.active;
                last_input_ms = now_ms;
                needs_redraw = 1;
                if (mode_player) {
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    if (player_timeline_dragging) {
                        pui_zone = PUI_ZONE_TIMELINE;
                        if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0)
                            player_scrub_sec = timeline_sec_for_x(ev.motion.x, vst_ev.duration_sec);
                        if (!(ev.motion.state & SDL_BUTTON_LMASK)) {
                            player_timeline_dragging = 0;
                            if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0)
                                video_seek_absolute(player_scrub_sec);
                        }
                    } else if (pui_popup != PUI_POPUP_NONE) {
                        int phit = pui_hit_test_popup(&pui_hit, ev.motion.x, ev.motion.y);
                        if (phit >= 0) pui_popup_sel = phit;
                    } else {
                        if (ev_show_next_ep && util_pt_in(ev.motion.x, ev.motion.y, pui_next_ep_now_rect())) {
                            pui_zone = PUI_ZONE_NEXT_EP; pui_col = 0;
                        } else if (ev_show_next_ep && util_pt_in(ev.motion.x, ev.motion.y, pui_next_ep_cancel_rect())) {
                            pui_zone = PUI_ZONE_NEXT_EP; pui_col = 1;
                        } else if (ev_show_skip_intro && util_pt_in(ev.motion.x, ev.motion.y, pui_skip_intro_btn_rect(osd_is_open))) {
                            pui_zone = PUI_ZONE_SKIP_INTRO;
                        } else if (util_pt_in(ev.motion.x, ev.motion.y, pui_back_btn_rect())) {
                            pui_zone = PUI_ZONE_TOP;
                        } else {
                            int chit = pui_hit_test_center_ex(ev.motion.x, ev.motion.y, playing_is_series_ep);
                            if (playing_is_series_ep && ((chit == 0 && !nav.has_prev_ep) || (chit == 4 && !nav.has_next_ep)))
                                chit = -1;
                            int thit = pui_hit_test_tools_ex(ev.motion.x, ev.motion.y, playing_is_series_ep);
                            if (chit >= 0) { pui_zone = PUI_ZONE_CENTER; pui_col = chit; }
                            else if (thit >= 0) { pui_zone = PUI_ZONE_TOOLS; pui_col = thit; }
                            else if (util_pt_in(ev.motion.x, ev.motion.y, pui_timeline_hit_rect())) pui_zone = PUI_ZONE_TIMELINE;
                        }
                    }
                } else if (sort_dd_open) {
                    int dhit = hui_hit_test_sort_dropdown(sort_dd_anchor, ev.motion.x, ev.motion.y);
                    if (dhit >= 0) sort_dd_sel = dhit;
                } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    if (util_pt_in(ev.motion.x, ev.motion.y, hui_sd_back_rect())) sd_zone = 0;
                    else if (util_pt_in(ev.motion.x, ev.motion.y, hui_sd_play_rect())) sd_zone = 1;
                    else {
                        int st_hit = hui_hit_test_sd_staff(&hui_hit, ev.motion.x, ev.motion.y);
                        if (st_hit >= 0) { sd_zone = 2; sd_staff_sel = st_hit; }
                        else {
                            int stab = -1;
                            for (int si = 0; si < nav.sd_season_cnt; si++) {
                                if (util_pt_in(ev.motion.x, ev.motion.y, hui_sd_season_tab_rect(si, sd_season_scroll_x))) {
                                    stab = si; break;
                                }
                            }
                            if (stab >= 0) sd_zone = 3;
                            else {
                                int ehit = hui_hit_test_sd_episodes(&hui_hit, ev.motion.x, ev.motion.y);
                                if (ehit >= 0) { sd_zone = 4; sd_ep_sel = ehit; }
                                else {
                                    int rhit = hui_hit_test_sd_recs(&hui_hit, ev.motion.x, ev.motion.y);
                                    if (rhit >= 0) { sd_zone = 5; sd_rec_sel = rhit; }
                                }
                            }
                        }
                    }
                } else {
                    int sbh = hui_hit_test_sidebar(ev.motion.x, ev.motion.y, 0.0f);
                    if (sbh >= 0) {
                        int prev_sel = sidebar_sel, was_foc = sidebar_focused;
                        sidebar_focused = 1; sidebar_sel = sbh;
                        home_ptr_hold = 0; movies_ui.ptr_hold = 0; series_ui.ptr_hold = 0;
                        if (sbh >= 1 && sbh <= 3) {
                            float tx = (float)hui_sidebar_item_rect(sbh, 0.0f).x;
                            if (!was_foc || prev_sel < 1 || prev_sel > 3) ui_tween_set(&tb_pill_x, tx);
                            else ui_tween_to(&tb_pill_x, tx, 0.28f, UI_EASE_ROW);
                        }
                    } else if (ev.motion.y >= UF_CLIP_TOP) {
                        sidebar_focused = 0;
                        if (active_screen == HUI_SCREEN_HOME) {
                            int hr = 0, hc = 0;
                            if (hui_hit_test_home_row_card(&hui_hit, ev.motion.x, ev.motion.y, &hr, &hc)) {
                                SDL_Rect hcr = hui_unfold_card_rect(&hui_hit, hr, hc);
                                if (ui_ptr_check_settle(&ptr_ctrl, hr * 1024 + hc, hcr.x, hcr.y, now_ms)) {
                                    if (hr == home_stage_row) { home_ptr_hold = 0; home_col[hr] = hc; }
                                    else { home_ptr_hold = 1; home_ptr_row = hr; home_ptr_col = hc; }
                                }
                            }
                        } else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                            BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                            int hr = 0, hc = 0;
                            if (hui_hit_test_home_row_card(&hui_hit, ev.motion.x, ev.motion.y, &hr, &hc)) {
                                SDL_Rect hcr = hui_unfold_card_rect(&hui_hit, hr, hc);
                                if (hr == bui->stage_row && hc == bui->col[hr] &&
                                    hr >= 0 && hr < nav.browse_rows &&
                                    nav.browse_has_sort[hr] && hc == nav.browse_rmeta[hr].count) {
                                    bui->ptr_hold = 0;
                                    if (util_pt_in(ev.motion.x, ev.motion.y, hui_unfold_merged_sort_rect(hcr)))
                                        bui->action_sub = 1;
                                    else if (util_pt_in(ev.motion.x, ev.motion.y, hui_unfold_merged_viewall_rect(hcr)))
                                        bui->action_sub = 0;
                                } else if (ui_ptr_check_settle(&ptr_ctrl, (active_screen == HUI_SCREEN_SERIES ? 200000 : 100000) + hr * 1024 + hc, hcr.x, hcr.y, now_ms)) {
                                    if (hr == bui->stage_row) {
                                        if (bui->col[hr] != hc) bui->action_sub = 0;
                                        bui->ptr_hold = 0; bui->col[hr] = hc;
                                    } else { bui->ptr_hold = 1; bui->ptr_row = hr; bui->ptr_col = hc; }
                                }
                            }
                        } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                            if (util_pt_in(ev.motion.x, ev.motion.y, hui_grid_back_rect())) {
                                grid_zone = 1; grid_hdr_col = 0;
                            } else if (col_mode == COLLECTION_MODE_CATEGORY &&
                                       util_pt_in(ev.motion.x, ev.motion.y, hui_grid_sort_rect())) {
                                grid_zone = 1; grid_hdr_col = 1;
                            } else {
                                int gh = hui_hit_test_browse_grid(&hui_hit, ev.motion.x, ev.motion.y);
                                if (gh >= 0) { grid_zone = 0; col_sel = gh; }
                            }
                        } else if (active_screen == HUI_SCREEN_SEARCH) {
                            if (util_pt_in(ev.motion.x, ev.motion.y, hui_search_input_rect())) { search_zone = 0; search_sub_col = 0; }
                            else if (util_pt_in(ev.motion.x, ev.motion.y, hui_search_clear_rect())) { search_zone = 0; search_sub_col = 1; }
                            else {
                                int fhit = -1;
                                for (int fi = 0; fi < 3; fi++) {
                                    if (util_pt_in(ev.motion.x, ev.motion.y, hui_search_filter_rect(fi))) { fhit = fi; break; }
                                }
                                if (fhit >= 0) { search_zone = 1; search_sub_col = fhit; }
                                else {
                                    int ghit = hui_hit_test_search_grid(&hui_hit, ev.motion.x, ev.motion.y);
                                    if (ghit >= 0) { search_zone = 2; search_sel_idx = ghit; }
                                }
                            }
                        } else if (active_screen == HUI_SCREEN_SETTINGS) {
                            int shit = hui_hit_test_settings(ev.motion.x, ev.motion.y);
                            if (shit >= 0) settings_sel = shit;
                        }
                    }
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                if (mode_player && player_timeline_dragging) {
                    player_timeline_dragging = 0;
                    if (vst_ev.duration_sec > 5.0) {
                        player_scrub_sec = timeline_sec_for_x(ev.button.x, vst_ev.duration_sec);
                        video_seek_absolute(player_scrub_sec);
                    }
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    needs_redraw = 1;
                }
            } else if (ev.type == SDL_MOUSEWHEEL) {
                if (!mode_player && !ui_ptr_wheel_allow(&ptr_ctrl, now_ms)) {
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                ptr_ctrl.anchor_armed = 0;
                ptr_ctrl.anchor_set = 0;
                g_last_input_us = util_now_mono_us();
                g_input_pending = 1;
                last_input_ms = now_ms;
                needs_redraw = 1;
                if (!mode_player) {
                    if (sort_dd_open) {
                        if (ev.wheel.y < 0 && sort_dd_sel + 1 < SORT_MODE_COUNT) sort_dd_sel++;
                        else if (ev.wheel.y > 0 && sort_dd_sel > 0) sort_dd_sel--;
                    } else if (active_screen == HUI_SCREEN_HOME && nav.home_rows > 0) {
                        sidebar_focused = 0; home_ptr_hold = 0;
                        int next_row = home_stage_row;
                        if (ev.wheel.y < 0 && home_stage_row + 1 < nav.home_rows) next_row = home_stage_row + 1;
                        else if (ev.wheel.y > 0 && home_stage_row > 0) next_row = home_stage_row - 1;
                        if (next_row != home_stage_row) {
                            home_col[next_row] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], next_row);
                            home_stage_row = next_row;
                        }
                    } else if ((active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) && nav.browse_rows > 0) {
                        BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                        sidebar_focused = 0; bui->ptr_hold = 0;
                        int next_row = bui->stage_row;
                        if (ev.wheel.y < 0 && bui->stage_row + 1 < nav.browse_rows) next_row = bui->stage_row + 1;
                        else if (ev.wheel.y > 0 && bui->stage_row > 0) next_row = bui->stage_row - 1;
                        if (next_row != bui->stage_row) {
                            bui->col[next_row] = hui_unfold_carry_col(&hui_hit, bui->stage_row, bui->col[bui->stage_row], next_row);
                            bui->stage_row = next_row;
                            bui->action_sub = 0;
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH) {
                        if (search_ime_active) {
                            SDL_StopTextInput();
                            search_ime_active = 0;
                            search_editing[0] = '\0';
                        }
                        if (nav.srch_count > 0) {
                            search_zone = 2;
                            if (ev.wheel.y < 0) { search_sel_idx += 5; if (search_sel_idx >= nav.srch_count) search_sel_idx = nav.srch_count - 1; }
                            else if (ev.wheel.y > 0) { search_sel_idx -= 5; if (search_sel_idx < 0) search_sel_idx = 0; }
                        }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID && nav.col_count > 0) {
                        grid_zone = 0;
                        if (ev.wheel.y < 0) { col_sel += 5; if (col_sel >= nav.col_count) col_sel = nav.col_count - 1; }
                        else if (ev.wheel.y > 0) { col_sel -= 5; if (col_sel < 0) col_sel = 0; }
                    } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                        if (ev.wheel.y < 0) {
                            if (sd_zone < 4 && nav.sd_ep_cnt > 0) sd_zone = 4;
                            else if (sd_zone == 4 && sd_ep_sel + 4 < nav.sd_ep_cnt) sd_ep_sel += 4;
                            else if (nav.sd_rec_cnt > 0) sd_zone = 5;
                        } else if (ev.wheel.y > 0) {
                            if (sd_zone == 5 && nav.sd_ep_cnt > 0) sd_zone = 4;
                            else if (sd_zone == 4 && sd_ep_sel >= 4) sd_ep_sel -= 4;
                            else sd_zone = 1;
                        }
                    }
                } else if (pui_popup != PUI_POPUP_NONE && popup_items > 0) {
                    if (ev.wheel.y < 0 && pui_popup_sel + 1 < popup_items) pui_popup_sel++;
                    else if (ev.wheel.y > 0 && pui_popup_sel > 0) pui_popup_sel--;
                    pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int on_timeline = (mode_player && !player_has_err && pui_popup == PUI_POPUP_NONE &&
                                   util_pt_in(ev.button.x, ev.button.y, pui_timeline_hit_rect()));
                if (on_timeline) ptr_ctrl.last_btn_ms = now_ms;
                else if (!ui_ptr_dedupe_event(&ptr_ctrl, 1, now_ms)) {
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                g_last_input_us = util_now_mono_us();
                g_input_pending = 1;
                last_input_ms = now_ms;
                needs_redraw = 1;

                if (mode_player) {
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    if (player_has_err && util_pt_in(ev.button.x, ev.button.y, pui_retry_btn_rect())) {
                        want_retry = 1;
                    } else if (pui_popup != PUI_POPUP_NONE) {
                        int phit = pui_hit_test_popup(&pui_hit, ev.button.x, ev.button.y);
                        if (phit >= 0) activate_popup_item = phit;
                        else if (!cursor_visible && popup_items > 0) activate_popup_item = pui_popup_sel;
                        else if (!util_pt_in(ev.button.x, ev.button.y, pui_popup_box(&pui_hit))) pui_popup = PUI_POPUP_NONE;
                    } else if (ev_show_next_ep && util_pt_in(ev.button.x, ev.button.y, pui_next_ep_now_rect())) {
                        switch_ep_target = nav.next_ep; want_switch_ep = 1;
                    } else if (ev_show_next_ep && util_pt_in(ev.button.x, ev.button.y, pui_next_ep_cancel_rect())) {
                        next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1;
                    } else if (ev_show_skip_intro && util_pt_in(ev.button.x, ev.button.y, pui_skip_intro_btn_rect(osd_is_open))) {
                        want_skip_intro = 1;
                    } else if (util_pt_in(ev.button.x, ev.button.y, pui_back_btn_rect())) {
                        want_exit_player = 1;
                    } else {
                        int chit = pui_hit_test_center_ex(ev.button.x, ev.button.y, playing_is_series_ep);
                        if (playing_is_series_ep && ((chit == 0 && !nav.has_prev_ep) || (chit == 4 && !nav.has_next_ep)))
                            chit = -1;
                        int thit = pui_hit_test_tools_ex(ev.button.x, ev.button.y, playing_is_series_ep);
                        if (chit >= 0) { pui_zone = PUI_ZONE_CENTER; pui_col = chit; activate_center = chit; }
                        else if (thit >= 0) { pui_zone = PUI_ZONE_TOOLS; pui_col = thit; activate_tool = thit; }
                        else if (util_pt_in(ev.button.x, ev.button.y, pui_timeline_hit_rect())) {
                            pui_zone = PUI_ZONE_TIMELINE;
                            if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0) {
                                player_timeline_dragging = 1;
                                player_scrub_sec = timeline_sec_for_x(ev.button.x, vst_ev.duration_sec);
                            }
                        } else if (!cursor_visible && osd_is_open) {
                            if (pui_zone == PUI_ZONE_TOP) want_exit_player = 1;
                            else if (pui_zone == PUI_ZONE_CENTER) activate_center = pui_col;
                            else if (pui_zone == PUI_ZONE_TOOLS) activate_tool = pui_col;
                            else if (pui_zone == PUI_ZONE_SKIP_INTRO && ev_show_skip_intro) want_skip_intro = 1;
                            else if (pui_zone == PUI_ZONE_NEXT_EP && ev_show_next_ep) {
                                if (pui_col == 0) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                                else { next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1; }
                            } else {
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            }
                        } else {
                            save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                            video_toggle_pause();
                        }
                    }
                } else if (sort_dd_open) {
                    int dhit = hui_hit_test_sort_dropdown(sort_dd_anchor, ev.button.x, ev.button.y);
                    if (dhit >= 0 && dhit < SORT_MODE_COUNT) {
                        sort_dd_sel = dhit;
                        want_apply_sort = 1;
                        req_apply_sort_mode = (CatalogSortMode)dhit;
                    }
                    sort_dd_open = 0;
                } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    if (util_pt_in(ev.button.x, ev.button.y, hui_sd_back_rect())) want_nav_back = 1;
                    else if (util_pt_in(ev.button.x, ev.button.y, hui_sd_play_rect())) {
                        sd_zone = 1;
                        pthread_mutex_lock(&g_data.lock);
                        pick_detail_play_target_locked(&act_target, NULL, 0, NULL);
                        want_activate = 1;
                        pthread_mutex_unlock(&g_data.lock);
                    } else if (nav.screen_failed && util_pt_in(ev.button.x, ev.button.y, hui_retry_btn_rect())) {
                        want_ui_retry = 1;
                    } else {
                        int st_hit = hui_hit_test_sd_staff(&hui_hit, ev.button.x, ev.button.y);
                        if (st_hit >= 0) {
                            sd_zone = 2; sd_staff_sel = st_hit;
                            pthread_mutex_lock(&g_data.lock);
                            if (st_hit < g_data.series_detail.staff_count && g_data.series_detail.staff[st_hit].id[0]) {
                                want_open_col = 1;
                                req_col_mode = COLLECTION_MODE_STAFF;
                                snprintf(req_col_id, sizeof(req_col_id), "%s", g_data.series_detail.staff[st_hit].id);
                                snprintf(req_col_title, sizeof(req_col_title), "%s", g_data.series_detail.staff[st_hit].name);
                            }
                            pthread_mutex_unlock(&g_data.lock);
                        } else {
                            int stab = -1;
                            for (int si = 0; si < nav.sd_season_cnt; si++) {
                                if (util_pt_in(ev.button.x, ev.button.y, hui_sd_season_tab_rect(si, sd_season_scroll_x))) {
                                    stab = si; break;
                                }
                            }
                            if (stab >= 0) {
                                pthread_mutex_lock(&g_data.lock);
                                g_data.series_detail.active_season_idx = stab;
                                g_data.series_detail.ep_cache_valid = 0;
                                app_data_bump_version(&g_data);
                                pthread_mutex_unlock(&g_data.lock);
                                sd_zone = 3; sd_ep_sel = 0; sd_scroll_y = 0.0f;
                            } else {
                                int ehit = hui_hit_test_sd_episodes(&hui_hit, ev.button.x, ev.button.y);
                                if (ehit >= 0 && ehit < nav.sd_ep_cnt) {
                                    sd_zone = 4; sd_ep_sel = ehit;
                                    pthread_mutex_lock(&g_data.lock);
                                    int ep_raw = nav.sd_ep_indices[ehit];
                                    if (ep_raw >= 0 && ep_raw < g_data.series_detail.episodes.count) {
                                        act_target = g_data.series_detail.episodes.items[ep_raw];
                                        if (act_target.episode_num <= 0) act_target.episode_num = ehit + 1;
                                        want_activate = 1;
                                    }
                                    pthread_mutex_unlock(&g_data.lock);
                                } else {
                                    int rhit = hui_hit_test_sd_recs(&hui_hit, ev.button.x, ev.button.y);
                                    if (rhit >= 0) {
                                        sd_zone = 5; sd_rec_sel = rhit;
                                        pthread_mutex_lock(&g_data.lock);
                                        if (rhit < g_data.series_detail.recommendations.count) {
                                            act_target = g_data.series_detail.recommendations.items[rhit];
                                            want_open_rec_detail = 1;
                                        }
                                        pthread_mutex_unlock(&g_data.lock);
                                    }
                                }
                            }
                        }
                    }
                } else {
                    int sbh = hui_hit_test_sidebar(ev.button.x, ev.button.y, 0.0f);
                    if (sbh >= 0) {
                        if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                        tb_pending_screen = -1;
                        sort_dd_open = 0;
                        nav_stack_clear(&nav_stack);
                        HuiScreen next_scr = hui_sidebar_screen_for_index(sbh);
                        if (sbh == 0 && active_screen == HUI_SCREEN_HOME) {
                            home_stage_row = 0; home_col[0] = 0; home_ptr_hold = 0;
                        }
                        sidebar_sel = sbh;
                        active_screen = next_scr;
                        sidebar_focused = 0; home_ptr_hold = 0; movies_ui.ptr_hold = 0; series_ui.ptr_hold = 0;
                        if (sbh >= 1 && sbh <= 3) ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(sbh, 0.0f).x);
                    } else if (nav.screen_failed && util_pt_in(ev.button.x, ev.button.y, hui_retry_btn_rect())) {
                        want_ui_retry = 1;
                    } else if (active_screen == HUI_SCREEN_HOME) {
                        int hr = 0, hc = 0;
                        if (hui_hit_test_home_row_card(&hui_hit, ev.button.x, ev.button.y, &hr, &hc) &&
                            hr >= 0 && hr < nav.home_rows) {
                            home_col[hr] = hc;
                            pthread_mutex_lock(&g_data.lock);
                            activate_home_row_card_locked(&nav.home_rmeta[hr], hc,
                                                          &act_target, &want_activate,
                                                          &want_open_col, &req_col_mode, &req_franchise_idx,
                                                          req_col_id, sizeof(req_col_id),
                                                          req_col_title, sizeof(req_col_title));
                            pthread_mutex_unlock(&g_data.lock);
                        }
                    } else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                        BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                        int vk = (active_screen == HUI_SCREEN_SERIES) ? 2 : 1;
                        int hr = 0, hc = 0;
                        if (hui_hit_test_home_row_card(&hui_hit, ev.button.x, ev.button.y, &hr, &hc) &&
                            hr >= 0 && hr < nav.browse_rows) {
                            const HomeRowMeta *rm = &nav.browse_rmeta[hr];
                            int ci = rm->group_idx;
                            int more_idx = (rm->has_more || nav.browse_has_sort[hr]) ? rm->count : -1;
                            SDL_Rect click_r = hui_unfold_card_rect(&hui_hit, hr, hc);
                            SDL_Rect sort_btn = hui_unfold_merged_sort_rect(click_r);
                            int clicked_sort = (hr == bui->stage_row && hc == more_idx &&
                                                nav.browse_has_sort[hr] && sort_btn.w > 0 &&
                                                util_pt_in(ev.button.x, ev.button.y, sort_btn));
                            bui->stage_row = hr;
                            bui->col[hr] = hc;
                            bui->ptr_hold = 0;
                            if (clicked_sort && ci >= 0) {
                                bui->action_sub = 1;
                                sort_dd_open = 1;
                                sort_dd_context = 1;
                                sort_dd_video_kind = vk;
                                sort_dd_row_idx = ci;
                                sort_dd_active = nav.browse_sort[hr];
                                sort_dd_sel = (int)nav.browse_sort[hr];
                                sort_dd_anchor = sort_btn;
                            } else {
                                bui->action_sub = 0;
                                pthread_mutex_lock(&g_data.lock);
                                const BrowseTabData *tab = (vk == 2) ? &g_data.series_tab : &g_data.movies_tab;
                                if (ci >= 0 && ci < tab->row_count) {
                                    const CategoryRowData *cr = &tab->rows[ci];
                                    if (hc == more_idx && cr->id[0]) {
                                        want_open_col = 1;
                                        req_col_mode = COLLECTION_MODE_CATEGORY;
                                        req_col_vk = vk;
                                        req_col_sort = cr->sort;
                                        snprintf(req_col_id, sizeof(req_col_id), "%s", cr->id);
                                        snprintf(req_col_title, sizeof(req_col_title), "%s", cr->title);
                                    } else if (hc >= 0 && hc < cr->list.count) {
                                        act_target = cr->list.items[hc];
                                        want_activate = 1;
                                    }
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                        if (util_pt_in(ev.button.x, ev.button.y, hui_grid_back_rect())) {
                            grid_zone = 1; grid_hdr_col = 0; want_nav_back = 1;
                        } else if (col_mode == COLLECTION_MODE_CATEGORY &&
                                   util_pt_in(ev.button.x, ev.button.y, hui_grid_sort_rect())) {
                            grid_zone = 1; grid_hdr_col = 1;
                            sort_dd_open = 1;
                            sort_dd_context = 0;
                            sort_dd_active = col_sort_mode;
                            sort_dd_sel = (int)col_sort_mode;
                            sort_dd_anchor = hui_grid_sort_rect();
                        } else {
                            int gh = hui_hit_test_browse_grid(&hui_hit, ev.button.x, ev.button.y);
                            if (gh >= 0) {
                                grid_zone = 0; col_sel = gh;
                                pthread_mutex_lock(&g_data.lock);
                                if (gh < g_data.col_videos.count) { act_target = g_data.col_videos.items[gh]; want_activate = 1; }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH) {
                        if (util_pt_in(ev.button.x, ev.button.y, hui_search_input_rect())) {
                            search_zone = 0; search_sub_col = 0;
                            SDL_Rect ir = hui_search_input_rect();
                            SDL_StopTextInput();
                            SDL_SetTextInputRect(&ir);
                            SDL_StartTextInput();
                            search_ime_active = 1;
                            ptr_ctrl.anchor_armed = 0;
                            ptr_ctrl.anchor_set = 0;
                        } else if (util_pt_in(ev.button.x, ev.button.y, hui_search_clear_rect())) {
                            if (search_ime_active) {
                                SDL_StopTextInput();
                                search_ime_active = 0;
                                search_editing[0] = '\0';
                            }
                            search_zone = 0; search_sub_col = 1;
                            search_query[0] = '\0'; search_editing[0] = '\0'; search_debounce_ms = 0;
                            api_trigger_search_page("", search_filter, 1);
                        } else {
                            int cf = -1;
                            for (int fi = 0; fi < 3; fi++) {
                                if (util_pt_in(ev.button.x, ev.button.y, hui_search_filter_rect(fi))) { cf = fi; break; }
                            }
                            if (cf >= 0) {
                                search_zone = 1; search_sub_col = cf;
                                search_filter = (HuiSearchFilter)cf;
                                search_sel_idx = 0; search_scroll_y = 0.0f;
                                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                                if (search_query[0]) api_trigger_search_page(search_query, search_filter, 1);
                            } else {
                                int ghit = hui_hit_test_search_grid(&hui_hit, ev.button.x, ev.button.y);
                                if (ghit >= 0) {
                                    if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                                    search_zone = 2; search_sel_idx = ghit;
                                    pthread_mutex_lock(&g_data.lock);
                                    if (ghit < g_data.search_list.count) { act_target = g_data.search_list.items[ghit]; want_activate = 1; }
                                    pthread_mutex_unlock(&g_data.lock);
                                } else if (search_ime_active) {
                                    SDL_StopTextInput();
                                    search_ime_active = 0;
                                    search_editing[0] = '\0';
                                }
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SETTINGS) {
                        int shit = hui_hit_test_settings(ev.button.x, ev.button.y);
                        if (shit >= 0) {
                            settings_sel = shit;
                            if (shit == 0) { g_subs.font_size_level = (g_subs.font_size_level + 1) % 3; settings_set_sub_size_level(g_subs.font_size_level); }
                            else if (shit == 1) { g_subs.enabled = !g_subs.enabled; settings_set_sub_enabled(g_subs.enabled); }
                            else if (shit == 2) {
                                progress_clear_all();
                                pthread_mutex_lock(&g_data.lock);
                                api_refresh_continue_watching_locked(&g_data);
                                pthread_mutex_unlock(&g_data.lock);
                                snprintf(toast_msg, sizeof(toast_msg), "تم مسح سجل متابعة المشاهدة");
                                toast_until_ms = now_ms + 2400;
                            }
                        }
                    }
                }
            } else if (ev.type == SDL_KEYDOWN) {
                int sc = (int)ev.key.keysym.scancode;
                SDL_Keycode kc = ev.key.keysym.sym;

                if (sc == WEBOS_SCANCODE_CURSOR_SHOW) {
                    ptr_ctrl.active = 1; ptr_ctrl.tv_visible = 1; ptr_ctrl.last_motion_ms = now_ms;
                    ptr_ctrl.anchor_armed = 0; ptr_ctrl.anchor_set = 0;
                    cursor_visible = 1; needs_redraw = 1;
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                if (sc == WEBOS_SCANCODE_CURSOR_HIDE) {
                    ptr_ctrl.active = 0; ptr_ctrl.tv_visible = 0;
                    cursor_visible = 0; needs_redraw = 1;
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }

                g_last_input_us = util_now_mono_us();
                g_input_pending = 1;
                last_input_ms = now_ms;
                needs_redraw = 1;

                if (sc == WEBOS_SCANCODE_EXIT) {
                    if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                    running = 0;
                    break;
                }

                int is_back = (sc == WEBOS_SCANCODE_BACK || sc == SDL_SCANCODE_AC_BACK ||
                               kc == SDLK_ESCAPE || kc == SDLK_BACKSPACE || (int)kc == 461);

                if (mode_player) {
                    if (is_ok_key(sc, kc) && !ui_ptr_dedupe_event(&ptr_ctrl, 0, now_ms)) {
                        have_ev = SDL_PollEvent(&ev);
                        continue;
                    }
                    int play_col = playing_is_series_ep ? 2 : 1;
                    int min_center_col = (playing_is_series_ep && !nav.has_prev_ep) ? 1 : 0;
                    int max_center_col = playing_is_series_ep ? (nav.has_next_ep ? 4 : 3) : 2;
                    int max_tool_col = playing_is_series_ep ? 3 : 2;

                    if (pui_popup != PUI_POPUP_NONE) {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        if (pui_popup == PUI_POPUP_EPISODES && (kc == SDLK_LEFT || kc == SDLK_RIGHT)) {
                            int new_sidx = drawer_season_idx + (kc == SDLK_LEFT ? 1 : -1);
                            if (new_sidx >= 0 && new_sidx < drawer_season_count) {
                                drawer_season_idx = new_sidx;
                                pthread_mutex_lock(&g_data.lock);
                                drawer_season_count = g_data.series_detail.season_count;
                                if (drawer_season_idx >= drawer_season_count) drawer_season_idx = 0;
                                drawer_season_num = (drawer_season_count > 0) ? g_data.series_detail.seasons[drawer_season_idx] : 1;
                                int tmp_idx[PUI_MAX_DRAWER_EPISODES];
                                int ec = series_detail_filter_episodes_by_season(
                                    &g_data.series_detail, drawer_season_num, tmp_idx, PUI_MAX_DRAWER_EPISODES);
                                drawer_ep_count = ec;
                                drawer_cur_ep_idx = -1;
                                for (int ei = 0; ei < ec; ei++) {
                                    drawer_ep_items[ei] = g_data.series_detail.episodes.items[tmp_idx[ei]];
                                    drawer_ep_labels[ei] = drawer_ep_items[ei].title;
                                    drawer_ep_nums[ei] = drawer_ep_items[ei].episode_num;
                                    ProgressEntry pe;
                                    drawer_ep_progress[ei] = progress_get(drawer_ep_items[ei].id, &pe) ? pe.percent : 0;
                                    if (strcmp(drawer_ep_items[ei].id, playing_id) == 0) drawer_cur_ep_idx = ei;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                                pui_hit.ep_count = drawer_ep_count;
                                pui_popup_sel = (drawer_cur_ep_idx >= 0) ? drawer_cur_ep_idx : 0;
                                pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                            }
                        } else if (is_back || (pui_popup != PUI_POPUP_EPISODES && kc == SDLK_RIGHT)) {
                            pui_popup = PUI_POPUP_NONE;
                        } else if (kc == SDLK_UP && pui_popup_sel > 0) {
                            cursor_visible = 0; pui_popup_sel--;
                            pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                        } else if (kc == SDLK_DOWN && pui_popup_sel + 1 < popup_items) {
                            cursor_visible = 0; pui_popup_sel++;
                            pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                        } else if (is_ok_key(sc, kc)) {
                            activate_popup_item = pui_popup_sel;
                        }
                    } else if (is_back) {
                        if (ev_show_next_ep) {
                            next_ep_cancelled = 1;
                            if (pui_zone == PUI_ZONE_NEXT_EP) { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                        } else if (osd_is_open && !player_has_err && !vst_ev.paused && vst_ev.playing) {
                            osd_until_ms = 0;
                        } else {
                            want_exit_player = 1;
                        }
                    } else if (player_has_err && is_ok_key(sc, kc)) {
                        want_retry = 1;
                    } else if (sc == WEBOS_SCANCODE_GREEN || kc == SDLK_s) {
                        g_subs.enabled = !g_subs.enabled;
                        settings_set_sub_enabled(g_subs.enabled);
                        snprintf(toast_msg, sizeof(toast_msg), "%s", g_subs.enabled ? "الترجمة: مفعّلة" : "الترجمة: متوقفة");
                        toast_until_ms = now_ms + 2200;
                    } else if (sc == WEBOS_SCANCODE_YELLOW || kc == SDLK_q) {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        pui_zone = PUI_ZONE_TOOLS; pui_col = 0; activate_tool = 0;
                    } else if (!osd_is_open) {
                        if (ev_show_skip_intro && is_ok_key(sc, kc)) want_skip_intro = 1;
                        else if (ev_show_next_ep && is_ok_key(sc, kc)) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                        else {
                            osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                            if (kc == SDLK_LEFT || (int)kc == 412) { do_seek_delta = -ev_cfg.seek_step_sec; pui_zone = PUI_ZONE_TIMELINE; }
                            else if (kc == SDLK_RIGHT || (int)kc == 417) { do_seek_delta = ev_cfg.seek_step_sec; pui_zone = PUI_ZONE_TIMELINE; }
                            else if (is_ok_key(sc, kc) || sc == SDL_SCANCODE_AUDIOPLAY || (int)kc == 415 || (int)kc == 19) {
                                pui_zone = PUI_ZONE_CENTER; pui_col = play_col;
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            } else if (kc == SDLK_DOWN) { pui_zone = PUI_ZONE_TOOLS; pui_col = 0; }
                            else if (kc == SDLK_UP) { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                        }
                    } else {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        if (kc == SDLK_UP) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TOOLS) pui_zone = PUI_ZONE_TIMELINE;
                            else if (pui_zone == PUI_ZONE_TIMELINE) {
                                if (ev_show_skip_intro) pui_zone = PUI_ZONE_SKIP_INTRO;
                                else if (ev_show_next_ep) { pui_zone = PUI_ZONE_NEXT_EP; pui_col = 0; }
                                else { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                            } else if (pui_zone == PUI_ZONE_SKIP_INTRO || pui_zone == PUI_ZONE_NEXT_EP) {
                                pui_zone = PUI_ZONE_CENTER; pui_col = play_col;
                            } else if (pui_zone == PUI_ZONE_CENTER) pui_zone = PUI_ZONE_TOP;
                        } else if (kc == SDLK_DOWN) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TOP) { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                            else if (pui_zone == PUI_ZONE_CENTER) {
                                if (ev_show_skip_intro) pui_zone = PUI_ZONE_SKIP_INTRO;
                                else if (ev_show_next_ep) { pui_zone = PUI_ZONE_NEXT_EP; pui_col = 0; }
                                else pui_zone = PUI_ZONE_TIMELINE;
                            } else if (pui_zone == PUI_ZONE_SKIP_INTRO || pui_zone == PUI_ZONE_NEXT_EP) pui_zone = PUI_ZONE_TIMELINE;
                            else if (pui_zone == PUI_ZONE_TIMELINE) { pui_zone = PUI_ZONE_TOOLS; if (pui_col > max_tool_col) pui_col = 0; }
                        } else if (kc == SDLK_LEFT || (int)kc == 412) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TIMELINE) do_seek_delta = -ev_cfg.seek_step_sec;
                            else if (pui_zone == PUI_ZONE_NEXT_EP) pui_col = 1;
                            else if (pui_zone == PUI_ZONE_CENTER && pui_col > min_center_col) pui_col--;
                            else if (pui_zone == PUI_ZONE_TOOLS && pui_col > 0) pui_col--;
                        } else if (kc == SDLK_RIGHT || (int)kc == 417) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TIMELINE) do_seek_delta = ev_cfg.seek_step_sec;
                            else if (pui_zone == PUI_ZONE_NEXT_EP) pui_col = 0;
                            else if (pui_zone == PUI_ZONE_CENTER && pui_col < max_center_col) pui_col++;
                            else if (pui_zone == PUI_ZONE_TOOLS && pui_col < max_tool_col) pui_col++;
                        } else if (is_ok_key(sc, kc) || sc == SDL_SCANCODE_AUDIOPLAY || (int)kc == 415 || (int)kc == 19) {
                            if (pui_zone == PUI_ZONE_TOP) want_exit_player = 1;
                            else if (pui_zone == PUI_ZONE_CENTER) activate_center = pui_col;
                            else if (pui_zone == PUI_ZONE_TOOLS) activate_tool = pui_col;
                            else if (pui_zone == PUI_ZONE_SKIP_INTRO && ev_show_skip_intro) want_skip_intro = 1;
                            else if (pui_zone == PUI_ZONE_NEXT_EP && ev_show_next_ep) {
                                if (pui_col == 0) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                                else { next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                            } else {
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            }
                        }
                    }
                } else {
                    int is_arrow = (kc == SDLK_UP || kc == SDLK_DOWN || kc == SDLK_LEFT || kc == SDLK_RIGHT);
                    if (is_arrow && !(active_screen == HUI_SCREEN_SEARCH && search_ime_active)) {
                        ui_ptr_on_arrow_key(&ptr_ctrl, now_ms);
                        cursor_visible = 0;
                    }
                    if (!(active_screen == HUI_SCREEN_SEARCH && search_ime_active) && is_ok_key(sc, kc)) {
                        if (!ui_ptr_dedupe_event(&ptr_ctrl, 0, now_ms)) {
                            have_ev = SDL_PollEvent(&ev);
                            continue;
                        }
                    }

                    if (sort_dd_open) {
                        if (is_back || kc == SDLK_LEFT || kc == SDLK_RIGHT) {
                            sort_dd_open = 0;
                        } else if (kc == SDLK_UP) {
                            if (sort_dd_sel > 0) sort_dd_sel--;
                        } else if (kc == SDLK_DOWN) {
                            if (sort_dd_sel + 1 < SORT_MODE_COUNT) sort_dd_sel++;
                        } else if (is_ok_key(sc, kc)) {
                            want_apply_sort = 1;
                            req_apply_sort_mode = (CatalogSortMode)sort_dd_sel;
                            sort_dd_open = 0;
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH && search_ime_active) {
                        if (kc == SDLK_BACKSPACE) {
                            utf8_pop_char(search_query);
                            search_editing[0] = '\0'; search_sel_idx = 0; search_scroll_y = 0.0f;
                            search_debounce_ms = now_ms + 260;
                        } else if (kc == SDLK_RETURN || kc == SDLK_KP_ENTER) {
                            SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0';
                            search_debounce_ms = 0;
                            api_trigger_search_page(search_query, search_filter, 1);
                        } else if (is_back) {
                            SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0';
                        }
                    } else if (sidebar_focused) {
                        if (is_back) {
                            tb_pending_screen = -1;
                            if (active_screen != HUI_SCREEN_HOME) {
                                active_screen = HUI_SCREEN_HOME; sidebar_sel = 0; sidebar_focused = 0;
                            } else if (now_ms < exit_prompt_until_ms) {
                                running = 0;
                            } else {
                                snprintf(toast_msg, sizeof(toast_msg), "اضغط رجوع مرة أخرى للخروج");
                                toast_until_ms = now_ms + 2500; exit_prompt_until_ms = now_ms + 2500;
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (sidebar_sel < HUI_SIDEBAR_COUNT - 1) {
                                int prev_s = sidebar_sel;
                                sidebar_sel++;
                                if (sidebar_sel >= 1 && sidebar_sel <= 3) {
                                    float tx = (float)hui_sidebar_item_rect(sidebar_sel, 0.0f).x;
                                    if (prev_s == 0) ui_tween_set(&tb_pill_x, tx);
                                    else ui_tween_to(&tb_pill_x, tx, 0.28f, UI_EASE_ROW);
                                    tb_pending_screen = (int)hui_sidebar_screen_for_index(sidebar_sel);
                                    tb_switch_at_ms = now_ms + 150;
                                } else {
                                    tb_pending_screen = -1; /* Settings activates on OK or click */
                                }
                            } else ui_nudge_trigger(&tb_nudge, -1.0f, 0.0f);
                        } else if (kc == SDLK_RIGHT) {
                            if (sidebar_sel > 0) {
                                int prev_s = sidebar_sel;
                                sidebar_sel--;
                                if (sidebar_sel >= 1 && sidebar_sel <= 3) {
                                    float tx = (float)hui_sidebar_item_rect(sidebar_sel, 0.0f).x;
                                    if (prev_s == 4) ui_tween_set(&tb_pill_x, tx);
                                    else ui_tween_to(&tb_pill_x, tx, 0.28f, UI_EASE_ROW);
                                }
                                tb_pending_screen = (int)hui_sidebar_screen_for_index(sidebar_sel);
                                tb_switch_at_ms = now_ms + 150;
                            } else ui_nudge_trigger(&tb_nudge, 1.0f, 0.0f);
                        } else if (kc == SDLK_UP) {
                            ui_nudge_trigger(&tb_nudge, 0.0f, -0.7f);
                        } else if (kc == SDLK_DOWN || is_ok_key(sc, kc)) {
                            tb_pending_screen = -1;
                            if (is_ok_key(sc, kc) || sidebar_sel <= 3) {
                                HuiScreen next_scr = hui_sidebar_screen_for_index(sidebar_sel);
                                if (is_ok_key(sc, kc) && sidebar_sel == 0 && active_screen == HUI_SCREEN_HOME) {
                                    home_stage_row = 0; home_col[0] = 0; home_ptr_hold = 0;
                                } else if (active_screen != next_scr) {
                                    if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                                    sort_dd_open = 0;
                                    nav_stack_clear(&nav_stack);
                                    active_screen = next_scr;
                                }
                            }
                            sidebar_focused = 0;
                        }
                    } else if (nav.screen_failed && is_ok_key(sc, kc)) {
                        want_ui_retry = 1;
                    } else if (active_screen == HUI_SCREEN_HOME) {
                        if (is_arrow && home_ptr_hold) {
                            if (home_ptr_row >= 0 && home_ptr_row < nav.home_rows) {
                                home_stage_row = home_ptr_row;
                                home_col[home_stage_row] = home_ptr_col;
                            }
                            home_ptr_hold = 0;
                        }
                        int cur_rc = (home_stage_row >= 0 && home_stage_row < nav.home_rows)
                            ? (nav.home_rmeta[home_stage_row].count + nav.home_rmeta[home_stage_row].has_more) : 0;
                        if (is_back) {
                            home_ptr_hold = 0; sidebar_focused = 1; sidebar_sel = 0;
                        } else if (kc == SDLK_UP) {
                            if (home_stage_row > 0) {
                                int nr = home_stage_row - 1;
                                home_col[nr] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], nr);
                                home_stage_row = nr;
                            } else {
                                sidebar_focused = 1; sidebar_sel = 0;
                            }
                        } else if (kc == SDLK_DOWN) {
                            if (home_stage_row + 1 < nav.home_rows) {
                                int nr = home_stage_row + 1;
                                home_col[nr] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], nr);
                                home_stage_row = nr;
                            } else ui_nudge_trigger(&home_nudge, 0.0f, 1.0f);
                        } else if (kc == SDLK_LEFT) {
                            if (home_stage_row >= 0 && home_stage_row < nav.home_rows && home_col[home_stage_row] + 1 < cur_rc)
                                home_col[home_stage_row]++;
                            else ui_nudge_trigger(&home_nudge, -1.0f, 0.0f);
                        } else if (kc == SDLK_RIGHT) {
                            if (home_stage_row >= 0 && home_stage_row < nav.home_rows && home_col[home_stage_row] > 0)
                                home_col[home_stage_row]--;
                            else ui_nudge_trigger(&home_nudge, 1.0f, 0.0f);
                        } else if (is_ok_key(sc, kc) || (int)kc == 415) {
                            int act_r = home_ptr_hold ? home_ptr_row : home_stage_row;
                            int act_c = home_ptr_hold ? home_ptr_col
                                : ((act_r >= 0 && act_r < HUI_MAX_HOME_ROWS) ? home_col[act_r] : 0);
                            home_ptr_hold = 0;
                            if (act_r >= 0 && act_r < nav.home_rows) {
                                pthread_mutex_lock(&g_data.lock);
                                activate_home_row_card_locked(&nav.home_rmeta[act_r], act_c,
                                                              &act_target, &want_activate,
                                                              &want_open_col, &req_col_mode, &req_franchise_idx,
                                                              req_col_id, sizeof(req_col_id),
                                                              req_col_title, sizeof(req_col_title));
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                        BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                        int vk = (active_screen == HUI_SCREEN_SERIES) ? 2 : 1;
                        int tb_idx = (active_screen == HUI_SCREEN_SERIES) ? 2 : 1;
                        if (is_arrow && bui->ptr_hold) {
                            if (bui->ptr_row >= 0 && bui->ptr_row < nav.browse_rows) {
                                bui->stage_row = bui->ptr_row;
                                bui->col[bui->stage_row] = bui->ptr_col;
                                bui->action_sub = 0;
                            }
                            bui->ptr_hold = 0;
                        }
                        int cur_rc = (bui->stage_row >= 0 && bui->stage_row < nav.browse_rows)
                            ? (nav.browse_rmeta[bui->stage_row].count +
                               ((nav.browse_rmeta[bui->stage_row].has_more || nav.browse_has_sort[bui->stage_row]) ? 1 : 0)) : 0;
                        int on_merged = (bui->stage_row >= 0 && bui->stage_row < nav.browse_rows &&
                                         nav.browse_has_sort[bui->stage_row] &&
                                         bui->col[bui->stage_row] == nav.browse_rmeta[bui->stage_row].count);
                        if (is_back) {
                            bui->ptr_hold = 0; bui->action_sub = 0; sidebar_focused = 1; sidebar_sel = tb_idx;
                            ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(tb_idx, 0.0f).x);
                        } else if (kc == SDLK_UP) {
                            if (bui->stage_row > 0) {
                                int nr = bui->stage_row - 1;
                                bui->col[nr] = hui_unfold_carry_col(&hui_hit, bui->stage_row, bui->col[bui->stage_row], nr);
                                bui->stage_row = nr;
                                bui->action_sub = 0;
                            } else {
                                bui->action_sub = 0;
                                sidebar_focused = 1; sidebar_sel = tb_idx;
                                ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(tb_idx, 0.0f).x);
                            }
                        } else if (kc == SDLK_DOWN) {
                            if (bui->stage_row + 1 < nav.browse_rows) {
                                int nr = bui->stage_row + 1;
                                bui->col[nr] = hui_unfold_carry_col(&hui_hit, bui->stage_row, bui->col[bui->stage_row], nr);
                                bui->stage_row = nr;
                                bui->action_sub = 0;
                            } else ui_nudge_trigger(&bui->nudge, 0.0f, 1.0f);
                        } else if (kc == SDLK_LEFT) {
                            if (on_merged && bui->action_sub == 0) {
                                bui->action_sub = 1;
                            } else if (bui->stage_row >= 0 && bui->stage_row < nav.browse_rows && bui->col[bui->stage_row] + 1 < cur_rc) {
                                bui->col[bui->stage_row]++;
                                bui->action_sub = 0;
                            } else ui_nudge_trigger(&bui->nudge, -1.0f, 0.0f);
                        } else if (kc == SDLK_RIGHT) {
                            if (on_merged && bui->action_sub == 1) {
                                bui->action_sub = 0;
                            } else if (bui->stage_row >= 0 && bui->stage_row < nav.browse_rows && bui->col[bui->stage_row] > 0) {
                                bui->col[bui->stage_row]--;
                                bui->action_sub = 0;
                            } else ui_nudge_trigger(&bui->nudge, 1.0f, 0.0f);
                        } else if (is_ok_key(sc, kc) || (int)kc == 415) {
                            int was_ptr = bui->ptr_hold;
                            int act_r = was_ptr ? bui->ptr_row : bui->stage_row;
                            int act_c = was_ptr ? bui->ptr_col
                                : ((act_r >= 0 && act_r < MAX_BROWSE_CATS) ? bui->col[act_r] : 0);
                            bui->ptr_hold = 0;
                            if (act_r >= 0 && act_r < nav.browse_rows) {
                                const HomeRowMeta *rm = &nav.browse_rmeta[act_r];
                                int ci = rm->group_idx;
                                int more_idx = (rm->has_more || nav.browse_has_sort[act_r]) ? rm->count : -1;
                                if (act_c == more_idx && nav.browse_has_sort[act_r] && !was_ptr && bui->action_sub == 1 && ci >= 0) {
                                    sort_dd_open = 1;
                                    sort_dd_context = 1;
                                    sort_dd_video_kind = vk;
                                    sort_dd_row_idx = ci;
                                    sort_dd_active = nav.browse_sort[act_r];
                                    sort_dd_sel = (int)nav.browse_sort[act_r];
                                    SDL_Rect tile_r = hui_unfold_card_rect(&hui_hit, act_r, act_c);
                                    SDL_Rect sbtn_r = hui_unfold_merged_sort_rect(tile_r);
                                    sort_dd_anchor = (sbtn_r.w > 0 && sbtn_r.h > 0) ? sbtn_r : tile_r;
                                } else {
                                    pthread_mutex_lock(&g_data.lock);
                                    const BrowseTabData *tab = (vk == 2) ? &g_data.series_tab : &g_data.movies_tab;
                                    if (ci >= 0 && ci < tab->row_count) {
                                        const CategoryRowData *cr = &tab->rows[ci];
                                        if (act_c == more_idx && cr->id[0]) {
                                            want_open_col = 1;
                                            req_col_mode = COLLECTION_MODE_CATEGORY;
                                            req_col_vk = vk;
                                            req_col_sort = cr->sort;
                                            snprintf(req_col_id, sizeof(req_col_id), "%s", cr->id);
                                            snprintf(req_col_title, sizeof(req_col_title), "%s", cr->title);
                                        } else if (act_c >= 0 && act_c < cr->list.count) {
                                            act_target = cr->list.items[act_c];
                                            want_activate = 1;
                                        }
                                    }
                                    pthread_mutex_unlock(&g_data.lock);
                                }
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                        int show_sort = (col_mode == COLLECTION_MODE_CATEGORY);
                        if (is_back) {
                            want_nav_back = 1;
                        } else if (show_sort && (sc == WEBOS_SCANCODE_YELLOW || kc == SDLK_q)) {
                            grid_zone = 1; grid_hdr_col = 1;
                            sort_dd_open = 1;
                            sort_dd_context = 0;
                            sort_dd_active = col_sort_mode;
                            sort_dd_sel = (int)col_sort_mode;
                            sort_dd_anchor = hui_grid_sort_rect();
                        } else if (grid_zone == 1) {
                            if (kc == SDLK_UP) {
                                int tb_idx = show_sort ? (col_video_kind == 2 ? 2 : 1) : 0;
                                sidebar_focused = 1; sidebar_sel = tb_idx;
                                if (tb_idx >= 1 && tb_idx <= 3) ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(tb_idx, 0.0f).x);
                            } else if (kc == SDLK_DOWN && nav.col_count > 0) {
                                grid_zone = 0;
                            } else if (kc == SDLK_LEFT) {
                                if (show_sort && grid_hdr_col == 0) grid_hdr_col = 1;
                            } else if (kc == SDLK_RIGHT) {
                                if (grid_hdr_col == 1) grid_hdr_col = 0;
                            } else if (is_ok_key(sc, kc)) {
                                if (grid_hdr_col == 0) {
                                    want_nav_back = 1;
                                } else if (show_sort && grid_hdr_col == 1) {
                                    sort_dd_open = 1;
                                    sort_dd_context = 0;
                                    sort_dd_active = col_sort_mode;
                                    sort_dd_sel = (int)col_sort_mode;
                                    sort_dd_anchor = hui_grid_sort_rect();
                                }
                            }
                        } else {
                            if (kc == SDLK_UP) {
                                if (col_sel >= 5) col_sel -= 5;
                                else { grid_zone = 1; grid_hdr_col = show_sort ? 1 : 0; }
                            } else if (kc == SDLK_DOWN && nav.col_count > 0) {
                                col_sel = (col_sel + 5 < nav.col_count) ? (col_sel + 5) : (nav.col_count - 1);
                            } else if (kc == SDLK_LEFT && (col_sel % 5) < 4 && col_sel + 1 < nav.col_count) {
                                col_sel++;
                            } else if (kc == SDLK_RIGHT && (col_sel % 5) > 0) {
                                col_sel--;
                            } else if ((is_ok_key(sc, kc) || (int)kc == 415) && col_sel >= 0 && col_sel < nav.col_count) {
                                pthread_mutex_lock(&g_data.lock);
                                if (col_sel < g_data.col_videos.count) { act_target = g_data.col_videos.items[col_sel]; want_activate = 1; }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH) {
                        if (is_back) {
                            sidebar_focused = 1; sidebar_sel = 3;
                            ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(3, 0.0f).x);
                        } else if (kc == SDLK_UP) {
                            if (search_zone == 2) {
                                if (search_sel_idx >= 5) search_sel_idx -= 5;
                                else { search_zone = 1; search_sub_col = (int)search_filter; }
                            } else if (search_zone == 1) { search_zone = 0; search_sub_col = 0; }
                            else { sidebar_focused = 1; sidebar_sel = 3; ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(3, 0.0f).x); }
                        } else if (kc == SDLK_DOWN) {
                            if (search_zone == 0) { search_zone = 1; search_sub_col = (int)search_filter; }
                            else if (search_zone == 1 && nav.srch_count > 0) { search_zone = 2; if (search_sel_idx >= nav.srch_count) search_sel_idx = 0; }
                            else if (search_zone == 2 && nav.srch_count > 0) {
                                search_sel_idx = (search_sel_idx + 5 < nav.srch_count) ? (search_sel_idx + 5) : (nav.srch_count - 1);
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (search_zone == 0 && search_sub_col == 0) search_sub_col = 1;
                            else if (search_zone == 1 && search_sub_col > 0) search_sub_col--;
                            else if (search_zone == 2 && (search_sel_idx % 5) < 4 && search_sel_idx + 1 < nav.srch_count) search_sel_idx++;
                        } else if (kc == SDLK_RIGHT) {
                            if (search_zone == 0 && search_sub_col == 1) search_sub_col = 0;
                            else if (search_zone == 1 && search_sub_col < 2) search_sub_col++;
                            else if (search_zone == 2 && (search_sel_idx % 5) > 0) search_sel_idx--;
                        } else if (is_ok_key(sc, kc)) {
                            if (search_zone == 0) {
                                if (search_sub_col == 0) {
                                    SDL_Rect ir = hui_search_input_rect();
                                    SDL_StopTextInput(); SDL_SetTextInputRect(&ir); SDL_StartTextInput();
                                    search_ime_active = 1;
                                    ptr_ctrl.anchor_armed = 0; ptr_ctrl.anchor_set = 0;
                                } else {
                                    search_query[0] = '\0'; search_editing[0] = '\0'; search_debounce_ms = 0;
                                    api_trigger_search_page("", search_filter, 1);
                                }
                            } else if (search_zone == 1) {
                                search_filter = (HuiSearchFilter)search_sub_col;
                                search_sel_idx = 0; search_scroll_y = 0.0f;
                                if (search_query[0]) api_trigger_search_page(search_query, search_filter, 1);
                            } else if (search_zone == 2 && search_sel_idx >= 0 && search_sel_idx < nav.srch_count) {
                                pthread_mutex_lock(&g_data.lock);
                                if (search_sel_idx < g_data.search_list.count) { act_target = g_data.search_list.items[search_sel_idx]; want_activate = 1; }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SETTINGS) {
                        if (is_back) { sidebar_focused = 1; sidebar_sel = 4; }
                        else if (kc == SDLK_UP) {
                            if (settings_sel > 0) settings_sel--;
                            else { sidebar_focused = 1; sidebar_sel = 4; }
                        } else if (kc == SDLK_DOWN && settings_sel < 2) settings_sel++;
                        else if (is_ok_key(sc, kc)) {
                            if (settings_sel == 0) { g_subs.font_size_level = (g_subs.font_size_level + 1) % 3; settings_set_sub_size_level(g_subs.font_size_level); }
                            else if (settings_sel == 1) { g_subs.enabled = !g_subs.enabled; settings_set_sub_enabled(g_subs.enabled); }
                            else if (settings_sel == 2) {
                                progress_clear_all();
                                pthread_mutex_lock(&g_data.lock);
                                api_refresh_continue_watching_locked(&g_data);
                                pthread_mutex_unlock(&g_data.lock);
                                snprintf(toast_msg, sizeof(toast_msg), "تم مسح سجل متابعة المشاهدة");
                                toast_until_ms = now_ms + 2400;
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                        cursor_visible = 0;
                        if (is_back) want_nav_back = 1;
                        else if (kc == SDLK_UP) {
                            if (sd_zone == 5) {
                                if (nav.sd_ep_cnt > 0) sd_zone = 4;
                                else if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_staff_cnt > 0) sd_zone = 2;
                                else sd_zone = 1;
                            } else if (sd_zone == 4) {
                                if (sd_ep_sel >= 4) sd_ep_sel -= 4;
                                else if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_staff_cnt > 0) sd_zone = 2;
                                else sd_zone = 1;
                            } else if (sd_zone == 3) sd_zone = (nav.sd_staff_cnt > 0) ? 2 : 1;
                            else if (sd_zone == 2) sd_zone = 1;
                            else if (sd_zone == 1) sd_zone = 0;
                        } else if (kc == SDLK_DOWN) {
                            if (sd_zone == 0) sd_zone = 1;
                            else if (sd_zone == 1) {
                                if (nav.sd_staff_cnt > 0) sd_zone = 2;
                                else if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_ep_cnt > 0) { sd_zone = 4; if (sd_ep_sel >= nav.sd_ep_cnt) sd_ep_sel = 0; }
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                            } else if (sd_zone == 2) {
                                if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_ep_cnt > 0) { sd_zone = 4; if (sd_ep_sel >= nav.sd_ep_cnt) sd_ep_sel = 0; }
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                            } else if (sd_zone == 3) {
                                if (nav.sd_ep_cnt > 0) { sd_zone = 4; if (sd_ep_sel >= nav.sd_ep_cnt) sd_ep_sel = 0; }
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                            } else if (sd_zone == 4 && nav.sd_ep_cnt > 0) {
                                if (sd_ep_sel + 4 < nav.sd_ep_cnt) sd_ep_sel += 4;
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                                else sd_ep_sel = nav.sd_ep_cnt - 1;
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (sd_zone == 1) sd_zone = 0;
                            else if (sd_zone == 2) { if (sd_staff_sel + 1 < nav.sd_staff_cnt) sd_staff_sel++; else sd_zone = 0; }
                            else if (sd_zone == 3) {
                                pthread_mutex_lock(&g_data.lock);
                                if (g_data.series_detail.active_season_idx + 1 < g_data.series_detail.season_count) {
                                    g_data.series_detail.active_season_idx++;
                                    g_data.series_detail.ep_cache_valid = 0;
                                    app_data_bump_version(&g_data);
                                    sd_ep_sel = 0; sd_scroll_y = 0.0f;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 4 && (sd_ep_sel % 4) < 3 && sd_ep_sel + 1 < nav.sd_ep_cnt) sd_ep_sel++;
                            else if (sd_zone == 5 && sd_rec_sel + 1 < nav.sd_rec_cnt) sd_rec_sel++;
                        } else if (kc == SDLK_RIGHT) {
                            if (sd_zone == 0) sd_zone = 1;
                            else if (sd_zone == 2 && sd_staff_sel > 0) sd_staff_sel--;
                            else if (sd_zone == 3) {
                                pthread_mutex_lock(&g_data.lock);
                                if (g_data.series_detail.active_season_idx > 0) {
                                    g_data.series_detail.active_season_idx--;
                                    g_data.series_detail.ep_cache_valid = 0;
                                    app_data_bump_version(&g_data);
                                    sd_ep_sel = 0; sd_scroll_y = 0.0f;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 4 && (sd_ep_sel % 4) > 0) sd_ep_sel--;
                            else if (sd_zone == 5 && sd_rec_sel > 0) sd_rec_sel--;
                        } else if (is_ok_key(sc, kc) || (int)kc == 415) {
                            if (sd_zone == 0) want_nav_back = 1;
                            else if (sd_zone == 1) {
                                pthread_mutex_lock(&g_data.lock);
                                pick_detail_play_target_locked(&act_target, NULL, 0, NULL);
                                want_activate = 1;
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 2 && sd_staff_sel >= 0 && sd_staff_sel < nav.sd_staff_cnt) {
                                pthread_mutex_lock(&g_data.lock);
                                if (sd_staff_sel < g_data.series_detail.staff_count && g_data.series_detail.staff[sd_staff_sel].id[0]) {
                                    want_open_col = 1; req_col_mode = COLLECTION_MODE_STAFF;
                                    snprintf(req_col_id, sizeof(req_col_id), "%s", g_data.series_detail.staff[sd_staff_sel].id);
                                    snprintf(req_col_title, sizeof(req_col_title), "%s", g_data.series_detail.staff[sd_staff_sel].name);
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 4 && sd_ep_sel >= 0 && sd_ep_sel < nav.sd_ep_cnt) {
                                pthread_mutex_lock(&g_data.lock);
                                int ep_raw = nav.sd_ep_indices[sd_ep_sel];
                                if (ep_raw >= 0 && ep_raw < g_data.series_detail.episodes.count) {
                                    act_target = g_data.series_detail.episodes.items[ep_raw];
                                    if (act_target.episode_num <= 0) act_target.episode_num = sd_ep_sel + 1;
                                    want_activate = 1;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 5 && sd_rec_sel >= 0 && sd_rec_sel < nav.sd_rec_cnt) {
                                pthread_mutex_lock(&g_data.lock);
                                if (sd_rec_sel < g_data.series_detail.recommendations.count) {
                                    act_target = g_data.series_detail.recommendations.items[sd_rec_sel];
                                    want_open_rec_detail = 1;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    }
                }
            }

            /* Execute Event-Triggered Actions */
            if (!mode_player && want_apply_sort) {
                if (sort_dd_context == 0) {
                    /* View All grid re-sort */
                    col_sort_mode = req_apply_sort_mode;
                    col_sel = 0;
                    col_scroll_y = 0.0f;
                    if (col_id[0]) {
                        api_trigger_category_grid_page(1, col_id, col_video_kind, col_sort_mode);
                    }
                } else if (sort_dd_context == 1 && sort_dd_row_idx >= 0) {
                    /* In-place category row re-sort (stay on Movies/Series tab) */
                    api_trigger_category_row_load(sort_dd_video_kind, sort_dd_row_idx, req_apply_sort_mode);
                }
            }

            if (mode_player && want_exit_player) {
                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                video_stop();
                subs_clear(&g_subs);
                pthread_mutex_lock(&g_data.lock);
                g_data.play_req_seq++; g_data.stream_req_seq++; g_data.sub_switch_seq++;
                g_data.stream_fetching = 0; g_data.sub_fetching = 0;
                g_data.active_has_intro_skipping = 0; g_data.active_intro_skip_count = 0;
                memset(g_data.active_intro_skips, 0, sizeof(g_data.active_intro_skips));
                api_refresh_continue_watching_locked(&g_data);
                pthread_mutex_unlock(&g_data.lock);

                playing_id[0] = '\0'; playing_accent_rgb = 0; playing_is_series_ep = 0;
                playing_series_id[0] = '\0'; playing_season_num = 0; playing_episode_num = 0;
                playing_ep_subtitle[0] = '\0'; intro_dismissed_end = -1.0;
                next_ep_cancelled = 0; next_ep_auto_fired = 0;
                seek_accum_sec = 0; seek_accum_until_ms = 0; cur_play_rate = 1.0;
                auto_recover_attempts = 0; stable_playing_since_ms = 0; pending_stream_recovering = 0;
                quality_count = 0; sub_track_count = 0; prev_quality_idx = -1;
                pui_popup = PUI_POPUP_NONE; pui_popup_scroll_y = 0; player_timeline_dragging = 0;
                mode_player = 0;
                /* Re-open full 512-slot Console Mode ceiling when returning to browse */
                poster_cache_set_mode_player(0, NULL);
                needs_redraw = 1;
                bench_log("Returned from Player (Console Mode full cache restored)");
            }

            if (mode_player && want_skip_intro && ev_show_skip_intro) {
                video_seek_absolute(ev_skip_intro_end);
                intro_dismissed_end = ev_skip_intro_end;
                if (pui_zone == PUI_ZONE_SKIP_INTRO) { pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1; }
                snprintf(toast_msg, sizeof(toast_msg), "تم تخطي المقدمة");
                toast_until_ms = now_ms + 1800;
            }

            if (mode_player && activate_center >= 0) {
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                if (playing_is_series_ep) {
                    if (activate_center == 0 && nav.has_prev_ep) { switch_ep_target = nav.prev_ep; want_switch_ep = 1; }
                    else if (activate_center == 1) do_seek_delta = -ev_cfg.seek_step_sec;
                    else if (activate_center == 3) do_seek_delta = ev_cfg.seek_step_sec;
                    else if (activate_center == 4 && nav.has_next_ep) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                    else if (activate_center == 2) {
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_toggle_pause();
                    }
                } else {
                    if (activate_center == 0) do_seek_delta = -ev_cfg.seek_step_sec;
                    else if (activate_center == 2) do_seek_delta = ev_cfg.seek_step_sec;
                    else {
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_toggle_pause();
                    }
                }
            }

            if (mode_player && do_seek_delta != 0) {
                video_seek_relative((double)do_seek_delta);
                if (now_ms < seek_accum_until_ms &&
                    ((seek_accum_sec > 0 && do_seek_delta > 0) || (seek_accum_sec < 0 && do_seek_delta < 0)))
                    seek_accum_sec += do_seek_delta;
                else
                    seek_accum_sec = do_seek_delta;
                seek_accum_until_ms = now_ms + 900;
            }

            if (mode_player && activate_tool >= 0) {
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                int settings_tool_col = playing_is_series_ep ? 3 : 2;
                if (activate_tool == 0) {
                    if (quality_count > 1) {
                        pui_popup = PUI_POPUP_QUALITY; pui_popup_sel = cur_quality_idx;
                        pui_hit.popup = pui_popup;
                        pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                    } else {
                        snprintf(toast_msg, sizeof(toast_msg), "تتوفر جودة واحدة فقط (%s)",
                                 playing_quality[0] ? playing_quality : "HD");
                        toast_until_ms = now_ms + 2200;
                    }
                } else if (activate_tool == 1) {
                    pui_popup = PUI_POPUP_SUBTITLES;
                    pui_popup_sel = (g_subs.enabled && cur_sub_track_idx >= 0) ? (1 + cur_sub_track_idx) : 0;
                    pui_hit.popup = pui_popup;
                    pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                } else if (playing_is_series_ep && activate_tool == 2) {
                    pthread_mutex_lock(&g_data.lock);
                    drawer_season_count = g_data.series_detail.season_count;
                    drawer_season_idx = 0;
                    for (int si = 0; si < drawer_season_count; si++) {
                        if (g_data.series_detail.seasons[si] == playing_season_num) { drawer_season_idx = si; break; }
                    }
                    drawer_season_num = (drawer_season_count > 0)
                        ? g_data.series_detail.seasons[drawer_season_idx]
                        : (playing_season_num > 0 ? playing_season_num : 1);
                    int tmp_idx[PUI_MAX_DRAWER_EPISODES];
                    int ec = series_detail_filter_episodes_by_season(
                        &g_data.series_detail, drawer_season_num, tmp_idx, PUI_MAX_DRAWER_EPISODES);
                    drawer_ep_count = ec; drawer_cur_ep_idx = -1;
                    for (int ei = 0; ei < ec; ei++) {
                        drawer_ep_items[ei] = g_data.series_detail.episodes.items[tmp_idx[ei]];
                        drawer_ep_labels[ei] = drawer_ep_items[ei].title;
                        drawer_ep_nums[ei] = drawer_ep_items[ei].episode_num;
                        ProgressEntry pe;
                        drawer_ep_progress[ei] = progress_get(drawer_ep_items[ei].id, &pe) ? pe.percent : 0;
                        if (strcmp(drawer_ep_items[ei].id, playing_id) == 0) drawer_cur_ep_idx = ei;
                    }
                    pthread_mutex_unlock(&g_data.lock);
                    if (drawer_ep_count > 0) {
                        pui_popup = PUI_POPUP_EPISODES;
                        pui_popup_sel = (drawer_cur_ep_idx >= 0) ? drawer_cur_ep_idx : 0;
                        pui_hit.popup = pui_popup; pui_hit.ep_count = drawer_ep_count;
                        pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                    } else {
                        snprintf(toast_msg, sizeof(toast_msg), "لا توجد حلقات محمّلة لهذا المسلسل");
                        toast_until_ms = now_ms + 2200;
                    }
                } else if (activate_tool == settings_tool_col) {
                    pui_popup = PUI_POPUP_SETTINGS; pui_popup_sel = 0; pui_popup_scroll_y = 0;
                }
            }

            if (mode_player && activate_popup_item >= 0) {
                if (pui_popup == PUI_POPUP_QUALITY && activate_popup_item < quality_count) {
                    if (activate_popup_item != cur_quality_idx) {
                        VideoStatus vst_sw;
                        video_get_status(&vst_sw);
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        prev_quality_idx = cur_quality_idx;
                        switch_resume_sec = vst_sw.current_sec;
                        cur_quality_idx = activate_popup_item;
                        cur_play_rate = 1.0; stable_playing_since_ms = 0;
                        snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[cur_quality_idx].label);
                        snprintf(toast_msg, sizeof(toast_msg), "جاري التبديل إلى %s...", playing_quality);
                        toast_until_ms = now_ms + 3000;
                        video_play_url_ex(active_qualities[cur_quality_idx].url, switch_resume_sec, VIDEO_STATE_SWITCHING_QUALITY);
                    }
                    pui_popup = PUI_POPUP_NONE;
                } else if (pui_popup == PUI_POPUP_SUBTITLES) {
                    int tc = sub_track_count > PUI_MAX_SUB_TRACKS ? PUI_MAX_SUB_TRACKS : sub_track_count;
                    int size_base = 1 + tc;
                    if (activate_popup_item == 0) {
                        g_subs.enabled = 0; settings_set_sub_enabled(0);
                        snprintf(toast_msg, sizeof(toast_msg), "الترجمة: متوقفة");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item >= 1 && activate_popup_item <= tc) {
                        int tidx = activate_popup_item - 1;
                        g_subs.enabled = 1; settings_set_sub_enabled(1);
                        if (active_sub_tracks[tidx].lang[0]) settings_set_preferred_sub_lang(active_sub_tracks[tidx].lang);
                        if (tidx != cur_sub_track_idx) {
                            if (api_trigger_subtitle_switch(active_sub_tracks[tidx].url, tidx))
                                snprintf(toast_msg, sizeof(toast_msg), "جاري تحميل الترجمة: %s", active_sub_tracks[tidx].label);
                            else
                                snprintf(toast_msg, sizeof(toast_msg), "تعذر تحميل الترجمة");
                            toast_until_ms = now_ms + 2500;
                        } else {
                            snprintf(toast_msg, sizeof(toast_msg), "الترجمة: مفعّلة");
                            toast_until_ms = now_ms + 2200;
                        }
                    } else if (activate_popup_item >= size_base && activate_popup_item < size_base + 3) {
                        g_subs.font_size_level = activate_popup_item - size_base;
                        settings_set_sub_size_level(g_subs.font_size_level);
                        snprintf(toast_msg, sizeof(toast_msg), "حجم الترجمة: %s", sub_size_label_ar(g_subs.font_size_level));
                        toast_until_ms = now_ms + 2200;
                    }
                } else if (pui_popup == PUI_POPUP_EPISODES && activate_popup_item < drawer_ep_count) {
                    pui_popup = PUI_POPUP_NONE;
                    if (strcmp(drawer_ep_items[activate_popup_item].id, playing_id) != 0) {
                        switch_ep_target = drawer_ep_items[activate_popup_item];
                        want_switch_ep = 1;
                    }
                } else if (pui_popup == PUI_POPUP_SETTINGS) {
                    if (activate_popup_item == 0) {
                        double nr = cycle_play_rate(cur_play_rate);
                        if (video_set_play_rate(nr)) {
                            cur_play_rate = nr;
                            snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل: %.2gx", nr);
                        } else {
                            cur_play_rate = 1.0;
                            snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل غير مدعومة لهذا الفيديو");
                        }
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 1) {
                        int ns = cycle_seek_step(ev_cfg.seek_step_sec);
                        settings_set_seek_step_sec(ns);
                        snprintf(toast_msg, sizeof(toast_msg), "خطوة التقديم: %d ثانية", ns);
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 2) {
                        int na = !ev_cfg.auto_play_next_episode;
                        settings_set_auto_play_next_episode(na);
                        snprintf(toast_msg, sizeof(toast_msg), "الحلقة التالية تلقائياً: %s", na ? "مفعّل" : "متوقف");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 3) {
                        int nm = (ev_cfg.video_scale_mode == 1) ? 0 : 1;
                        settings_set_video_scale_mode(nm);
                        video_set_scale_mode(nm);
                        snprintf(toast_msg, sizeof(toast_msg), "عرض الفيديو: %s", nm == 1 ? "ملء الشاشة (تكبير)" : "ملاءمة طبيعية");
                        toast_until_ms = now_ms + 2200;
                    }
                }
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
            }

            if (mode_player && want_retry && playing_id[0]) {
                VideoStatus vst_r;
                video_get_status(&vst_r);
                pending_resume_sec = vst_r.current_sec > 5.0 ? vst_r.current_sec : pending_resume_sec;
                prev_quality_idx = -1; cur_play_rate = 1.0;
                auto_recover_attempts = 0; stable_playing_since_ms = 0; pending_stream_recovering = 0;
                video_stop();
                api_trigger_stream_fetch(playing_id, playing_kind);
                snprintf(toast_msg, sizeof(toast_msg), "جاري إعادة الاتصال وتجديد رابط البث...");
                toast_until_ms = now_ms + 3000;
                bench_log("Retry requested -> refreshing stream URLs via API pool");
            }

            if (want_ui_retry && !mode_player) {
                if (active_screen == HUI_SCREEN_HOME) api_trigger_home_load();
                else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES)
                    api_trigger_categories_load();
                else if (active_screen == HUI_SCREEN_COLLECTION_GRID && col_id[0]) {
                    if (col_mode == COLLECTION_MODE_CATEGORY) {
                        api_trigger_category_grid_page(1, col_id, col_video_kind, col_sort_mode);
                    } else {
                        api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                    }
                } else if (active_screen == HUI_SCREEN_SEARCH && search_query[0])
                    api_trigger_search_page(search_query, search_filter, 1);
                else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    CatalogItem s_copy;
                    pthread_mutex_lock(&g_data.lock);
                    s_copy = g_data.series_detail.series;
                    pthread_mutex_unlock(&g_data.lock);
                    api_trigger_series_detail(&s_copy);
                }
            }

            if (((want_open_rec_detail && act_target.id[0]) ||
                 (want_open_col && req_col_id[0]) ||
                 (want_activate && act_target.id[0] && active_screen != HUI_SCREEN_SERIES_DETAIL)) &&
                !mode_player) {
                NavStackEntry cur;
                memset(&cur, 0, sizeof(cur));
                cur.screen = (int)active_screen;
                pthread_mutex_lock(&g_data.lock);
                cur.detail_item = g_data.series_detail.series;
                cur.sd_active_season_idx = g_data.series_detail.active_season_idx;
                pthread_mutex_unlock(&g_data.lock);
                cur.sd_zone = sd_zone; cur.sd_ep_sel = sd_ep_sel;
                cur.sd_staff_sel = sd_staff_sel; cur.sd_rec_sel = sd_rec_sel;
                cur.sd_season_scroll_x = sd_season_scroll_x; cur.sd_staff_scroll_x = sd_staff_scroll_x;
                cur.sd_rec_scroll_x = sd_rec_scroll_x; cur.sd_scroll_y = sd_scroll_y;
                cur.col_mode = (int)col_mode;
                snprintf(cur.col_id, sizeof(cur.col_id), "%s", col_id);
                snprintf(cur.col_title, sizeof(cur.col_title), "%s", col_title);
                cur.col_video_kind = col_video_kind;
                cur.col_sort_mode = (int)col_sort_mode;
                cur.col_sel = col_sel; cur.col_scroll_y = col_scroll_y;
                if (active_screen == HUI_SCREEN_MOVIES) {
                    cur.home_focus_row = movies_ui.stage_row; cur.home_scroll_y = movies_ui.sy.v;
                } else if (active_screen == HUI_SCREEN_SERIES) {
                    cur.home_focus_row = series_ui.stage_row; cur.home_scroll_y = series_ui.sy.v;
                } else {
                    cur.home_focus_row = home_stage_row; cur.home_scroll_y = home_sy.v;
                }
                cur.search_zone = search_zone; cur.search_sel = search_sel_idx;
                nav_stack_push(&nav_stack, &cur);
            }

            if (want_open_rec_detail && !mode_player && act_target.id[0]) {
                sort_dd_open = 0;
                active_screen = HUI_SCREEN_SERIES_DETAIL; sidebar_focused = 0;
                sd_zone = 1; sd_ep_sel = 0; sd_staff_sel = 0; sd_rec_sel = 0;
                sd_season_scroll_x = 0.0f; sd_staff_scroll_x = 0.0f; sd_rec_scroll_x = 0.0f; sd_scroll_y = 0.0f;
                api_trigger_series_detail(&act_target);
            }

            if (want_open_col && !mode_player && req_col_id[0]) {
                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                sort_dd_open = 0;
                col_mode = req_col_mode;
                snprintf(col_id, sizeof(col_id), "%s", req_col_id);
                snprintf(col_title, sizeof(col_title), "%s", req_col_title);
                col_video_kind = req_col_vk;
                col_sort_mode = req_col_sort;
                col_sel = 0; col_scroll_y = 0.0f;
                grid_zone = 0; grid_hdr_col = 0;
                active_screen = HUI_SCREEN_COLLECTION_GRID; sidebar_focused = 0;

                int used_inline = 0;
                if (col_mode == COLLECTION_MODE_FRANCHISE) {
                    pthread_mutex_lock(&g_data.lock);
                    int fidx = req_franchise_idx;
                    if (fidx < 0 || fidx >= g_data.collection_count) {
                        for (int k = 0; k < g_data.collection_count; k++) {
                            if (strcmp(g_data.collections[k].id, col_id) == 0) { fidx = k; break; }
                        }
                    }
                    if (fidx >= 0 && fidx < g_data.collection_count &&
                        g_data.collections[fidx].inline_items.count > 0) {
                        g_data.col_videos.seq++;
                        catalog_list_reset(&g_data.col_videos);
                        const CatalogList *src = &g_data.collections[fidx].inline_items;
                        for (int i = 0; i < src->count; i++) catalog_list_push_dedup(&g_data.col_videos, &src->items[i]);
                        g_data.col_videos.has_more = 0; g_data.col_videos.loading = 0;
                        app_data_bump_version(&g_data);
                        used_inline = 1;
                    }
                    pthread_mutex_unlock(&g_data.lock);
                }
                if (!used_inline) {
                    if (col_mode == COLLECTION_MODE_CATEGORY) {
                        api_trigger_category_grid_page(1, col_id, col_video_kind, col_sort_mode);
                    } else {
                        api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                    }
                }
            }

            if (want_nav_back && !mode_player) {
                sort_dd_open = 0;
                NavStackEntry prev;
                if (nav_stack_pop(&nav_stack, &prev)) {
                    active_screen = (HuiScreen)prev.screen; sidebar_focused = 0;
                    if (active_screen == HUI_SCREEN_SERIES_DETAIL && prev.detail_item.id[0]) {
                        sd_zone = 1; sd_ep_sel = prev.sd_ep_sel; sd_staff_sel = prev.sd_staff_sel;
                        sd_rec_sel = prev.sd_rec_sel; sd_season_scroll_x = prev.sd_season_scroll_x;
                        sd_staff_scroll_x = prev.sd_staff_scroll_x; sd_rec_scroll_x = prev.sd_rec_scroll_x;
                        sd_scroll_y = 0.0f;
                        api_trigger_series_detail(&prev.detail_item);
                        pthread_mutex_lock(&g_data.lock);
                        g_data.series_detail.active_season_idx = prev.sd_active_season_idx;
                        g_data.series_detail.ep_cache_valid = 0;
                        pthread_mutex_unlock(&g_data.lock);
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID && prev.col_id[0]) {
                        col_mode = (CollectionMode)prev.col_mode;
                        snprintf(col_id, sizeof(col_id), "%s", prev.col_id);
                        snprintf(col_title, sizeof(col_title), "%s", prev.col_title);
                        col_video_kind = (prev.col_video_kind == 2) ? 2 : 1;
                        col_sort_mode = (prev.col_sort_mode >= 0 && prev.col_sort_mode < SORT_MODE_COUNT)
                            ? (CatalogSortMode)prev.col_sort_mode : SORT_ADDED_DESC;
                        col_sel = prev.col_sel; col_scroll_y = prev.col_scroll_y;
                        grid_zone = 0; grid_hdr_col = 0;
                        int reused = 0;
                        if (col_mode == COLLECTION_MODE_FRANCHISE) {
                            pthread_mutex_lock(&g_data.lock);
                            for (int k = 0; k < g_data.collection_count; k++) {
                                if (strcmp(g_data.collections[k].id, col_id) == 0 &&
                                    g_data.collections[k].inline_items.count > 0) {
                                    g_data.col_videos.seq++;
                                    catalog_list_reset(&g_data.col_videos);
                                    const CatalogList *src = &g_data.collections[k].inline_items;
                                    for (int i = 0; i < src->count; i++) catalog_list_push_dedup(&g_data.col_videos, &src->items[i]);
                                    g_data.col_videos.has_more = 0; g_data.col_videos.loading = 0;
                                    app_data_bump_version(&g_data);
                                    reused = 1; break;
                                }
                            }
                            pthread_mutex_unlock(&g_data.lock);
                        }
                        if (!reused) {
                            if (col_mode == COLLECTION_MODE_CATEGORY) {
                                api_trigger_category_grid_page(1, col_id, col_video_kind, col_sort_mode);
                            } else {
                                api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_MOVIES) {
                        movies_ui.stage_row = prev.home_focus_row; movies_ui.ptr_hold = 0;
                        ui_tween_set(&movies_ui.sy, prev.home_scroll_y);
                    } else if (active_screen == HUI_SCREEN_SERIES) {
                        series_ui.stage_row = prev.home_focus_row; series_ui.ptr_hold = 0;
                        ui_tween_set(&series_ui.sy, prev.home_scroll_y);
                    } else {
                        home_stage_row = prev.home_focus_row; home_ptr_hold = 0;
                        ui_tween_set(&home_sy, prev.home_scroll_y);
                        search_zone = prev.search_zone; search_sel_idx = prev.search_sel;
                    }
                } else {
                    active_screen = HUI_SCREEN_HOME; sidebar_sel = 0; sidebar_focused = 0;
                }
            }

            if (mode_player && want_switch_ep && switch_ep_target.id[0]) {
                pending_play_item = switch_ep_target;
                pending_start_play = 1;
            }

            if (want_activate && !mode_player && act_target.id[0]) {
                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                sort_dd_open = 0;
                if (active_screen != HUI_SCREEN_SERIES_DETAIL) {
                    active_screen = HUI_SCREEN_SERIES_DETAIL; sidebar_focused = 0;
                    sd_zone = 1; sd_ep_sel = 0; sd_staff_sel = 0; sd_rec_sel = 0;
                    sd_season_scroll_x = 0.0f; sd_staff_scroll_x = 0.0f; sd_rec_scroll_x = 0.0f; sd_scroll_y = 0.0f;
                    api_trigger_series_detail(&act_target);
                } else {
                    pending_play_item = act_target;
                    pending_start_play = 1;
                }
            }

            /* Refresh NavSnap if a state-changing screen transition happened inside multi-event burst */
            if (want_nav_back || want_open_col || want_open_rec_detail || want_activate || want_exit_player || want_apply_sort) {
                take_nav_snap(&nav, active_screen, mode_player,
                              playing_is_series_ep, playing_series_id,
                              playing_season_num, playing_episode_num);
            }
            have_ev = SDL_PollEvent(&ev);
        }

        /* Unified Playback Launcher */
        if (pending_start_play && pending_play_item.id[0]) {
            pending_start_play = 0;
            player_timeline_dragging = 0;
            playing_accent_rgb = 0;
            if (mode_player && playing_id[0]) {
                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                video_stop();
            }

            pthread_mutex_lock(&g_data.lock);
            snprintf(playing_id, sizeof(playing_id), "%s", pending_play_item.id);
            if (pending_play_item.episode_num > 0) {
                int snum = pending_play_item.season_num > 0 ? pending_play_item.season_num : 1;
                snprintf(playing_title, sizeof(playing_title), "%.190s",
                         g_data.series_detail.series.title[0] ? g_data.series_detail.series.title : pending_play_item.title);
                snprintf(playing_ep_subtitle, sizeof(playing_ep_subtitle), "الموسم %d - الحلقة %d", snum, pending_play_item.episode_num);
                snprintf(playing_poster, sizeof(playing_poster), "%s",
                         pending_play_item.poster_url[0] ? pending_play_item.poster_url : g_data.series_detail.series.poster_url);
                snprintf(playing_year, sizeof(playing_year), "%s",
                         pending_play_item.year[0] ? pending_play_item.year : g_data.series_detail.series.year);
                playing_kind = 1; playing_is_series_ep = 1;
                snprintf(playing_series_id, sizeof(playing_series_id), "%s", g_data.series_detail.series.id);
                playing_season_num = snum; playing_episode_num = pending_play_item.episode_num;
            } else {
                snprintf(playing_title, sizeof(playing_title), "%s", pending_play_item.title);
                playing_ep_subtitle[0] = '\0';
                snprintf(playing_poster, sizeof(playing_poster), "%s", pending_play_item.poster_url);
                snprintf(playing_year, sizeof(playing_year), "%s", pending_play_item.year);
                playing_kind = (pending_play_item.kind == 2) ? 2 : 1;
                playing_is_series_ep = 0; playing_series_id[0] = '\0';
                playing_season_num = 0; playing_episode_num = 0;
            }
            g_data.play_req_seq++;
            g_data.sub_switch_seq++;
            g_data.active_has_intro_skipping = 0;
            g_data.active_intro_skip_count = 0;
            memset(g_data.active_intro_skips, 0, sizeof(g_data.active_intro_skips));
            pthread_mutex_unlock(&g_data.lock);

            ProgressEntry saved;
            pending_resume_sec = progress_get(playing_id, &saved) ? saved.current_sec : 0.0;

            playing_quality[0] = '\0'; playing_sub_lbl[0] = '\0';
            quality_count = 0; cur_quality_idx = 0; prev_quality_idx = -1;
            sub_track_count = 0; cur_sub_track_idx = -1;
            intro_dismissed_end = -1.0; next_ep_cancelled = 0; next_ep_auto_fired = 0;
            seek_accum_sec = 0; seek_accum_until_ms = 0; cur_play_rate = 1.0;
            auto_recover_attempts = 0; stable_playing_since_ms = 0; pending_stream_recovering = 0;
            pui_popup = PUI_POPUP_NONE; pui_popup_scroll_y = 0;
            pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1;
            g_subs.offset_sec = 0.0;
            subs_clear(&g_subs);

            g_play_pressed_ms = util_now_mono_ms();
            g_stream_api_ms = 0; g_sub_api_ms = 0; g_total_ttff_ms = 0;
            last_prog_save_ms = now_ms;
            osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
            mode_player = 1;
            last_sub_hash = UINT64_MAX;
            last_p_sec = -1;
            needs_redraw = 1;

            /* Safety Valve: shrink poster cache <= 144 & free frost_tex before uMS allocates 1080p/4K buffers */
            poster_cache_set_mode_player(1, playing_poster);

            api_trigger_stream_fetch(playing_id, playing_kind);
            api_trigger_subtitle_fetch(playing_id, playing_kind);
            bench_log("Play started -> parallel stream + subtitle fetch launched (uMS memory valve active)");
        }

        /* 2. Console Mode Adaptive GPU Poster Uploads + Idle Prefetching */
        if (!g_app_background) {
            int is_still = (!has_active_anim && (now_ms - last_input_ms) >= IDLE_PREFETCH_DELAY_MS);
            int upload_budget = is_still ? 12 : 3;
            if (poster_cache_upload_step(ren, upload_budget) > 0) {
                needs_redraw = 1;
            }
            if (!mode_player && is_still && (now_ms - last_idle_prefetch_ms) >= 350) {
                last_idle_prefetch_ms = now_ms;
                run_idle_prefetch(active_screen, home_stage_row, home_col, &movies_ui, &series_ui, &nav,
                                  col_scroll_y, search_scroll_y, now_ms);
            }
        }

        /* 2b. Handle arrived stream URLs & subtitles in player mode */
        if (mode_player) {
            int stream_arrived = 0;
            char stream_copy[2048] = "";
            AppSettings play_cfg;
            settings_get(&play_cfg);

            pthread_mutex_lock(&g_data.lock);
            if (g_data.stream_res.ready) {
                quality_count = g_data.stream_res.quality_count;
                if (quality_count > MAX_QUALITIES) quality_count = MAX_QUALITIES;
                for (int qi = 0; qi < quality_count; qi++) active_qualities[qi] = g_data.stream_res.qualities[qi];
                cur_quality_idx = 0;
                int matched_pref = 0;
                if (play_cfg.preferred_quality[0]) {
                    for (int qi = 0; qi < quality_count; qi++) {
                        if (strcasecmp(active_qualities[qi].label, play_cfg.preferred_quality) == 0) {
                            cur_quality_idx = qi; matched_pref = 1; break;
                        }
                    }
                }
                if (!matched_pref) {
                    for (int qi = 0; qi < quality_count; qi++) {
                        if (active_qualities[qi].height > 0 && active_qualities[qi].height <= 1080) {
                            cur_quality_idx = qi; break;
                        }
                    }
                }
                prev_quality_idx = -1;
                snprintf(stream_copy, sizeof(stream_copy), "%s", active_qualities[cur_quality_idx].url);
                snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[cur_quality_idx].label);
                g_stream_api_ms = g_data.stream_res.api_ms;
                g_data.stream_res.ready = 0;
                stream_arrived = 1;
            }
            pthread_mutex_unlock(&g_data.lock);

            if (stream_arrived) {
                VideoState init_st = pending_stream_recovering ? VIDEO_STATE_RECOVERING : VIDEO_STATE_LOADING;
                pending_stream_recovering = 0;
                char bmsg[180];
                snprintf(bmsg, sizeof(bmsg),
                         "Stream API ready in %ld ms (%s, %d qualities, resume=%.0fs) -> starting uMS",
                         g_stream_api_ms, playing_quality, quality_count, pending_resume_sec);
                bench_log(bmsg);
                video_play_url_ex(stream_copy, pending_resume_sec, init_st);
                needs_redraw = 1;
            }

            int sub_arrived = 0, is_sw = 0;
            unsigned char *sb = NULL;
            size_t sl = 0;
            pthread_mutex_lock(&g_data.lock);
            if (g_data.sub_res.ready) {
                is_sw = g_data.sub_res.is_switch;
                int sw_idx = g_data.sub_res.switch_track_idx;
                if (!is_sw) {
                    sub_track_count = g_data.sub_res.track_count;
                    if (sub_track_count > MAX_SUB_TRACKS) sub_track_count = MAX_SUB_TRACKS;
                    for (int si = 0; si < sub_track_count; si++) active_sub_tracks[si] = g_data.sub_res.tracks[si];
                    cur_sub_track_idx = (sub_track_count > 0) ? 0 : -1;
                    g_data.active_has_intro_skipping = g_data.sub_res.has_intro_skipping;
                    g_data.active_intro_skip_count = g_data.sub_res.intro_skip_count;
                    for (int ii = 0; ii < g_data.active_intro_skip_count && ii < MAX_INTRO_SKIPS; ii++)
                        g_data.active_intro_skips[ii] = g_data.sub_res.intro_skips[ii];
                } else if (sw_idx >= 0 && sw_idx < sub_track_count) {
                    cur_sub_track_idx = sw_idx;
                }
                if (cur_sub_track_idx >= 0 && cur_sub_track_idx < sub_track_count)
                    snprintf(playing_sub_lbl, sizeof(playing_sub_lbl), "%s", active_sub_tracks[cur_sub_track_idx].label);
                g_sub_api_ms = g_data.sub_res.fetch_ms;
                sb = g_data.sub_res.sub_bytes; sl = g_data.sub_res.sub_len;
                g_data.sub_res.sub_bytes = NULL; g_data.sub_res.sub_len = 0;
                g_data.sub_res.ready = 0; g_data.sub_res.is_switch = 0;
                sub_arrived = 1;
            }
            pthread_mutex_unlock(&g_data.lock);

            if (sub_arrived) {
                int cue_n = (sb && sl > 0) ? subs_load_bytes(&g_subs, sb, sl) : 0;
                free(sb);
                if (is_sw) {
                    snprintf(toast_msg, sizeof(toast_msg),
                             cue_n > 0 ? "تم تفعيل الترجمة: %s" : "تعذر تحميل ملف الترجمة", playing_sub_lbl);
                    toast_until_ms = now_ms + 2500;
                }
                last_sub_hash = UINT64_MAX;
                needs_redraw = 1;
            }
        }

        /* 3. Throttled /proc/self/status read + Safety Valve RSS guard + Async 5s progress save */
        int64_t mem_interval = (!mode_player && active_screen == HUI_SCREEN_SETTINGS) ? 500 : 2500;
        if (now_ms - mem_t0 >= mem_interval) {
            util_read_proc_memory(&g_rss_mb, &g_peak_mb);
            poster_cache_check_memory_pressure(g_rss_mb);
            mem_t0 = now_ms;
            if (!mode_player && active_screen == HUI_SCREEN_SETTINGS) needs_redraw = 1;
        }
        if (mode_player && now_ms - last_prog_save_ms >= 5000) {
            save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
            last_prog_save_ms = now_ms;
        }

        if (g_app_background && smoke_frames == 0) continue;

        video_poll_main_thread();

        /* 4. Render Frame (Demand Rendering: skip GPU work completely when screen is static!) */
        if (mode_player) {
            VideoStatus vst;
            video_get_status(&vst);

            /* Automatic Quality Switch Rollback */
            if (vst.state == VIDEO_STATE_PLAYING && prev_quality_idx >= 0) {
                prev_quality_idx = -1;
                settings_set_preferred_quality(playing_quality);
            } else if (vst.state == VIDEO_STATE_ERROR && prev_quality_idx >= 0 && prev_quality_idx < quality_count) {
                int fallback = prev_quality_idx;
                prev_quality_idx = -1; cur_quality_idx = fallback;
                cur_play_rate = 1.0; stable_playing_since_ms = 0;
                snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[fallback].label);
                snprintf(toast_msg, sizeof(toast_msg), "فشل تبديل الجودة — تم الرجوع تلقائياً إلى %s", playing_quality);
                toast_until_ms = now_ms + 3500;
                video_play_url_ex(active_qualities[fallback].url, switch_resume_sec, VIDEO_STATE_RECOVERING);
                video_get_status(&vst);
                needs_redraw = 1;
            }

            if (vst.state == VIDEO_STATE_PLAYING && !vst.has_error) {
                if (stable_playing_since_ms == 0) stable_playing_since_ms = now_ms;
                else if (now_ms - stable_playing_since_ms >= 5000) auto_recover_attempts = 0;
            } else if (vst.state != VIDEO_STATE_PAUSED && vst.state != VIDEO_STATE_SEEKING) {
                stable_playing_since_ms = 0;
            }

            /* Bounded single auto-recovery on expired stream URL */
            if (vst.state == VIDEO_STATE_ERROR && prev_quality_idx < 0 && auto_recover_attempts < 1 && playing_id[0]) {
                int can_auto = 0;
                pthread_mutex_lock(&g_data.lock);
                can_auto = (!g_data.stream_fetching && !g_data.stream_res.failed);
                pthread_mutex_unlock(&g_data.lock);
                if (can_auto) {
                    pending_resume_sec = vst.current_sec > 5.0 ? vst.current_sec : pending_resume_sec;
                    auto_recover_attempts++; stable_playing_since_ms = 0;
                    cur_play_rate = 1.0; pending_stream_recovering = 1;
                    video_stop();
                    api_trigger_stream_fetch(playing_id, playing_kind);
                    snprintf(toast_msg, sizeof(toast_msg), "انتهت صلاحية رابط البث — جاري التجديد تلقائياً...");
                    toast_until_ms = now_ms + 3000;
                    video_get_status(&vst);
                    needs_redraw = 1;
                }
            }

            if (vst.playing && g_total_ttff_ms == 0 && g_play_pressed_ms > 0) {
                g_total_ttff_ms = (long)(util_now_mono_ms() - g_play_pressed_ms);
                char bmsg[160];
                snprintf(bmsg, sizeof(bmsg), "TOTAL TTFF: %ld ms (StreamAPI=%ldms, uMSLoad=%ldms)",
                         g_total_ttff_ms, g_stream_api_ms, vst.load_completed_ms);
                bench_log(bmsg);
            }

            if (vst.play_rate_err_seq != last_play_rate_err_seq) {
                last_play_rate_err_seq = vst.play_rate_err_seq;
                cur_play_rate = 1.0;
                snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل غير مدعومة لهذا الفيديو");
                toast_until_ms = now_ms + 2500;
                needs_redraw = 1;
            }

            int sf_ren = 0, sfail_ren = 0, subf_ren = 0;
            char serr_ren[160] = "";
            int ren_has_prev_ep = 0, ren_has_next_ep = 0;
            CatalogItem ren_next_ep;
            memset(&ren_next_ep, 0, sizeof(ren_next_ep));
            pthread_mutex_lock(&g_data.lock);
            sf_ren = g_data.stream_fetching;
            sfail_ren = g_data.stream_res.failed;
            snprintf(serr_ren, sizeof(serr_ren), "%s", g_data.stream_res.err_msg);
            subf_ren = g_data.sub_fetching;
            if (playing_is_series_ep && playing_series_id[0] &&
                strcmp(g_data.series_detail.series.id, playing_series_id) == 0) {
                ren_has_prev_ep = series_detail_find_adjacent_episode(
                    &g_data.series_detail, playing_season_num, playing_episode_num, -1, NULL);
                ren_has_next_ep = series_detail_find_adjacent_episode(
                    &g_data.series_detail, playing_season_num, playing_episode_num, +1, &ren_next_ep);
            }
            pthread_mutex_unlock(&g_data.lock);

            AppSettings ren_cfg;
            settings_get(&ren_cfg);

            if (vst.state == VIDEO_STATE_ERROR || vst.has_error || sfail_ren || pui_popup != PUI_POPUP_NONE)
                player_timeline_dragging = 0;
            int show_osd = (now_ms < osd_until_ms) || sf_ren || vst.paused ||
                           vst.has_error || sfail_ren || !vst.playing ||
                           (pui_popup != PUI_POPUP_NONE) || player_timeline_dragging;
            int ren_show_next_ep = playing_is_series_ep && ren_cfg.auto_play_next_episode &&
                                   ren_has_next_ep && !next_ep_cancelled && !vst.paused &&
                                   pui_popup == PUI_POPUP_NONE && !vst.has_error && !sfail_ren &&
                                   ((vst.playing && vst.duration_sec > 30.0 &&
                                     (vst.duration_sec - vst.current_sec) <= 20.0) ||
                                    vst.state == VIDEO_STATE_COMPLETED);
            double ren_skip_end = 0.0;
            int ren_show_skip_intro = !ren_show_next_ep && vst.playing && !vst.has_error && !sfail_ren &&
                                      pui_popup == PUI_POPUP_NONE &&
                                      find_active_intro_skip(vst.current_sec, intro_dismissed_end, &ren_skip_end);

            int ren_next_cd = 0;
            char ren_next_lbl[96] = "";
            if (ren_show_next_ep) {
                ren_next_cd = (vst.state == VIDEO_STATE_COMPLETED) ? 0 : (int)ceil(vst.duration_sec - vst.current_sec);
                if (ren_next_cd < 0) ren_next_cd = 0;
                if (ren_next_cd > 20) ren_next_cd = 20;
                snprintf(ren_next_lbl, sizeof(ren_next_lbl), "الموسم %d - الحلقة %d",
                         ren_next_ep.season_num > 0 ? ren_next_ep.season_num : 1, ren_next_ep.episode_num);
                if ((ren_next_cd <= 0 || vst.state == VIDEO_STATE_COMPLETED) && !next_ep_auto_fired) {
                    next_ep_auto_fired = 1;
                    pending_play_item = ren_next_ep;
                    pending_start_play = 1;
                }
            }

            int show_toast = (toast_msg[0] != '\0' && now_ms < toast_until_ms);
            int show_seek_acc = (seek_accum_sec != 0 && now_ms < seek_accum_until_ms);
            uint64_t sub_hash = subs_active_hash(&g_subs, vst.current_sec);
            int p_spinner = (sf_ren || vst.state == VIDEO_STATE_LOADING || vst.state == VIDEO_STATE_BUFFERING ||
                             vst.state == VIDEO_STATE_SEEKING || vst.state == VIDEO_STATE_SWITCHING_QUALITY ||
                             vst.state == VIDEO_STATE_RECOVERING);

            /* Player Demand Rendering: when OSD is hidden & playing smoothly, only redraw when cue/state changes! */
            int cur_p_sec = (int)vst.current_sec;
            int osd_sec_tick = ((show_osd || ren_show_next_ep) && vst.playing && cur_p_sec != last_p_sec);
            has_active_anim = p_spinner;
            int must_draw_player = (needs_redraw || has_active_anim || smoke_frames > 0 ||
                                    osd_sec_tick ||
                                    sub_hash != last_sub_hash || show_osd != last_p_show_osd ||
                                    ren_show_skip_intro != last_p_skip || ren_show_next_ep != last_p_next ||
                                    (int)vst.state != last_p_state || show_toast != last_p_toast ||
                                    show_seek_acc != last_p_seek_acc);

            if (!must_draw_player) continue;

            last_sub_hash = sub_hash;
            last_p_show_osd = show_osd;
            last_p_skip = ren_show_skip_intro;
            last_p_next = ren_show_next_ep;
            last_p_state = (int)vst.state;
            last_p_toast = show_toast;
            last_p_seek_acc = show_seek_acc;
            last_p_sec = cur_p_sec;
            needs_redraw = 0;

            if (pui_zone == PUI_ZONE_CENTER) {
                int ren_min_col = (playing_is_series_ep && !ren_has_prev_ep) ? 1 : 0;
                int ren_max_col = playing_is_series_ep ? (ren_has_next_ep ? 4 : 3) : 2;
                if (pui_col < ren_min_col) pui_col = ren_min_col;
                if (pui_col > ren_max_col) pui_col = ren_max_col;
            }

            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
            SDL_RenderClear(ren);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

            if (vst.simulated) {
                SDL_Rect full = { 0, 0, 1920, 1080 };
                SDL_SetRenderDrawColor(ren, 12, 16, 26, 255);
                SDL_RenderFillRect(ren, &full);
            }

            subs_render(&g_subs, ren, te, vst.current_sec, show_osd);

            PlayerUiModel ui;
            memset(&ui, 0, sizeof(ui));
            ui.title = playing_title;
            ui.episode_subtitle = playing_is_series_ep ? playing_ep_subtitle : NULL;
            ui.quality_label = playing_quality;
            ui.sub_label = playing_sub_lbl;
            ui.vst = vst;
            if (player_timeline_dragging && vst.duration_sec > 5.0) ui.vst.current_sec = player_scrub_sec;
            ui.stream_fetching = sf_ren; ui.stream_failed = sfail_ren; ui.stream_err = serr_ren;
            ui.sub_fetching = subf_ren; ui.sub_enabled = g_subs.enabled;
            ui.sub_size_level = g_subs.font_size_level;
            ui.sub_cue_count = g_subs.count;
            ui.is_series_ep = playing_is_series_ep;
            ui.has_prev_ep = ren_has_prev_ep; ui.has_next_ep = ren_has_next_ep;
            ui.show_skip_intro = ren_show_skip_intro; ui.skip_intro_target_sec = ren_skip_end;
            ui.show_next_ep_card = ren_show_next_ep; ui.next_ep_countdown_sec = ren_next_cd;
            ui.next_ep_label = ren_next_lbl;
            ui.seek_step_sec = ren_cfg.seek_step_sec;
            ui.seek_accum_sec = seek_accum_sec; ui.show_seek_accum = show_seek_acc;
            ui.play_rate = cur_play_rate;
            ui.auto_play_next_episode = ren_cfg.auto_play_next_episode;
            ui.video_scale_mode = ren_cfg.video_scale_mode;
            ui.drawer_season_num = drawer_season_num; ui.drawer_season_idx = drawer_season_idx;
            ui.drawer_season_count = drawer_season_count;
            ui.ep_labels = drawer_ep_labels; ui.ep_nums = drawer_ep_nums;
            ui.ep_progress = drawer_ep_progress; ui.ep_count = drawer_ep_count; ui.cur_ep_idx = drawer_cur_ep_idx;
            ui.quality_count = quality_count; ui.cur_quality_idx = cur_quality_idx;
            for (int qi = 0; qi < quality_count && qi < PUI_MAX_QUALITIES; qi++) ui.quality_labels[qi] = active_qualities[qi].label;
            ui.sub_track_count = sub_track_count; ui.cur_sub_track_idx = cur_sub_track_idx;
            for (int si = 0; si < sub_track_count && si < PUI_MAX_SUB_TRACKS; si++) ui.sub_track_labels[si] = active_sub_tracks[si].label;
            ui.show_osd = show_osd;
            ui.total_ttff_ms = g_total_ttff_ms; ui.rss_mb = g_rss_mb; ui.fps = g_fps;
            ui.win_w = win_w; ui.win_h = win_h; ui.out_w = out_w; ui.out_h = out_h;
            ui.focus_zone = pui_zone; ui.focus_col = pui_col;
            ui.popup = pui_popup; ui.popup_sel = pui_popup_sel; ui.popup_scroll_y = pui_popup_scroll_y;
            ui.toast_msg = toast_msg; ui.show_toast = show_toast;
            if (playing_accent_rgb == 0 && playing_poster[0]) {
                poster_cache_get_or_queue(playing_poster, 3, now_ms, NULL, NULL, &playing_accent_rgb, NULL);
            }
            ui.accent_rgb = playing_accent_rgb;
            ui.now_ms = now_ms;
            pui_render(ren, te, &ui);
        } else {
            /* Non-player Demand Rendering: skip entirely when nothing changed or animated */
            int fading_posters = poster_cache_has_fading(now_ms);
            if (!needs_redraw && !has_active_anim && !fading_posters && smoke_frames == 0) {
                continue;
            }
            needs_redraw = 0;
            int anim_on = 0;

            anim_on |= ui_tween_tick(&tb_pill_x, dt);
            ui_tween_to(&tb_set_k,
                        ((sidebar_focused && sidebar_sel == 4) || active_screen == HUI_SCREEN_SETTINGS) ? 1.0f : 0.0f,
                        0.22f, UI_EASE_OUT);
            anim_on |= ui_tween_tick(&tb_set_k, dt);
            anim_on |= ui_nudge_tick(&tb_nudge, dt);
            anim_on |= ui_nudge_tick(&home_nudge, dt);
            anim_on |= ui_nudge_tick(&movies_ui.nudge, dt);
            anim_on |= ui_nudge_tick(&series_ui.nudge, dt);

            HuiModel hm;
            memset(&hm, 0, sizeof(hm));
            hm.active_screen = active_screen;
            hm.sidebar_focused = sidebar_focused;
            hm.sidebar_sel = sidebar_sel;
            hm.topbar_pill_x = tb_pill_x.v;
            ui_fx_stretch(&tb_pill_x, &hm.topbar_pill_sx, &hm.topbar_pill_sy);
            ui_nudge_offset(&tb_nudge, &hm.topbar_nudge_x, &hm.topbar_nudge_y);
            hm.topbar_squish = ui_nudge_squish(&tb_nudge);
            hm.topbar_settings_k = tb_set_k.v;

            char herr[256] = "", gerr[256] = "", serr[256] = "", sderr[256] = "";
            char sd_story_snap[1024] = "", sd_genres_snap[192] = "", sd_actors_snap[256] = "";
            char sd_age_snap[32] = "", sd_lang_snap[64] = "", sd_play_lbl_snap[64] = "";
            StaffMember sd_staff_snap[MAX_STAFF_MEMBERS];
            int sd_staff_cnt = 0;
            char group_titles[MAX_HOME_GROUPS][128];
            char cat_titles[MAX_BROWSE_CATS][128];
            CatalogItem sd_series_snap;
            memset(&sd_series_snap, 0, sizeof(sd_series_snap));
            int sd_seasons_snap[MAX_SERIES_SEASONS];
            int sd_season_cnt = 0, sd_active_sidx = 0;
            int cw_saved_cnt = 0;
            char active_unfold_story[512] = "";
            HuiCardView *active_story_view = NULL;
            int active_unfold_has_summary = 0;

            /* Track visible ranges per Unfold row so poster binding runs OUTSIDE g_data.lock */
            struct { ViewBuf *vb; int row_idx; int vlo; int vhi; int foc; int prio; } home_bind[HUI_MAX_HOME_ROWS];
            int home_bind_n = 0;
            HuiCardView *home_row_views_w[HUI_MAX_HOME_ROWS];
            memset(home_row_views_w, 0, sizeof(home_row_views_w));

            int grid_vlo = 0, grid_vhi = -1;
            int srch_vlo = 0, srch_vhi = -1;
            int rec_vlo = 0, rec_vhi = -1;

            pthread_mutex_lock(&g_data.lock);
            cw_saved_cnt = g_data.cw.count;

            if (active_screen == HUI_SCREEN_HOME) {
                hm.home_loading = (g_data.home_state == 0);
                hm.home_failed = (g_data.home_state < 0);
                snprintf(herr, sizeof(herr), "%s", g_data.home_error);
                hm.home_error = herr;

                int rcount = 0;
                if (g_data.cw.count > 0 && rcount < HUI_MAX_HOME_ROWS) {
                    int n = sync_cached_view_locked(&cv_cw, &g_data.cw, cur_data_ver, cur_prog_gen, 1);
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &cv_cw.vb, rcount, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    hm.home_rows[rcount] = (HuiRowView){ "متابعة المشاهدة", cv_cw.vb.views, n, 1, 0, 0, NULL, 0 };
                    home_row_views_w[rcount] = cv_cw.vb.views;
                    rcount++;
                }
                if (g_data.hero.count > 0 && rcount < HUI_MAX_HOME_ROWS) {
                    int n = sync_cached_view_locked(&cv_hero, &g_data.hero, cur_data_ver, cur_prog_gen, 0);
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &cv_hero.vb, rcount, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    hm.home_rows[rcount] = (HuiRowView){ "أحدث الأعمال", cv_hero.vb.views, n, 0, 0, 0, NULL, 0 };
                    home_row_views_w[rcount] = cv_hero.vb.views;
                    rcount++;
                }
                if (g_data.newly_added.count > 0 && rcount < HUI_MAX_HOME_ROWS) {
                    int n = sync_cached_view_locked(&cv_newly, &g_data.newly_added, cur_data_ver, cur_prog_gen, 0);
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &cv_newly.vb, rcount, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    hm.home_rows[rcount] = (HuiRowView){ "الإصدارات الجديدة", cv_newly.vb.views, n, 0, 0, 0, NULL, 0 };
                    home_row_views_w[rcount] = cv_newly.vb.views;
                    rcount++;
                }
                for (int gi = 0; gi < g_data.home_group_count && rcount < HUI_MAX_HOME_ROWS; gi++) {
                    if (g_data.home_groups[gi].list.count == 0) continue;
                    snprintf(group_titles[gi], sizeof(group_titles[gi]), "%s", g_data.home_groups[gi].title);
                    int n = sync_cached_view_locked(&cv_groups[gi], &g_data.home_groups[gi].list, cur_data_ver, cur_prog_gen, 0);
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &cv_groups[gi].vb, rcount, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    int hmore = (g_data.home_groups[gi].has_pagination && g_data.home_groups[gi].id[0]) ? 1 : 0;
                    hm.home_rows[rcount] = (HuiRowView){ group_titles[gi], cv_groups[gi].vb.views, n, 0, hmore, 0, NULL, 0 };
                    home_row_views_w[rcount] = cv_groups[gi].vb.views;
                    rcount++;
                }
                if (g_data.collection_count > 0 && rcount < HUI_MAX_HOME_ROWS &&
                    viewbuf_ensure(&vb_franchises, g_data.collection_count)) {
                    int n = g_data.collection_count;
                    vb_franchises.count = n;
                    for (int ci = 0; ci < n; ci++) {
                        memset(&vb_franchises.items[ci], 0, sizeof(CatalogItem));
                        snprintf(vb_franchises.items[ci].id, sizeof(vb_franchises.items[ci].id), "%.31s", g_data.collections[ci].id);
                        snprintf(vb_franchises.items[ci].title, sizeof(vb_franchises.items[ci].title), "%.127s", g_data.collections[ci].title);
                        snprintf(vb_franchises.items[ci].poster_url, sizeof(vb_franchises.items[ci].poster_url), "%.511s", g_data.collections[ci].poster_url);
                        vb_franchises.items[ci].kind = 3;
                        vb_franchises.views[ci] = (HuiCardView){
                            .id = vb_franchises.items[ci].id, .title = vb_franchises.items[ci].title,
                            .year = "", .stars = "", .kind = 3, .tex_alpha = 255
                        };
                    }
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &vb_franchises, rcount, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    hm.home_rows[rcount] = (HuiRowView){ "السلاسل والمجموعات", vb_franchises.views, n, 0, 0, 0, NULL, 0 };
                    home_row_views_w[rcount] = vb_franchises.views;
                    rcount++;
                }
                hm.home_row_count = rcount;
                if (rcount > 0) {
                    int sr = home_stage_row < 0 ? 0 : (home_stage_row >= rcount ? rcount - 1 : home_stage_row);
                    int sc = home_col[sr] < 0 ? 0 : (home_col[sr] >= hm.home_rows[sr].count ? hm.home_rows[sr].count - 1 : home_col[sr]);
                    if (sc >= 0 && home_row_views_w[sr] && home_row_views_w[sr][sc].kind != 3 &&
                        home_row_views_w[sr][sc].id && home_row_views_w[sr][sc].id[0]) {
                        const char *st_ptr = NULL;
                        int dur_v = 0;
                        if (api_summary_lookup_locked(&g_data, home_row_views_w[sr][sc].id, &st_ptr, &dur_v)) {
                            active_unfold_has_summary = 1;
                            if (st_ptr && st_ptr[0]) {
                                snprintf(active_unfold_story, sizeof(active_unfold_story), "%s", st_ptr);
                                home_row_views_w[sr][sc].story = active_unfold_story;
                                active_story_view = &home_row_views_w[sr][sc];
                            }
                            if (dur_v > 0) home_row_views_w[sr][sc].duration_min = dur_v;
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                const BrowseTabData *tab = (active_screen == HUI_SCREEN_SERIES) ? &g_data.series_tab : &g_data.movies_tab;
                hm.home_loading = (g_data.cats_state == 0);
                hm.home_failed = (g_data.cats_state < 0);
                snprintf(herr, sizeof(herr), "%s", g_data.cats_error);
                hm.home_error = herr;

                int rcount = 0;
                for (int ci = 0; ci < tab->row_count && rcount < HUI_MAX_HOME_ROWS; ci++) {
                    const CategoryRowData *cr = &tab->rows[ci];
                    if (cr->loaded && !cr->loading && cr->list.count == 0) continue;
                    snprintf(cat_titles[ci], sizeof(cat_titles[ci]), "%s", cr->title);
                    int n = sync_cached_view_locked(&bui->cv_rows[ci], &cr->list, cur_data_ver, cur_prog_gen, 0);
                    if (n > 0) {
                        int vis = (rcount >= bui->stage_row - 1 && rcount <= bui->stage_row + 2);
                        int vlo = 999999, vhi = -1;
                        calc_home_row_vis_range(vis, rcount == bui->stage_row, bui->sx[rcount].v, bui->col[rcount], n, &vlo, &vhi);
                        home_bind[home_bind_n++] = (typeof(home_bind[0])){ &bui->cv_rows[ci].vb, rcount, vlo, vhi, (rcount == bui->stage_row) ? bui->col[rcount] : -1, (rcount <= bui->stage_row + 1 && rcount >= bui->stage_row) ? 2 : 1 };
                    }
                    int has_actions = (n > 0) ? 1 : 0;
                    hm.home_rows[rcount] = (HuiRowView){
                        cat_titles[ci],
                        (n > 0) ? bui->cv_rows[ci].vb.views : NULL,
                        n,
                        0,
                        has_actions,
                        has_actions,
                        catalog_sort_short_label_ar(cr->sort),
                        cr->loading || (!cr->loaded && n == 0)
                    };
                    home_row_views_w[rcount] = (n > 0) ? bui->cv_rows[ci].vb.views : NULL;
                    rcount++;
                }
                hm.home_row_count = rcount;
                if (rcount > 0) {
                    int sr = bui->stage_row < 0 ? 0 : (bui->stage_row >= rcount ? rcount - 1 : bui->stage_row);
                    int sc = bui->col[sr];
                    if (sc >= 0 && sc < hm.home_rows[sr].count && home_row_views_w[sr] &&
                        home_row_views_w[sr][sc].id && home_row_views_w[sr][sc].id[0]) {
                        const char *st_ptr = NULL;
                        int dur_v = 0;
                        if (api_summary_lookup_locked(&g_data, home_row_views_w[sr][sc].id, &st_ptr, &dur_v)) {
                            active_unfold_has_summary = 1;
                            if (st_ptr && st_ptr[0]) {
                                snprintf(active_unfold_story, sizeof(active_unfold_story), "%s", st_ptr);
                                home_row_views_w[sr][sc].story = active_unfold_story;
                                active_story_view = &home_row_views_w[sr][sc];
                            }
                            if (dur_v > 0) home_row_views_w[sr][sc].duration_min = dur_v;
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                int vis_row = (int)(col_scroll_y / 482.0f);
                if (vis_row < 0) vis_row = 0;
                grid_vlo = (vis_row > 1 ? vis_row - 1 : 0) * 5;
                grid_vhi = (vis_row + 4) * 5 - 1;
                int n = sync_cached_view_locked(&cv_grid, &g_data.col_videos, cur_data_ver, cur_prog_gen, 0);
                hm.grid_title = col_title; hm.grid_show_back = 1;
                hm.grid_show_sort = (col_mode == COLLECTION_MODE_CATEGORY) ? 1 : 0;
                hm.grid_sort_label = catalog_sort_short_label_ar(col_sort_mode);
                hm.grid_zone = grid_zone;
                hm.grid_hdr_col = grid_hdr_col;
                hm.grid_items = cv_grid.vb.views; hm.grid_count = n;
                hm.grid_loading = g_data.col_videos.loading;
                hm.grid_has_more = g_data.col_videos.has_more;
                hm.grid_failed = g_data.col_videos.failed;
                snprintf(gerr, sizeof(gerr), "%s", g_data.col_videos.err_msg);
                hm.grid_error = gerr;
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                int vis_row = (int)(search_scroll_y / 482.0f);
                if (vis_row < 0) vis_row = 0;
                srch_vlo = (vis_row > 1 ? vis_row - 1 : 0) * 5;
                srch_vhi = (vis_row + 4) * 5 - 1;
                int n = sync_cached_view_locked(&cv_search, &g_data.search_list, cur_data_ver, cur_prog_gen, 0);
                hm.search_results = cv_search.vb.views; hm.search_count = n;
                hm.search_loading = g_data.search_list.loading;
                hm.search_has_more = g_data.search_list.has_more;
                hm.search_failed = g_data.search_list.failed;
                snprintf(serr, sizeof(serr), "%s", g_data.search_list.err_msg);
                hm.search_error = serr;
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                SeriesDetailState *sd = &g_data.series_detail;
                sd_series_snap = sd->series;
                snprintf(sd_story_snap, sizeof(sd_story_snap), "%s", sd->story);
                snprintf(sd_genres_snap, sizeof(sd_genres_snap), "%s", sd->genres);
                snprintf(sd_actors_snap, sizeof(sd_actors_snap), "%s", sd->actors);
                snprintf(sd_age_snap, sizeof(sd_age_snap), "%s", sd->age_rating);
                snprintf(sd_lang_snap, sizeof(sd_lang_snap), "%s", sd->language);
                hm.sd_story = sd_story_snap; hm.sd_genres = sd_genres_snap;
                hm.sd_actors = sd_actors_snap; hm.sd_age_rating = sd_age_snap; hm.sd_language = sd_lang_snap;
                sd_staff_cnt = sd->staff_count > MAX_STAFF_MEMBERS ? MAX_STAFF_MEMBERS : sd->staff_count;
                for (int si = 0; si < sd_staff_cnt; si++) sd_staff_snap[si] = sd->staff[si];
                hm.sd_staff = sd_staff_snap; hm.sd_staff_count = sd_staff_cnt;

                int rec_n = sync_cached_view_locked(&cv_sd_recs, &sd->recommendations, cur_data_ver, cur_prog_gen, 0);
                rec_vlo = sd_rec_sel - 2; rec_vhi = sd_rec_sel + 8;
                hm.sd_recs = cv_sd_recs.vb.views; hm.sd_rec_count = rec_n;
                hm.sd_rec_loading = sd->recommendations.loading;
                hm.sd_duration_min = sd->duration_min; hm.sd_info_loading = sd->info_loading;

                int res_pct = 0;
                pick_detail_play_target_locked(NULL, sd_play_lbl_snap, sizeof(sd_play_lbl_snap), &res_pct);
                hm.sd_play_label = sd_play_lbl_snap; hm.sd_resume_percent = res_pct;

                sd_season_cnt = sd->season_count > MAX_SERIES_SEASONS ? MAX_SERIES_SEASONS : sd->season_count;
                for (int si = 0; si < sd_season_cnt; si++) sd_seasons_snap[si] = sd->seasons[si];
                sd_active_sidx = sd->active_season_idx;

                const int *ep_indices = NULL;
                int ep_n = series_detail_get_cached_episodes(sd, &ep_indices);
                if (ep_n > 0 && ep_indices && viewbuf_ensure(&vb_sd_eps, ep_n)) {
                    for (int ei = 0; ei < ep_n; ei++) {
                        vb_sd_eps.items[ei] = sd->episodes.items[ep_indices[ei]];
                        ProgressEntry pe;
                        int pct = progress_get(vb_sd_eps.items[ei].id, &pe) ? pe.percent : 0;
                        vb_sd_eps.views[ei] = (HuiCardView){
                            .id = vb_sd_eps.items[ei].id, .title = vb_sd_eps.items[ei].title,
                            .year = vb_sd_eps.items[ei].year, .stars = vb_sd_eps.items[ei].stars,
                            .kind = vb_sd_eps.items[ei].kind, .season_num = vb_sd_eps.items[ei].season_num,
                            .episode_num = vb_sd_eps.items[ei].episode_num, .progress_percent = pct
                        };
                    }
                    hm.sd_episodes = vb_sd_eps.views; hm.sd_episode_count = ep_n;
                }
                hm.sd_seasons = sd_seasons_snap; hm.sd_season_count = sd_season_cnt;
                hm.sd_active_season_idx = sd_active_sidx;
                hm.sd_loading = sd->episodes.loading; hm.sd_failed = sd->episodes.failed;
                snprintf(sderr, sizeof(sderr), "%s", sd->episodes.err_msg);
                hm.sd_error = sderr;
            }
            pthread_mutex_unlock(&g_data.lock);

            /* Tick Unfold clamping & tweens BEFORE binding posters to remove 1-frame lag */
            if (active_screen == HUI_SCREEN_HOME) {
                if (hm.home_row_count > 0) {
                    if (home_stage_row < 0) home_stage_row = 0;
                    if (home_stage_row >= hm.home_row_count) home_stage_row = hm.home_row_count - 1;
                } else home_stage_row = 0;
                hm.home_stage_row = home_stage_row;
                hm.home_focus_row = home_ptr_hold ? home_ptr_row : home_stage_row;
                hm.home_ptr_hold = home_ptr_hold; hm.home_ptr_row = home_ptr_row; hm.home_ptr_col = home_ptr_col;

                float ty_home = hui_home_target_scroll_y(&hm);
                ui_tween_to(&home_sy, ty_home, UF_T_ROW, UI_EASE_EMPH);
                anim_on |= ui_tween_tick(&home_sy, dt);
                hm.home_scroll_y = home_sy.v;
                ui_nudge_offset(&home_nudge, &hm.home_nudge_x, &hm.home_nudge_y);

                for (int ri = 0; ri < hm.home_row_count && ri < HUI_MAX_HOME_ROWS; ri++) {
                    int rc = hm.home_rows[ri].count + (hm.home_rows[ri].has_more ? 1 : 0);
                    if (home_col[ri] < 0) home_col[ri] = 0;
                    if (rc > 0 && home_col[ri] >= rc) home_col[ri] = rc - 1;
                    int is_stage = (ri == home_stage_row);
                    ui_tween_to(&home_uk[ri], is_stage ? 1.0f : 0.0f, UF_T_ROW, UI_EASE_EMPH);
                    ui_tween_to(&home_fc[ri], (float)home_col[ri], UF_T_COL, UI_EASE_EMPH);
                    ui_tween_to(&home_sx[ri], hui_unfold_target_row_scroll_x(home_col[ri], rc, is_stage), UF_T_COL, UI_EASE_EMPH);
                    anim_on |= ui_tween_tick(&home_uk[ri], dt);
                    anim_on |= ui_tween_tick(&home_fc[ri], dt);
                    anim_on |= ui_tween_tick(&home_sx[ri], dt);
                    hm.home_col[ri] = home_col[ri];
                    hm.home_row_uk[ri] = home_uk[ri].v;
                    hm.home_row_fc[ri] = home_fc[ri].v;
                    hm.home_row_scroll[ri] = home_sx[ri].v;
                }
            } else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                if (hm.home_row_count > 0) {
                    if (bui->stage_row < 0) bui->stage_row = 0;
                    if (bui->stage_row >= hm.home_row_count) bui->stage_row = hm.home_row_count - 1;
                } else bui->stage_row = 0;
                hm.home_stage_row = bui->stage_row;
                hm.home_focus_row = bui->ptr_hold ? bui->ptr_row : bui->stage_row;
                hm.home_ptr_hold = bui->ptr_hold; hm.home_ptr_row = bui->ptr_row; hm.home_ptr_col = bui->ptr_col;

                float ty_tab = hui_home_target_scroll_y(&hm);
                ui_tween_to(&bui->sy, ty_tab, UF_T_ROW, UI_EASE_EMPH);
                anim_on |= ui_tween_tick(&bui->sy, dt);
                hm.home_scroll_y = bui->sy.v;
                ui_nudge_offset(&bui->nudge, &hm.home_nudge_x, &hm.home_nudge_y);

                for (int ri = 0; ri < hm.home_row_count && ri < HUI_MAX_HOME_ROWS; ri++) {
                    int rc = hm.home_rows[ri].count + ((hm.home_rows[ri].has_more || hm.home_rows[ri].has_sort) ? 1 : 0);
                    if (bui->col[ri] < 0) bui->col[ri] = 0;
                    if (rc > 0 && bui->col[ri] >= rc) bui->col[ri] = rc - 1;
                    int is_stage = (ri == bui->stage_row);
                    ui_tween_to(&bui->uk[ri], is_stage ? 1.0f : 0.0f, UF_T_ROW, UI_EASE_EMPH);
                    ui_tween_to(&bui->fc[ri], (float)bui->col[ri], UF_T_COL, UI_EASE_EMPH);
                    ui_tween_to(&bui->sx[ri], hui_unfold_target_row_scroll_x(bui->col[ri], rc, is_stage), UF_T_COL, UI_EASE_EMPH);
                    anim_on |= ui_tween_tick(&bui->uk[ri], dt);
                    anim_on |= ui_tween_tick(&bui->fc[ri], dt);
                    anim_on |= ui_tween_tick(&bui->sx[ri], dt);
                    hm.home_col[ri] = bui->col[ri];
                    hm.home_row_uk[ri] = bui->uk[ri].v;
                    hm.home_row_fc[ri] = bui->fc[ri].v;
                    hm.home_row_scroll[ri] = bui->sx[ri].v;
                }
                if (hm.home_row_count > 0) {
                    int sr = bui->stage_row;
                    if (!hm.home_rows[sr].has_sort || bui->col[sr] != hm.home_rows[sr].count) {
                        bui->action_sub = 0;
                    }
                    hm.home_action_sub = bui->action_sub;
                } else {
                    bui->action_sub = 0;
                    hm.home_action_sub = 0;
                }
                if (sort_dd_open && sort_dd_context == 1 && hm.home_row_count > 0) {
                    SDL_Rect tile_a = hui_unfold_card_rect(&hm, bui->stage_row, bui->col[bui->stage_row]);
                    SDL_Rect live_a = hui_unfold_merged_sort_rect(tile_a);
                    if (live_a.w <= 0 || live_a.h <= 0) live_a = tile_a;
                    if (live_a.w > 0 && live_a.h > 0) sort_dd_anchor = live_a;
                }
            }

            /* Bind posters OUTSIDE g_data.lock using O(1) poster_cache hash table */
            poster_cache_next_frame();
            if (active_screen == HUI_SCREEN_HOME) {
                for (int b = 0; b < home_bind_n; b++) {
                    int ridx = home_bind[b].row_idx;
                    int vlo = home_bind[b].vlo, vhi = home_bind[b].vhi;
                    calc_home_row_vis_range(ridx >= home_stage_row - 1 && ridx <= home_stage_row + 2,
                                            ridx == home_stage_row, home_sx[ridx].v, home_col[ridx],
                                            home_bind[b].vb->count, &vlo, &vhi);
                    bind_viewbuf_posters(home_bind[b].vb, vlo, vhi,
                                         home_bind[b].foc, home_bind[b].prio, now_ms);
                }
            } else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                for (int b = 0; b < home_bind_n; b++) {
                    int ridx = home_bind[b].row_idx;
                    int vlo = home_bind[b].vlo, vhi = home_bind[b].vhi;
                    calc_home_row_vis_range(ridx >= bui->stage_row - 1 && ridx <= bui->stage_row + 2,
                                            ridx == bui->stage_row, bui->sx[ridx].v, bui->col[ridx],
                                            home_bind[b].vb->count, &vlo, &vhi);
                    bind_viewbuf_posters(home_bind[b].vb, vlo, vhi,
                                         home_bind[b].foc, home_bind[b].prio, now_ms);
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                bind_viewbuf_posters(&cv_grid.vb, grid_vlo, grid_vhi, col_sel, 2, now_ms);
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                bind_viewbuf_posters(&cv_search.vb, srch_vlo, srch_vhi, search_sel_idx, 2, now_ms);
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                SDL_Texture *stex = NULL, *sfrost = NULL;
                uint32_t sacc = 0;
                Uint8 salpha = 255;
                poster_cache_get_or_queue(sd_series_snap.poster_url, 3, now_ms, &stex, &sfrost, &sacc, &salpha);
                hm.sd_series = (HuiCardView){
                    .id = sd_series_snap.id, .title = sd_series_snap.title,
                    .year = sd_series_snap.year, .stars = sd_series_snap.stars, .kind = sd_series_snap.kind,
                    .tex = stex, .frost_tex = sfrost, .accent_rgb = sacc, .tex_alpha = salpha
                };
                bind_viewbuf_posters(&cv_sd_recs.vb, rec_vlo, rec_vhi, sd_rec_sel, 2, now_ms);
            }

            /* Tick screen tweens / smooth scrolls and record whether animations remain active */
            uint32_t target_accent = 0;
            float k22 = 1.0f - powf(0.78f, dt * 60.0f);
            float k24 = 1.0f - powf(0.76f, dt * 60.0f);
            if (active_screen == HUI_SCREEN_HOME) {
                int amb_r = (home_ptr_hold && home_ptr_row >= 0 && home_ptr_row < hm.home_row_count) ? home_ptr_row : home_stage_row;
                int amb_c = (home_ptr_hold && home_ptr_row >= 0 && home_ptr_row < hm.home_row_count)
                    ? home_ptr_col : ((amb_r >= 0 && amb_r < HUI_MAX_HOME_ROWS) ? home_col[amb_r] : 0);
                if (amb_r >= 0 && amb_r < hm.home_row_count && amb_c >= 0 && amb_c < hm.home_rows[amb_r].count && hm.home_rows[amb_r].items)
                    target_accent = hm.home_rows[amb_r].items[amb_c].accent_rgb;

                if (!active_unfold_has_summary && home_stage_row >= 0 && home_stage_row < hm.home_row_count) {
                    int sc = home_col[home_stage_row];
                    if (sc >= 0 && sc < hm.home_rows[home_stage_row].count && hm.home_rows[home_stage_row].items) {
                        const HuiCardView *fcv = &hm.home_rows[home_stage_row].items[sc];
                        if (fcv->kind != 3 && fcv->id && fcv->id[0] && strcmp(pending_summary_id, fcv->id) != 0) {
                            snprintf(pending_summary_id, sizeof(pending_summary_id), "%s", fcv->id);
                            pending_summary_at_ms = now_ms + 250;
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_MOVIES || active_screen == HUI_SCREEN_SERIES) {
                BrowseTabUi *bui = (active_screen == HUI_SCREEN_SERIES) ? &series_ui : &movies_ui;
                int amb_r = (bui->ptr_hold && bui->ptr_row >= 0 && bui->ptr_row < hm.home_row_count) ? bui->ptr_row : bui->stage_row;
                int amb_c = (bui->ptr_hold && bui->ptr_row >= 0 && bui->ptr_row < hm.home_row_count)
                    ? bui->ptr_col : ((amb_r >= 0 && amb_r < MAX_BROWSE_CATS) ? bui->col[amb_r] : 0);
                if (amb_r >= 0 && amb_r < hm.home_row_count && amb_c >= 0 && amb_c < hm.home_rows[amb_r].count && hm.home_rows[amb_r].items)
                    target_accent = hm.home_rows[amb_r].items[amb_c].accent_rgb;

                if (!active_unfold_has_summary && bui->stage_row >= 0 && bui->stage_row < hm.home_row_count) {
                    int sc = bui->col[bui->stage_row];
                    if (sc >= 0 && sc < hm.home_rows[bui->stage_row].count && hm.home_rows[bui->stage_row].items) {
                        const HuiCardView *fcv = &hm.home_rows[bui->stage_row].items[sc];
                        if (fcv->id && fcv->id[0] && strcmp(pending_summary_id, fcv->id) != 0) {
                            snprintf(pending_summary_id, sizeof(pending_summary_id), "%s", fcv->id);
                            pending_summary_at_ms = now_ms + 250;
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                if (col_sel >= hm.grid_count && hm.grid_count > 0) col_sel = hm.grid_count - 1;
                float ty = (grid_zone == 0) ? hui_browse_target_scroll_y(col_sel, 202) : 0.0f;
                if (fabsf(ty - col_scroll_y) >= 0.5f) { col_scroll_y += (ty - col_scroll_y) * k22; anim_on = 1; }
                else col_scroll_y = ty;
                hm.grid_sel_idx = col_sel; hm.grid_scroll_y = col_scroll_y;
                if (col_sel >= 0 && col_sel < hm.grid_count && hm.grid_items) target_accent = hm.grid_items[col_sel].accent_rgb;
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                if (search_sel_idx >= hm.search_count && hm.search_count > 0) search_sel_idx = hm.search_count - 1;
                float ty_srch = (search_zone == 2) ? hui_search_target_scroll_y(search_sel_idx) : 0.0f;
                if (fabsf(ty_srch - search_scroll_y) >= 0.5f) { search_scroll_y += (ty_srch - search_scroll_y) * k22; anim_on = 1; }
                else search_scroll_y = ty_srch;
                hm.search_query = search_query; hm.search_editing = search_editing; hm.search_ime_active = search_ime_active;
                hm.search_filter = search_filter; hm.search_zone = search_zone; hm.search_sub_col = search_sub_col;
                hm.search_sel_idx = search_sel_idx; hm.search_scroll_y = search_scroll_y;
                if (search_zone == 2 && search_sel_idx >= 0 && search_sel_idx < hm.search_count && hm.search_results)
                    target_accent = hm.search_results[search_sel_idx].accent_rgb;
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                if (sd_ep_sel >= hm.sd_episode_count && hm.sd_episode_count > 0) sd_ep_sel = hm.sd_episode_count - 1;
                if (sd_staff_sel >= hm.sd_staff_count && hm.sd_staff_count > 0) sd_staff_sel = hm.sd_staff_count - 1;
                if (sd_rec_sel >= hm.sd_rec_count && hm.sd_rec_count > 0) sd_rec_sel = hm.sd_rec_count - 1;
                float tx_s = hui_sd_target_season_scroll_x(sd_active_sidx, sd_season_cnt);
                if (fabsf(tx_s - sd_season_scroll_x) >= 0.5f) { sd_season_scroll_x += (tx_s - sd_season_scroll_x) * k24; anim_on = 1; }
                else sd_season_scroll_x = tx_s;
                float tx_st = hui_sd_target_staff_scroll_x(sd_staff_sel, hm.sd_staff_count);
                if (fabsf(tx_st - sd_staff_scroll_x) >= 0.5f) { sd_staff_scroll_x += (tx_st - sd_staff_scroll_x) * k24; anim_on = 1; }
                else sd_staff_scroll_x = tx_st;
                float tx_rc = hui_sd_target_rec_scroll_x(sd_rec_sel, hm.sd_rec_count);
                if (fabsf(tx_rc - sd_rec_scroll_x) >= 0.5f) { sd_rec_scroll_x += (tx_rc - sd_rec_scroll_x) * k24; anim_on = 1; }
                else sd_rec_scroll_x = tx_rc;
                float ty_sd = hui_sd_target_scroll_y_ex(sd_zone, sd_ep_sel, hm.sd_episode_count);
                if (fabsf(ty_sd - sd_scroll_y) >= 0.5f) { sd_scroll_y += (ty_sd - sd_scroll_y) * k22; anim_on = 1; }
                else sd_scroll_y = ty_sd;
                hm.sd_zone = sd_zone; hm.sd_ep_sel = sd_ep_sel; hm.sd_staff_sel = sd_staff_sel; hm.sd_rec_sel = sd_rec_sel;
                hm.sd_season_scroll_x = sd_season_scroll_x; hm.sd_staff_scroll_x = sd_staff_scroll_x;
                hm.sd_rec_scroll_x = sd_rec_scroll_x; hm.sd_scroll_y = sd_scroll_y;
                target_accent = hm.sd_series.accent_rgb;
            }

            if (target_accent != 0) ui_ambient_set_target(&ui_ambient, target_accent);
            anim_on |= ui_ambient_tick(&ui_ambient, dt);
            hm.ambient = ui_ambient;
            has_active_anim = anim_on || fading_posters;

            int tex_cnt_snap = 0;
            double tex_mb_snap = 0.0;
            poster_cache_get_stats(&tex_cnt_snap, &tex_mb_snap, NULL);

            hm.sort_dd_open = sort_dd_open;
            hm.sort_dd_sel = sort_dd_sel;
            hm.sort_dd_active = sort_dd_active;
            hm.sort_dd_anchor = sort_dd_anchor;

            hm.settings_sel = settings_sel;
            hm.sub_size_level = g_subs.font_size_level;
            hm.sub_enabled = g_subs.enabled;
            hm.cw_saved_count = cw_saved_cnt;
            hm.win_w = win_w; hm.win_h = win_h; hm.out_w = out_w; hm.out_h = out_h;
            hm.rss_mb = g_rss_mb; hm.tex_mb = tex_mb_snap; hm.tex_count = tex_cnt_snap; hm.fps = g_fps;
            hm.toast_msg = toast_msg;
            hm.show_toast = (toast_msg[0] != '\0' && now_ms < toast_until_ms);
            hm.now_ms = now_ms;

            hui_render(ren, te, &hm);
            if (active_story_view) { active_story_view->story = NULL; active_story_view = NULL; }
        }

        SDL_RenderPresent(ren);

        if (g_first_frame_ms == 0) {
            g_first_frame_ms = (long)(util_now_mono_ms() - g_t0_launch_ms);
            char bmsg[96];
            snprintf(bmsg, sizeof(bmsg), "Cold launch -> First UI frame: %ld ms", g_first_frame_ms);
            bench_log(bmsg);
        }
        if (g_input_pending) g_input_pending = 0;

        fps_frames++;
        total_frames++;
        int64_t fnow = util_now_mono_ms();
        if (fnow - fps_t0 >= 500) {
            g_fps = (double)fps_frames * 1000.0 / (double)(fnow - fps_t0);
            fps_frames = 0;
            fps_t0 = fnow;
        }
        if (smoke_frames > 0 && total_frames >= smoke_frames) running = 0;
    }

    /* Clean Shutdown Sequence (zero detached threads, zero leaks) */
    if (search_ime_active) SDL_StopTextInput();
    if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
    video_shutdown();
    subs_clear(&g_subs);

    http_begin_shutdown();
    api_pool_shutdown();
    poster_cache_shutdown();
    progress_shutdown();

    cached_view_free(&cv_hero);
    cached_view_free(&cv_cw);
    cached_view_free(&cv_newly);
    cached_view_free(&cv_grid);
    cached_view_free(&cv_search);
    cached_view_free(&cv_sd_recs);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) cached_view_free(&cv_groups[gi]);
    browse_tab_ui_free(&movies_ui);
    browse_tab_ui_free(&series_ui);
    viewbuf_free(&vb_franchises);
    viewbuf_free(&vb_sd_eps);

    api_data_free(&g_data);
    text_engine_destroy(te);
    http_global_cleanup();
    hui_gfx_shutdown();
    pui_gfx_shutdown();
    ui_fx_shutdown();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();

    if (g_bench_log) fclose(g_bench_log);
    return 0;
}
