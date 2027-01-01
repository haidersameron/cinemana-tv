#include "api.h"
#include "http.h"
#include "poster_cache.h"
#include "progress.h"
#include "search_fuzzy.h"
#include "settings.h"
#include "util.h"

#include "../third_party/cJSON.h"

#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define API_POOL_WORKERS   4
#define API_JOB_QUEUE_MAX  128

typedef void (*ApiJobFn)(void *arg);

typedef struct {
    ApiJobFn fn;
    void *arg;
} ApiJob;

static AppDataState *g_data = NULL;
static ApiBenchLogFn g_bench_cb = NULL;

static pthread_mutex_t g_pool_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_pool_cond = PTHREAD_COND_INITIALIZER;
static ApiJob          g_pool_q[API_JOB_QUEUE_MAX];
static int             g_pool_head = 0;
static int             g_pool_tail = 0;
static int             g_pool_count = 0;
static int             g_pool_running = 0;
static pthread_t       g_pool_tids[API_POOL_WORKERS];
static int             g_pool_tid_ok[API_POOL_WORKERS];

static void api_log(const char *msg) {
    if (g_bench_cb && msg) g_bench_cb(msg);
}

static int api_pool_is_running(void) {
    return __atomic_load_n(&g_pool_running, __ATOMIC_ACQUIRE);
}

static int api_pool_submit(ApiJobFn fn, void *arg) {
    if (!fn) {
        free(arg);
        return 0;
    }
    pthread_mutex_lock(&g_pool_lock);
    if (!g_pool_running || g_pool_count >= API_JOB_QUEUE_MAX) {
        pthread_mutex_unlock(&g_pool_lock);
        free(arg);
        return 0;
    }
    g_pool_q[g_pool_tail].fn = fn;
    g_pool_q[g_pool_tail].arg = arg;
    g_pool_tail = (g_pool_tail + 1) % API_JOB_QUEUE_MAX;
    g_pool_count++;
    pthread_cond_signal(&g_pool_cond);
    pthread_mutex_unlock(&g_pool_lock);
    return 1;
}

static void *api_pool_worker(void *arg) {
    (void)arg;
    for (;;) {
        ApiJob job = { NULL, NULL };
        pthread_mutex_lock(&g_pool_lock);
        while (g_pool_running && g_pool_count == 0) {
            pthread_cond_wait(&g_pool_cond, &g_pool_lock);
        }
        if (!g_pool_running) {
            pthread_mutex_unlock(&g_pool_lock);
            break;
        }
        job = g_pool_q[g_pool_head];
        g_pool_head = (g_pool_head + 1) % API_JOB_QUEUE_MAX;
        g_pool_count--;
        pthread_mutex_unlock(&g_pool_lock);

        if (job.fn) job.fn(job.arg);
    }
    return NULL;
}

void api_data_init(AppDataState *data) {
    if (!data) return;
    memset(data, 0, sizeof(*data));
    pthread_mutex_init(&data->lock, NULL);
    snprintf(data->active_host, sizeof(data->active_host),
             "https://cinemana.shabakaty.cc/api/android/");
    catalog_list_init(&data->hero);
    catalog_list_init(&data->cw);
    catalog_list_init(&data->newly_added);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) {
        catalog_list_init(&data->home_groups[gi].list);
    }
    data->movies_tab.video_kind = 1;
    data->series_tab.video_kind = 2;
    for (int ci = 0; ci < MAX_BROWSE_CATS; ci++) {
        catalog_list_init(&data->movies_tab.rows[ci].list);
        catalog_list_init(&data->series_tab.rows[ci].list);
    }
    catalog_list_init(&data->search_list);
    catalog_list_init(&data->series_detail.episodes);
    catalog_list_init(&data->series_detail.recommendations);
    catalog_list_init(&data->col_videos);
}

void api_data_free(AppDataState *data) {
    if (!data) return;
    pthread_mutex_lock(&data->lock);
    catalog_list_free(&data->hero);
    catalog_list_free(&data->cw);
    catalog_list_free(&data->newly_added);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) {
        catalog_list_free(&data->home_groups[gi].list);
    }
    for (int ci = 0; ci < MAX_BROWSE_CATS; ci++) {
        catalog_list_free(&data->movies_tab.rows[ci].list);
        catalog_list_free(&data->series_tab.rows[ci].list);
    }
    catalog_list_free(&data->search_list);
    catalog_list_free(&data->series_detail.episodes);
    catalog_list_free(&data->series_detail.recommendations);
    catalog_list_free(&data->col_videos);
    for (int ci = 0; ci < data->collection_count && ci < MAX_COLLECTIONS; ci++) {
        catalog_collection_free(&data->collections[ci]);
    }
    free(data->sub_res.sub_bytes);
    data->sub_res.sub_bytes = NULL;
    pthread_mutex_unlock(&data->lock);
    pthread_mutex_destroy(&data->lock);
}

void api_pool_init(AppDataState *data, ApiBenchLogFn bench_cb) {
    g_data = data;
    g_bench_cb = bench_cb;
    pthread_mutex_lock(&g_pool_lock);
    g_pool_head = 0;
    g_pool_tail = 0;
    g_pool_count = 0;
    __atomic_store_n(&g_pool_running, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g_pool_lock);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    for (int i = 0; i < API_POOL_WORKERS; i++) {
        g_pool_tid_ok[i] = (pthread_create(&g_pool_tids[i], &attr, api_pool_worker, NULL) == 0);
    }
    pthread_attr_destroy(&attr);
}

void api_pool_begin_shutdown(void) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_pool_running, 0, __ATOMIC_RELEASE);
    pthread_cond_broadcast(&g_pool_cond);
    pthread_mutex_unlock(&g_pool_lock);
}

void api_pool_shutdown(void) {
    api_pool_begin_shutdown();
    for (int i = 0; i < API_POOL_WORKERS; i++) {
        if (g_pool_tid_ok[i]) {
            pthread_join(g_pool_tids[i], NULL);
            g_pool_tid_ok[i] = 0;
        }
    }
    /* Free any queued job payloads that never started */
    pthread_mutex_lock(&g_pool_lock);
    while (g_pool_count > 0) {
        free(g_pool_q[g_pool_head].arg);
        g_pool_head = (g_pool_head + 1) % API_JOB_QUEUE_MAX;
        g_pool_count--;
    }
    pthread_mutex_unlock(&g_pool_lock);
}

/* ============================================================================
 * HTTP Failover & JSON Helpers
 * ============================================================================ */
static int api_get_with_failover(const char *path, long timeout_ms, HttpResponse *out) {
    char base[128];
    pthread_mutex_lock(&g_data->lock);
    snprintf(base, sizeof(base), "%s", g_data->active_host);
    pthread_mutex_unlock(&g_data->lock);

    char url[1408];
    snprintf(url, sizeof(url), "%s%s", base, path);
    if (http_get(url, timeout_ms, 4 * 1024 * 1024, out)) return 1;
    http_response_free(out);
    if (!api_pool_is_running()) return 0;

    const char *alt = strstr(base, ".com")
        ? "https://cinemana.shabakaty.cc/api/android/"
        : "https://cinemana.shabakaty.com/api/android/";
    snprintf(url, sizeof(url), "%s%s", alt, path);
    if (http_get(url, timeout_ms, 4 * 1024 * 1024, out)) {
        pthread_mutex_lock(&g_data->lock);
        snprintf(g_data->active_host, sizeof(g_data->active_host), "%s", alt);
        pthread_mutex_unlock(&g_data->lock);
        return 1;
    }
    return 0;
}

static int fetch_json_array_into_list(const char *path, int default_kind,
                                      CatalogList *tmp_out, char *err_out, size_t err_cap) {
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "تعذر الاتصال بالسيرفر (%.90s)",
                     res.error[0] ? res.error : "offline");
        }
        http_response_free(&res);
        return -1;
    }
    cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!root) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "استجابة غير صالحة من السيرفر");
        return -1;
    }

    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "videos");
    if (!cJSON_IsArray(arr)) arr = cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(arr)) arr = cJSON_GetObjectItemCaseSensitive(root, "content");
    int count = 0;
    if (cJSON_IsArray(arr)) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, arr) {
            CatalogItem item;
            if (catalog_parse_item(el, default_kind, &item)) {
                catalog_list_push_dedup(tmp_out, &item);
                count++;
            }
        }
    }
    cJSON_Delete(root);
    return count;
}

static int fetch_staff_filmography_into_list(const char *path, CatalogList *tmp_out,
                                             char *err_out, size_t err_cap) {
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "تعذر الاتصال بالسيرفر (%.90s)",
                     res.error[0] ? res.error : "offline");
        }
        http_response_free(&res);
        return -1;
    }
    cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!root) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "استجابة غير صالحة من السيرفر");
        return -1;
    }

    int count = 0;
    const cJSON *sources[2] = { root, cJSON_GetObjectItemCaseSensitive(root, "data") };
    static const char *const keys[] = {
        "videos", "movies", "series", "content", "works", "items", "filmography", "data"
    };
    if (cJSON_IsArray(root)) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, root) {
            CatalogItem it;
            if (catalog_parse_item(el, 1, &it)) {
                catalog_list_push_dedup(tmp_out, &it);
                count++;
            }
        }
    } else {
        for (int s = 0; s < 2; s++) {
            if (!cJSON_IsObject(sources[s])) continue;
            for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
                const cJSON *arr = cJSON_GetObjectItemCaseSensitive(sources[s], keys[k]);
                if (!cJSON_IsArray(arr)) continue;
                int def_k = (strcmp(keys[k], "series") == 0) ? 2 : 1;
                const cJSON *el = NULL;
                cJSON_ArrayForEach(el, arr) {
                    CatalogItem it;
                    if (catalog_parse_item(el, def_k, &it)) {
                        catalog_list_push_dedup(tmp_out, &it);
                        count++;
                    }
                }
            }
        }
    }
    cJSON_Delete(root);
    return count;
}

static void probe_outage_diagnostics(char *out, size_t cap) {
    char comp[128] = "";
    int status_degraded = 0;
    int status_reachable = 0;

    HttpResponse sres;
    if (http_get("https://6b1m6vnfz2jk.statuspage.io/api/v2/components.json",
                 4000, 512 * 1024, &sres)) {
        status_reachable = 1;
        cJSON *sroot = cJSON_ParseWithLength((const char *)sres.data, sres.size);
        if (sroot) {
            status_degraded = catalog_parse_statuspage_degraded(sroot, comp, sizeof(comp));
            cJSON_Delete(sroot);
        }
    }
    http_response_free(&sres);

    HttpResponse hres;
    int ha_ok = http_get("https://cinemana.shabakaty.com/hacheckphp.php", 4000, 64 * 1024, &hres);
    long ha_code = hres.http_code;
    http_response_free(&hres);

    if (status_degraded && comp[0]) {
        snprintf(out, cap, "عطل مؤقت في خوادم شبكتي سينمانا (%.96s)", comp);
    } else if (status_degraded || (!ha_ok && (ha_code >= 500 || status_reachable))) {
        snprintf(out, cap, "عطل مؤقت في خوادم شبكتي سينمانا");
    } else {
        snprintf(out, cap, "تعذر الاتصال — تأكد من الإنترنت أو من اتصالك بشبكة شبكتي المحلية");
    }
}

void api_refresh_continue_watching_locked(AppDataState *data) {
    if (!data) return;
    ProgressEntry recent[10];
    int n = progress_list_recent(recent, 10);
    catalog_list_reset(&data->cw);
    for (int i = 0; i < n; i++) {
        CatalogItem c;
        memset(&c, 0, sizeof(c));
        snprintf(c.id, sizeof(c.id), "%.31s", recent[i].id);
        snprintf(c.title, sizeof(c.title), "%.191s", recent[i].title[0] ? recent[i].title : recent[i].id);
        snprintf(c.poster_url, sizeof(c.poster_url), "%.511s", recent[i].poster_url);
        snprintf(c.year, sizeof(c.year), "%.15s", recent[i].year);
        c.kind = (recent[i].kind == 2) ? 2 : 1;
        c.progress_percent = recent[i].percent;
        catalog_list_push_dedup(&data->cw, &c);
    }
    app_data_bump_version(data);
}

/* ============================================================================
 * 256-Slot Summary Ring Cache + Non-blocking Prefetch via API Thread Pool
 * ============================================================================ */
int api_summary_lookup_locked(AppDataState *data, const char *id,
                              const char **out_story, int *out_dur) {
    if (out_story) *out_story = NULL;
    if (out_dur) *out_dur = 0;
    if (!data || !id || !id[0]) return 0;
    uint64_t h = util_fnv1a_64(id);
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (data->summaries[i].state == 2 &&
            data->summaries[i].id_hash == h &&
            strcmp(data->summaries[i].id, id) == 0) {
            data->summaries[i].last_used = ++data->summary_clock;
            if (out_story) *out_story = data->summaries[i].story;
            if (out_dur) *out_dur = data->summaries[i].duration_min;
            return 1;
        }
    }
    return 0;
}

typedef struct {
    char id[32];
} SummaryFetchReq;

static void job_summary_fetch(void *arg) {
    SummaryFetchReq *req = (SummaryFetchReq *)arg;
    char vid[32];
    snprintf(vid, sizeof(vid), "%s", req->id);
    free(req);
    if (!api_pool_is_running()) return;

    char path[96];
    snprintf(path, sizeof(path), "allVideoInfo/id/%s", vid);
    char story[512] = "";
    char fetched_poster[512] = "";
    int dur_min = 0;
    int ok = 0;

    HttpResponse res;
    if (api_get_with_failover(path, 5000, &res)) {
        cJSON *info = cJSON_ParseWithLength((const char *)res.data, res.size);
        http_response_free(&res);
        if (info && cJSON_IsObject(info)) {
            const char *st = util_json_str(info, "ar_content");
            if (!st) st = util_json_str(info, "en_content");
            if (!st) st = util_json_str(info, "story");
            if (!st) st = util_json_str(info, "description");
            if (st) snprintf(story, sizeof(story), "%s", st);

            catalog_extract_poster_url(info, fetched_poster, sizeof(fetched_poster));

            int dur_raw = util_json_int(info, "duration", 0);
            if (dur_raw <= 0) dur_raw = util_json_int(info, "time", 0);
            if (dur_raw >= 400) dur_min = (dur_raw + 30) / 60;
            else if (dur_raw > 0) dur_min = dur_raw;
            ok = 1;
        }
        if (info) cJSON_Delete(info);
    } else {
        http_response_free(&res);
    }

    uint64_t h = util_fnv1a_64(vid);
    pthread_mutex_lock(&g_data->lock);
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (g_data->summaries[i].state == 1 &&
            g_data->summaries[i].id_hash == h &&
            strcmp(g_data->summaries[i].id, vid) == 0) {
            if (ok) {
                snprintf(g_data->summaries[i].story, sizeof(g_data->summaries[i].story), "%s", story);
                g_data->summaries[i].duration_min = dur_min;
                g_data->summaries[i].state = 2;
            } else {
                g_data->summaries[i].state = -1;
            }
            g_data->summaries[i].last_used = ++g_data->summary_clock;
            break;
        }
    }
    if (fetched_poster[0]) {
        for (int hi = 0; hi < g_data->hero.count; hi++) {
            if (strcmp(g_data->hero.items[hi].id, vid) != 0) continue;
            int need_replace = (g_data->hero.items[hi].poster_url[0] == '\0');
            if (!need_replace && strcmp(g_data->hero.items[hi].poster_url, fetched_poster) != 0) {
                if (poster_cache_is_failed(g_data->hero.items[hi].poster_url)) need_replace = 1;
            }
            if (need_replace) {
                snprintf(g_data->hero.items[hi].poster_url, sizeof(g_data->hero.items[hi].poster_url),
                         "%s", fetched_poster);
            }
        }
    }
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);
}

void api_trigger_summary_fetch(const char *id) {
    if (!g_data || !id || !id[0]) return;
    uint64_t h = util_fnv1a_64(id);
    int slot = -1;

    pthread_mutex_lock(&g_data->lock);
    int empty = -1, lru = -1;
    uint64_t lru_t = UINT64_MAX;
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (g_data->summaries[i].state != 0 &&
            g_data->summaries[i].id_hash == h &&
            strcmp(g_data->summaries[i].id, id) == 0) {
            g_data->summaries[i].last_used = ++g_data->summary_clock;
            pthread_mutex_unlock(&g_data->lock);
            return;
        }
        if (g_data->summaries[i].state == 0 && empty < 0) empty = i;
        if (g_data->summaries[i].state != 1 && g_data->summaries[i].last_used < lru_t) {
            lru_t = g_data->summaries[i].last_used;
            lru = i;
        }
    }
    slot = (empty >= 0) ? empty : lru;
    if (slot >= 0) {
        memset(&g_data->summaries[slot], 0, sizeof(g_data->summaries[slot]));
        snprintf(g_data->summaries[slot].id, sizeof(g_data->summaries[slot].id), "%s", id);
        g_data->summaries[slot].id_hash = h;
        g_data->summaries[slot].state = 1;
        g_data->summaries[slot].last_used = ++g_data->summary_clock;
    }
    pthread_mutex_unlock(&g_data->lock);
    if (slot < 0) return;

    SummaryFetchReq *req = (SummaryFetchReq *)calloc(1, sizeof(SummaryFetchReq));
    if (!req) {
        pthread_mutex_lock(&g_data->lock);
        if (g_data->summaries[slot].state == 1 && g_data->summaries[slot].id_hash == h) {
            g_data->summaries[slot].state = 0;
        }
        pthread_mutex_unlock(&g_data->lock);
        return;
    }
    snprintf(req->id, sizeof(req->id), "%s", id);
    if (!api_pool_submit(job_summary_fetch, req)) {
        pthread_mutex_lock(&g_data->lock);
        if (g_data->summaries[slot].state == 1 && g_data->summaries[slot].id_hash == h) {
            g_data->summaries[slot].state = 0;
        }
        pthread_mutex_unlock(&g_data->lock);
    }
}

/* ============================================================================
 * Parallel Progressive Home Loader (videoGroups || banner || collectionsId)
 * ============================================================================ */
typedef struct {
    unsigned seq;
} HomeJobReq;

static void backfill_hero_from_groups_locked(AppDataState *d) {
    for (int bi = 0; bi < d->hero.count; bi++) {
        if (d->hero.items[bi].poster_url[0]) continue;
        for (int gi = 0; gi < d->home_group_count && !d->hero.items[bi].poster_url[0]; gi++) {
            for (int ki = 0; ki < d->home_groups[gi].list.count; ki++) {
                const CatalogItem *it = &d->home_groups[gi].list.items[ki];
                if (it->poster_url[0] && strcmp(it->id, d->hero.items[bi].id) == 0) {
                    snprintf(d->hero.items[bi].poster_url, sizeof(d->hero.items[bi].poster_url),
                             "%s", it->poster_url);
                    break;
                }
            }
        }
    }
}

static void check_home_all_failed(unsigned seq) {
    int all_empty_done = 0;
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq && g_data->home_groups_done && g_data->home_banners_done &&
        g_data->home_newly_done && g_data->home_group_count == 0 &&
        g_data->hero.count == 0 && g_data->newly_added.count == 0) {
        all_empty_done = 1;
    }
    pthread_mutex_unlock(&g_data->lock);

    if (!all_empty_done) return;
    char diag_err[256] = "";
    probe_outage_diagnostics(diag_err, sizeof(diag_err));
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq && g_data->home_group_count == 0 &&
        g_data->hero.count == 0 && g_data->newly_added.count == 0) {
        g_data->home_state = -1;
        snprintf(g_data->home_error, sizeof(g_data->home_error), "%s", diag_err);
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
}

static void job_home_groups(void *arg) {
    HomeJobReq *req = (HomeJobReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogGroup groups[MAX_HOME_GROUPS];
    int gcount = 0;
    for (int i = 0; i < MAX_HOME_GROUPS; i++) {
        memset(&groups[i], 0, sizeof(groups[i]));
        catalog_list_init(&groups[i].list);
    }

    HttpResponse gres;
    if (api_get_with_failover("videoGroups/lang/ar/level/0", 7000, &gres)) {
        cJSON *groot = cJSON_ParseWithLength((const char *)gres.data, gres.size);
        http_response_free(&gres);
        if (groot) {
            const cJSON *garr = cJSON_IsArray(groot)
                ? groot : cJSON_GetObjectItemCaseSensitive(groot, "groups");
            if (cJSON_IsArray(garr)) {
                const cJSON *grp = NULL;
                cJSON_ArrayForEach(grp, garr) {
                    if (gcount >= MAX_HOME_GROUPS) break;
                    if (!cJSON_IsObject(grp)) continue;
                    const cJSON *content = cJSON_GetObjectItemCaseSensitive(grp, "content");
                    if (!cJSON_IsArray(content)) content = cJSON_GetObjectItemCaseSensitive(grp, "videos");
                    if (!cJSON_IsArray(content) || cJSON_GetArraySize(content) == 0) continue;

                    catalog_parse_group_meta(grp,
                                             groups[gcount].id, sizeof(groups[gcount].id),
                                             groups[gcount].title, sizeof(groups[gcount].title),
                                             &groups[gcount].has_pagination);
                    const cJSON *el = NULL;
                    cJSON_ArrayForEach(el, content) {
                        CatalogItem it;
                        if (catalog_parse_item(el, 1, &it)) {
                            catalog_list_push_dedup(&groups[gcount].list, &it);
                        }
                    }
                    if (groups[gcount].list.count > 0) gcount++;
                }
            }
            cJSON_Delete(groot);
        }
    } else {
        http_response_free(&gres);
    }

    /* Fallback if videoGroups returned empty */
    if (gcount == 0 && api_pool_is_running()) {
        snprintf(groups[gcount].title, sizeof(groups[gcount].title), "أحدث الإضافات");
        if (fetch_json_array_into_list("newlyVideosItems/level/0/offset/12/", 1,
                                       &groups[gcount].list, NULL, 0) > 0) gcount++;
        if (gcount < MAX_HOME_GROUPS) {
            snprintf(groups[gcount].title, sizeof(groups[gcount].title), "الأفلام المضافة حديثاً");
            if (fetch_json_array_into_list("latestMovies/level/0/itemsPerPage/24/page/0/", 1,
                                           &groups[gcount].list, NULL, 0) > 0) gcount++;
        }
        if (gcount < MAX_HOME_GROUPS) {
            snprintf(groups[gcount].title, sizeof(groups[gcount].title), "المسلسلات المضافة حديثاً");
            if (fetch_json_array_into_list("latestSeries/level/0/itemsPerPage/24/page/0/", 2,
                                           &groups[gcount].list, NULL, 0) > 0) gcount++;
        }
    }

    long elapsed_ms = 0;
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq) {
        g_data->home_groups_done = 1;
        for (int i = 0; i < g_data->home_group_count; i++) catalog_list_free(&g_data->home_groups[i].list);
        g_data->home_group_count = gcount;
        for (int i = 0; i < gcount; i++) {
            g_data->home_groups[i] = groups[i];
            memset(&groups[i], 0, sizeof(groups[i]));
        }
        if (gcount > 0) {
            backfill_hero_from_groups_locked(g_data);
            /* If banners finished empty already, seed Hero from first group */
            if (g_data->home_banners_done && g_data->hero.count == 0) {
                for (int i = 0; i < g_data->home_groups[0].list.count && g_data->hero.count < 6; i++) {
                    catalog_list_push_dedup(&g_data->hero, &g_data->home_groups[0].list.items[i]);
                }
            }
            api_refresh_continue_watching_locked(g_data);
            if (g_data->home_state != 1) {
                g_data->home_state = 1;
                g_data->grid_api_ms = (long)(util_now_mono_ms() - g_data->home_t0_ms);
            }
            elapsed_ms = g_data->grid_api_ms;
            app_data_bump_version(g_data);
        }
    }
    pthread_mutex_unlock(&g_data->lock);

    for (int i = 0; i < MAX_HOME_GROUPS; i++) catalog_list_free(&groups[i].list);

    if (gcount > 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Home videoGroups ready (%d groups) in %ld ms (progressive)",
                 gcount, elapsed_ms);
        api_log(msg);
    } else {
        check_home_all_failed(seq);
    }
}

static void job_home_banners(void *arg) {
    HomeJobReq *req = (HomeJobReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogList banners;
    catalog_list_init(&banners);
    fetch_json_array_into_list("banner/level/0", 1, &banners, NULL, 0);

    char missing_ids[8][32];
    int missing_cnt = 0;
    int got_banners = banners.count;

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq) {
        g_data->home_banners_done = 1;
        catalog_list_free(&g_data->hero);
        g_data->hero = banners;
        memset(&banners, 0, sizeof(banners));

        if (g_data->hero.count == 0 && g_data->home_group_count > 0) {
            for (int i = 0; i < g_data->home_groups[0].list.count && g_data->hero.count < 6; i++) {
                catalog_list_push_dedup(&g_data->hero, &g_data->home_groups[0].list.items[i]);
            }
        }
        backfill_hero_from_groups_locked(g_data);

        /* Collect up to 8 banners still missing posters for non-blocking background backfill */
        for (int bi = 0; bi < g_data->hero.count && missing_cnt < 8; bi++) {
            if (!g_data->hero.items[bi].poster_url[0] && g_data->hero.items[bi].id[0]) {
                snprintf(missing_ids[missing_cnt++], sizeof(missing_ids[0]),
                         "%s", g_data->hero.items[bi].id);
            }
        }

        if (g_data->hero.count > 0) {
            if (g_data->home_state != 1) {
                g_data->home_state = 1;
                g_data->grid_api_ms = (long)(util_now_mono_ms() - g_data->home_t0_ms);
            }
            app_data_bump_version(g_data);
        }
    }
    pthread_mutex_unlock(&g_data->lock);

    catalog_list_free(&banners);

    for (int i = 0; i < missing_cnt; i++) {
        api_trigger_summary_fetch(missing_ids[i]);
    }
    if (got_banners == 0) check_home_all_failed(seq);
}

static void job_home_collections(void *arg) {
    HomeJobReq *req = (HomeJobReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CollectionItemApi cols[MAX_COLLECTIONS];
    memset(cols, 0, sizeof(cols));
    int col_cnt = 0;

    HttpResponse colres;
    if (api_get_with_failover("collectionsId/level/0", 6000, &colres)) {
        cJSON *colroot = cJSON_ParseWithLength((const char *)colres.data, colres.size);
        http_response_free(&colres);
        if (colroot) {
            col_cnt = catalog_parse_collections(colroot, cols, MAX_COLLECTIONS);
            cJSON_Delete(colroot);
        }
    } else {
        http_response_free(&colres);
    }

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq) {
        g_data->home_cols_done = 1;
        for (int i = 0; i < g_data->collection_count; i++) catalog_collection_free(&g_data->collections[i]);
        g_data->collection_count = col_cnt;
        for (int i = 0; i < col_cnt; i++) {
            g_data->collections[i] = cols[i];
            memset(&cols[i], 0, sizeof(cols[i]));
        }
        if (col_cnt > 0) app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);

    for (int i = 0; i < MAX_COLLECTIONS; i++) catalog_collection_free(&cols[i]);
}

static void job_home_newly(void *arg) {
    HomeJobReq *req = (HomeJobReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogList newly;
    catalog_list_init(&newly);
    fetch_json_array_into_list("newlyVideosItems/level/0/offset/12/", 1, &newly, NULL, 0);
    int got_newly = newly.count;

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq) {
        g_data->home_newly_done = 1;
        catalog_list_free(&g_data->newly_added);
        g_data->newly_added = newly;
        memset(&newly, 0, sizeof(newly));
        if (g_data->newly_added.count > 0) {
            if (g_data->home_state != 1) {
                g_data->home_state = 1;
                g_data->grid_api_ms = (long)(util_now_mono_ms() - g_data->home_t0_ms);
            }
            app_data_bump_version(g_data);
        }
    }
    pthread_mutex_unlock(&g_data->lock);

    catalog_list_free(&newly);
    if (got_newly == 0) check_home_all_failed(seq);
}

void api_trigger_home_load(void) {
    if (!g_data) return;
    pthread_mutex_lock(&g_data->lock);
    g_data->home_seq++;
    unsigned seq = g_data->home_seq;
    g_data->home_state = 0;
    g_data->home_error[0] = '\0';
    g_data->home_groups_done = 0;
    g_data->home_banners_done = 0;
    g_data->home_cols_done = 0;
    g_data->home_newly_done = 0;
    g_data->home_t0_ms = util_now_mono_ms();
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    HomeJobReq *rg = (HomeJobReq *)malloc(sizeof(HomeJobReq));
    HomeJobReq *rb = (HomeJobReq *)malloc(sizeof(HomeJobReq));
    HomeJobReq *rc = (HomeJobReq *)malloc(sizeof(HomeJobReq));
    HomeJobReq *rn = (HomeJobReq *)malloc(sizeof(HomeJobReq));
    if (rg) { rg->seq = seq; api_pool_submit(job_home_groups, rg); }
    if (rb) { rb->seq = seq; api_pool_submit(job_home_banners, rb); }
    if (rc) { rc->seq = seq; api_pool_submit(job_home_collections, rc); }
    if (rn) { rn->seq = seq; api_pool_submit(job_home_newly, rn); }
}

/* ============================================================================
 * Movies & Series Category Rows Loader (GET categories + GET video/V/2)
 * ============================================================================ */
typedef struct {
    unsigned seq;
} CategoriesLoadReq;

static void job_categories_load(void *arg) {
    CategoriesLoadReq *req = (CategoriesLoadReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogCategory cats[MAX_BROWSE_CATS];
    memset(cats, 0, sizeof(cats));
    int count = 0;
    char err[256] = "";

    HttpResponse res;
    if (api_get_with_failover("categories", 7000, &res)) {
        cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
        http_response_free(&res);
        if (root) {
            count = catalog_parse_categories(root, cats, MAX_BROWSE_CATS);
            cJSON_Delete(root);
        }
        if (count <= 0) {
            snprintf(err, sizeof(err), "لم يتم العثور على تصنيفات متاحة من السيرفر");
        }
    } else {
        snprintf(err, sizeof(err), "تعذر تحميل التصنيفات (%.90s)",
                 res.error[0] ? res.error : "offline");
        http_response_free(&res);
    }

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->cats_seq) {
        g_data->cats_loading = 0;
        if (count > 0) {
            g_data->category_count = count;
            for (int i = 0; i < count; i++) {
                g_data->categories[i] = cats[i];
            }

            BrowseTabData *tabs[2] = { &g_data->movies_tab, &g_data->series_tab };
            for (int ti = 0; ti < 2; ti++) {
                BrowseTabData *tab = tabs[ti];
                tab->video_kind = (ti == 0) ? 1 : 2;
                tab->row_count = count;
                for (int i = 0; i < MAX_BROWSE_CATS; i++) {
                    catalog_list_free(&tab->rows[i].list);
                    catalog_list_init(&tab->rows[i].list);
                    tab->rows[i].loaded = 0;
                    tab->rows[i].loading = 0;
                    tab->rows[i].row_seq++;
                    if (i < count) {
                        snprintf(tab->rows[i].id, sizeof(tab->rows[i].id), "%.31s", cats[i].id);
                        snprintf(tab->rows[i].title, sizeof(tab->rows[i].title), "%.127s", cats[i].title);
                        tab->rows[i].sort = SORT_ADDED_DESC;
                    } else {
                        tab->rows[i].id[0] = '\0';
                        tab->rows[i].title[0] = '\0';
                        tab->rows[i].sort = SORT_ADDED_DESC;
                    }
                }
            }
            g_data->cats_state = 1;
            g_data->cats_error[0] = '\0';
        } else {
            g_data->cats_state = -1;
            snprintf(g_data->cats_error, sizeof(g_data->cats_error), "%s", err);
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
}

void api_trigger_categories_load(void) {
    if (!g_data) return;
    pthread_mutex_lock(&g_data->lock);
    if (g_data->cats_loading) {
        pthread_mutex_unlock(&g_data->lock);
        return;
    }
    g_data->cats_seq++;
    unsigned seq = g_data->cats_seq;
    g_data->cats_state = 0;
    g_data->cats_loading = 1;
    g_data->cats_error[0] = '\0';
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    CategoriesLoadReq *req = (CategoriesLoadReq *)malloc(sizeof(CategoriesLoadReq));
    if (!req) {
        pthread_mutex_lock(&g_data->lock);
        g_data->cats_loading = 0;
        pthread_mutex_unlock(&g_data->lock);
        return;
    }
    req->seq = seq;
    if (!api_pool_submit(job_categories_load, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->cats_loading = 0;
        pthread_mutex_unlock(&g_data->lock);
    }
}

typedef struct {
    unsigned cats_seq;
    unsigned row_seq;
    int video_kind;
    int row_idx;
    char cat_id[32];
    CatalogSortMode sort;
} CategoryRowReq;

static void job_category_row_load(void *arg) {
    CategoryRowReq *req = (CategoryRowReq *)arg;
    CategoryRowReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    char path[384];
    snprintf(path, sizeof(path),
             "video/V/2?categoryNb=%s&videoKind=%d&langNb=&itemsPerPage=10&pageNumber=0&level=0&sortParam=%s",
             r.cat_id, (r.video_kind == 2) ? 2 : 1, catalog_sort_param(r.sort));

    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int fetched = fetch_json_array_into_list(path, (r.video_kind == 2) ? 2 : 1, &tmp, err, sizeof(err));

    pthread_mutex_lock(&g_data->lock);
    BrowseTabData *tab = (r.video_kind == 2) ? &g_data->series_tab : &g_data->movies_tab;
    if (r.cats_seq == g_data->cats_seq && r.row_idx >= 0 && r.row_idx < tab->row_count) {
        CategoryRowData *row = &tab->rows[r.row_idx];
        if (r.row_seq == row->row_seq) {
            row->loading = 0;
            row->loaded = 1;
            if (fetched >= 0) {
                catalog_list_free(&row->list);
                row->list = tmp;
                memset(&tmp, 0, sizeof(tmp));
                row->list.failed = 0;
                row->list.err_msg[0] = '\0';
                row->list.has_more = (fetched >= 10) ? 1 : 0;
            } else {
                row->list.failed = 1;
                snprintf(row->list.err_msg, sizeof(row->list.err_msg), "%s", err);
            }
            app_data_bump_version(g_data);
        }
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

void api_trigger_category_row_load(int video_kind, int row_idx, CatalogSortMode sort) {
    if (!g_data || row_idx < 0 || row_idx >= MAX_BROWSE_CATS) return;
    if (sort < 0 || sort >= SORT_MODE_COUNT) sort = SORT_ADDED_DESC;

    CategoryRowReq *req = (CategoryRowReq *)calloc(1, sizeof(CategoryRowReq));
    if (!req) return;

    pthread_mutex_lock(&g_data->lock);
    BrowseTabData *tab = (video_kind == 2) ? &g_data->series_tab : &g_data->movies_tab;
    if (g_data->cats_state != 1 || row_idx >= tab->row_count || !tab->rows[row_idx].id[0]) {
        pthread_mutex_unlock(&g_data->lock);
        free(req);
        return;
    }
    CategoryRowData *row = &tab->rows[row_idx];
    row->row_seq++;
    unsigned my_row_seq = row->row_seq;
    row->sort = sort;
    row->loading = 1;
    row->list.failed = 0;
    req->cats_seq = g_data->cats_seq;
    req->row_seq = my_row_seq;
    req->video_kind = (video_kind == 2) ? 2 : 1;
    req->row_idx = row_idx;
    snprintf(req->cat_id, sizeof(req->cat_id), "%s", row->id);
    req->sort = sort;
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_category_row_load, req)) {
        pthread_mutex_lock(&g_data->lock);
        if (row_idx < tab->row_count && tab->rows[row_idx].row_seq == my_row_seq) {
            tab->rows[row_idx].loading = 0;
        }
        pthread_mutex_unlock(&g_data->lock);
    }
}

/* ============================================================================
 * Infinite-Scroll Collection / Group / Staff / Category Loader
 * ============================================================================ */
typedef struct {
    HuiScreen target_screen;
    unsigned seq;
    int page;
    int offset;
    CollectionMode col_mode;
    char col_id[32];
    int video_kind;
    CatalogSortMode sort_mode;
} BrowsePageReq;

static void job_browse_page(void *arg) {
    BrowsePageReq *req = (BrowsePageReq *)arg;
    BrowsePageReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    char path[384];
    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int fetched = 0;
    int force_no_more = 0;

    if (r.target_screen == HUI_SCREEN_COLLECTION_GRID) {
        if (r.col_mode == COLLECTION_MODE_GROUP) {
            snprintf(path, sizeof(path),
                     "videoListPagination?groupID=%s&level=0&itemsPerPage=24&page=%d",
                     r.col_id, r.page);
            fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            if (fetched <= 0) {
                snprintf(path, sizeof(path),
                         "videoListPagination/groupID/%s/level/0/itemsPerPage/24/page/%d",
                         r.col_id, r.page);
                fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            }
        } else if (r.col_mode == COLLECTION_MODE_FRANCHISE) {
            snprintf(path, sizeof(path), "getCollection/collectionID/%s/level/0", r.col_id);
            fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            if (fetched <= 0) {
                snprintf(path, sizeof(path), "collectionVideos/collectionID/%s", r.col_id);
                fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            }
            force_no_more = 1;
        } else if (r.col_mode == COLLECTION_MODE_STAFF) {
            snprintf(path, sizeof(path), "staff/actorID/%s/level/0", r.col_id);
            fetched = fetch_staff_filmography_into_list(path, &tmp, err, sizeof(err));
            force_no_more = 1;
        } else if (r.col_mode == COLLECTION_MODE_CATEGORY) {
            int vk = (r.video_kind == 2) ? 2 : 1;
            snprintf(path, sizeof(path),
                     "video/V/2?categoryNb=%s&videoKind=%d&langNb=&itemsPerPage=30&pageNumber=%d&level=0&sortParam=%s",
                     r.col_id, vk, r.page, catalog_sort_param(r.sort_mode));
            fetched = fetch_json_array_into_list(path, vk, &tmp, err, sizeof(err));
            if (fetched >= 0 && fetched < 30) force_no_more = 1;
        }
    }

    pthread_mutex_lock(&g_data->lock);
    CatalogList *dst = &g_data->col_videos;
    if (r.seq == dst->seq) {
        dst->loading = 0;
        if (fetched < 0) {
            dst->failed = 1;
            snprintf(dst->err_msg, sizeof(dst->err_msg), "%s", err);
        } else {
            dst->failed = 0;
            int added = 0;
            for (int i = 0; i < tmp.count; i++) {
                if (catalog_list_push_dedup(dst, &tmp.items[i])) added++;
            }
            dst->next_page = r.page + 1;
            dst->next_offset = r.offset + (fetched > 0 ? fetched : 0);
            if (force_no_more || fetched == 0 || added == 0) dst->has_more = 0;
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

static void trigger_browse_page_ex(HuiScreen target_screen, int reset,
                                   CollectionMode col_mode, const char *col_id,
                                   int video_kind, CatalogSortMode sort_mode) {
    if (!g_data) return;
    BrowsePageReq *req = (BrowsePageReq *)calloc(1, sizeof(BrowsePageReq));
    if (!req) return;

    pthread_mutex_lock(&g_data->lock);
    CatalogList *dst = &g_data->col_videos;
    if (reset) {
        dst->seq++;
        catalog_list_reset(dst);
    } else if (dst->loading || !dst->has_more) {
        pthread_mutex_unlock(&g_data->lock);
        free(req);
        return;
    }
    dst->loading = 1;
    dst->failed = 0;
    dst->err_msg[0] = '\0';
    req->target_screen = target_screen;
    req->seq = dst->seq;
    req->page = dst->next_page;
    req->offset = dst->next_offset;
    req->col_mode = col_mode;
    req->video_kind = (video_kind == 2) ? 2 : 1;
    req->sort_mode = (sort_mode >= 0 && sort_mode < SORT_MODE_COUNT) ? sort_mode : SORT_ADDED_DESC;
    if (col_id) snprintf(req->col_id, sizeof(req->col_id), "%s", col_id);
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_browse_page, req)) {
        pthread_mutex_lock(&g_data->lock);
        dst->loading = 0;
        pthread_mutex_unlock(&g_data->lock);
    }
}

void api_trigger_browse_page(HuiScreen target_screen, int reset,
                             CollectionMode col_mode, const char *col_id) {
    trigger_browse_page_ex(target_screen, reset, col_mode, col_id, 1, SORT_ADDED_DESC);
}

void api_trigger_category_grid_page(int reset, const char *category_id,
                                    int video_kind, CatalogSortMode sort_mode) {
    trigger_browse_page_ex(HUI_SCREEN_COLLECTION_GRID, reset,
                           COLLECTION_MODE_CATEGORY, category_id, video_kind, sort_mode);
}

/* ============================================================================
 * Android-Aligned Search Loader (Pre-normalized FuzzyQuery Scoring)
 * ============================================================================ */
typedef struct {
    char query[192];
    HuiSearchFilter filter;
    int page;
    unsigned seq;
} SearchPageReq;

static const char *search_type_param(HuiSearchFilter filter) {
    if (filter == HUI_SEARCH_MOVIES) return "movies";
    if (filter == HUI_SEARCH_SERIES) return "series";
    return NULL;
}

static void search_build_adv_path(char *out, size_t cap,
                                  const char *title_enc, const char *staff_enc,
                                  const char *type_str, int page) {
    if (!out || cap == 0) return;
    int off = snprintf(out, cap, "AdvancedSearch?level=0");
    if (off < 0 || (size_t)off >= cap) return;
    if (title_enc && title_enc[0]) off += snprintf(out + off, cap - (size_t)off, "&videoTitle=%s", title_enc);
    if (staff_enc && staff_enc[0] && (size_t)off < cap) off += snprintf(out + off, cap - (size_t)off, "&staffTitle=%s", staff_enc);
    if (type_str && type_str[0] && (size_t)off < cap) off += snprintf(out + off, cap - (size_t)off, "&type=%s", type_str);
    if ((size_t)off < cap) snprintf(out + off, cap - (size_t)off, "&page=%d", page >= 0 ? page : 0);
}

static int fetch_adv_search_page(const char *title_enc, const char *staff_enc,
                                 HuiSearchFilter filter, int page,
                                 CatalogList *out, char *err_out, size_t err_cap) {
    const char *type_str = search_type_param(filter);
    char path[1200];
    search_build_adv_path(path, sizeof(path), title_enc, staff_enc, type_str, page);
    int def_kind = (filter == HUI_SEARCH_SERIES) ? 2 : 1;
    int n = fetch_json_array_into_list(path, def_kind, out, err_out, err_cap);

    if (n <= 0 && type_str != NULL) {
        search_build_adv_path(path, sizeof(path), title_enc, staff_enc, NULL, page);
        CatalogList utmp;
        catalog_list_init(&utmp);
        int un = fetch_json_array_into_list(path, 1, &utmp, err_out, err_cap);
        if (un >= 0) {
            if (err_out && err_cap > 0) err_out[0] = '\0';
            int want_k = (filter == HUI_SEARCH_SERIES) ? 2 : 1;
            for (int i = 0; i < utmp.count; i++) {
                if (utmp.items[i].kind == want_k) catalog_list_push_dedup(out, &utmp.items[i]);
            }
            n = un;
        }
        catalog_list_free(&utmp);
    }
    return n;
}

static void job_search_page(void *arg) {
    SearchPageReq *req = (SearchPageReq *)arg;
    SearchPageReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    util_trim_ascii(r.query);
    if (!r.query[0]) {
        pthread_mutex_lock(&g_data->lock);
        if (r.seq == g_data->search_list.seq) {
            g_data->search_list.loading = 0;
            g_data->search_list.has_more = 0;
            app_data_bump_version(g_data);
        }
        pthread_mutex_unlock(&g_data->lock);
        return;
    }

    char orig_enc[768];
    fuzzy_url_encode(r.query, orig_enc, sizeof(orig_enc));

    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int used_staff_fallback = 0;

    int fetched = fetch_adv_search_page(orig_enc, NULL, r.filter, r.page, &tmp, err, sizeof(err));
    if (r.page == 0 && fetched >= 0 && tmp.count == 0) {
        char norm[192];
        fuzzy_normalize_utf8(r.query, norm, sizeof(norm));
        util_trim_ascii(norm);
        if (norm[0] && strcmp(norm, r.query) != 0) {
            char norm_enc[768];
            fuzzy_url_encode(norm, norm_enc, sizeof(norm_enc));
            int nn = fetch_adv_search_page(norm_enc, NULL, r.filter, 0, &tmp, NULL, 0);
            if (nn > 0) fetched = nn;
        }
        if (tmp.count == 0 && orig_enc[0]) {
            int nst = fetch_adv_search_page(NULL, orig_enc, r.filter, 0, &tmp, NULL, 0);
            if (nst > 0) {
                for (int i = 0; i < tmp.count; i++) tmp.items[i].match_score = 320;
                fetched = nst;
                used_staff_fallback = 1;
            }
        }
    }

    /* Normalize search query ONCE outside the candidate loop */
    FuzzyQuery fq;
    fuzzy_prepare_query(r.query, &fq);

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->search_list.seq) {
        g_data->search_list.loading = 0;
        if (fetched < 0 && g_data->search_list.count == 0) {
            g_data->search_list.failed = 1;
            snprintf(g_data->search_list.err_msg, sizeof(g_data->search_list.err_msg), "%s", err);
        } else {
            g_data->search_list.failed = 0;
            int added = 0;
            int base_order = g_data->search_list.count;
            for (int i = 0; i < tmp.count; i++) {
                CatalogItem it = tmp.items[i];
                if (r.filter == HUI_SEARCH_MOVIES && it.kind != 1) continue;
                if (r.filter == HUI_SEARCH_SERIES && it.kind != 2) continue;
                int s1 = fuzzy_match_score_prenorm(&fq, it.title);
                int s2 = it.alt_title[0] ? fuzzy_match_score_prenorm(&fq, it.alt_title) : 0;
                int fsc = (s1 >= s2) ? s1 : s2;
                if (it.match_score > fsc) fsc = it.match_score;
                it.match_score = fsc;
                it.server_order = base_order + i;
                if (catalog_list_push_dedup(&g_data->search_list, &it)) added++;
            }
            if (r.page == 0 && !used_staff_fallback) {
                catalog_list_sort_by_score(&g_data->search_list);
            }
            g_data->search_list.next_page = r.page + 1;
            if (used_staff_fallback || fetched <= 0 || (added == 0 && r.page >= 2)) {
                g_data->search_list.has_more = 0;
            }
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

void api_trigger_search_page(const char *query, HuiSearchFilter filter, int reset) {
    if (!g_data) return;
    char clean_q[192];
    snprintf(clean_q, sizeof(clean_q), "%s", query ? query : "");
    util_trim_ascii(clean_q);
    if (!clean_q[0]) {
        pthread_mutex_lock(&g_data->lock);
        g_data->search_list.seq++;
        catalog_list_reset(&g_data->search_list);
        g_data->search_list.has_more = 0;
        g_data->search_list.loading = 0;
        app_data_bump_version(g_data);
        pthread_mutex_unlock(&g_data->lock);
        return;
    }

    SearchPageReq *req = (SearchPageReq *)calloc(1, sizeof(SearchPageReq));
    if (!req) return;

    pthread_mutex_lock(&g_data->lock);
    if (reset) {
        g_data->search_list.seq++;
        catalog_list_reset(&g_data->search_list);
    } else if (g_data->search_list.loading || !g_data->search_list.has_more) {
        pthread_mutex_unlock(&g_data->lock);
        free(req);
        return;
    }
    g_data->search_list.loading = 1;
    g_data->search_list.failed = 0;
    g_data->search_list.err_msg[0] = '\0';
    req->seq = g_data->search_list.seq;
    req->filter = filter;
    req->page = g_data->search_list.next_page;
    snprintf(req->query, sizeof(req->query), "%s", clean_q);
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_search_page, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->search_list.loading = 0;
        pthread_mutex_unlock(&g_data->lock);
    }
}

/* ============================================================================
 * Universal Title Detail & Recommendations Loader
 * ============================================================================ */
typedef struct {
    char series_id[32];
    int kind;
    unsigned seq;
} SeriesDetailReq;

typedef struct {
    char id[32];
    char title[192];
    unsigned seq;
} DetailRecReq;

static void append_joined_str(char *dst, size_t cap, const char *val, const char *sep) {
    if (!dst || !val || !val[0] || cap == 0) return;
    size_t cur = strlen(dst);
    size_t slen = cur > 0 ? strlen(sep) : 0;
    size_t vlen = strlen(val);
    if (cur + slen + vlen + 1 >= cap) return;
    if (cur > 0) { memcpy(dst + cur, sep, slen); cur += slen; }
    memcpy(dst + cur, val, vlen);
    dst[cur + vlen] = '\0';
}

static void json_copy_str_or_num(const cJSON *obj, const char *key, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!obj || !key) return;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        snprintf(out, cap, "%s", it->valuestring);
    } else if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) {
        snprintf(out, cap, "%.1f", it->valuedouble);
        size_t l = strlen(out);
        if (l >= 2 && out[l - 2] == '.' && out[l - 1] == '0') out[l - 2] = '\0';
    }
}

static int is_numeric_only_str(const char *s) {
    if (!s || !s[0]) return 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return 0;
    int digits = 0;
    while (*p) {
        if (*p >= '0' && *p <= '9') digits++;
        else if (*p != ' ' && *p != '\t') return 0;
        p++;
    }
    return digits > 0;
}

static void parse_staff_group(const cJSON *arr, const char *role_label,
                              char *joined_out, size_t joined_cap, int max_joined,
                              StaffMember *staff, int *staff_count, int max_staff) {
    if (!cJSON_IsArray(arr)) return;
    const cJSON *el = NULL;
    int jc = 0;
    cJSON_ArrayForEach(el, arr) {
        const char *nm = cJSON_IsObject(el) ? util_json_str(el, "name")
            : (cJSON_IsString(el) ? el->valuestring : NULL);
        if (!nm || !nm[0]) continue;
        if (jc < max_joined && joined_out && joined_cap > 0) {
            append_joined_str(joined_out, joined_cap, nm, "، ");
            jc++;
        }
        if (staff && staff_count && *staff_count < max_staff && cJSON_IsObject(el)) {
            char sid[32] = "";
            util_json_copy_id(el, "nb", sid, sizeof(sid));
            if (!sid[0]) util_json_copy_id(el, "id", sid, sizeof(sid));
            int dup = 0;
            for (int k = 0; k < *staff_count; k++) {
                if ((sid[0] && strcmp(staff[k].id, sid) == 0) || strcmp(staff[k].name, nm) == 0) {
                    dup = 1;
                    break;
                }
            }
            if (dup) continue;
            StaffMember *sm = &staff[*staff_count];
            memset(sm, 0, sizeof(*sm));
            snprintf(sm->id, sizeof(sm->id), "%s", sid);
            snprintf(sm->name, sizeof(sm->name), "%s", nm);
            const char *role = util_json_str(el, "role");
            int valid_role = (role && role[0] && !is_numeric_only_str(role));
            snprintf(sm->role, sizeof(sm->role), "%s", valid_role ? role : role_label);
            const char *thumb = util_json_str(el, "staff_img_medium_thumb");
            if (!thumb) thumb = util_json_str(el, "staff_img_thumb");
            if (!thumb) thumb = util_json_str(el, "staff_img");
            if (thumb) snprintf(sm->thumb_url, sizeof(sm->thumb_url), "%s", thumb);
            (*staff_count)++;
        }
    }
}

static void job_series_detail(void *arg) {
    SeriesDetailReq *req = (SeriesDetailReq *)arg;
    SeriesDetailReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    AppSettings cur_set;
    settings_get(&cur_set);

    char info_path[128];
    snprintf(info_path, sizeof(info_path), "allVideoInfo/id/%s", r.series_id);
    char story[1024] = "", genres[192] = "", actors[256] = "", directors[256] = "", writers[256] = "";
    char language[64] = "", root_series_id[32] = "", trailer_url[256] = "", age_rating[32] = "";
    char better_title[192] = "", better_poster[512] = "", better_stars[16] = "", better_year[16] = "";
    int use_parent_img = 0, duration_min = 0, detected_kind = r.kind, has_intro_skipping = 0;
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count = 0;
    StaffMember staff[MAX_STAFF_MEMBERS];
    int staff_count = 0;
    EmbeddedSubTrack embedded_subs[MAX_EMBEDDED_SUBS];
    int embedded_sub_count = 0;
    memset(intro_skips, 0, sizeof(intro_skips));
    memset(staff, 0, sizeof(staff));
    memset(embedded_subs, 0, sizeof(embedded_subs));

    HttpResponse ires;
    if (api_get_with_failover(info_path, 7000, &ires)) {
        cJSON *info = cJSON_ParseWithLength((const char *)ires.data, ires.size);
        http_response_free(&ires);
        if (info && cJSON_IsObject(info)) {
            const char *st = util_json_str(info, "ar_content");
            if (!st) st = util_json_str(info, "en_content");
            if (!st) st = util_json_str(info, "story");
            if (!st) st = util_json_str(info, "description");
            if (st) snprintf(story, sizeof(story), "%s", st);

            const char *bt = util_json_str(info, "custom_ar_title");
            if (!bt) bt = util_json_str(info, "ar_title");
            if (!bt) bt = util_json_str(info, "custom_en_title");
            if (!bt) bt = util_json_str(info, "en_title");
            if (!bt) bt = util_json_str(info, "title");
            if (bt) snprintf(better_title, sizeof(better_title), "%s", bt);

            json_copy_str_or_num(info, "filmRating", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "seriesRating", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "rate", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "m_age", age_rating, sizeof(age_rating));
            if (is_numeric_only_str(age_rating)) {
                int age_num = atoi(age_rating);
                if (age_num >= 10) snprintf(age_rating, sizeof(age_rating), "+%d", age_num);
                else age_rating[0] = '\0';
            }

            const char *sr = util_json_str(info, "stars");
            if (sr) snprintf(better_stars, sizeof(better_stars), "%.3s", sr);
            const char *yr = util_json_str(info, "year");
            if (yr) snprintf(better_year, sizeof(better_year), "%s", yr);
            catalog_extract_poster_url(info, better_poster, sizeof(better_poster));

            const cJSON *vlang = cJSON_GetObjectItemCaseSensitive(info, "videoLanguages");
            if (cJSON_IsObject(vlang)) {
                const char *lt = util_json_str(vlang, "ar_title");
                if (!lt) lt = util_json_str(vlang, "en_title");
                if (lt) snprintf(language, sizeof(language), "%s", lt);
            } else if (cJSON_IsArray(vlang)) {
                const cJSON *le = NULL;
                int lc = 0;
                cJSON_ArrayForEach(le, vlang) {
                    if (lc >= 2 || !cJSON_IsObject(le)) continue;
                    const char *lt = util_json_str(le, "ar_title");
                    if (!lt) lt = util_json_str(le, "en_title");
                    if (lt) { append_joined_str(language, sizeof(language), lt, " / "); lc++; }
                }
            }

            const cJSON *rs = cJSON_GetObjectItemCaseSensitive(info, "rootSeries");
            if (cJSON_IsString(rs) && rs->valuestring && rs->valuestring[0]) {
                snprintf(root_series_id, sizeof(root_series_id), "%s", rs->valuestring);
            } else if (cJSON_IsNumber(rs) && rs->valuedouble > 0) {
                snprintf(root_series_id, sizeof(root_series_id), "%.0f", rs->valuedouble);
            } else if (cJSON_IsObject(rs)) {
                util_json_copy_id(rs, "nb", root_series_id, sizeof(root_series_id));
                if (!root_series_id[0]) util_json_copy_id(rs, "id", root_series_id, sizeof(root_series_id));
            }

            const char *tr = util_json_str(info, "trailer");
            if (tr) snprintf(trailer_url, sizeof(trailer_url), "%s", tr);
            use_parent_img = util_json_bool(info, "useParentImg", 0);

            int dur_raw = util_json_int(info, "duration", 0);
            if (dur_raw >= 400) duration_min = (dur_raw + 30) / 60;
            else if (dur_raw > 0) duration_min = dur_raw;

            int k = util_json_int(info, "kind", detected_kind);
            if (k == 1 || k == 2) detected_kind = k;

            intro_skip_count = catalog_parse_intro_skips(info, &has_intro_skipping, intro_skips, MAX_INTRO_SKIPS);

            const cJSON *cats = cJSON_GetObjectItemCaseSensitive(info, "categories");
            if (cJSON_IsArray(cats)) {
                const cJSON *ce = NULL;
                int gc = 0;
                cJSON_ArrayForEach(ce, cats) {
                    if (gc >= 5 || !cJSON_IsObject(ce)) continue;
                    const char *ct = util_json_str(ce, "ar_title");
                    if (!ct) ct = util_json_str(ce, "en_title");
                    if (!ct) ct = util_json_str(ce, "title");
                    if (ct) { append_joined_str(genres, sizeof(genres), ct, "  •  "); gc++; }
                }
            }

            const cJSON *acts = cJSON_GetObjectItemCaseSensitive(info, "actorsInfo");
            if (!cJSON_IsArray(acts)) acts = cJSON_GetObjectItemCaseSensitive(info, "actors");
            parse_staff_group(acts, "ممثل", actors, sizeof(actors), 5, staff, &staff_count, MAX_STAFF_MEMBERS);

            const cJSON *dirs = cJSON_GetObjectItemCaseSensitive(info, "directorsInfo");
            if (!cJSON_IsArray(dirs)) dirs = cJSON_GetObjectItemCaseSensitive(info, "directors");
            parse_staff_group(dirs, "مخرج", directors, sizeof(directors), 3, staff, &staff_count, MAX_STAFF_MEMBERS);

            const cJSON *wrts = cJSON_GetObjectItemCaseSensitive(info, "writersInfo");
            if (!cJSON_IsArray(wrts)) wrts = cJSON_GetObjectItemCaseSensitive(info, "writers");
            parse_staff_group(wrts, "كاتب", writers, sizeof(writers), 3, staff, &staff_count, MAX_STAFF_MEMBERS);

            embedded_sub_count = catalog_collect_embedded_subs(info, cur_set.preferred_sub_lang,
                                                               embedded_subs, MAX_EMBEDDED_SUBS);
        }
        if (info) cJSON_Delete(info);
    } else {
        http_response_free(&ires);
    }

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->series_detail.seq) {
        SeriesDetailState *sd = &g_data->series_detail;
        sd->info_loading = 0;
        sd->info_ready = 1;
        snprintf(sd->story, sizeof(sd->story), "%s", story);
        snprintf(sd->genres, sizeof(sd->genres), "%s", genres);
        snprintf(sd->actors, sizeof(sd->actors), "%s", actors);
        snprintf(sd->directors, sizeof(sd->directors), "%s", directors);
        snprintf(sd->writers, sizeof(sd->writers), "%s", writers);
        snprintf(sd->language, sizeof(sd->language), "%s", language);
        snprintf(sd->root_series_id, sizeof(sd->root_series_id), "%s", root_series_id);
        snprintf(sd->trailer_url, sizeof(sd->trailer_url), "%s", trailer_url);
        snprintf(sd->age_rating, sizeof(sd->age_rating), "%s", age_rating);
        sd->use_parent_img = use_parent_img;
        sd->duration_min = duration_min;
        sd->has_intro_skipping = has_intro_skipping;
        sd->intro_skip_count = intro_skip_count;
        for (int i = 0; i < intro_skip_count; i++) sd->intro_skips[i] = intro_skips[i];
        sd->staff_count = staff_count;
        for (int i = 0; i < staff_count; i++) sd->staff[i] = staff[i];
        sd->embedded_sub_count = embedded_sub_count;
        for (int i = 0; i < embedded_sub_count; i++) sd->embedded_subs[i] = embedded_subs[i];
        if (better_title[0]) snprintf(sd->series.title, sizeof(sd->series.title), "%s", better_title);
        if (detected_kind == 1 || detected_kind == 2) sd->series.kind = detected_kind;
        if (better_stars[0] && !sd->series.stars[0]) snprintf(sd->series.stars, sizeof(sd->series.stars), "%s", better_stars);
        if (better_year[0] && !sd->series.year[0]) snprintf(sd->series.year, sizeof(sd->series.year), "%s", better_year);
        if (better_poster[0] && !sd->series.poster_url[0]) snprintf(sd->series.poster_url, sizeof(sd->series.poster_url), "%s", better_poster);
        if (detected_kind != 2) {
            sd->episodes.loading = 0;
            sd->episodes.failed = 0;
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);

    if (detected_kind != 2 || !api_pool_is_running()) return;

    char path[128];
    snprintf(path, sizeof(path), "videoSeason/id/%s", r.series_id);
    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int fetched = fetch_json_array_into_list(path, 2, &tmp, err, sizeof(err));

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->series_detail.seq) {
        g_data->series_detail.episodes.loading = 0;
        if (fetched < 0) {
            g_data->series_detail.episodes.failed = 1;
            snprintf(g_data->series_detail.episodes.err_msg, sizeof(g_data->series_detail.episodes.err_msg), "%s", err);
        } else {
            g_data->series_detail.episodes.failed = 0;
            catalog_list_reset(&g_data->series_detail.episodes);
            for (int i = 0; i < tmp.count; i++) {
                if (tmp.items[i].season_num <= 0) tmp.items[i].season_num = 1;
                if (tmp.items[i].episode_num <= 0) tmp.items[i].episode_num = i + 1;
                catalog_list_push_dedup(&g_data->series_detail.episodes, &tmp.items[i]);
            }
            series_detail_rebuild_seasons(&g_data->series_detail);
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

static void job_detail_recs(void *arg) {
    DetailRecReq *req = (DetailRecReq *)arg;
    DetailRecReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogList tmp;
    catalog_list_init(&tmp);

    char url[256];
    snprintf(url, sizeof(url),
             "https://recommend.shabakaty.com/api/recommendation/recommend?MovieId=%s", r.id);
    HttpResponse res;
    if (http_get(url, 6000, 2 * 1024 * 1024, &res)) {
        cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
        if (root) {
            catalog_parse_recommendations(root, &tmp, MAX_RECOMMENDATIONS);
            cJSON_Delete(root);
        }
    }
    http_response_free(&res);

    if (tmp.count == 0 && api_pool_is_running()) {
        cJSON *body = cJSON_CreateObject();
        if (body) {
            cJSON_AddStringToObject(body, "MovieId", r.id);
            cJSON_AddStringToObject(body, "MovieName", r.title);
            cJSON_AddBoolToObject(body, "ReProcessIfExpired", 1);
            char *jstr = cJSON_PrintUnformatted(body);
            cJSON_Delete(body);
            if (jstr) {
                HttpResponse pres;
                if (http_post_json("https://recommend.shabakaty.com/api/recommendation/recommend",
                                   jstr, 6000, 2 * 1024 * 1024, &pres)) {
                    cJSON *proot = cJSON_ParseWithLength((const char *)pres.data, pres.size);
                    if (proot) {
                        catalog_parse_recommendations(proot, &tmp, MAX_RECOMMENDATIONS);
                        cJSON_Delete(proot);
                    }
                }
                http_response_free(&pres);
                free(jstr);
            }
        }
    }

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->series_detail.seq) {
        catalog_list_reset(&g_data->series_detail.recommendations);
        g_data->series_detail.recommendations.loading = 0;
        g_data->series_detail.recommendations.has_more = 0;
        for (int i = 0; i < tmp.count; i++) {
            catalog_list_push_dedup(&g_data->series_detail.recommendations, &tmp.items[i]);
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

void api_trigger_series_detail(const CatalogItem *series) {
    if (!g_data || !series || !series->id[0]) return;
    SeriesDetailReq *req = (SeriesDetailReq *)calloc(1, sizeof(SeriesDetailReq));
    if (!req) return;

    pthread_mutex_lock(&g_data->lock);
    SeriesDetailState *sd = &g_data->series_detail;
    sd->seq++;
    sd->series = *series;
    series_detail_clear_meta(sd);
    sd->info_loading = 1;
    sd->info_ready = 0;
    catalog_list_reset(&sd->episodes);
    catalog_list_reset(&sd->recommendations);
    sd->recommendations.loading = 1;
    sd->recommendations.has_more = 0;
    sd->season_count = 0;
    sd->active_season_idx = 0;
    sd->ep_cache_valid = 0;
    sd->episodes.loading = (series->kind == 2) ? 1 : 0;
    sd->episodes.failed = 0;
    sd->episodes.err_msg[0] = '\0';
    unsigned dseq = sd->seq;
    req->seq = dseq;
    req->kind = (series->kind == 2) ? 2 : 1;
    snprintf(req->series_id, sizeof(req->series_id), "%s", series->id);
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_series_detail, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->series_detail.info_loading = 0;
        g_data->series_detail.episodes.loading = 0;
        pthread_mutex_unlock(&g_data->lock);
    }

    DetailRecReq *rreq = (DetailRecReq *)calloc(1, sizeof(DetailRecReq));
    if (rreq) {
        rreq->seq = dseq;
        snprintf(rreq->id, sizeof(rreq->id), "%s", series->id);
        snprintf(rreq->title, sizeof(rreq->title), "%s", series->title);
        if (!api_pool_submit(job_detail_recs, rreq)) {
            pthread_mutex_lock(&g_data->lock);
            g_data->series_detail.recommendations.loading = 0;
            pthread_mutex_unlock(&g_data->lock);
        }
    }
}

/* ============================================================================
 * Stream, Subtitle & Subtitle-Switch Loaders (API Thread Pool)
 * ============================================================================ */
typedef struct {
    char id[32];
    int kind;
    unsigned seq;
    unsigned sub_seq;
} PlayReq;

typedef struct {
    char url[1024];
    int track_idx;
    unsigned seq;
    unsigned sub_seq;
} SubSwitchReq;

static void resolve_playable_id(const char *id, int kind, char *out, size_t cap) {
    snprintf(out, cap, "%s", id);
    if (kind != 2 || !id || !id[0]) return;

    char path[128];
    snprintf(path, sizeof(path), "videoSeason/id/%s", id);
    HttpResponse res;
    if (!api_get_with_failover(path, 5000, &res)) {
        http_response_free(&res);
        return;
    }
    cJSON *arr = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (arr && cJSON_IsArray(arr) && cJSON_GetArraySize(arr) > 0) {
        int best_season = INT_MAX, best_ep = INT_MAX;
        char best_id[32] = "";
        const cJSON *ep = NULL;
        cJSON_ArrayForEach(ep, arr) {
            if (!cJSON_IsObject(ep)) continue;
            char eid[32] = "";
            util_json_copy_id(ep, "nb", eid, sizeof(eid));
            if (!eid[0]) continue;
            int sn = util_json_int(ep, "season", 0);
            if (sn <= 0) sn = 1;
            int en = util_json_int(ep, "episodeNummer", 0);
            if (en <= 0) en = util_json_int(ep, "episodeNumber", 0);
            if (en <= 0) en = util_json_int(ep, "episode", 0);
            if (en <= 0) en = INT_MAX;
            if (!best_id[0] || sn < best_season || (sn == best_season && en < best_ep)) {
                best_season = sn;
                best_ep = en;
                snprintf(best_id, sizeof(best_id), "%s", eid);
            }
        }
        if (best_id[0]) snprintf(out, cap, "%s", best_id);
    }
    if (arr) cJSON_Delete(arr);
}

static void job_stream_loader(void *arg) {
    PlayReq *req = (PlayReq *)arg;
    char raw_id[32], vid[32];
    int kind = req->kind;
    unsigned seq = req->seq;
    snprintf(raw_id, sizeof(raw_id), "%s", req->id);
    free(req);
    if (!api_pool_is_running()) return;

    int64_t t0 = util_now_mono_ms();
    StreamFetchResult out;
    memset(&out, 0, sizeof(out));

    resolve_playable_id(raw_id, kind, vid, sizeof(vid));
    char path[128];
    snprintf(path, sizeof(path), "transcoddedFiles/id/%s", vid);
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "Streams API failed: %s", res.error);
        http_response_free(&res);
        goto publish;
    }

    cJSON *files = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!files || !cJSON_IsArray(files)) {
        if (files) cJSON_Delete(files);
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "No playable stream files found");
        goto publish;
    }

    const cJSON *f = NULL;
    cJSON_ArrayForEach(f, files) {
        if (!cJSON_IsObject(f)) continue;
        const char *u = util_json_str(f, "videoUrl");
        if (!u) u = util_json_str(f, "url");
        if (!u) continue;
        if (strncasecmp(u, "http://", 7) != 0 && strncasecmp(u, "https://", 8) != 0) continue;
        if (strlen(u) >= sizeof(out.qualities[0].url)) continue;

        char lbl[32];
        int height = catalog_parse_resolution(f, "resolution", lbl, sizeof(lbl));
        const char *name = util_json_str(f, "name");
        const char *container = util_json_str(f, "container");
        int sc = catalog_score_stream_quality(lbl, u, container);

        int existing = -1;
        for (int k = 0; k < out.quality_count; k++) {
            if (strcasecmp(out.qualities[k].label, lbl) == 0) { existing = k; break; }
        }
        if (existing >= 0) {
            if (sc > out.qualities[existing].score) {
                snprintf(out.qualities[existing].url, sizeof(out.qualities[existing].url), "%s", u);
                snprintf(out.qualities[existing].name, sizeof(out.qualities[existing].name), "%s", name ? name : "");
                snprintf(out.qualities[existing].container, sizeof(out.qualities[existing].container), "%s", container ? container : "");
                out.qualities[existing].height = height;
                out.qualities[existing].score = sc;
            }
            continue;
        }

        StreamQuality q;
        memset(&q, 0, sizeof(q));
        snprintf(q.url, sizeof(q.url), "%s", u);
        snprintf(q.label, sizeof(q.label), "%s", lbl);
        if (name) snprintf(q.name, sizeof(q.name), "%s", name);
        if (container) snprintf(q.container, sizeof(q.container), "%s", container);
        q.height = height;
        q.score = sc;

        if (out.quality_count < MAX_QUALITIES) {
            out.qualities[out.quality_count++] = q;
        } else {
            int worst = 0;
            for (int k = 1; k < out.quality_count; k++) {
                if (out.qualities[k].score < out.qualities[worst].score ||
                    (out.qualities[k].score == out.qualities[worst].score &&
                     out.qualities[k].height < out.qualities[worst].height)) {
                    worst = k;
                }
            }
            if (q.score > out.qualities[worst].score ||
                (q.score == out.qualities[worst].score && q.height > out.qualities[worst].height)) {
                out.qualities[worst] = q;
            }
        }
    }
    cJSON_Delete(files);

    if (out.quality_count == 0) {
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "Empty stream URL");
        goto publish;
    }

    for (int i = 1; i < out.quality_count; i++) {
        StreamQuality key = out.qualities[i];
        int j = i - 1;
        while (j >= 0 && (out.qualities[j].height < key.height ||
                          (out.qualities[j].height == key.height && out.qualities[j].score < key.score))) {
            out.qualities[j + 1] = out.qualities[j];
            j--;
        }
        out.qualities[j + 1] = key;
    }

    out.api_ms = (long)(util_now_mono_ms() - t0);
    out.ready = 1;

publish:
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->stream_req_seq) {
        g_data->stream_res = out;
        g_data->stream_fetching = 0;
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
}

static int collect_subs_from_array(const cJSON *arr, const char *preferred_lang,
                                   SubTrackOption *tracks, int *count_inout, int max_tracks) {
    if (!cJSON_IsArray(arr) || !tracks || !count_inout || max_tracks <= 0) return 0;
    int added = 0;
    const cJSON *it = NULL;
    cJSON_ArrayForEach(it, arr) {
        if (*count_inout >= max_tracks) break;
        if (!cJSON_IsObject(it)) continue;
        const char *file = util_json_str(it, "file");
        if (!file) file = util_json_str(it, "url");
        if (!file) continue;

        const char *name = util_json_str(it, "name");
        const char *type = util_json_str(it, "type");
        const char *ext = util_json_str(it, "extention");
        if (!ext) ext = util_json_str(it, "extension");

        char lang[16];
        catalog_infer_sub_lang(type, name, file, lang, sizeof(lang));
        int score = catalog_score_sub_track(lang, type, name, ext, file, preferred_lang);

        char label[64];
        if (name && *name) snprintf(label, sizeof(label), "%s", name);
        else if (strcmp(lang, "ar") == 0) snprintf(label, sizeof(label), "عربي %d", *count_inout + 1);
        else if (strcmp(lang, "en") == 0) snprintf(label, sizeof(label), "English %d", *count_inout + 1);
        else if (type && *type) snprintf(label, sizeof(label), "%s", type);
        else snprintf(label, sizeof(label), "Track %d", *count_inout + 1);

        added += catalog_merge_embedded_sub(tracks, count_inout, max_tracks, file, label, lang, score);
    }
    return added;
}

static void job_subtitle_loader(void *arg) {
    PlayReq *req = (PlayReq *)arg;
    char raw_id[32], vid[32];
    int kind = req->kind;
    unsigned seq = req->seq;
    unsigned sub_seq = req->sub_seq;
    snprintf(raw_id, sizeof(raw_id), "%s", req->id);
    free(req);
    if (!api_pool_is_running()) return;

    AppSettings cur_set;
    settings_get(&cur_set);

    int64_t t0 = util_now_mono_ms();
    SubFetchResult out;
    memset(&out, 0, sizeof(out));

    resolve_playable_id(raw_id, kind, vid, sizeof(vid));

    int need_video_info = 1;
    pthread_mutex_lock(&g_data->lock);
    if (strcmp(g_data->series_detail.series.id, vid) == 0 && g_data->series_detail.info_ready) {
        for (int i = 0; i < g_data->series_detail.embedded_sub_count; i++) {
            const EmbeddedSubTrack *es = &g_data->series_detail.embedded_subs[i];
            int sc = catalog_score_sub_track(es->lang, es->lang, es->label, NULL, es->url,
                                             cur_set.preferred_sub_lang);
            catalog_merge_embedded_sub(out.tracks, &out.track_count, MAX_SUB_TRACKS,
                                       es->url, es->label, es->lang, sc);
        }
        out.has_intro_skipping = g_data->series_detail.has_intro_skipping;
        out.intro_skip_count = g_data->series_detail.intro_skip_count;
        for (int i = 0; i < out.intro_skip_count; i++) {
            out.intro_skips[i] = g_data->series_detail.intro_skips[i];
        }
        need_video_info = 0;
    }
    pthread_mutex_unlock(&g_data->lock);

    char path[128];
    HttpResponse res;
    snprintf(path, sizeof(path), "translationFiles/id/%s", vid);
    if (api_get_with_failover(path, 5000, &res)) {
        cJSON *sroot = cJSON_ParseWithLength((const char *)res.data, res.size);
        http_response_free(&res);
        if (sroot) {
            const cJSON *arr = cJSON_IsArray(sroot) ? sroot : cJSON_GetObjectItemCaseSensitive(sroot, "translations");
            collect_subs_from_array(arr, cur_set.preferred_sub_lang, out.tracks, &out.track_count, MAX_SUB_TRACKS);
            cJSON_Delete(sroot);
        }
    } else {
        http_response_free(&res);
    }

    if ((out.track_count == 0 || need_video_info) && api_pool_is_running()) {
        snprintf(path, sizeof(path), "allVideoInfo/id/%s", vid);
        if (api_get_with_failover(path, 5000, &res)) {
            cJSON *info = cJSON_ParseWithLength((const char *)res.data, res.size);
            http_response_free(&res);
            if (info) {
                if (out.track_count == 0) {
                    EmbeddedSubTrack emb[MAX_EMBEDDED_SUBS];
                    int en = catalog_collect_embedded_subs(info, cur_set.preferred_sub_lang, emb, MAX_EMBEDDED_SUBS);
                    for (int i = 0; i < en; i++) {
                        catalog_merge_embedded_sub(out.tracks, &out.track_count, MAX_SUB_TRACKS,
                                                   emb[i].url, emb[i].label, emb[i].lang, emb[i].score);
                    }
                }
                int has_intro = 0;
                IntroSkipSegment segs[MAX_INTRO_SKIPS];
                memset(segs, 0, sizeof(segs));
                int scount = catalog_parse_intro_skips(info, &has_intro, segs, MAX_INTRO_SKIPS);
                out.has_intro_skipping = has_intro;
                out.intro_skip_count = scount;
                for (int i = 0; i < scount; i++) out.intro_skips[i] = segs[i];
                cJSON_Delete(info);
            }
        } else {
            http_response_free(&res);
        }
    }

    catalog_sort_embedded_subs(out.tracks, out.track_count);

    if (out.track_count > 0 && api_pool_is_running()) {
        HttpResponse sres;
        if (http_get(out.tracks[0].url, 6000, 2 * 1024 * 1024, &sres)) {
            out.sub_bytes = sres.data;
            out.sub_len = sres.size;
            sres.data = NULL;
        }
        http_response_free(&sres);
    }

    out.fetch_ms = (long)(util_now_mono_ms() - t0);
    out.ready = 1;

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->play_req_seq && sub_seq == g_data->sub_switch_seq) {
        free(g_data->sub_res.sub_bytes);
        g_data->sub_res = out;
        g_data->sub_fetching = 0;
        app_data_bump_version(g_data);
    } else {
        free(out.sub_bytes);
    }
    pthread_mutex_unlock(&g_data->lock);
}

static void job_subtitle_switch(void *arg) {
    SubSwitchReq *req = (SubSwitchReq *)arg;
    char url[1024];
    int tidx = req->track_idx;
    unsigned seq = req->seq;
    unsigned sub_seq = req->sub_seq;
    snprintf(url, sizeof(url), "%s", req->url);
    free(req);
    if (!api_pool_is_running()) return;

    int64_t t0 = util_now_mono_ms();
    unsigned char *bytes = NULL;
    size_t blen = 0;
    HttpResponse sres;
    if (http_get(url, 6000, 2 * 1024 * 1024, &sres)) {
        bytes = sres.data;
        blen = sres.size;
        sres.data = NULL;
    }
    http_response_free(&sres);
    long elapsed = (long)(util_now_mono_ms() - t0);

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->play_req_seq && sub_seq == g_data->sub_switch_seq) {
        free(g_data->sub_res.sub_bytes);
        g_data->sub_res.sub_bytes = bytes;
        g_data->sub_res.sub_len = blen;
        g_data->sub_res.fetch_ms = elapsed;
        g_data->sub_res.is_switch = 1;
        g_data->sub_res.switch_track_idx = tidx;
        g_data->sub_res.ready = 1;
        g_data->sub_fetching = 0;
        app_data_bump_version(g_data);
    } else {
        free(bytes);
    }
    pthread_mutex_unlock(&g_data->lock);
}

int api_trigger_stream_fetch(const char *id, int kind) {
    if (!g_data || !id || !id[0]) return 0;
    PlayReq *req = (PlayReq *)calloc(1, sizeof(PlayReq));
    if (!req) {
        pthread_mutex_lock(&g_data->lock);
        g_data->stream_fetching = 0;
        g_data->stream_res.failed = 1;
        snprintf(g_data->stream_res.err_msg, sizeof(g_data->stream_res.err_msg),
                 "تعذر بدء تحميل البث (ذاكرة غير كافية)");
        app_data_bump_version(g_data);
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }

    pthread_mutex_lock(&g_data->lock);
    g_data->stream_req_seq++;
    req->seq = g_data->stream_req_seq;
    req->sub_seq = g_data->sub_switch_seq;
    req->kind = kind;
    snprintf(req->id, sizeof(req->id), "%s", id);
    memset(&g_data->stream_res, 0, sizeof(g_data->stream_res));
    g_data->stream_fetching = 1;
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_stream_loader, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->stream_fetching = 0;
        g_data->stream_res.failed = 1;
        snprintf(g_data->stream_res.err_msg, sizeof(g_data->stream_res.err_msg),
                 "تعذر بدء خيط تحميل البث");
        app_data_bump_version(g_data);
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }
    return 1;
}

int api_trigger_subtitle_fetch(const char *id, int kind) {
    if (!g_data || !id || !id[0]) return 0;
    PlayReq *req = (PlayReq *)calloc(1, sizeof(PlayReq));
    if (!req) return 0;

    pthread_mutex_lock(&g_data->lock);
    req->seq = g_data->play_req_seq;
    req->sub_seq = g_data->sub_switch_seq;
    req->kind = kind;
    snprintf(req->id, sizeof(req->id), "%s", id);
    free(g_data->sub_res.sub_bytes);
    memset(&g_data->sub_res, 0, sizeof(g_data->sub_res));
    g_data->sub_fetching = 1;
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_subtitle_loader, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->sub_fetching = 0;
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }
    return 1;
}

int api_trigger_subtitle_switch(const char *url, int track_idx) {
    if (!g_data || !url || !url[0]) return 0;
    SubSwitchReq *req = (SubSwitchReq *)calloc(1, sizeof(SubSwitchReq));
    if (!req) return 0;

    pthread_mutex_lock(&g_data->lock);
    g_data->sub_switch_seq++;
    req->seq = g_data->play_req_seq;
    req->sub_seq = g_data->sub_switch_seq;
    req->track_idx = track_idx;
    snprintf(req->url, sizeof(req->url), "%s", url);
    g_data->sub_fetching = 1;
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_subtitle_switch, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->sub_fetching = 0;
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }
    return 1;
}
