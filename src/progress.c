#include "progress.h"
#include "../third_party/cJSON.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_PROGRESS_ENTRIES 100

static pthread_mutex_t g_prog_lock = PTHREAD_MUTEX_INITIALIZER;
static ProgressEntry g_entries[MAX_PROGRESS_ENTRIES];
static int g_entry_count = 0;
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
        snprintf(g_store_path, sizeof(g_store_path), "%s/cinemana-native-progress.json", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (is_dir_writable(home)) {
        snprintf(g_store_path, sizeof(g_store_path), "%s/.cinemana-native-progress.json", home);
        return;
    }
    if (is_dir_writable("/media/developer")) {
        snprintf(g_store_path, sizeof(g_store_path), "/media/developer/cinemana-native-progress.json");
        return;
    }
    snprintf(g_store_path, sizeof(g_store_path), "/tmp/cinemana-native-progress.json");
}

static void persist_locked(void) {
    if (!g_store_path[0]) return;
    cJSON *root = cJSON_CreateArray();
    if (!root) return;

    for (int i = 0; i < g_entry_count; i++) {
        cJSON *obj = cJSON_CreateObject();
        if (!obj) continue;
        cJSON_AddStringToObject(obj, "id", g_entries[i].id);
        if (g_entries[i].title[0]) cJSON_AddStringToObject(obj, "title", g_entries[i].title);
        if (g_entries[i].poster_url[0]) cJSON_AddStringToObject(obj, "poster_url", g_entries[i].poster_url);
        if (g_entries[i].year[0]) cJSON_AddStringToObject(obj, "year", g_entries[i].year);
        cJSON_AddNumberToObject(obj, "kind", g_entries[i].kind ? g_entries[i].kind : 1);
        cJSON_AddNumberToObject(obj, "current_sec", g_entries[i].current_sec);
        cJSON_AddNumberToObject(obj, "duration_sec", g_entries[i].duration_sec);
        cJSON_AddNumberToObject(obj, "percent", g_entries[i].percent);
        cJSON_AddNumberToObject(obj, "updated_at", (double)g_entries[i].updated_at);
        cJSON_AddItemToArray(root, obj);
    }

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
            if (rename(tmp_path, g_store_path) != 0) {
                unlink(tmp_path);
            }
        } else {
            unlink(tmp_path);
        }
    }
    free(text);
}

void progress_init(const char *custom_path) {
    pthread_mutex_lock(&g_prog_lock);
    g_entry_count = 0;
    pick_store_path(custom_path);

    FILE *f = fopen(g_store_path, "rb");
    if (!f) {
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 512 * 1024) {
        fclose(f);
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';

    cJSON *root = cJSON_ParseWithLength(buf, rd);
    free(buf);
    if (!root || !cJSON_IsArray(root)) {
        if (root) cJSON_Delete(root);
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, root) {
        if (g_entry_count >= MAX_PROGRESS_ENTRIES) break;
        if (!cJSON_IsObject(el)) continue;
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(el, "id");
        const cJSON *title = cJSON_GetObjectItemCaseSensitive(el, "title");
        const cJSON *poster = cJSON_GetObjectItemCaseSensitive(el, "poster_url");
        const cJSON *year = cJSON_GetObjectItemCaseSensitive(el, "year");
        const cJSON *kind = cJSON_GetObjectItemCaseSensitive(el, "kind");
        const cJSON *cur = cJSON_GetObjectItemCaseSensitive(el, "current_sec");
        const cJSON *dur = cJSON_GetObjectItemCaseSensitive(el, "duration_sec");
        const cJSON *pct = cJSON_GetObjectItemCaseSensitive(el, "percent");
        const cJSON *upd = cJSON_GetObjectItemCaseSensitive(el, "updated_at");
        if (!cJSON_IsString(id) || !id->valuestring || !id->valuestring[0]) continue;
        if (!cJSON_IsNumber(cur) || !isfinite(cur->valuedouble) || cur->valuedouble < 5.0) continue;

        ProgressEntry e;
        memset(&e, 0, sizeof(e));
        snprintf(e.id, sizeof(e.id), "%s", id->valuestring);
        if (cJSON_IsString(title) && title->valuestring) {
            snprintf(e.title, sizeof(e.title), "%s", title->valuestring);
        }
        if (cJSON_IsString(poster) && poster->valuestring) {
            snprintf(e.poster_url, sizeof(e.poster_url), "%s", poster->valuestring);
        }
        if (cJSON_IsString(year) && year->valuestring) {
            snprintf(e.year, sizeof(e.year), "%s", year->valuestring);
        }
        e.kind = (cJSON_IsNumber(kind) && (int)kind->valuedouble == 2) ? 2 : 1;
        e.current_sec = cur->valuedouble;
        e.duration_sec = (cJSON_IsNumber(dur) && isfinite(dur->valuedouble) && dur->valuedouble > 0.0)
                             ? dur->valuedouble : 0.0;
        int epct = (cJSON_IsNumber(pct) && isfinite(pct->valuedouble)) ? (int)pct->valuedouble : 1;
        if (epct < 1) epct = 1;
        if (epct > 99) epct = 99;
        e.percent = epct;
        e.updated_at = (cJSON_IsNumber(upd) && isfinite(upd->valuedouble)) ? (long long)upd->valuedouble : 0;
        g_entries[g_entry_count++] = e;
    }
    cJSON_Delete(root);
    fprintf(stderr, "[progress] loaded %d entries from %s\n", g_entry_count, g_store_path);
    pthread_mutex_unlock(&g_prog_lock);
}

int progress_get(const char *id, ProgressEntry *out) {
    if (!id || !id[0]) return 0;
    pthread_mutex_lock(&g_prog_lock);
    for (int i = 0; i < g_entry_count; i++) {
        if (strcmp(g_entries[i].id, id) == 0 && g_entries[i].current_sec >= 5.0) {
            if (out) *out = g_entries[i];
            pthread_mutex_unlock(&g_prog_lock);
            return 1;
        }
    }
    pthread_mutex_unlock(&g_prog_lock);
    return 0;
}

void progress_save_meta(const char *id, const char *title, const char *poster_url,
                        const char *year, int kind,
                        double current_sec, double duration_sec) {
    if (!id || !id[0] || !isfinite(current_sec) || !isfinite(duration_sec) || duration_sec < 10.0) return;
    double ratio = current_sec / duration_sec;

    pthread_mutex_lock(&g_prog_lock);
    int idx = -1;
    for (int i = 0; i < g_entry_count; i++) {
        if (strcmp(g_entries[i].id, id) == 0) {
            idx = i;
            break;
        }
    }

    if (ratio >= 0.93) {
        /* Completed -> clear saved resume entry */
        if (idx >= 0) {
            for (int j = idx; j + 1 < g_entry_count; j++) {
                g_entries[j] = g_entries[j + 1];
            }
            g_entry_count--;
            persist_locked();
        }
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    if (current_sec < 5.0) {
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    ProgressEntry e;
    if (idx >= 0) {
        e = g_entries[idx];
    } else {
        memset(&e, 0, sizeof(e));
        snprintf(e.id, sizeof(e.id), "%s", id);
        e.kind = 1;
    }
    if (title && title[0]) snprintf(e.title, sizeof(e.title), "%s", title);
    if (poster_url && poster_url[0]) snprintf(e.poster_url, sizeof(e.poster_url), "%s", poster_url);
    if (year && year[0]) snprintf(e.year, sizeof(e.year), "%s", year);
    if (kind == 1 || kind == 2) e.kind = kind;

    e.current_sec = (double)((long long)current_sec);
    e.duration_sec = (double)((long long)duration_sec);
    int pct = (int)(ratio * 100.0 + 0.5);
    if (pct < 1) pct = 1;
    if (pct > 99) pct = 99;
    e.percent = pct;
    e.updated_at = (long long)time(NULL);

    if (idx >= 0) {
        for (int j = idx; j > 0; j--) {
            g_entries[j] = g_entries[j - 1];
        }
        g_entries[0] = e;
    } else {
        if (g_entry_count < MAX_PROGRESS_ENTRIES) g_entry_count++;
        for (int j = g_entry_count - 1; j > 0; j--) {
            g_entries[j] = g_entries[j - 1];
        }
        g_entries[0] = e;
    }

    persist_locked();
    pthread_mutex_unlock(&g_prog_lock);
}

void progress_save(const char *id, double current_sec, double duration_sec) {
    progress_save_meta(id, NULL, NULL, NULL, 0, current_sec, duration_sec);
}

int progress_list_recent(ProgressEntry *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    pthread_mutex_lock(&g_prog_lock);
    int n = g_entry_count < max_count ? g_entry_count : max_count;
    for (int i = 0; i < n; i++) {
        out[i] = g_entries[i];
    }
    pthread_mutex_unlock(&g_prog_lock);
    return n;
}

void progress_clear_all(void) {
    pthread_mutex_lock(&g_prog_lock);
    g_entry_count = 0;
    persist_locked();
    pthread_mutex_unlock(&g_prog_lock);
}
