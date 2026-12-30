#include "search_fuzzy.h"
#include "arabic.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_arabic_diacritic(uint32_t cp) {
    return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 || cp == 0x0640;
}

static uint32_t normalize_cp(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    if (cp == 0x0622 || cp == 0x0623 || cp == 0x0625 || cp == 0x0671) return 0x0627;
    if (cp == 0x0629) return 0x0647;
    if (cp == 0x0649 || cp == 0x06CC) return 0x064A;
    if (cp == 0x06A9) return 0x0643;
    if (cp == 0x0624) return 0x0648;
    if (cp == 0x0626) return 0x064A;
    if (cp >= 0x0660 && cp <= 0x0669) return '0' + (cp - 0x0660);
    if (cp >= 0x06F0 && cp <= 0x06F9) return '0' + (cp - 0x06F0);
    if (cp < 128 && !isalnum((int)cp)) return ' ';
    return cp;
}

void fuzzy_normalize_utf8(const char *src, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!src || !*src) return;

    size_t pos = 0;
    int prev_space = 1;
    const char *p = src;
    while (*p && pos + 1 < cap) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        cp = text_normalize_space_cp(cp);
        if (text_is_ignorable_cp(cp)) continue;
        if (is_arabic_diacritic(cp)) continue;
        cp = normalize_cp(cp);
        if (cp == ' ') {
            if (!prev_space) {
                out[pos++] = ' ';
                prev_space = 1;
            }
            continue;
        }
        char tmp[4];
        int wrote = utf8_encode(cp, tmp);
        if (wrote <= 0) continue;
        if (pos + (size_t)wrote >= cap) break;
        memcpy(out + pos, tmp, (size_t)wrote);
        pos += (size_t)wrote;
        prev_space = 0;
    }
    while (pos > 0 && out[pos - 1] == ' ') pos--;
    out[pos] = '\0';
}

static int utf8_to_cps(const char *s, uint32_t *out, int max_n) {
    int n = 0;
    const char *p = s;
    while (*p && n < max_n) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        out[n++] = cp;
    }
    return n;
}

/* 3-row rolling Damerau-Levenshtein (~780B stack instead of 16.9KB) with max_d early exit */
int fuzzy_damerau_levenshtein_bounded(const uint32_t *a, int na,
                                      const uint32_t *b, int nb, int max_d) {
    if (na > 64) na = 64;
    if (nb > 64) nb = 64;
    if (na == 0) return nb;
    if (nb == 0) return na;
    if (max_d >= 0 && abs(na - nb) > max_d) return max_d + 1;

    int row_buf[3][65];
    int *prev2 = row_buf[0];
    int *prev1 = row_buf[1];
    int *curr  = row_buf[2];

    for (int j = 0; j <= nb; j++) prev1[j] = j;

    for (int i = 1; i <= na; i++) {
        curr[0] = i;
        int row_min = i;
        for (int j = 1; j <= nb; j++) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            int del_c = prev1[j] + 1;
            int ins_c = curr[j - 1] + 1;
            int sub_c = prev1[j - 1] + cost;
            int best = del_c < ins_c ? del_c : ins_c;
            if (sub_c < best) best = sub_c;
            if (i > 1 && j > 1 &&
                a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                int trans = prev2[j - 2] + 1;
                if (trans < best) best = trans;
            }
            curr[j] = best;
            if (best < row_min) row_min = best;
        }
        if (max_d >= 0 && row_min > max_d) return max_d + 1;
        int *tmp = prev2;
        prev2 = prev1;
        prev1 = curr;
        curr = tmp;
    }
    return prev1[nb];
}

int fuzzy_damerau_levenshtein(const uint32_t *a, int na, const uint32_t *b, int nb) {
    return fuzzy_damerau_levenshtein_bounded(a, na, b, nb, -1);
}

static void strip_spaces(const char *src, char *out, size_t cap) {
    size_t n = 0;
    while (*src && n + 1 < cap) {
        if (*src != ' ') out[n++] = *src;
        src++;
    }
    out[n] = '\0';
}

static int split_tokens(char *buf, char *toks[], int max_toks) {
    int n = 0;
    char *p = buf;
    while (*p && n < max_toks) {
        while (*p == ' ') p++;
        if (!*p) break;
        toks[n++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = '\0';
    }
    return n;
}

void fuzzy_prepare_query(const char *query, FuzzyQuery *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!query || !*query) return;

    fuzzy_normalize_utf8(query, out->norm, sizeof(out->norm));
    out->norm_len = strlen(out->norm);
    if (out->norm_len == 0) return;

    strip_spaces(out->norm, out->stripped, sizeof(out->stripped));
    out->stripped_n = utf8_to_cps(out->stripped, out->stripped_cps, 64);

    snprintf(out->tok_buf, sizeof(out->tok_buf), "%s", out->norm);
    char *tmp_toks[12];
    out->tok_count = split_tokens(out->tok_buf, tmp_toks, 12);
    for (int i = 0; i < out->tok_count; i++) {
        out->toks[i] = tmp_toks[i];
        out->tok_lens[i] = strlen(tmp_toks[i]);
        out->tok_cp_n[i] = utf8_to_cps(tmp_toks[i], out->tok_cps[i], 64);
    }
}

int fuzzy_match_score_prenorm(const FuzzyQuery *q, const char *candidate) {
    if (!q || !q->norm[0] || !candidate || !*candidate) return 0;

    char nc[256];
    fuzzy_normalize_utf8(candidate, nc, sizeof(nc));
    if (!nc[0]) return 0;

    /* 1. Exact / prefix / substring match on normalized strings */
    if (strcmp(q->norm, nc) == 0) return 1000;
    if (strncmp(nc, q->norm, q->norm_len) == 0) return 880;
    if (strstr(nc, q->norm) != NULL) return 760;

    /* 2. Space-stripped match */
    char sc[256];
    strip_spaces(nc, sc, sizeof(sc));
    if (q->stripped[0] && sc[0]) {
        if (strcmp(q->stripped, sc) == 0) return 940;
        if (strstr(sc, q->stripped) != NULL) return 740;
    }

    /* 3. Whole-string typo tolerance with early exit */
    uint32_t ccps[64];
    int cn = utf8_to_cps(sc, ccps, 64);
    if (q->stripped_n >= 3 && cn >= 3) {
        int max_d = (q->stripped_n >= 6) ? 2 : 1;
        int dist = fuzzy_damerau_levenshtein_bounded(q->stripped_cps, q->stripped_n, ccps, cn, max_d);
        if (dist <= max_d) {
            return 680 - dist * 90;
        }
    }

    /* 4. Token-by-token fuzzy matching */
    char cbuf[256];
    snprintf(cbuf, sizeof(cbuf), "%s", nc);
    char *ctoks[24];
    int ctc = split_tokens(cbuf, ctoks, 24);
    if (q->tok_count <= 0 || ctc <= 0) return 0;

    int total_score = 0;
    int matched_tokens = 0;
    for (int qi = 0; qi < q->tok_count; qi++) {
        int qtn = q->tok_cp_n[qi];
        int max_d = (qtn >= 5) ? 2 : (qtn >= 3 ? 1 : 0);
        int best_tok = 0;

        for (int ci = 0; ci < ctc; ci++) {
            if (strcmp(q->toks[qi], ctoks[ci]) == 0) {
                best_tok = 100;
                break;
            }
            if (strncmp(ctoks[ci], q->toks[qi], q->tok_lens[qi]) == 0) {
                if (90 > best_tok) best_tok = 90;
                continue;
            }
            if (max_d > 0) {
                uint32_t ct[64];
                int ctn = utf8_to_cps(ctoks[ci], ct, 64);
                int d = fuzzy_damerau_levenshtein_bounded(q->tok_cps[qi], qtn, ct, ctn, max_d);
                if (d <= max_d) {
                    int sc_val = (d == 1) ? 75 : 55;
                    if (sc_val > best_tok) best_tok = sc_val;
                } else if (ctn > qtn && qtn >= 3) {
                    int dp = fuzzy_damerau_levenshtein_bounded(q->tok_cps[qi], qtn, ct, qtn, 1);
                    if (dp <= 1 && 65 > best_tok) best_tok = 65;
                }
            }
        }
        if (best_tok > 0) {
            matched_tokens++;
            total_score += best_tok;
        }
    }

    if (matched_tokens == q->tok_count) {
        return 300 + (total_score * 3) / q->tok_count;
    }
    if (q->tok_count >= 2 && matched_tokens * 2 >= q->tok_count) {
        return 200 + (total_score * 2) / q->tok_count;
    }
    return 0;
}

int fuzzy_match_score(const char *query, const char *candidate) {
    if (!query || !*query || !candidate || !*candidate) return 0;
    FuzzyQuery q;
    fuzzy_prepare_query(query, &q);
    return fuzzy_match_score_prenorm(&q, candidate);
}

void fuzzy_url_encode(const char *src, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!src) return;

    static const char hex[] = "0123456789ABCDEF";
    size_t pos = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        unsigned char c = *p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            if (pos + 2 >= cap) break;
            out[pos++] = (char)c;
        } else {
            if (pos + 4 >= cap) break;
            out[pos++] = '%';
            out[pos++] = hex[(c >> 4) & 0xF];
            out[pos++] = hex[c & 0xF];
        }
    }
    out[pos] = '\0';
}

void utf8_pop_char(char *s) {
    if (!s || !s[0]) return;
    size_t len = strlen(s);
    while (len > 0) {
        len--;
        unsigned char b = (unsigned char)s[len];
        s[len] = '\0';
        if ((b & 0xC0) != 0x80) break;
    }
}
