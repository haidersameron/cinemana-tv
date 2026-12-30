#include "util.h"
#include "../third_party/cJSON.h"

#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int64_t util_now_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000LL);
}

int64_t util_now_mono_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000LL + (int64_t)(ts.tv_nsec / 1000LL);
}

uint64_t util_fnv1a_64_bytes(const void *data, size_t len, uint64_t seed) {
    uint64_t h = seed;
    const unsigned char *p = (const unsigned char *)data;
    if (!p) return h;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= UTIL_FNV1A_64_PRIME;
    }
    return h;
}

uint64_t util_fnv1a_64(const char *s) {
    uint64_t h = UTIL_FNV1A_64_OFFSET;
    if (!s) return h;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= UTIL_FNV1A_64_PRIME;
    }
    return h;
}

int util_str_icontains(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        if (strncasecmp(p, needle, nlen) == 0) return 1;
    }
    return 0;
}

void util_trim_ascii(char *s) {
    if (!s || !s[0]) return;
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    size_t len = strlen(start);
    while (len > 0 && isspace((unsigned char)start[len - 1])) len--;
    if (start != s && len > 0) memmove(s, start, len);
    s[len] = '\0';
}

int util_is_dir_writable(const char *dir) {
    return dir && dir[0] && access(dir, W_OK | X_OK) == 0;
}

int util_ensure_writable_dir(const char *dir) {
    if (!dir || !dir[0]) return 0;
    struct stat st;
    if (stat(dir, &st) != 0) {
        if (mkdir(dir, 0755) != 0 && errno != EEXIST) return 0;
    } else if (!S_ISDIR(st.st_mode)) {
        return 0;
    }
    return (access(dir, W_OK | X_OK) == 0);
}

void util_pick_config_path(const char *custom_path, const char *filename, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (custom_path && custom_path[0]) {
        snprintf(out, cap, "%s", custom_path);
        return;
    }
    if (!filename || !filename[0]) return;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (util_is_dir_writable(xdg)) {
        snprintf(out, cap, "%s/%s", xdg, filename);
        return;
    }
    const char *home = getenv("HOME");
    if (util_is_dir_writable(home)) {
        snprintf(out, cap, "%s/.%s", home, filename);
        return;
    }
    if (util_is_dir_writable("/media/developer")) {
        snprintf(out, cap, "/media/developer/%s", filename);
        return;
    }
    snprintf(out, cap, "/tmp/%s", filename);
}

int util_atomic_write_file(const char *path, const void *data, size_t len, int do_fsync) {
    if (!path || !path[0] || (!data && len > 0)) return 0;
    char tmp_path[640];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu", path, (unsigned long)pthread_self());
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return 0;

    int ok = 1;
    if (len > 0 && fwrite(data, 1, len, f) != len) ok = 0;
    if (ok && fflush(f) != 0) ok = 0;
    if (ok && do_fsync && fsync(fileno(f)) != 0) ok = 0;
    if (fclose(f) != 0) ok = 0;

    if (ok) {
        if (rename(tmp_path, path) != 0) {
            unlink(tmp_path);
            return 0;
        }
        return 1;
    }
    unlink(tmp_path);
    return 0;
}

char *util_read_file_text(const char *path, size_t max_bytes, size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!path || !path[0]) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz <= 0 || (max_bytes > 0 && (size_t)sz > max_bytes) || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';
    if (out_len) *out_len = rd;
    return buf;
}

const char *util_json_str(const cJSON *obj, const char *key) {
    if (!obj || !key) return NULL;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        return it->valuestring;
    }
    return NULL;
}

int util_json_int(const cJSON *obj, const char *key, int def_val) {
    if (!obj || !key) return def_val;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return def_val;
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it) ? 1 : 0;
    if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) return (int)it->valuedouble;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) return atoi(it->valuestring);
    return def_val;
}

double util_json_double(const cJSON *obj, const char *key, double def_val) {
    if (!obj || !key) return def_val;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return def_val;
    if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) return it->valuedouble;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        char *endp = NULL;
        double v = strtod(it->valuestring, &endp);
        if (endp != it->valuestring && isfinite(v)) return v;
    }
    return def_val;
}

int util_json_bool(const cJSON *obj, const char *key, int def_val) {
    if (!obj || !key) return def_val;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return def_val;
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it) ? 1 : 0;
    if (cJSON_IsNumber(it)) return (it->valuedouble != 0.0) ? 1 : 0;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        if (strcasecmp(it->valuestring, "true") == 0 || strcmp(it->valuestring, "1") == 0) return 1;
        if (strcasecmp(it->valuestring, "false") == 0 || strcmp(it->valuestring, "0") == 0) return 0;
    }
    return def_val;
}

void util_json_copy_id(const cJSON *obj, const char *key, char *out, size_t cap) {
    if (!obj || !key || !out || cap == 0 || out[0]) return;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        snprintf(out, cap, "%s", it->valuestring);
    } else if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) {
        snprintf(out, cap, "%.0f", it->valuedouble);
    }
}

int util_cpu_cores(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) n = 1;
    if (n > 16) n = 16;
    return (int)n;
}

void util_read_proc_memory(double *out_rss_mb, double *out_peak_mb) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        long kb = 0;
        if (out_rss_mb && sscanf(line, "VmRSS: %ld kB", &kb) == 1) {
            *out_rss_mb = (double)kb / 1024.0;
        } else if (out_peak_mb && sscanf(line, "VmPeak: %ld kB", &kb) == 1) {
            *out_peak_mb = (double)kb / 1024.0;
        }
    }
    fclose(f);
}
