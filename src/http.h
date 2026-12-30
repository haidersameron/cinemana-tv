#ifndef CINEMANA_HTTP_H
#define CINEMANA_HTTP_H

#include <stddef.h>

typedef struct {
    unsigned char *data;
    size_t size;
    long http_code;
    int curl_code;
    char error[128];
} HttpResponse;

/* Initialize libcurl dynamically and configure the bundled CA certificate file. */
int http_global_init(const char *ca_bundle_path);
void http_begin_shutdown(void);
void http_global_cleanup(void);

/* Perform an HTTP(S) GET request reusing persistent TLS connections from the pool.
 * Always enforces strict TLS certificate and hostname verification.
 * Caller must call http_response_free(). Returns 1 on HTTP 2xx, 0 otherwise. */
int http_get(const char *url, long timeout_ms, size_t max_bytes, HttpResponse *out);

/* Perform an HTTP(S) POST request with a JSON body reusing the connection pool.
 * Always enforces strict TLS certificate and hostname verification and sets
 * Content-Type/Accept to application/json.
 * Caller must call http_response_free(). Returns 1 on HTTP 2xx, 0 otherwise. */
int http_post_json(const char *url, const char *json_body, long timeout_ms, size_t max_bytes, HttpResponse *out);

void http_response_free(HttpResponse *res);

#endif
