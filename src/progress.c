#include "progress.h"
#include "util.h"
#include "../third_party/cJSON.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_PROGRESS_ENTRIES 100

static pthread_mutex_t g_prog_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_prog_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t  g_prog_flushed_cond = PTHREAD_COND_INITIALIZER;

static ProgressEntry g_entries[MAX_PROGRESS_ENTRIES];
static int g_entry_count = 0;
static char g_store_path[512] = "";
static uint32_t g_prog_gen = 1;

static int g_prog_dirty = 0;
static int g_prog_writing = 0;
static int g_prog_thread_started = 0;
static int g_prog_thread_stop = 0;
static pthread_t g_prog_thread;

static char *serialize_entries(const ProgressEntry *entries, int count) {
    cJSON *root = cJSON_CreateArray();
    if (!root) return NULL;
    for (int i = 0; i < count; i++) {
        cJSON *obj = cJSON_CreateObject();
        if (!obj) continue;
        cJSON_AddStringToObject(obj, "id", entries[i].id);
        if (entries[i].title[0]) cJSON_AddStringToObject(obj, "title", entries[i].title);
        if (entries[i].poster_url[0]) cJSON_AddStringToObject(obj, "poster_url", entries[i].poster_url);
        if (entries[i].year[0]) cJSON_AddStringToObject(obj, "year", entries[i].year);
        cJSON_AddNumberToObject(obj, "kind", entries[i].kind ? entries[i].kind : 1);
        cJSON_AddNumberToObject(obj, "current_sec", entries[i].current_sec);
        cJSON_AddNumberToObject(obj, "duration_sec", entries[i].duration_sec);
        cJSON_AddNumberToObject(obj, "percent", entries[i].percent);
        cJSON_AddNumberToObject(obj, "updated_at", (double)entries[i].updated_at);
        cJSON_AddItemToArray(root, obj);
    }
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return text;
}

static void *progress_writer_loop(void *arg) {
    (void)arg;
    ProgressEntry *snap = (ProgressEntry *)malloc(sizeof(ProgressEntry) * MAX_PROGRESS_ENTRIES);
    if (!snap) {
        pthread_detach(pthread_self());
        pthread_mutex_lock(&g_prog_lock);
        g_prog_thread_started = 0;
        g_prog_dirty = 0;
        pthread_cond_broadcast(&g_prog_flushed_cond);
        pthread_mutex_unlock(&g_prog_lock);
        return NULL;
    }

    for (;;) {
        int snap_count = 0;
        char path_copy[512] = "";

        pthread_mutex_lock(&g_prog_lock);
        while (!g_prog_dirty && !g_prog_thread_stop) {
            pthread_cond_wait(&g_prog_cond, &g_prog_lock);
        }
        if (!g_prog_dirty && g_prog_thread_stop) {
            pthread_mutex_unlock(&g_prog_lock);
            break;
        }
        g_prog_dirty = 0;
        g_prog_writing = 1;
        snap_count = g_entry_count;
        if (snap_count > MAX_PROGRESS_ENTRIES) snap_count = MAX_PROGRESS_ENTRIES;
        if (snap_count > 0) memcpy(snap, g_entries, (size_t)snap_count * sizeof(ProgressEntry));
        snprintf(path_copy, sizeof(path_copy), "%s", g_store_path);
        pthread_mutex_unlock(&g_prog_lock);

        if (path_copy[0]) {
            char *text = serialize_entries(snap, snap_count);
            if (text) {
                util_atomic_write_file(path_copy, text, strlen(text), 1);
                free(text);
            }
        }

        pthread_mutex_lock(&g_prog_lock);
        g_prog_writing = 0;
        if (!g_prog_dirty) {
            pthread_cond_broadcast(&g_prog_flushed_cond);
        }
        pthread_mutex_unlock(&g_prog_lock);
    }

    free(snap);
    return NULL;
}

static void ensure_writer_started_locked(void) {
    if (g_prog_thread_started) return;
    g_prog_thread_stop = 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    if (pthread_create(&g_prog_thread, &attr, progress_writer_loop, NULL) == 0) {
        g_prog_thread_started = 1;
    }
    pthread_attr_destroy(&attr);
}

static void schedule_persist_locked(void) {
    __atomic_fetch_add(&g_prog_gen, 1u, __ATOMIC_RELEASE);
    if (!g_store_path[0]) return;
    ensure_writer_started_locked();
    if (g_prog_thread_started) {
        g_prog_dirty = 1;
        pthread_cond_signal(&g_prog_cond);
    } else {
        /* Fallback if thread creation failed */
        char *text = serialize_entries(g_entries, g_entry_count);
        if (text) {
            util_atomic_write_file(g_store_path, text, strlen(text), 1);
            free(text);
        }
    }
}

static void wait_flush_locked(void) {
    if (!g_prog_thread_started) return;
    if (g_prog_dirty) pthread_cond_signal(&g_prog_cond);
    while (g_prog_dirty || g_prog_writing) {
        pthread_cond_wait(&g_prog_flushed_cond, &g_prog_lock);
    }
}

void progress_flush_sync(void) {
    pthread_mutex_lock(&g_prog_lock);
    wait_flush_locked();
    pthread_mutex_unlock(&g_prog_lock);
}

void progress_shutdown(void) {
    pthread_t tid;
    int do_join = 0;
    pthread_mutex_lock(&g_prog_lock);
    if (g_prog_thread_started) {
        wait_flush_locked();
        g_prog_thread_stop = 1;
        pthread_cond_signal(&g_prog_cond);
        tid = g_prog_thread;
        g_prog_thread_started = 0;
        do_join = 1;
    }
    pthread_mutex_unlock(&g_prog_lock);
    if (do_join) {
        pthread_join(tid, NULL);
    }
}

uint32_t progress_generation(void) {
    return __atomic_load_n(&g_prog_gen, __ATOMIC_ACQUIRE);
}

void progress_init(const char *custom_path) {
    pthread_mutex_lock(&g_prog_lock);
    /* Wait for any pending async write from previous session before reloading */
    wait_flush_locked();
    ensure_writer_started_locked();

    g_entry_count = 0;
    __atomic_fetch_add(&g_prog_gen, 1u, __ATOMIC_RELEASE);
    util_pick_config_path(custom_path, "cinemana-native-progress.json",
                          g_store_path, sizeof(g_store_path));

    size_t rd = 0;
    char *buf = util_read_file_text(g_store_path, 512 * 1024, &rd);
    if (!buf) {
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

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
        const char *id = util_json_str(el, "id");
        double cur = util_json_double(el, "current_sec", -1.0);
        if (!id || cur < 5.0) continue;

        ProgressEntry e;
        memset(&e, 0, sizeof(e));
        snprintf(e.id, sizeof(e.id), "%s", id);
        const char *title = util_json_str(el, "title");
        const char *poster = util_json_str(el, "poster_url");
        const char *year = util_json_str(el, "year");
        if (title) snprintf(e.title, sizeof(e.title), "%s", title);
        if (poster) snprintf(e.poster_url, sizeof(e.poster_url), "%s", poster);
        if (year) snprintf(e.year, sizeof(e.year), "%s", year);
        e.kind = (util_json_int(el, "kind", 1) == 2) ? 2 : 1;
        e.current_sec = cur;
        double dur = util_json_double(el, "duration_sec", 0.0);
        e.duration_sec = (dur > 0.0) ? dur : 0.0;
        int epct = util_json_int(el, "percent", 1);
        if (epct < 1) epct = 1;
        if (epct > 99) epct = 99;
        e.percent = epct;
        e.updated_at = (long long)util_json_double(el, "updated_at", 0.0);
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
    long long cur_whole = (long long)current_sec;
    long long dur_whole = (long long)duration_sec;

    pthread_mutex_lock(&g_prog_lock);
    int idx = -1;
    for (int i = 0; i < g_entry_count; i++) {
        if (strcmp(g_entries[i].id, id) == 0) {
            idx = i;
            break;
        }
    }

    if (ratio >= 0.93) {
        if (idx >= 0) {
            for (int j = idx; j + 1 < g_entry_count; j++) {
                g_entries[j] = g_entries[j + 1];
            }
            g_entry_count--;
            schedule_persist_locked();
        }
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    if (current_sec < 5.0) {
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    /* Skip redundant disk writes when playback is paused at the exact same second */
    if (idx == 0 &&
        (long long)g_entries[0].current_sec == cur_whole &&
        (long long)g_entries[0].duration_sec == dur_whole &&
        (!title || !title[0] || strcmp(g_entries[0].title, title) == 0)) {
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

    e.current_sec = (double)cur_whole;
    e.duration_sec = (double)dur_whole;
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

    schedule_persist_locked();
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
    schedule_persist_locked();
    pthread_mutex_unlock(&g_prog_lock);
}
