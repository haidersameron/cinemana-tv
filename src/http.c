#include "http.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.2.0"
#endif

/* Minimal libcurl ABI constants (stable across libcurl.so.4 and libcurl.so.5) */
typedef void CURL;
typedef void CURLSH;
typedef struct curl_slist curl_slist;
typedef size_t (*curl_write_cb)(char *ptr, size_t size, size_t nmemb, void *userdata);
typedef int (*curl_xferinfo_cb)(void *clientp, int64_t dltotal, int64_t dlnow, int64_t ultotal, int64_t ulnow);
typedef void (*curl_lock_cb)(CURL *handle, int data, int access, void *userptr);
typedef void (*curl_unlock_cb)(CURL *handle, int data, void *userptr);

enum {
    CURL_GLOBAL_DEFAULT_VAL = 3,
    CURLOPT_WRITEDATA_VAL = 10001,
    CURLOPT_URL_VAL = 10002,
    CURLOPT_POSTFIELDS_VAL = 10015,
    CURLOPT_USERAGENT_VAL = 10018,
    CURLOPT_HTTPHEADER_VAL = 10023,
    CURLOPT_WRITEFUNCTION_VAL = 20011,
    CURLOPT_NOPROGRESS_VAL = 43,
    CURLOPT_POST_VAL = 47,
    CURLOPT_FOLLOWLOCATION_VAL = 52,
    CURLOPT_POSTFIELDSIZE_VAL = 60,
    CURLOPT_MAXREDIRS_VAL = 68,
    CURLOPT_FORBID_REUSE_VAL = 75,
    CURLOPT_FRESH_CONNECT_VAL = 74,
    CURLOPT_SSL_VERIFYPEER_VAL = 64,
    CURLOPT_SSL_VERIFYHOST_VAL = 81,
    CURLOPT_NOSIGNAL_VAL = 99,
    CURLOPT_SHARE_VAL = 10100,
    CURLOPT_TCP_NODELAY_VAL = 121,
    CURLOPT_TIMEOUT_MS_VAL = 155,
    CURLOPT_CONNECTTIMEOUT_MS_VAL = 156,
    CURLOPT_PROTOCOLS_VAL = 181,
    CURLOPT_REDIR_PROTOCOLS_VAL = 182,
    CURLPROTO_HTTP_VAL = 1,
    CURLPROTO_HTTPS_VAL = 2,
    CURLOPT_TCP_KEEPALIVE_VAL = 213,
    CURLOPT_XFERINFOFUNCTION_VAL = 20219,
    CURLOPT_CAINFO_VAL = 10065,
    CURLOPT_ACCEPT_ENCODING_VAL = 10102,
    CURLINFO_RESPONSE_CODE_VAL = 0x200002,
    CURLE_OK_VAL = 0,

    /* CURLSH constants for DNS & TLS session ticket sharing across pooled connections */
    CURLSHOPT_SHARE_VAL = 1,
    CURLSHOPT_LOCKFUNC_VAL = 3,
    CURLSHOPT_UNLOCKFUNC_VAL = 4,
    CURL_LOCK_DATA_DNS_VAL = 3,
    CURL_LOCK_DATA_SSL_SESSION_VAL = 4
};

/* Console Mode: 16 persistent pooled connections sharing DNS & TLS session tickets */
#define HTTP_POOL_SIZE 16

static void *g_curl_handle = NULL;
static int (*p_global_init)(long) = NULL;
static void (*p_global_cleanup)(void) = NULL;
static CURL *(*p_easy_init)(void) = NULL;
static void (*p_easy_cleanup)(CURL *) = NULL;
static void (*p_easy_reset)(CURL *) = NULL;
static int (*p_easy_setopt)(CURL *, int, ...) = NULL;
static int (*p_easy_perform)(CURL *) = NULL;
static int (*p_easy_getinfo)(CURL *, int, ...) = NULL;
static const char *(*p_easy_strerror)(int) = NULL;
static curl_slist *(*p_slist_append)(curl_slist *, const char *) = NULL;
static void (*p_slist_free_all)(curl_slist *) = NULL;
static CURLSH *(*p_share_init)(void) = NULL;
static int (*p_share_setopt)(CURLSH *, int, ...) = NULL;
static int (*p_share_cleanup)(CURLSH *) = NULL;

static pthread_mutex_t g_pool_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_share_locks[8] = {
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER
};
static CURLSH *g_share = NULL;
static CURL *g_pool[HTTP_POOL_SIZE];
static int g_pool_count = 0;
static int g_active_requests = 0;
static int g_http_shutting_down = 0;
static char g_ca_path[640] = "";

typedef struct {
    unsigned char *buf;
    size_t len;
    size_t cap;
    size_t max_bytes;
    int overflow;
} MemBuf;

static void share_lock_cb(CURL *handle, int data, int access, void *userptr) {
    (void)handle; (void)access; (void)userptr;
    pthread_mutex_lock(&g_share_locks[(unsigned)data & 7u]);
}

static void share_unlock_cb(CURL *handle, int data, void *userptr) {
    (void)handle; (void)userptr;
    pthread_mutex_unlock(&g_share_locks[(unsigned)data & 7u]);
}

static int abort_on_shutdown_xfer_cb(void *clientp, int64_t dltotal, int64_t dlnow,
                                     int64_t ultotal, int64_t ulnow) {
    (void)clientp; (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;
    return __atomic_load_n(&g_http_shutting_down, __ATOMIC_ACQUIRE) ? 1 : 0;
}

static size_t write_callback(char *ptr, size_t size, size_t nmemb, void *userdata) {
    if (__atomic_load_n(&g_http_shutting_down, __ATOMIC_ACQUIRE)) return 0;
    MemBuf *m = (MemBuf *)userdata;
    if (size == 0 || nmemb == 0) return 0;
    if (size > m->max_bytes / nmemb) {
        m->overflow = 1;
        return 0;
    }
    size_t n = size * nmemb;
    if (n > m->max_bytes || m->len > m->max_bytes - n) {
        m->overflow = 1;
        return 0;
    }
    if (m->len + n + 1 > m->cap) {
        size_t next = m->cap ? m->cap * 2 : 16384;
        while (next < m->len + n + 1) next *= 2;
        if (next > m->max_bytes + 1) next = m->max_bytes + 1;
        unsigned char *nb = (unsigned char *)realloc(m->buf, next);
        if (!nb) return 0;
        m->buf = nb;
        m->cap = next;
    }
    memcpy(m->buf + m->len, ptr, n);
    m->len += n;
    m->buf[m->len] = '\0';
    return n;
}

static CURL *pool_acquire(char *ca_out, size_t ca_cap, CURLSH **share_out) {
    CURL *c = NULL;
    if (ca_out && ca_cap > 0) ca_out[0] = '\0';
    if (share_out) *share_out = NULL;
    pthread_mutex_lock(&g_pool_lock);
    if (g_http_shutting_down || !g_curl_handle) {
        pthread_mutex_unlock(&g_pool_lock);
        return NULL;
    }
    if (ca_out && ca_cap > 0 && g_ca_path[0]) {
        snprintf(ca_out, ca_cap, "%s", g_ca_path);
    }
    if (share_out) *share_out = g_share;
    g_active_requests++;
    if (g_pool_count > 0) {
        c = g_pool[--g_pool_count];
        g_pool[g_pool_count] = NULL;
    }
    pthread_mutex_unlock(&g_pool_lock);

    if (c) {
        if (p_easy_reset) {
            p_easy_reset(c);
            return c;
        }
        p_easy_cleanup(c);
    }
    c = p_easy_init ? p_easy_init() : NULL;
    if (!c) {
        pthread_mutex_lock(&g_pool_lock);
        if (g_active_requests > 0) g_active_requests--;
        pthread_mutex_unlock(&g_pool_lock);
    }
    return c;
}

static void pool_release(CURL *c, int reusable) {
    int put_in_pool = 0;
    pthread_mutex_lock(&g_pool_lock);
    if (c && reusable && p_easy_reset && !g_http_shutting_down && g_pool_count < HTTP_POOL_SIZE) {
        g_pool[g_pool_count++] = c;
        put_in_pool = 1;
    }
    if (g_active_requests > 0) g_active_requests--;
    pthread_mutex_unlock(&g_pool_lock);

    if (c && !put_in_pool && p_easy_cleanup) {
        p_easy_cleanup(c);
    }
}

int http_global_init(const char *ca_bundle_path) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_http_shutting_down, 0, __ATOMIC_RELEASE);
    if (ca_bundle_path && ca_bundle_path[0] && access(ca_bundle_path, R_OK) == 0) {
        snprintf(g_ca_path, sizeof(g_ca_path), "%s", ca_bundle_path);
    } else if (!g_ca_path[0] && access("/etc/ssl/certs/ca-certificates.crt", R_OK) == 0) {
        snprintf(g_ca_path, sizeof(g_ca_path), "/etc/ssl/certs/ca-certificates.crt");
    }

    if (g_curl_handle) {
        pthread_mutex_unlock(&g_pool_lock);
        return 1;
    }
    const char *candidates[] = { "libcurl.so.5", "libcurl.so.4", "libcurl.so", NULL };
    for (int i = 0; candidates[i]; i++) {
        g_curl_handle = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
        if (g_curl_handle) {
            fprintf(stderr, "[http] loaded %s (pool=%d, CA=%s)\n",
                    candidates[i], HTTP_POOL_SIZE, g_ca_path[0] ? g_ca_path : "system-default");
            break;
        }
    }
    if (!g_curl_handle) {
        fprintf(stderr, "[http] failed to dlopen libcurl: %s\n", dlerror());
        pthread_mutex_unlock(&g_pool_lock);
        return 0;
    }

    *(void **)(&p_global_init) = dlsym(g_curl_handle, "curl_global_init");
    *(void **)(&p_global_cleanup) = dlsym(g_curl_handle, "curl_global_cleanup");
    *(void **)(&p_easy_init) = dlsym(g_curl_handle, "curl_easy_init");
    *(void **)(&p_easy_cleanup) = dlsym(g_curl_handle, "curl_easy_cleanup");
    *(void **)(&p_easy_reset) = dlsym(g_curl_handle, "curl_easy_reset");
    *(void **)(&p_easy_setopt) = dlsym(g_curl_handle, "curl_easy_setopt");
    *(void **)(&p_easy_perform) = dlsym(g_curl_handle, "curl_easy_perform");
    *(void **)(&p_easy_getinfo) = dlsym(g_curl_handle, "curl_easy_getinfo");
    *(void **)(&p_easy_strerror) = dlsym(g_curl_handle, "curl_easy_strerror");
    *(void **)(&p_slist_append) = dlsym(g_curl_handle, "curl_slist_append");
    *(void **)(&p_slist_free_all) = dlsym(g_curl_handle, "curl_slist_free_all");
    *(void **)(&p_share_init) = dlsym(g_curl_handle, "curl_share_init");
    *(void **)(&p_share_setopt) = dlsym(g_curl_handle, "curl_share_setopt");
    *(void **)(&p_share_cleanup) = dlsym(g_curl_handle, "curl_share_cleanup");

    if (!p_easy_init || !p_easy_cleanup || !p_easy_setopt || !p_easy_perform || !p_easy_getinfo) {
        fprintf(stderr, "[http] missing required libcurl symbols\n");
        dlclose(g_curl_handle);
        g_curl_handle = NULL;
        pthread_mutex_unlock(&g_pool_lock);
        return 0;
    }
    if (p_global_init) p_global_init(CURL_GLOBAL_DEFAULT_VAL);

    /* Create CURLSH to share DNS cache and TLS session tickets across all pooled handles */
    if (p_share_init && p_share_setopt && p_share_cleanup) {
        g_share = p_share_init();
        if (g_share) {
            p_share_setopt(g_share, CURLSHOPT_LOCKFUNC_VAL, (curl_lock_cb)share_lock_cb);
            p_share_setopt(g_share, CURLSHOPT_UNLOCKFUNC_VAL, (curl_unlock_cb)share_unlock_cb);
            p_share_setopt(g_share, CURLSHOPT_SHARE_VAL, (long)CURL_LOCK_DATA_DNS_VAL);
            p_share_setopt(g_share, CURLSHOPT_SHARE_VAL, (long)CURL_LOCK_DATA_SSL_SESSION_VAL);
        }
    }
    pthread_mutex_unlock(&g_pool_lock);
    return 1;
}

void http_begin_shutdown(void) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_http_shutting_down, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g_pool_lock);
}

void http_global_cleanup(void) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_http_shutting_down, 1, __ATOMIC_RELEASE);
    g_ca_path[0] = '\0';
    for (int i = 0; i < g_pool_count; i++) {
        if (g_pool[i] && p_easy_cleanup) p_easy_cleanup(g_pool[i]);
        g_pool[i] = NULL;
    }
    g_pool_count = 0;
    int busy = g_active_requests;
    CURLSH *sh = (busy == 0) ? g_share : NULL;
    if (busy == 0) g_share = NULL;
    pthread_mutex_unlock(&g_pool_lock);

    if (busy == 0) {
        if (sh && p_share_cleanup) p_share_cleanup(sh);
        if (p_global_cleanup) p_global_cleanup();
        if (g_curl_handle) {
            dlclose(g_curl_handle);
            g_curl_handle = NULL;
        }
    }
}

static int http_perform(const char *url, const char *json_body, int is_post,
                        long timeout_ms, size_t max_bytes, HttpResponse *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!url || !url[0]) {
        snprintf(out->error, sizeof(out->error), "empty URL");
        return 0;
    }

    char ca_path[640];
    CURLSH *sh = NULL;
    CURL *c = pool_acquire(ca_path, sizeof(ca_path), &sh);
    if (!c) {
        snprintf(out->error, sizeof(out->error), "libcurl unavailable or shutting down");
        return 0;
    }
    if (is_post && (!p_slist_append || !p_slist_free_all)) {
        pool_release(c, 1);
        snprintf(out->error, sizeof(out->error), "curl_slist unavailable");
        return 0;
    }

    curl_slist *headers = NULL;
    if (is_post) {
        const char *body = json_body ? json_body : "{}";
        curl_slist *h1 = p_slist_append(NULL, "Content-Type: application/json");
        curl_slist *h2 = h1 ? p_slist_append(h1, "Accept: application/json") : NULL;
        if (!h2) {
            if (h1) p_slist_free_all(h1);
            pool_release(c, 1);
            snprintf(out->error, sizeof(out->error), "header alloc failed");
            return 0;
        }
        headers = h2;
        p_easy_setopt(c, CURLOPT_POST_VAL, 1L);
        p_easy_setopt(c, CURLOPT_POSTFIELDS_VAL, body);
        p_easy_setopt(c, CURLOPT_POSTFIELDSIZE_VAL, (long)strlen(body));
        p_easy_setopt(c, CURLOPT_HTTPHEADER_VAL, headers);
    }

    MemBuf mb;
    memset(&mb, 0, sizeof(mb));
    mb.max_bytes = max_bytes ? max_bytes : (4 * 1024 * 1024);

    if (sh) {
        p_easy_setopt(c, CURLOPT_SHARE_VAL, sh);
    }
    p_easy_setopt(c, CURLOPT_URL_VAL, url);
    p_easy_setopt(c, CURLOPT_WRITEFUNCTION_VAL, (curl_write_cb)write_callback);
    p_easy_setopt(c, CURLOPT_WRITEDATA_VAL, &mb);
    p_easy_setopt(c, CURLOPT_FOLLOWLOCATION_VAL, 1L);
    p_easy_setopt(c, CURLOPT_MAXREDIRS_VAL, 5L);
    p_easy_setopt(c, CURLOPT_PROTOCOLS_VAL, (long)(CURLPROTO_HTTP_VAL | CURLPROTO_HTTPS_VAL));
    p_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_VAL, (long)(CURLPROTO_HTTP_VAL | CURLPROTO_HTTPS_VAL));
    p_easy_setopt(c, CURLOPT_NOSIGNAL_VAL, 1L);
    p_easy_setopt(c, CURLOPT_NOPROGRESS_VAL, 0L);
    p_easy_setopt(c, CURLOPT_XFERINFOFUNCTION_VAL, (curl_xferinfo_cb)abort_on_shutdown_xfer_cb);
    p_easy_setopt(c, CURLOPT_FORBID_REUSE_VAL, 0L);
    p_easy_setopt(c, CURLOPT_FRESH_CONNECT_VAL, 0L);
    p_easy_setopt(c, CURLOPT_TCP_KEEPALIVE_VAL, 1L);
    p_easy_setopt(c, CURLOPT_TCP_NODELAY_VAL, 1L);
    long connect_timeout_ms = (timeout_ms > 0)
        ? (timeout_ms < 3500L ? timeout_ms : 3500L)
        : 3500L;
    p_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS_VAL, connect_timeout_ms);
    p_easy_setopt(c, CURLOPT_TIMEOUT_MS_VAL, timeout_ms > 0 ? timeout_ms : 8000L);
    p_easy_setopt(c, CURLOPT_USERAGENT_VAL, "CinemanaNative/" CINEMANA_VERSION " (webOS5)");
    p_easy_setopt(c, CURLOPT_ACCEPT_ENCODING_VAL, "");

    /* Strict TLS verification ALWAYS enabled; never downgrade to insecure SSL */
    p_easy_setopt(c, CURLOPT_SSL_VERIFYPEER_VAL, 1L);
    p_easy_setopt(c, CURLOPT_SSL_VERIFYHOST_VAL, 2L);
    if (ca_path[0]) {
        p_easy_setopt(c, CURLOPT_CAINFO_VAL, ca_path);
    }

    int rc = p_easy_perform(c);
    long code = 0;
    p_easy_getinfo(c, CURLINFO_RESPONSE_CODE_VAL, &code);
    if (headers && p_slist_free_all) {
        p_slist_free_all(headers);
    }
    pool_release(c, rc == CURLE_OK_VAL);

    out->curl_code = rc;
    out->http_code = code;

    if (rc != CURLE_OK_VAL) {
        free(mb.buf);
        if (mb.overflow) {
            snprintf(out->error, sizeof(out->error), "response exceeded max_bytes");
        } else {
            const char *msg = p_easy_strerror ? p_easy_strerror(rc) : "curl error";
            snprintf(out->error, sizeof(out->error), "%s (%d)", msg ? msg : "curl error", rc);
        }
        return 0;
    }

    if (code < 200 || code >= 300) {
        free(mb.buf);
        snprintf(out->error, sizeof(out->error), "HTTP %ld", code);
        return 0;
    }

    if (!mb.buf) {
        mb.buf = (unsigned char *)calloc(1, 1);
    }
    out->data = mb.buf;
    out->size = mb.len;
    return 1;
}

int http_get(const char *url, long timeout_ms, size_t max_bytes, HttpResponse *out) {
    return http_perform(url, NULL, 0, timeout_ms, max_bytes, out);
}

int http_post_json(const char *url, const char *json_body, long timeout_ms, size_t max_bytes, HttpResponse *out) {
    return http_perform(url, json_body, 1, timeout_ms, max_bytes, out);
}

void http_response_free(HttpResponse *res) {
    if (!res) return;
    free(res->data);
    res->data = NULL;
    res->size = 0;
}
