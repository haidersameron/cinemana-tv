#define _GNU_SOURCE
#include "video_webos.h"
#include "../third_party/cJSON.h"

#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef void LSHandle;
typedef void LSMessage;
typedef int (*LSFilterFunc)(LSHandle *, LSMessage *, void *);

typedef struct {
    int error_code;
    const char *func;
    const char *file;
    int line;
    char *message;
    unsigned int magic;
    char pad[256];
} RawLSError;

static void *g_ls_lib = NULL;
static void *g_glib_lib = NULL;

static int (*p_LSRegister)(const char *, LSHandle **, RawLSError *) = NULL;
static int (*p_LSUnregister)(LSHandle *, RawLSError *) = NULL;
static int (*p_LSGmainAttach)(LSHandle *, void *, RawLSError *) = NULL;
static int (*p_LSCall)(LSHandle *, const char *, const char *, LSFilterFunc, void *, unsigned long *, RawLSError *) = NULL;
static int (*p_LSCallCancel)(LSHandle *, unsigned long, RawLSError *) = NULL;
static const char *(*p_LSMessageGetPayload)(LSMessage *) = NULL;
static void (*p_LSErrorInit)(RawLSError *) = NULL;
static void (*p_LSErrorFree)(RawLSError *) = NULL;

static void *(*p_g_main_loop_new)(void *, int) = NULL;
static void (*p_g_main_loop_run)(void *) = NULL;
static void (*p_g_main_loop_quit)(void *) = NULL;
static void (*p_g_main_loop_unref)(void *) = NULL;

static const char *(*p_SDL_webOSCreateExportedWindow)(int) = NULL;
static SDL_bool (*p_SDL_webOSSetExportedWindow)(const char *, SDL_Rect *, SDL_Rect *) = NULL;
static void (*p_SDL_webOSDestroyExportedWindow)(const char *) = NULL;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_bus_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_glib_thread;
static int g_glib_running = 0;
static LSHandle *g_bus = NULL;
static void *g_loop = NULL;
static unsigned long g_screensaver_tok = 0;
static unsigned long g_subscribe_tok = 0;

static int g_initialized = 0;
static int g_native_ready = 0;
static int g_in_background = 0;
static int g_display_w = 1920;
static int g_display_h = 1080;
static int g_scale_mode = 0; /* 0=Fit, 1=Zoom */
static char g_app_id[96] = "com.cinemana.c";
static char g_exp_win[64] = "";
static char g_media_id[96] = "";
static unsigned g_session = 0;
static unsigned g_play_rate_req_seq = 0;
static unsigned g_play_rate_err_seq = 0;
static double g_prev_play_rate = 1.0;
static double g_pending_resume_sec = 0.0;
static int g_pending_seeks = 0;
static double g_seek_target_sec = 0.0;
static int64_t g_seek_guard_until_ms = 0;
static int g_pending_rect_update = 0;
static int g_pending_rect_vw = 1920;
static int g_pending_rect_vh = 1080;
static int g_pending_rect_mode = 0;

static VideoStatus g_st;
static int64_t g_play_t0_ms = 0;
static int64_t g_sim_start_ms = 0;
static double g_sim_base_sec = 0.0;

const char *video_state_name(VideoState st) {
    switch (st) {
        case VIDEO_STATE_IDLE: return "Idle";
        case VIDEO_STATE_LOADING: return "Loading";
        case VIDEO_STATE_BUFFERING: return "Buffering";
        case VIDEO_STATE_PLAYING: return "Playing";
        case VIDEO_STATE_PAUSED: return "Paused";
        case VIDEO_STATE_SEEKING: return "Seeking";
        case VIDEO_STATE_SWITCHING_QUALITY: return "SwitchingQuality";
        case VIDEO_STATE_RECOVERING: return "Recovering";
        case VIDEO_STATE_COMPLETED: return "Completed";
        case VIDEO_STATE_ERROR: return "Error";
        default: return "Unknown";
    }
}

static int64_t now_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000LL);
}

static double sim_current_sec_locked(void) {
    if (g_st.paused) return g_sim_base_sec;
    double rate = (g_st.play_rate > 0.05) ? g_st.play_rate : 1.0;
    double cur = g_sim_base_sec + ((double)(now_mono_ms() - g_sim_start_ms) / 1000.0) * rate;
    if (g_st.duration_sec > 0.0 && cur > g_st.duration_sec) cur = g_st.duration_sec;
    return cur;
}

static void apply_exported_window_rect(int vw, int vh, int scale_mode) {
    if (!g_exp_win[0] || !p_SDL_webOSSetExportedWindow) return;
    if (vw <= 0) vw = 1920;
    if (vh <= 0) vh = 1080;
    SDL_Rect src = { 0, 0, vw, vh };
    SDL_Rect dst = { 0, 0, g_display_w, g_display_h };

    if (scale_mode == 1 && g_display_w > 0 && g_display_h > 0) {
        double video_ar = (double)vw / (double)vh;
        double disp_ar = (double)g_display_w / (double)g_display_h;
        if (video_ar - disp_ar > 0.02) {
            /* Ultrawide video -> crop left/right evenly to fill 16:9 */
            int crop_w = (int)((double)vh * disp_ar + 0.5) & ~1;
            if (crop_w > 0 && crop_w < vw) {
                src.x = ((vw - crop_w) / 2) & ~1;
                src.w = crop_w;
            }
        } else if (disp_ar - video_ar > 0.02) {
            /* Narrower video -> crop top/bottom evenly to fill 16:9 */
            int crop_h = (int)((double)vw / disp_ar + 0.5) & ~1;
            if (crop_h > 0 && crop_h < vh) {
                src.y = ((vh - crop_h) / 2) & ~1;
                src.h = crop_h;
            }
        } else {
            /* Same aspect ratio (e.g. letterboxed 16:9) -> clean 1.15x center zoom */
            int crop_w = (int)((double)vw / 1.15 + 0.5) & ~1;
            int crop_h = (int)((double)vh / 1.15 + 0.5) & ~1;
            if (crop_w > 0 && crop_w < vw && crop_h > 0 && crop_h < vh) {
                src.x = ((vw - crop_w) / 2) & ~1;
                src.y = ((vh - crop_h) / 2) & ~1;
                src.w = crop_w;
                src.h = crop_h;
            }
        }
    }

    p_SDL_webOSSetExportedWindow(g_exp_win, &src, &dst);
}

static void json_escape(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    size_t w = 0;
    for (const unsigned char *p = (const unsigned char *)src; p && *p; p++) {
        unsigned char ch = *p;
        if (ch == '"' || ch == '\\') {
            if (w + 2 >= cap) break;
            dst[w++] = '\\';
            dst[w++] = (char)ch;
        } else if (ch < 0x20) {
            if (ch == '\b' || ch == '\f' || ch == '\n' || ch == '\r' || ch == '\t') {
                if (w + 2 >= cap) break;
                dst[w++] = '\\';
                dst[w++] = (ch == '\b') ? 'b' : (ch == '\f') ? 'f' :
                           (ch == '\n') ? 'n' : (ch == '\r') ? 'r' : 't';
            } else {
                if (w + 6 >= cap) break;
                w += (size_t)snprintf(dst + w, cap - w, "\\u%04x", (unsigned)ch);
            }
        } else {
            if (w + 1 >= cap) break;
            dst[w++] = (char)ch;
        }
    }
    dst[w] = '\0';
}

static int cj_get_number(const cJSON *obj, const char *key, double *out_val) {
    if (!obj || !cJSON_IsObject(obj) || !key || !out_val) return 0;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return 0;
    if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) {
        *out_val = it->valuedouble;
        return 1;
    }
    if (cJSON_IsObject(it)) {
        const cJSON *nested = cJSON_GetObjectItemCaseSensitive(it, key);
        if (cJSON_IsNumber(nested) && isfinite(nested->valuedouble)) {
            *out_val = nested->valuedouble;
            return 1;
        }
    }
    return 0;
}

static int cj_find_number_deep(const cJSON *node, const char *key, double *out_val, int depth) {
    if (!node || !key || !out_val || depth <= 0) return 0;
    if (cJSON_IsObject(node)) {
        if (cj_get_number(node, key, out_val)) return 1;
        for (const cJSON *child = node->child; child; child = child->next) {
            if (cj_find_number_deep(child, key, out_val, depth - 1)) return 1;
        }
    } else if (cJSON_IsArray(node)) {
        for (const cJSON *child = node->child; child; child = child->next) {
            if (cj_find_number_deep(child, key, out_val, depth - 1)) return 1;
        }
    }
    return 0;
}

static void ls_cancel_token(unsigned long tok) {
    if (tok == 0 || !p_LSCallCancel) return;
    pthread_mutex_lock(&g_bus_lock);
    if (!g_bus) {
        pthread_mutex_unlock(&g_bus_lock);
        return;
    }
    RawLSError err;
    memset(&err, 0, sizeof(err));
    if (p_LSErrorInit) p_LSErrorInit(&err);
    p_LSCallCancel(g_bus, tok, &err);
    if (p_LSErrorFree) p_LSErrorFree(&err);
    pthread_mutex_unlock(&g_bus_lock);
}

static int ls_call_uri(const char *uri, const char *payload, LSFilterFunc cb, void *ctx, unsigned long *out_tok) {
    if (!p_LSCall) return 0;
    pthread_mutex_lock(&g_bus_lock);
    if (!g_bus) {
        pthread_mutex_unlock(&g_bus_lock);
        return 0;
    }
    RawLSError err;
    memset(&err, 0, sizeof(err));
    if (p_LSErrorInit) p_LSErrorInit(&err);
    unsigned long tok = 0;
    int ok = p_LSCall(g_bus, uri, payload, cb, ctx, &tok, &err);
    if (!ok) {
        fprintf(stderr, "[video] luna %s failed: code=%d msg=%s\n",
                uri, err.error_code, err.message ? err.message : "");
    } else if (out_tok) {
        *out_tok = tok;
    }
    if (p_LSErrorFree) p_LSErrorFree(&err);
    pthread_mutex_unlock(&g_bus_lock);
    return ok;
}

static int ls_call_media(const char *method, const char *payload, LSFilterFunc cb, void *ctx) {
    char uri[128];
    snprintf(uri, sizeof(uri), "luna://com.webos.media/%s", method);
    return ls_call_uri(uri, payload, cb, ctx, NULL);
}

static int on_log_reply(LSHandle *h, LSMessage *m, void *u) {
    (void)h; (void)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (p) fprintf(stderr, "[video] reply: %.240s\n", p);
    return 1;
}

static int on_play_rate_reply(LSHandle *h, LSMessage *m, void *u) {
    (void)h;
    uintptr_t packed = (uintptr_t)u;
    unsigned my_sess16 = (unsigned)((packed >> 16) & 0xFFFFU);
    unsigned my_rate16 = (unsigned)(packed & 0xFFFFU);
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (p) fprintf(stderr, "[video] setPlayRate reply: %.240s\n", p);
    if (!p) return 1;

    cJSON *root = cJSON_Parse(p);
    if (!root) return 1;

    int failed = 0;
    const cJSON *rv = cJSON_GetObjectItemCaseSensitive(root, "returnValue");
    if (cJSON_IsFalse(rv)) {
        failed = 1;
    } else {
        double code = 0.0;
        if (cj_get_number(root, "errorCode", &code) && (int)code != 0) {
            failed = 1;
        }
    }
    cJSON_Delete(root);

    if (failed) {
        pthread_mutex_lock(&g_lock);
        if ((g_session & 0xFFFFU) == my_sess16 &&
            (g_play_rate_req_seq & 0xFFFFU) == my_rate16) {
            g_st.play_rate = g_prev_play_rate;
            g_play_rate_err_seq++;
            g_st.play_rate_err_seq = g_play_rate_err_seq;
        }
        pthread_mutex_unlock(&g_lock);
    }
    return 1;
}

static int on_screensaver_request(LSHandle *h, LSMessage *m, void *u) {
    (void)h; (void)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (!p) return 1;

    cJSON *root = cJSON_Parse(p);
    if (!root) return 1;

    const cJSON *jts = cJSON_GetObjectItemCaseSensitive(root, "timestamp");
    if (!cJSON_IsString(jts) || !jts->valuestring || !jts->valuestring[0]) {
        cJSON_Delete(root);
        return 1; /* initial subscription ack without timestamp */
    }
    char esc_ts[128];
    json_escape(jts->valuestring, esc_ts, sizeof(esc_ts));
    cJSON_Delete(root);

    int block = 0;
    pthread_mutex_lock(&g_lock);
    if (g_st.active && !g_in_background &&
        (g_st.state == VIDEO_STATE_PLAYING || g_st.state == VIDEO_STATE_BUFFERING ||
         g_st.state == VIDEO_STATE_LOADING || g_st.state == VIDEO_STATE_SWITCHING_QUALITY)) {
        block = 1;
    }
    pthread_mutex_unlock(&g_lock);

    char resp[320];
    snprintf(resp, sizeof(resp),
             "{\"clientName\":\"%s\",\"ack\":%s,\"timestamp\":\"%s\"}",
             g_app_id, block ? "false" : "true", esc_ts);
    ls_call_uri("luna://com.webos.service.tvpower/power/responseScreenSaverRequest",
                resp, on_log_reply, NULL, NULL);
    return 1;
}

static void screensaver_register(void) {
    if (!g_native_ready) return;
    pthread_mutex_lock(&g_lock);
    int already = (g_screensaver_tok != 0);
    pthread_mutex_unlock(&g_lock);
    if (already) return;

    char req[200];
    snprintf(req, sizeof(req), "{\"clientName\":\"%s\",\"subscribe\":true}", g_app_id);
    unsigned long tok = 0;
    if (!ls_call_uri("luna://com.webos.service.tvpower/power/registerScreenSaverRequest",
                     req, on_screensaver_request, NULL, &tok) || tok == 0) {
        return;
    }

    unsigned long cancel_dup = 0;
    pthread_mutex_lock(&g_lock);
    if (g_screensaver_tok == 0 && g_st.active) {
        g_screensaver_tok = tok;
    } else {
        cancel_dup = tok;
    }
    pthread_mutex_unlock(&g_lock);
    if (cancel_dup != 0) ls_cancel_token(cancel_dup);
}

static void screensaver_unregister(void) {
    unsigned long tok = 0;
    pthread_mutex_lock(&g_lock);
    tok = g_screensaver_tok;
    g_screensaver_tok = 0;
    pthread_mutex_unlock(&g_lock);
    if (tok != 0) ls_cancel_token(tok);
}

static void process_subscribe_json_locked(const cJSON *root,
                                          char *seek_mid, size_t seek_mid_cap,
                                          double *seek_target_out, double *seek_dur_out,
                                          int *pause_bg_out,
                                          char *pause_mid, size_t pause_mid_cap) {
    int64_t now_ms = now_mono_ms();
    if ((g_pending_seeks > 0 || g_st.state == VIDEO_STATE_SEEKING) && now_ms >= g_seek_guard_until_ms) {
        g_pending_seeks = 0;
        if (g_st.state == VIDEO_STATE_SEEKING) {
            g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
            g_st.playing = g_st.paused ? 0 : 1;
        }
    }

    double num = 0.0;
    if (cj_get_number(root, "currentTime", &num) && isfinite(num) && num >= 0.0) {
        double sec = num / 1000.0;
        int guarded = (g_pending_seeks > 0) || (now_ms < g_seek_guard_until_ms);
        if (!guarded || fabs(sec - g_seek_target_sec) <= 2.5) {
            g_st.current_sec = sec;
        }
    }

    const cJSON *si = cJSON_GetObjectItemCaseSensitive(root, "sourceInfo");
    if (cJSON_IsObject(si)) {
        double dur = 0.0;
        int got_dur = cj_get_number(si, "duration", &dur);
        if (!got_dur) {
            const cJSON *pi = cJSON_GetObjectItemCaseSensitive(si, "programInfo");
            if (cJSON_IsArray(pi) && cJSON_GetArraySize(pi) > 0) {
                got_dur = cj_get_number(cJSON_GetArrayItem(pi, 0), "duration", &dur);
            }
        }
        if (!got_dur) got_dur = cj_get_number(root, "duration", &dur);
        if (!got_dur) got_dur = cj_find_number_deep(si, "duration", &dur, 4);
        if (got_dur && isfinite(dur) && dur > 0.0) {
            g_st.duration_sec = dur / 1000.0;
        }
    }

    const cJSON *vi = cJSON_GetObjectItemCaseSensitive(root, "videoInfo");
    if (cJSON_IsObject(vi)) {
        double vw = 0.0, vh = 0.0;
        int got_w = cj_get_number(vi, "width", &vw) || cj_get_number(root, "width", &vw) ||
                    cj_find_number_deep(vi, "width", &vw, 3);
        int got_h = cj_get_number(vi, "height", &vh) || cj_get_number(root, "height", &vh) ||
                    cj_find_number_deep(vi, "height", &vh, 3);
        if (got_w && got_h && isfinite(vw) && isfinite(vh) && vw > 0.0 && vh > 0.0) {
            g_st.video_w = (int)vw;
            g_st.video_h = (int)vh;
            g_pending_rect_update = 1;
            g_pending_rect_vw = g_st.video_w;
            g_pending_rect_vh = g_st.video_h;
            g_pending_rect_mode = g_scale_mode;
        }
    }

    if (cJSON_GetObjectItemCaseSensitive(root, "loadCompleted") != NULL) {
        if (g_st.load_completed_ms == 0 && g_play_t0_ms > 0) {
            g_st.load_completed_ms = (long)(now_ms - g_play_t0_ms);
            fprintf(stderr, "[video] loadCompleted in %ld ms\n", g_st.load_completed_ms);
        }
        g_st.state = VIDEO_STATE_BUFFERING;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Loaded");
        if (g_pending_resume_sec >= 5.0 && g_media_id[0]) {
            double seek_target = g_pending_resume_sec;
            if (g_st.duration_sec > 15.0 && seek_target > g_st.duration_sec - 5.0) {
                seek_target = 0.0;
            }
            g_pending_resume_sec = 0.0;
            if (seek_target >= 5.0 && seek_mid && seek_target_out && seek_dur_out) {
                snprintf(seek_mid, seek_mid_cap, "%s", g_media_id);
                *seek_target_out = seek_target;
                *seek_dur_out = g_st.duration_sec;
                g_st.current_sec = seek_target;
                g_st.ended = 0;
                g_st.state = VIDEO_STATE_SEEKING;
                g_pending_seeks++;
                g_seek_target_sec = seek_target;
                g_seek_guard_until_ms = now_ms + 2000;
            }
        }
    }

    if (cJSON_GetObjectItemCaseSensitive(root, "seekDone") != NULL) {
        if (g_pending_seeks > 0) g_pending_seeks--;
        if (g_pending_seeks == 0 && g_st.state == VIDEO_STATE_SEEKING) {
            g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
            g_st.playing = g_st.paused ? 0 : 1;
        }
    }

    if (cJSON_GetObjectItemCaseSensitive(root, "bufferRange") != NULL && !g_st.playing && !g_st.paused &&
        g_st.state != VIDEO_STATE_SWITCHING_QUALITY && g_st.state != VIDEO_STATE_ERROR &&
        g_st.state != VIDEO_STATE_SEEKING) {
        g_st.state = VIDEO_STATE_BUFFERING;
    }

    const cJSON *j_playing = cJSON_GetObjectItemCaseSensitive(root, "playing");
    const cJSON *j_paused = cJSON_GetObjectItemCaseSensitive(root, "paused");
    const cJSON *j_eos = cJSON_GetObjectItemCaseSensitive(root, "endOfStream");
    const cJSON *j_err = cJSON_GetObjectItemCaseSensitive(root, "error");

    if (j_playing != NULL) {
        g_pending_seeks = 0;
        if (g_in_background && g_media_id[0]) {
            if (pause_bg_out) *pause_bg_out = 1;
            if (pause_mid) snprintf(pause_mid, pause_mid_cap, "%s", g_media_id);
            g_st.playing = 0;
            g_st.paused = 1;
            g_st.state = VIDEO_STATE_PAUSED;
        } else {
            g_st.playing = 1;
            g_st.paused = 0;
            g_st.ended = 0;
            g_st.has_error = 0;
            g_st.state = VIDEO_STATE_PLAYING;
            if (g_st.ttff_ms == 0 && g_play_t0_ms > 0) {
                g_st.ttff_ms = (long)(now_ms - g_play_t0_ms);
                fprintf(stderr, "[video] PLAYING (TTFF) in %ld ms\n", g_st.ttff_ms);
            }
            snprintf(g_st.status_label, sizeof(g_st.status_label), "Playing (Hardware)");
        }
    } else if (j_paused != NULL) {
        g_st.playing = 0;
        g_st.paused = 1;
        g_st.state = VIDEO_STATE_PAUSED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Paused");
    } else if (j_eos != NULL) {
        g_st.playing = 0;
        g_st.ended = 1;
        g_st.state = VIDEO_STATE_COMPLETED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Ended");
    } else if (j_err != NULL) {
        double code = 0.0;
        int has_code = (cJSON_IsObject(j_err) && cj_get_number(j_err, "errorCode", &code)) ||
                       cj_get_number(root, "errorCode", &code);
        if (has_code && isfinite(code) && (int)code != 0) {
            g_st.has_error = 1;
            g_st.playing = 0;
            g_st.state = VIDEO_STATE_ERROR;
            snprintf(g_st.error_msg, sizeof(g_st.error_msg), "uMS error %d", (int)code);
            snprintf(g_st.status_label, sizeof(g_st.status_label), "Error %d", (int)code);
        }
    }
}

static int on_subscribe_event(LSHandle *h, LSMessage *m, void *u) {
    (void)h;
    unsigned my_sess = (unsigned)(uintptr_t)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (!p) return 1;

    cJSON *root = cJSON_Parse(p);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        return 1;
    }

    char seek_mid[96] = "";
    double seek_target = 0.0;
    double seek_dur = 0.0;
    int pause_bg = 0;
    char pause_mid[96] = "";

    pthread_mutex_lock(&g_lock);
    if (my_sess != g_session) {
        pthread_mutex_unlock(&g_lock);
        cJSON_Delete(root);
        return 1;
    }
    process_subscribe_json_locked(root, seek_mid, sizeof(seek_mid),
                                  &seek_target, &seek_dur,
                                  &pause_bg, pause_mid, sizeof(pause_mid));
    pthread_mutex_unlock(&g_lock);
    cJSON_Delete(root);

    if (seek_mid[0] && seek_target >= 5.0) {
        long long pos_ms = (long long)(seek_target * 1000.0);
        fprintf(stderr, "[video] seek -> %lld ms (dur=%.1fs)\n", pos_ms, seek_dur);
        char sb[192];
        snprintf(sb, sizeof(sb), "{\"mediaId\":\"%s\",\"position\":%lld}",
                 seek_mid, pos_ms);
        if (!ls_call_media("seek", sb, on_log_reply, NULL)) {
            pthread_mutex_lock(&g_lock);
            if (my_sess == g_session) {
                if (g_pending_seeks > 0) g_pending_seeks--;
                if (g_pending_seeks == 0 && g_st.state == VIDEO_STATE_SEEKING) {
                    g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
                    g_st.playing = g_st.paused ? 0 : 1;
                }
            }
            pthread_mutex_unlock(&g_lock);
        }
    }
    if (pause_bg && pause_mid[0]) {
        char pb[160];
        snprintf(pb, sizeof(pb), "{\"mediaId\":\"%s\"}", pause_mid);
        ls_call_media("pause", pb, on_log_reply, NULL);
    }
    return 1;
}

static int on_load_reply(LSHandle *h, LSMessage *m, void *u) {
    (void)h;
    unsigned my_sess = (unsigned)(uintptr_t)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    fprintf(stderr, "[video] load reply: %.240s\n", p ? p : "(null)");
    if (!p) return 1;

    char mid[96] = "";
    cJSON *root = cJSON_Parse(p);
    if (root && cJSON_IsObject(root)) {
        const cJSON *jm = cJSON_GetObjectItemCaseSensitive(root, "mediaId");
        if (cJSON_IsString(jm) && jm->valuestring && jm->valuestring[0]) {
            snprintf(mid, sizeof(mid), "%s", jm->valuestring);
        }
    }
    if (root) cJSON_Delete(root);

    int bg = 0;
    pthread_mutex_lock(&g_lock);
    if (my_sess != g_session) {
        pthread_mutex_unlock(&g_lock);
        if (mid[0]) {
            char b[160];
            snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid);
            ls_call_media("unload", b, on_log_reply, NULL);
        }
        return 1;
    }

    if (!mid[0]) {
        g_st.has_error = 1;
        g_st.state = VIDEO_STATE_ERROR;
        snprintf(g_st.error_msg, sizeof(g_st.error_msg), "media/load returned no mediaId");
        pthread_mutex_unlock(&g_lock);
        return 1;
    }

    snprintf(g_media_id, sizeof(g_media_id), "%s", mid);
    bg = g_in_background;
    if (bg) {
        g_st.playing = 0;
        g_st.paused = 1;
        g_st.state = VIDEO_STATE_PAUSED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Paused (Background)");
    } else {
        if (g_st.state != VIDEO_STATE_SWITCHING_QUALITY && g_st.state != VIDEO_STATE_RECOVERING) {
            g_st.state = VIDEO_STATE_BUFFERING;
        }
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Buffering...");
    }
    pthread_mutex_unlock(&g_lock);

    char b[160];
    snprintf(b, sizeof(b), "{\"connectionId\":\"%s\"}", mid);
    ls_call_media(bg ? "notifyBackground" : "notifyForeground", b, on_log_reply, NULL);

    unsigned long sub_tok = 0;
    snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid);
    if (ls_call_uri("luna://com.webos.media/subscribe", b, on_subscribe_event, u, &sub_tok) && sub_tok != 0) {
        unsigned long cancel_stale = 0;
        pthread_mutex_lock(&g_lock);
        if (my_sess == g_session) {
            cancel_stale = g_subscribe_tok;
            g_subscribe_tok = sub_tok;
        } else {
            cancel_stale = sub_tok;
        }
        pthread_mutex_unlock(&g_lock);
        if (cancel_stale != 0) ls_cancel_token(cancel_stale);
    }

    if (!bg) {
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid);
        ls_call_media("play", b, on_log_reply, NULL);
    }
    return 1;
}

static void *glib_loop_thread(void *arg) {
    (void)arg;
    p_g_main_loop_run(g_loop);
    return NULL;
}

int video_init(int display_w, int display_h, const char *app_id) {
    if (g_initialized) return 1;
    g_initialized = 1;
    g_display_w = display_w > 0 ? display_w : 1920;
    g_display_h = display_h > 0 ? display_h : 1080;
    if (app_id && *app_id) snprintf(g_app_id, sizeof(g_app_id), "%s", app_id);

    *(void **)(&p_SDL_webOSCreateExportedWindow) = dlsym(RTLD_DEFAULT, "SDL_webOSCreateExportedWindow");
    *(void **)(&p_SDL_webOSSetExportedWindow) = dlsym(RTLD_DEFAULT, "SDL_webOSSetExportedWindow");
    *(void **)(&p_SDL_webOSDestroyExportedWindow) = dlsym(RTLD_DEFAULT, "SDL_webOSDestroyExportedWindow");

    g_ls_lib = dlopen("libluna-service2.so.3", RTLD_NOW | RTLD_LOCAL);
    g_glib_lib = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_LOCAL);

    if (!g_ls_lib || !g_glib_lib || !p_SDL_webOSCreateExportedWindow || !p_SDL_webOSSetExportedWindow) {
        fprintf(stderr, "[video] webOS Luna/ExportedWindow not present -> desktop simulation mode\n");
        g_native_ready = 0;
        return 1;
    }

    *(void **)(&p_LSRegister) = dlsym(g_ls_lib, "LSRegister");
    *(void **)(&p_LSUnregister) = dlsym(g_ls_lib, "LSUnregister");
    *(void **)(&p_LSGmainAttach) = dlsym(g_ls_lib, "LSGmainAttach");
    *(void **)(&p_LSCall) = dlsym(g_ls_lib, "LSCall");
    *(void **)(&p_LSCallCancel) = dlsym(g_ls_lib, "LSCallCancel");
    *(void **)(&p_LSMessageGetPayload) = dlsym(g_ls_lib, "LSMessageGetPayload");
    *(void **)(&p_LSErrorInit) = dlsym(g_ls_lib, "LSErrorInit");
    *(void **)(&p_LSErrorFree) = dlsym(g_ls_lib, "LSErrorFree");

    *(void **)(&p_g_main_loop_new) = dlsym(g_glib_lib, "g_main_loop_new");
    *(void **)(&p_g_main_loop_run) = dlsym(g_glib_lib, "g_main_loop_run");
    *(void **)(&p_g_main_loop_quit) = dlsym(g_glib_lib, "g_main_loop_quit");
    *(void **)(&p_g_main_loop_unref) = dlsym(g_glib_lib, "g_main_loop_unref");

    if (!p_LSRegister || !p_LSGmainAttach || !p_LSCall || !p_LSMessageGetPayload ||
        !p_g_main_loop_new || !p_g_main_loop_run || !p_g_main_loop_quit) {
        fprintf(stderr, "[video] missing Luna/GLib symbols -> desktop simulation mode\n");
        g_native_ready = 0;
        return 1;
    }

    const char *wid = p_SDL_webOSCreateExportedWindow(0);
    if (!wid || !*wid) {
        fprintf(stderr, "[video] SDL_webOSCreateExportedWindow(0) failed\n");
        g_native_ready = 0;
        return 1;
    }
    snprintf(g_exp_win, sizeof(g_exp_win), "%s", wid);
    fprintf(stderr, "[video] exported video window: %s\n", g_exp_win);

    RawLSError err;
    char client_name[128];
    const char *candidates[4];
    char cand1[128];
    snprintf(cand1, sizeof(cand1), "com.webos.media.client.cinemana.%d", (int)getpid());
    candidates[0] = "com.webos.media.client.cinemana";
    candidates[1] = cand1;
    candidates[2] = g_app_id;
    candidates[3] = NULL;

    int reg_ok = 0;
    for (int ci = 0; ci < 4; ci++) {
        memset(&err, 0, sizeof(err));
        if (p_LSErrorInit) p_LSErrorInit(&err);
        if (p_LSRegister(candidates[ci], &g_bus, &err)) {
            snprintf(client_name, sizeof(client_name), "%s", candidates[ci] ? candidates[ci] : "(anon)");
            if (p_LSErrorFree) p_LSErrorFree(&err);
            reg_ok = 1;
            break;
        }
        fprintf(stderr, "[video] LSRegister(%s) failed: code=%d msg=%s\n",
                candidates[ci] ? candidates[ci] : "NULL", err.error_code, err.message ? err.message : "");
        if (p_LSErrorFree) p_LSErrorFree(&err);
    }
    if (!reg_ok) {
        g_native_ready = 0;
        return 1;
    }

    g_loop = p_g_main_loop_new(NULL, 0);
    if (!g_loop) {
        fprintf(stderr, "[video] g_main_loop_new failed\n");
        pthread_mutex_lock(&g_bus_lock);
        if (g_bus && p_LSUnregister) {
            memset(&err, 0, sizeof(err));
            if (p_LSErrorInit) p_LSErrorInit(&err);
            p_LSUnregister(g_bus, &err);
            if (p_LSErrorFree) p_LSErrorFree(&err);
        }
        g_bus = NULL;
        pthread_mutex_unlock(&g_bus_lock);
        g_native_ready = 0;
        return 1;
    }

    memset(&err, 0, sizeof(err));
    if (p_LSErrorInit) p_LSErrorInit(&err);
    if (!p_LSGmainAttach(g_bus, g_loop, &err)) {
        fprintf(stderr, "[video] LSGmainAttach failed\n");
        if (p_LSErrorFree) p_LSErrorFree(&err);
        if (p_g_main_loop_unref) p_g_main_loop_unref(g_loop);
        g_loop = NULL;
        pthread_mutex_lock(&g_bus_lock);
        if (g_bus && p_LSUnregister) {
            memset(&err, 0, sizeof(err));
            if (p_LSErrorInit) p_LSErrorInit(&err);
            p_LSUnregister(g_bus, &err);
            if (p_LSErrorFree) p_LSErrorFree(&err);
        }
        g_bus = NULL;
        pthread_mutex_unlock(&g_bus_lock);
        g_native_ready = 0;
        return 1;
    }
    if (p_LSErrorFree) p_LSErrorFree(&err);

    if (pthread_create(&g_glib_thread, NULL, glib_loop_thread, NULL) == 0) {
        g_glib_running = 1;
        g_native_ready = 1;
        fprintf(stderr, "[video] webOS 5 Luna hardware pipeline ready (%s)\n", client_name);
    } else {
        fprintf(stderr, "[video] failed to start GLib main loop thread\n");
        pthread_mutex_lock(&g_bus_lock);
        if (g_bus && p_LSUnregister) {
            memset(&err, 0, sizeof(err));
            if (p_LSErrorInit) p_LSErrorInit(&err);
            p_LSUnregister(g_bus, &err);
            if (p_LSErrorFree) p_LSErrorFree(&err);
        }
        g_bus = NULL;
        pthread_mutex_unlock(&g_bus_lock);
        if (p_g_main_loop_unref) p_g_main_loop_unref(g_loop);
        g_loop = NULL;
        g_native_ready = 0;
    }
    return 1;
}

void video_stop(void) {
    char mid_copy[96] = "";
    unsigned long sub_tok = 0;
    pthread_mutex_lock(&g_lock);
    g_session++;
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    g_media_id[0] = '\0';
    sub_tok = g_subscribe_tok;
    g_subscribe_tok = 0;
    g_pending_resume_sec = 0.0;
    g_pending_seeks = 0;
    g_seek_target_sec = 0.0;
    g_seek_guard_until_ms = 0;
    g_pending_rect_update = 0;
    g_prev_play_rate = 1.0;
    memset(&g_st, 0, sizeof(g_st));
    g_st.state = VIDEO_STATE_IDLE;
    g_st.play_rate = 1.0;
    g_st.play_rate_err_seq = g_play_rate_err_seq;
    g_st.scale_mode = g_scale_mode;
    pthread_mutex_unlock(&g_lock);

    if (sub_tok != 0) ls_cancel_token(sub_tok);
    screensaver_unregister();

    if (g_native_ready && mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid_copy);
        ls_call_media("unload", b, on_log_reply, NULL);
    }
}

void video_shutdown(void) {
    video_stop();
    if (g_native_ready) usleep(20000);
    if (g_glib_running && g_loop && p_g_main_loop_quit) {
        p_g_main_loop_quit(g_loop);
        pthread_join(g_glib_thread, NULL);
        g_glib_running = 0;
    }
    pthread_mutex_lock(&g_bus_lock);
    if (g_bus && p_LSUnregister) {
        RawLSError err;
        memset(&err, 0, sizeof(err));
        if (p_LSErrorInit) p_LSErrorInit(&err);
        p_LSUnregister(g_bus, &err);
        if (p_LSErrorFree) p_LSErrorFree(&err);
        g_bus = NULL;
    }
    pthread_mutex_unlock(&g_bus_lock);
    if (g_loop && p_g_main_loop_unref) {
        p_g_main_loop_unref(g_loop);
        g_loop = NULL;
    }
    if (g_exp_win[0] && p_SDL_webOSDestroyExportedWindow) {
        p_SDL_webOSDestroyExportedWindow(g_exp_win);
        g_exp_win[0] = '\0';
    }
    if (g_ls_lib) { dlclose(g_ls_lib); g_ls_lib = NULL; }
    if (g_glib_lib) { dlclose(g_glib_lib); g_glib_lib = NULL; }
    g_initialized = 0;
    g_native_ready = 0;
}

int video_play_url_ex(const char *url, double resume_sec, VideoState initial_state) {
    if (!url || !*url) return 0;
    video_stop();

    if (initial_state == VIDEO_STATE_IDLE) initial_state = VIDEO_STATE_LOADING;

    int scale_mode_snap = 0;
    pthread_mutex_lock(&g_lock);
    unsigned my_sess = ++g_session;
    memset(&g_st, 0, sizeof(g_st));
    g_st.state = initial_state;
    g_st.active = 1;
    g_st.play_rate = 1.0;
    g_prev_play_rate = 1.0;
    g_st.play_rate_err_seq = g_play_rate_err_seq;
    g_st.scale_mode = g_scale_mode;
    scale_mode_snap = g_scale_mode;
    g_st.video_w = 1920;
    g_st.video_h = 1080;
    g_pending_resume_sec = (isfinite(resume_sec) && resume_sec >= 5.0) ? resume_sec : 0.0;
    g_pending_seeks = 0;
    g_seek_target_sec = 0.0;
    g_seek_guard_until_ms = 0;
    g_pending_rect_update = 0;
    g_play_t0_ms = now_mono_ms();

    if (!g_native_ready) {
        g_st.simulated = 1;
        g_st.playing = !g_in_background;
        g_st.paused = g_in_background;
        g_st.state = g_in_background ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
        g_st.duration_sec = 7200.0;
        g_st.load_completed_ms = 12;
        g_st.ttff_ms = 18;
        g_sim_start_ms = g_play_t0_ms;
        g_sim_base_sec = g_pending_resume_sec;
        g_st.current_sec = g_pending_resume_sec;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Desktop Sim (webOS TV uses Hardware uMS)");
        pthread_mutex_unlock(&g_lock);
        return 1;
    }

    if (initial_state == VIDEO_STATE_SWITCHING_QUALITY) {
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Switching quality...");
    } else if (initial_state == VIDEO_STATE_RECOVERING) {
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Recovering stream...");
    } else {
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Loading hardware pipeline...");
    }
    pthread_mutex_unlock(&g_lock);

    screensaver_register();
    apply_exported_window_rect(1920, 1080, scale_mode_snap);

    char esc_url[2048];
    json_escape(url, esc_url, sizeof(esc_url));
    char payload[3072];
    snprintf(payload, sizeof(payload),
             "{\"payload\":{\"option\":{\"useSeekableRanges\":true,"
             "\"appId\":\"%s\","
             "\"bufferControl\":{\"userBufferCtrl\":false},"
             "\"windowId\":\"%s\"}},"
             "\"uri\":\"%s\",\"type\":\"media\"}",
             g_app_id, g_exp_win, esc_url);

    int ok = ls_call_media("load", payload, on_load_reply, (void *)(uintptr_t)my_sess);
    if (!ok) {
        pthread_mutex_lock(&g_lock);
        if (my_sess == g_session) {
            g_st.has_error = 1;
            g_st.state = VIDEO_STATE_ERROR;
            snprintf(g_st.error_msg, sizeof(g_st.error_msg), "Luna media/load call failed");
            snprintf(g_st.status_label, sizeof(g_st.status_label), "Load Error");
        }
        pthread_mutex_unlock(&g_lock);
    }
    return ok;
}

int video_play_url(const char *url, double resume_sec) {
    return video_play_url_ex(url, resume_sec, VIDEO_STATE_LOADING);
}

int video_set_play_rate(double rate) {
    if (rate < 0.5) rate = 0.5;
    if (rate > 2.0) rate = 2.0;

    char mid_copy[96] = "";
    unsigned my_sess = 0;
    unsigned my_rate_seq = 0;

    pthread_mutex_lock(&g_lock);
    if (!g_st.active || g_st.state == VIDEO_STATE_ERROR) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    if (g_st.simulated) {
        g_sim_base_sec = sim_current_sec_locked();
        g_sim_start_ms = now_mono_ms();
        g_prev_play_rate = (g_st.play_rate > 0.05) ? g_st.play_rate : 1.0;
        g_st.play_rate = rate;
        g_st.current_sec = g_sim_base_sec;
        pthread_mutex_unlock(&g_lock);
        return 1;
    }
    if (!g_media_id[0]) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    my_sess = g_session;
    my_rate_seq = ++g_play_rate_req_seq;
    g_prev_play_rate = (g_st.play_rate > 0.05) ? g_st.play_rate : 1.0;
    g_st.play_rate = rate;
    pthread_mutex_unlock(&g_lock);

    char payload[192];
    snprintf(payload, sizeof(payload),
             "{\"mediaId\":\"%s\",\"playRate\":%.2f,\"audioOutput\":true}",
             mid_copy, rate);
    uintptr_t packed = (((uintptr_t)(my_sess & 0xFFFFU)) << 16) |
                       (uintptr_t)(my_rate_seq & 0xFFFFU);
    int ok = ls_call_media("setPlayRate", payload, on_play_rate_reply, (void *)packed);
    if (!ok) {
        pthread_mutex_lock(&g_lock);
        if (my_sess == g_session && my_rate_seq == g_play_rate_req_seq) {
            g_st.play_rate = g_prev_play_rate;
            g_play_rate_err_seq++;
            g_st.play_rate_err_seq = g_play_rate_err_seq;
        }
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    return 1;
}

void video_set_scale_mode(int mode) {
    int clean = (mode == 1) ? 1 : 0;
    int apply = 0;
    int vw = 1920, vh = 1080;

    pthread_mutex_lock(&g_lock);
    g_scale_mode = clean;
    g_st.scale_mode = clean;
    if (g_native_ready && g_st.active) {
        apply = 1;
        vw = g_st.video_w;
        vh = g_st.video_h;
    }
    pthread_mutex_unlock(&g_lock);

    if (apply) {
        apply_exported_window_rect(vw, vh, clean);
    }
}

void video_pause_for_background(void) {
    char mid_copy[96] = "";
    pthread_mutex_lock(&g_lock);
    g_in_background = 1;
    if (g_st.active) {
        if (g_st.simulated && !g_st.paused) {
            g_sim_base_sec = sim_current_sec_locked();
        }
        g_st.playing = 0;
        g_st.paused = 1;
        g_st.state = VIDEO_STATE_PAUSED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Paused (Background)");
        snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    }
    pthread_mutex_unlock(&g_lock);

    if (g_native_ready && mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid_copy);
        ls_call_media("pause", b, on_log_reply, NULL);
        snprintf(b, sizeof(b), "{\"connectionId\":\"%s\"}", mid_copy);
        ls_call_media("notifyBackground", b, on_log_reply, NULL);
    }
}

void video_notify_foreground(void) {
    char mid_copy[96] = "";
    pthread_mutex_lock(&g_lock);
    g_in_background = 0;
    if (g_st.active && g_media_id[0]) {
        snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    }
    pthread_mutex_unlock(&g_lock);

    if (g_native_ready && mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"connectionId\":\"%s\"}", mid_copy);
        ls_call_media("notifyForeground", b, on_log_reply, NULL);
    }
}

void video_toggle_pause(void) {
    char mid_copy[96] = "";
    int want_pause = 0;

    pthread_mutex_lock(&g_lock);
    if (!g_st.active || g_st.state == VIDEO_STATE_ERROR) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    if (g_st.simulated) {
        if (g_st.paused) {
            g_st.paused = 0;
            g_st.playing = 1;
            g_st.ended = 0;
            g_st.state = VIDEO_STATE_PLAYING;
            g_sim_start_ms = now_mono_ms();
        } else {
            g_sim_base_sec = sim_current_sec_locked();
            g_st.playing = 0;
            g_st.paused = 1;
            g_st.state = VIDEO_STATE_PAUSED;
        }
        pthread_mutex_unlock(&g_lock);
        return;
    }
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    want_pause = !g_st.paused;
    pthread_mutex_unlock(&g_lock);

    if (mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid_copy);
        ls_call_media(want_pause ? "pause" : "play", b, on_log_reply, NULL);
    }
}

void video_seek_absolute(double target_sec) {
    if (!isfinite(target_sec)) return;
    char mid_copy[96] = "";
    double target = target_sec;
    double dur_snap = 0.0;
    unsigned my_sess = 0;

    pthread_mutex_lock(&g_lock);
    if (!g_st.active || g_st.state == VIDEO_STATE_ERROR) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    if (target < 0.0) target = 0.0;
    if (g_st.duration_sec > 5.0 && target > g_st.duration_sec - 2.0) target = g_st.duration_sec - 2.0;
    dur_snap = g_st.duration_sec;

    g_st.ended = 0;
    if (g_st.simulated) {
        g_sim_base_sec = target;
        g_sim_start_ms = now_mono_ms();
        g_st.current_sec = target;
        pthread_mutex_unlock(&g_lock);
        fprintf(stderr, "[video] seek -> %lld ms (dur=%.1fs)\n", (long long)(target * 1000.0), dur_snap);
        return;
    }
    if (g_native_ready && !g_media_id[0]) {
        g_pending_resume_sec = target;
        pthread_mutex_unlock(&g_lock);
        return;
    }
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    my_sess = g_session;
    g_st.current_sec = target;
    g_st.state = VIDEO_STATE_SEEKING;
    g_pending_seeks++;
    g_seek_target_sec = target;
    g_seek_guard_until_ms = now_mono_ms() + 2000;
    pthread_mutex_unlock(&g_lock);

    if (mid_copy[0]) {
        long long pos_ms = (long long)(target * 1000.0);
        fprintf(stderr, "[video] seek -> %lld ms (dur=%.1fs)\n", pos_ms, dur_snap);
        char b[192];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\",\"position\":%lld}", mid_copy, pos_ms);
        if (!ls_call_media("seek", b, on_log_reply, NULL)) {
            pthread_mutex_lock(&g_lock);
            if (my_sess == g_session) {
                if (g_pending_seeks > 0) g_pending_seeks--;
                if (g_pending_seeks == 0 && g_st.state == VIDEO_STATE_SEEKING) {
                    g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
                    g_st.playing = g_st.paused ? 0 : 1;
                }
            }
            pthread_mutex_unlock(&g_lock);
        }
    }
}

void video_seek_relative(double delta_sec) {
    double cur = 0.0;
    pthread_mutex_lock(&g_lock);
    if (!g_st.active) { pthread_mutex_unlock(&g_lock); return; }
    cur = g_st.simulated ? sim_current_sec_locked() : g_st.current_sec;
    pthread_mutex_unlock(&g_lock);
    video_seek_absolute(cur + delta_sec);
}

void video_poll_main_thread(void) {
    int pending = 0;
    int vw = 1920, vh = 1080, mode = 0;
    pthread_mutex_lock(&g_lock);
    if (g_pending_rect_update) {
        pending = 1;
        vw = g_pending_rect_vw;
        vh = g_pending_rect_vh;
        mode = g_pending_rect_mode;
        g_pending_rect_update = 0;
    }
    pthread_mutex_unlock(&g_lock);
    if (pending) {
        apply_exported_window_rect(vw, vh, mode);
    }
}

void video_get_status(VideoStatus *out) {
    if (!out) return;
    pthread_mutex_lock(&g_lock);
    if (g_st.active && g_st.simulated) {
        g_st.current_sec = sim_current_sec_locked();
    } else if ((g_pending_seeks > 0 || g_st.state == VIDEO_STATE_SEEKING) &&
               now_mono_ms() >= g_seek_guard_until_ms) {
        g_pending_seeks = 0;
        if (g_st.state == VIDEO_STATE_SEEKING) {
            g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
            g_st.playing = g_st.paused ? 0 : 1;
        }
    }
    if (g_st.play_rate <= 0.05) g_st.play_rate = 1.0;
    *out = g_st;
    pthread_mutex_unlock(&g_lock);
}

#ifdef CINEMANA_HOST_TEST
void video_test_reset_session(int active, VideoState state, double current_sec, double duration_sec) {
    pthread_mutex_lock(&g_lock);
    g_session++;
    memset(&g_st, 0, sizeof(g_st));
    g_st.active = active;
    g_st.state = state;
    g_st.playing = (state == VIDEO_STATE_PLAYING) ? 1 : 0;
    g_st.paused = (state == VIDEO_STATE_PAUSED) ? 1 : 0;
    g_st.current_sec = current_sec;
    g_st.duration_sec = duration_sec;
    g_st.play_rate = 1.0;
    g_prev_play_rate = 1.0;
    g_pending_seeks = 0;
    g_seek_target_sec = 0.0;
    g_seek_guard_until_ms = 0;
    g_pending_resume_sec = 0.0;
    g_pending_rect_update = 0;
    g_in_background = 0;
    g_media_id[0] = '\0';
    pthread_mutex_unlock(&g_lock);
}

void video_test_set_seeking(double target_sec, int64_t guard_offset_ms) {
    pthread_mutex_lock(&g_lock);
    g_st.current_sec = target_sec;
    g_st.state = VIDEO_STATE_SEEKING;
    g_pending_seeks++;
    g_seek_target_sec = target_sec;
    g_seek_guard_until_ms = now_mono_ms() + guard_offset_ms;
    pthread_mutex_unlock(&g_lock);
}

void video_test_apply_subscribe_json(const char *json) {
    if (!json) return;
    cJSON *root = cJSON_Parse(json);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        return;
    }
    pthread_mutex_lock(&g_lock);
    process_subscribe_json_locked(root, NULL, 0, NULL, NULL, NULL, NULL, 0);
    pthread_mutex_unlock(&g_lock);
    cJSON_Delete(root);
}
#endif
