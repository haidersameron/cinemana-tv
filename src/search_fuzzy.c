#include "search_fuzzy.h"
#include "arabic.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int is_arabic_diacritic(uint32_t cp) {
    return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 || cp == 0x0640;
}

static uint32_t normalize_cp(uint32_t cp) {
    /* ASCII uppercase -> lowercase */
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    /* Arabic Alef variants -> Alef */
    if (cp == 0x0622 || cp == 0x0623 || cp == 0x0625 || cp == 0x0671) return 0x0627;
    /* Teh Marbuta -> Heh */
    if (cp == 0x0629) return 0x0647;
    /* Alef Maksura & Farsi Yeh -> Yeh */
    if (cp == 0x0649 || cp == 0x06CC) return 0x064A;
    /* Farsi Keheh -> Arabic Kaf */
    if (cp == 0x06A9) return 0x0643;
    /* Hamza on Waw / Yeh */
    if (cp == 0x0624) return 0x0648;
    if (cp == 0x0626) return 0x064A;
    /* Arabic-Indic & Eastern Arabic digits -> ASCII 0-9 */
    if (cp >= 0x0660 && cp <= 0x0669) return '0' + (cp - 0x0660);
    if (cp >= 0x06F0 && cp <= 0x06F9) return '0' + (cp - 0x06F0);
    /* Punctuation & separators -> space */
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

int fuzzy_damerau_levenshtein(const uint32_t *a, int na, const uint32_t *b, int nb) {
    if (na > 64) na = 64;
    if (nb > 64) nb = 64;
    if (na == 0) return nb;
    if (nb == 0) return na;

    int d[65][65];
    for (int i = 0; i <= na; i++) d[i][0] = i;
    for (int j = 0; j <= nb; j++) d[0][j] = j;

    for (int i = 1; i <= na; i++) {
        for (int j = 1; j <= nb; j++) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            int del_c = d[i - 1][j] + 1;
            int ins_c = d[i][j - 1] + 1;
            int sub_c = d[i - 1][j - 1] + cost;
            int best = del_c < ins_c ? del_c : ins_c;
            if (sub_c < best) best = sub_c;
            if (i > 1 && j > 1 &&
                a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                int trans = d[i - 2][j - 2] + 1;
                if (trans < best) best = trans;
            }
            d[i][j] = best;
        }
    }
    return d[na][nb];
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

int fuzzy_match_score(const char *query, const char *candidate) {
    if (!query || !*query || !candidate || !*candidate) return 0;

    char nq[256], nc[256];
    fuzzy_normalize_utf8(query, nq, sizeof(nq));
    fuzzy_normalize_utf8(candidate, nc, sizeof(nc));
    if (!nq[0] || !nc[0]) return 0;

    /* 1. Exact / prefix / substring match on normalized strings */
    if (strcmp(nq, nc) == 0) return 1000;
    size_t nq_len = strlen(nq);
    if (strncmp(nc, nq, nq_len) == 0) return 880;
    if (strstr(nc, nq) != NULL) return 760;

    /* 2. Space-stripped match (e.g. "سبايدر مان" <-> "سبايدرمان", "spider man" <-> "spiderman") */
    char sq[256], sc[256];
    strip_spaces(nq, sq, sizeof(sq));
    strip_spaces(nc, sc, sizeof(sc));
    if (sq[0] && sc[0]) {
        if (strcmp(sq, sc) == 0) return 940;
        if (strstr(sc, sq) != NULL) return 740;
    }

    /* 3. Whole-string typo tolerance (e.g. "incepton" -> "inception") */
    uint32_t qcps[64], ccps[64];
    int qn = utf8_to_cps(sq, qcps, 64);
    int cn = utf8_to_cps(sc, ccps, 64);
    if (qn >= 3 && cn >= 3) {
        int max_d = (qn >= 6) ? 2 : 1;
        int dist = fuzzy_damerau_levenshtein(qcps, qn, ccps, cn);
        if (dist <= max_d) {
            return 680 - dist * 90;
        }
    }

    /* 4. Token-by-token fuzzy matching (every query token must match some candidate token) */
    char qbuf[256], cbuf[256];
    snprintf(qbuf, sizeof(qbuf), "%s", nq);
    snprintf(cbuf, sizeof(cbuf), "%s", nc);
    char *qtoks[12], *ctoks[24];
    int qtc = split_tokens(qbuf, qtoks, 12);
    int ctc = split_tokens(cbuf, ctoks, 24);
    if (qtc <= 0 || ctc <= 0) return 0;

    int total_score = 0;
    int matched_tokens = 0;
    for (int qi = 0; qi < qtc; qi++) {
        uint32_t qt[64];
        int qtn = utf8_to_cps(qtoks[qi], qt, 64);
        int max_d = (qtn >= 5) ? 2 : (qtn >= 3 ? 1 : 0);
        int best_tok = 0;

        for (int ci = 0; ci < ctc; ci++) {
            if (strcmp(qtoks[qi], ctoks[ci]) == 0) {
                best_tok = 100;
                break;
            }
            if (strncmp(ctoks[ci], qtoks[qi], strlen(qtoks[qi])) == 0) {
                if (90 > best_tok) best_tok = 90;
                continue;
            }
            if (max_d > 0) {
                uint32_t ct[64];
                int ctn = utf8_to_cps(ctoks[ci], ct, 64);
                int d = fuzzy_damerau_levenshtein(qt, qtn, ct, ctn);
                if (d <= max_d) {
                    int sc_val = (d == 1) ? 75 : 55;
                    if (sc_val > best_tok) best_tok = sc_val;
                } else if (ctn > qtn && qtn >= 3) {
                    /* Prefix typo match on longer candidate word */
                    int dp = fuzzy_damerau_levenshtein(qt, qtn, ct, qtn);
                    if (dp <= 1 && 65 > best_tok) best_tok = 65;
                }
            }
        }
        if (best_tok > 0) {
            matched_tokens++;
            total_score += best_tok;
        }
    }

    if (matched_tokens == qtc) {
        return 300 + (total_score * 3) / qtc; /* 465..600 */
    }
    if (qtc >= 2 && matched_tokens * 2 >= qtc) {
        return 200 + (total_score * 2) / qtc;
    }
    return 0;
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
        /* Stop once we remove the UTF-8 leading byte (not 10xxxxxx continuation) */
        if ((b & 0xC0) != 0x80) break;
    }
}
