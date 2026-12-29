#include "settings.h"
#include "../third_party/cJSON.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static pthread_mutex_t g_settings_lock = PTHREAD_MUTEX_INITIALIZER;
static AppSettings g_settings;
static int g_settings_ready = 0;
static char g_store_path[512] = "";

static int is_dir_writable(const char *dir) {
    return dir && dir[0] && access(dir, W_OK | X_OK) == 0;
}

static void pick_store_path(const char *custom_path) {
    if (custom_path && custom_path[0]) {
        snprintf(g_store_path, sizeof(g_store_path), "%s", custom_path);
        return;
    }
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (is_dir_writable(xdg)) {
        snprintf(g_store_path, sizeof(g_store_path), "%s/cinemana-native-settings.json", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (is_dir_writable(home)) {
        snprintf(g_store_path, sizeof(g_store_path), "%s/.cinemana-native-settings.json", home);
        return;
    }
    if (is_dir_writable("/media/developer")) {
        snprintf(g_store_path, sizeof(g_store_path), "/media/developer/cinemana-native-settings.json");
        return;
    }
    snprintf(g_store_path, sizeof(g_store_path), "/tmp/cinemana-native-settings.json");
}

static void trim_and_copy(char *dst, size_t cap, const char *src, int lowercase) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    while (*src && isspace((unsigned char)*src)) src++;
    size_t len = strlen(src);
    while (len > 0 && isspace((unsigned char)src[len - 1])) len--;
    if (len >= cap) len = cap - 1;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)src[i];
        dst[i] = lowercase ? (char)tolower(ch) : (char)ch;
    }
    dst[len] = '\0';
}

void settings_defaults(AppSettings *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->preferred_quality[0] = '\0';
    snprintf(out->preferred_sub_lang, sizeof(out->preferred_sub_lang), "ar");
    out->sub_enabled = 1;
    out->sub_size_level = 1;
    out->seek_step_sec = 10;
    out->auto_play_next_episode = 1;
    out->video_scale_mode = 0;
    out->show_dev_hud = 0;
}

void settings_sanitize(AppSettings *s) {
    if (!s) return;
    char qtmp[sizeof(s->preferred_quality)];
    s->preferred_quality[sizeof(s->preferred_quality) - 1] = '\0';
    trim_and_copy(qtmp, sizeof(qtmp), s->preferred_quality, 0);
    snprintf(s->preferred_quality, sizeof(s->preferred_quality), "%s", qtmp);

    char ltmp[sizeof(s->preferred_sub_lang)];
    s->preferred_sub_lang[sizeof(s->preferred_sub_lang) - 1] = '\0';
    trim_and_copy(ltmp, sizeof(ltmp), s->preferred_sub_lang, 1);
    if (!ltmp[0]) {
        snprintf(s->preferred_sub_lang, sizeof(s->preferred_sub_lang), "ar");
    } else {
        snprintf(s->preferred_sub_lang, sizeof(s->preferred_sub_lang), "%s", ltmp);
    }

    s->sub_enabled = s->sub_enabled ? 1 : 0;
    if (s->sub_size_level < 0 || s->sub_size_level > 2) {
        s->sub_size_level = 1;
    }
    if (s->seek_step_sec != 10 && s->seek_step_sec != 15 && s->seek_step_sec != 30) {
        s->seek_step_sec = 10;
    }
    s->auto_play_next_episode = s->auto_play_next_episode ? 1 : 0;
    s->video_scale_mode = (s->video_scale_mode == 1) ? 1 : 0;
    s->show_dev_hud = s->show_dev_hud ? 1 : 0;
}

static void ensure_defaults_locked(void) {
    if (!g_settings_ready) {
        settings_defaults(&g_settings);
        g_settings_ready = 1;
    }
}

static void persist_locked(void) {
    if (!g_store_path[0]) return;
    cJSON *root = cJSON_CreateObject();
    if (!root) return;

    cJSON_AddStringToObject(root, "preferred_quality", g_settings.preferred_quality);
    cJSON_AddStringToObject(root, "preferred_sub_lang", g_settings.preferred_sub_lang);
    cJSON_AddNumberToObject(root, "sub_enabled", g_settings.sub_enabled);
    cJSON_AddNumberToObject(root, "sub_size_level", g_settings.sub_size_level);
    cJSON_AddNumberToObject(root, "seek_step_sec", g_settings.seek_step_sec);
    cJSON_AddNumberToObject(root, "auto_play_next_episode", g_settings.auto_play_next_episode);
    cJSON_AddNumberToObject(root, "video_scale_mode", g_settings.video_scale_mode);
    cJSON_AddNumberToObject(root, "show_dev_hud", g_settings.show_dev_hud);

    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!text) return;

    char tmp_path[560];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_store_path);
    FILE *f = fopen(tmp_path, "wb");
    if (f) {
        size_t len = strlen(text);
        int ok = (fwrite(text, 1, len, f) == len);
        if (ok) {
            if (fflush(f) != 0) ok = 0;
            if (ok && fsync(fileno(f)) != 0) ok = 0;
        }
        if (fclose(f) != 0) ok = 0;
        if (ok) {
            if (rename(tmp_path, g_store_path) != 0) unlink(tmp_path);
        } else {
            unlink(tmp_path);
        }
    }
    free(text);
}

static int json_bool_or_int(const cJSON *obj, const char *key, int def_val) {
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it) ? 1 : 0;
    if (cJSON_IsNumber(it)) return (int)it->valuedouble;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) return atoi(it->valuestring);
    return def_val;
}

void settings_init(const char *custom_path) {
    pthread_mutex_lock(&g_settings_lock);
    settings_defaults(&g_settings);
    g_settings_ready = 1;
    pick_store_path(custom_path);

    FILE *f = fopen(g_store_path, "rb");
    if (!f) {
        pthread_mutex_unlock(&g_settings_lock);
        return;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 64 * 1024) {
        fclose(f);
        pthread_mutex_unlock(&g_settings_lock);
        return;
    }

    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        pthread_mutex_unlock(&g_settings_lock);
        return;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';

    cJSON *root = cJSON_ParseWithLength(buf, rd);
    free(buf);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        pthread_mutex_unlock(&g_settings_lock);
        return;
    }

    const cJSON *pq = cJSON_GetObjectItemCaseSensitive(root, "preferred_quality");
    if (cJSON_IsString(pq) && pq->valuestring) {
        snprintf(g_settings.preferred_quality, sizeof(g_settings.preferred_quality), "%s", pq->valuestring);
    }
    const cJSON *pl = cJSON_GetObjectItemCaseSensitive(root, "preferred_sub_lang");
    if (cJSON_IsString(pl) && pl->valuestring) {
        snprintf(g_settings.preferred_sub_lang, sizeof(g_settings.preferred_sub_lang), "%s", pl->valuestring);
    }
    g_settings.sub_enabled = json_bool_or_int(root, "sub_enabled", g_settings.sub_enabled);
    g_settings.sub_size_level = json_bool_or_int(root, "sub_size_level", g_settings.sub_size_level);
    g_settings.seek_step_sec = json_bool_or_int(root, "seek_step_sec", g_settings.seek_step_sec);
    g_settings.auto_play_next_episode = json_bool_or_int(root, "auto_play_next_episode", g_settings.auto_play_next_episode);
    g_settings.video_scale_mode = json_bool_or_int(root, "video_scale_mode", g_settings.video_scale_mode);
    g_settings.show_dev_hud = json_bool_or_int(root, "show_dev_hud", g_settings.show_dev_hud);

    cJSON_Delete(root);
    settings_sanitize(&g_settings);
    fprintf(stderr, "[settings] loaded from %s (q=%s sub=%s/%d size=%d seek=%d auto=%d scale=%d hud=%d)\n",
            g_store_path,
            g_settings.preferred_quality[0] ? g_settings.preferred_quality : "auto",
            g_settings.preferred_sub_lang,
            g_settings.sub_enabled,
            g_settings.sub_size_level,
            g_settings.seek_step_sec,
            g_settings.auto_play_next_episode,
            g_settings.video_scale_mode,
            g_settings.show_dev_hud);
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_get(AppSettings *out) {
    if (!out) return;
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    *out = g_settings;
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_save(const AppSettings *in) {
    if (!in) return;
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings = *in;
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_preferred_quality(const char *quality) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    snprintf(g_settings.preferred_quality, sizeof(g_settings.preferred_quality), "%s", quality ? quality : "");
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_preferred_sub_lang(const char *lang) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    snprintf(g_settings.preferred_sub_lang, sizeof(g_settings.preferred_sub_lang), "%s", lang ? lang : "ar");
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_sub_enabled(int enabled) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.sub_enabled = enabled ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_sub_size_level(int level) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.sub_size_level = level;
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_seek_step_sec(int sec) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.seek_step_sec = sec;
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_auto_play_next_episode(int enabled) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.auto_play_next_episode = enabled ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_video_scale_mode(int mode) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.video_scale_mode = (mode == 1) ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_show_dev_hud(int show) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.show_dev_hud = show ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}
