#include "subtitles.h"
#include "arabic.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void subs_init(SubtitleTrack *st) {
    memset(st, 0, sizeof(*st));
    st->enabled = 1;
    st->font_size_level = 1;
    st->offset_sec = 0.0;
}

void subs_clear(SubtitleTrack *st) {
    if (!st) return;
    for (int i = 0; i < st->count; i++) {
        free(st->cues[i].text);
    }
    free(st->cues);
    st->cues = NULL;
    st->count = 0;
    st->cap = 0;
    st->max_dur = 0.0;
}

static int parse_ts(const char *s, double *out_sec) {
    int a = 0, b = 0, c = 0;
    char frac[16] = "";
    while (*s == ' ' || *s == '\t') s++;
    /* HH:MM:SS,mmm or HH:MM:SS.mmm or ASS H:MM:SS.cc */
    if (sscanf(s, "%d:%d:%d%*[,.:]%15[0-9]", &a, &b, &c, frac) == 4) {
        double ms = 0.0;
        size_t fl = strlen(frac);
        if (fl == 1) ms = (double)atoi(frac) * 100.0;
        else if (fl == 2) ms = (double)atoi(frac) * 10.0;
        else if (fl >= 3) {
            frac[3] = '\0';
            ms = (double)atoi(frac);
        }
        *out_sec = a * 3600.0 + b * 60.0 + c + ms / 1000.0;
        return 1;
    }
    /* HH:MM:SS without fractional seconds */
    if (sscanf(s, "%d:%d:%d", &a, &b, &c) == 3) {
        *out_sec = a * 3600.0 + b * 60.0 + c;
        return 1;
    }
    /* MM:SS.mmm (WebVTT short form) */
    if (sscanf(s, "%d:%d%*[,.]%15[0-9]", &b, &c, frac) == 3) {
        double ms = 0.0;
        size_t fl = strlen(frac);
        if (fl == 1) ms = (double)atoi(frac) * 100.0;
        else if (fl == 2) ms = (double)atoi(frac) * 10.0;
        else if (fl >= 3) {
            frac[3] = '\0';
            ms = (double)atoi(frac);
        }
        *out_sec = b * 60.0 + c + ms / 1000.0;
        return 1;
    }
    /* MM:SS without fractional seconds */
    if (sscanf(s, "%d:%d", &b, &c) == 2) {
        *out_sec = b * 60.0 + c;
        return 1;
    }
    return 0;
}

static int subs_utf8_encode_one(uint32_t cp, char *out, size_t rem) {
    if (cp < 0x80) {
        if (rem < 1) return 0;
        out[0] = (char)cp; return 1;
    } else if (cp < 0x800) {
        if (rem < 2) return 0;
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F)); return 2;
    } else if (cp < 0x10000) {
        if (rem < 3) return 0;
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F)); return 3;
    } else if (cp <= 0x10FFFF) {
        if (rem < 4) return 0;
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F)); return 4;
    }
    return 0;
}

static void strip_tags_inplace(char *s) {
    char *r = s, *w = s;
    while (*r) {
        if (*r == '<' && (isalpha((unsigned char)r[1]) || r[1] == '/')) {
            char *close = NULL;
            for (int k = 1; k <= 256 && r[k]; k++) {
                if (r[k] == '>') { close = r + k; break; }
                if (r[k] == '<') break;
            }
            if (close) {
                r = close + 1;
                continue;
            }
        }
        if (*r == '{' && r[1] == '\\') {
            char *close = strchr(r + 2, '}');
            if (close) {
                r = close + 1;
                continue;
            }
        }
        if (*r == '\r') { r++; continue; }
        if (*r == '\\' && (r[1] == 'N' || r[1] == 'n')) {
            *w++ = '\n';
            r += 2;
            continue;
        }
        if (*r == '\\' && r[1] == 'h') {
            *w++ = ' ';
            r += 2;
            continue;
        }
        *w++ = *r++;
    }
    *w = '\0';
}

static void decode_html_entities_inplace(char *s) {
    if (!s) return;
    const char *r = s;
    char *w = s;
    while (*r) {
        if (*r == '&') {
            if (strncmp(r, "&quot;", 6) == 0) { *w++ = '"'; r += 6; continue; }
            if (strncmp(r, "&amp;", 5) == 0)  { *w++ = '&'; r += 5; continue; }
            if (strncmp(r, "&lt;", 4) == 0)   { *w++ = '<'; r += 4; continue; }
            if (strncmp(r, "&gt;", 4) == 0)   { *w++ = '>'; r += 4; continue; }
            if (strncmp(r, "&nbsp;", 6) == 0) { *w++ = ' '; r += 6; continue; }
            if (strncmp(r, "&#39;", 5) == 0)  { *w++ = '\''; r += 5; continue; }
            if (strncmp(r, "&apos;", 6) == 0) { *w++ = '\''; r += 6; continue; }
            if (r[1] == '#') {
                const char *p = r + 2;
                int is_hex = 0;
                if (*p == 'x' || *p == 'X') {
                    is_hex = 1;
                    p++;
                }
                uint32_t cp = 0;
                int digits = 0;
                int overflow = 0;
                while (*p && *p != ';' && digits < 8) {
                    unsigned char ch = (unsigned char)*p;
                    uint32_t d = 0;
                    if (is_hex) {
                        if (ch >= '0' && ch <= '9') d = (uint32_t)(ch - '0');
                        else if (ch >= 'a' && ch <= 'f') d = (uint32_t)(10 + ch - 'a');
                        else if (ch >= 'A' && ch <= 'F') d = (uint32_t)(10 + ch - 'A');
                        else break;
                        cp = (cp << 4) | d;
                    } else {
                        if (ch >= '0' && ch <= '9') d = (uint32_t)(ch - '0');
                        else break;
                        cp = cp * 10U + d;
                    }
                    if (cp > 0x10FFFFU) overflow = 1;
                    digits++;
                    p++;
                }
                if (digits > 0 && *p == ';' && !overflow &&
                    cp > 0 && cp <= 0x10FFFFU && !(cp >= 0xD800U && cp <= 0xDFFFU)) {
                    size_t avail = (size_t)((p + 1) - w);
                    int wrote = subs_utf8_encode_one(cp, w, avail);
                    if (wrote > 0) {
                        w += wrote;
                        r = p + 1;
                        continue;
                    }
                }
            }
        }
        *w++ = *r++;
    }
    *w = '\0';
}

typedef struct {
    int total;
    uint32_t samples[8];
    int sample_count;
} SubStripStats;

static void subs_record_stripped(SubStripStats *stats, uint32_t cp) {
    if (!stats) return;
    stats->total++;
    for (int i = 0; i < stats->sample_count; i++) {
        if (stats->samples[i] == cp) return;
    }
    if (stats->sample_count < 8) {
        stats->samples[stats->sample_count++] = cp;
    }
}

static void subs_sanitize_utf8_ex(char *s, int *out_stripped, SubStripStats *stats) {
    if (!s) return;
    const char *r = s;
    char *w = s;
    size_t cap = strlen(s);
    int stripped = 0;

    while (*r) {
        const char *prev = r;
        uint32_t cp = utf8_next(&r);
        if (r == prev) {
            r++;
            stripped++;
            subs_record_stripped(stats, 0xFFFD);
            continue;
        }
        if (cp == 0) break;

        cp = text_normalize_space_cp(cp);
        if (text_is_ignorable_cp(cp)) {
            stripped++;
            subs_record_stripped(stats, cp);
            continue;
        }
        if (cp == ' ' && (w == s || *(w - 1) == '\n')) continue;
        if (cp == '\n') {
            while (w > s && *(w - 1) == ' ') w--;
            if (w == s || *(w - 1) == '\n') continue;
        }

        size_t rem = (size_t)((s + cap) - w);
        int wrote = subs_utf8_encode_one(cp, w, rem);
        if (wrote <= 0) break;
        w += wrote;
    }
    while (w > s && (*(w - 1) == ' ' || *(w - 1) == '\n')) w--;
    *w = '\0';
    if (out_stripped) *out_stripped = stripped;
}

void subs_sanitize_utf8_inplace(char *s, int *out_stripped) {
    subs_sanitize_utf8_ex(s, out_stripped, NULL);
}

static int cue_cmp(const void *a, const void *b) {
    const SubCue *ca = (const SubCue *)a;
    const SubCue *cb = (const SubCue *)b;
    if (ca->start < cb->start) return -1;
    if (ca->start > cb->start) return 1;
    if (ca->end < cb->end) return -1;
    if (ca->end > cb->end) return 1;
    return 0;
}

static void push_cue(SubtitleTrack *st, double start, double end, const char *text, SubStripStats *stats) {
    if (!text || !*text || end <= start) return;
    if (st->count >= st->cap) {
        int next = st->cap ? st->cap * 2 : 256;
        SubCue *nc = (SubCue *)realloc(st->cues, (size_t)next * sizeof(SubCue));
        if (!nc) return;
        st->cues = nc;
        st->cap = next;
    }
    char *copy = strdup(text);
    if (!copy) return;
    strip_tags_inplace(copy);
    decode_html_entities_inplace(copy);
    subs_sanitize_utf8_ex(copy, NULL, stats);
    if (copy[0] == '\0') {
        free(copy);
        return;
    }
    st->cues[st->count].start = start;
    st->cues[st->count].end = end;
    st->cues[st->count].text = copy;
    st->count++;
    if (end - start > st->max_dur) st->max_dur = end - start;
}

int subs_load_bytes(SubtitleTrack *st, const unsigned char *raw, size_t len) {
    subs_clear(st);
    if (!raw || len == 0) return 0;

    char *utf8 = arabic_decode_text_auto(raw, len);
    if (!utf8) return 0;

    SubStripStats stats;
    memset(&stats, 0, sizeof(stats));

    char *p = utf8;
    while (*p) {
        /* Read one line */
        char *line = p;
        char *nl = strchr(p, '\n');
        if (nl) {
            *nl = '\0';
            p = nl + 1;
        } else {
            p += strlen(p);
        }

        /* Basic ASS/SSA Dialogue line: Dialogue: Layer,Start,End,Style,Name,MarginL,MarginR,MarginV,Effect,Text */
        if (strncmp(line, "Dialogue:", 9) == 0) {
            char *f = line + 9;
            char *commas[9];
            int ci = 0;
            for (char *q = f; *q && ci < 9; q++) {
                if (*q == ',') commas[ci++] = q;
            }
            if (ci == 9) {
                double t_start = 0.0, t_end = 0.0;
                if (parse_ts(commas[0] + 1, &t_start) && parse_ts(commas[1] + 1, &t_end)) {
                    push_cue(st, t_start, t_end, commas[8] + 1, &stats);
                }
            }
            continue;
        }

        char *arrow = strstr(line, "-->");
        if (!arrow) continue;

        double t_start = 0.0, t_end = 0.0;
        if (!parse_ts(line, &t_start) || !parse_ts(arrow + 3, &t_end)) continue;

        /* Accumulate text lines until blank line */
        char body[1024];
        body[0] = '\0';
        size_t bpos = 0;
        int lines_added = 0;
        while (*p) {
            char *tline = p;
            char *tnl = strchr(p, '\n');
            if (tnl) {
                *tnl = '\0';
                p = tnl + 1;
            } else {
                p += strlen(p);
            }
            size_t tl = strlen(tline);
            while (tl > 0 && (tline[tl - 1] == '\r' || tline[tl - 1] == ' ' || tline[tl - 1] == '\t')) {
                tline[--tl] = '\0';
            }
            if (tl == 0) break;
            if (lines_added < 3 && bpos + tl + 2 < sizeof(body)) {
                if (lines_added > 0) body[bpos++] = '\n';
                memcpy(body + bpos, tline, tl);
                bpos += tl;
                body[bpos] = '\0';
                lines_added++;
            }
        }
        if (lines_added > 0) {
            push_cue(st, t_start, t_end, body, &stats);
        }
    }

    free(utf8);
    if (stats.total > 0) {
        fprintf(stderr, "[subs] stripped %d invisible chars (", stats.total);
        for (int i = 0; i < stats.sample_count; i++) {
            fprintf(stderr, "%sU+%04X", i > 0 ? " " : "", (unsigned)stats.samples[i]);
        }
        fprintf(stderr, ")\n");
    }
    if (st->count > 1) {
        qsort(st->cues, (size_t)st->count, sizeof(SubCue), cue_cmp);
    }
    return st->count;
}

void subs_render(const SubtitleTrack *st, SDL_Renderer *ren, TextEngine *te, double time_sec, int osd_visible) {
    (void)ren;
    if (!st || !st->enabled || st->count <= 0 || !te) return;

    double t = time_sec + st->offset_sec;
    if (t < 0.0) t = 0.0;

    double scan_win = (st->max_dur > 60.0) ? 60.0 : st->max_dur;
    double min_start = t - scan_win;
    int lo = 0, hi = st->count - 1, first = st->count;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        if (st->cues[mid].start >= min_start) {
            first = mid;
            hi = mid - 1;
        } else {
            lo = mid + 1;
        }
    }

    const char *lines[6];
    int line_count = 0;
    char scratch[1024];
    size_t spos = 0;

    for (int i = first; i < st->count && line_count < 4; i++) {
        const SubCue *c = &st->cues[i];
        if (c->start > t) break;
        if (t >= c->start && t <= c->end && c->text) {
            size_t len = strlen(c->text);
            if (spos + len + 1 >= sizeof(scratch)) break;
            char *dst = scratch + spos;
            memcpy(dst, c->text, len + 1);
            spos += len + 1;

            char *q = dst;
            while (*q && line_count < 4) {
                lines[line_count++] = q;
                char *nl = strchr(q, '\n');
                if (!nl) break;
                *nl = '\0';
                q = nl + 1;
            }
        }
    }

    if (line_count == 0) return;

    int font_px = (st->font_size_level == 0) ? 48 : (st->font_size_level == 2 ? 72 : 60);
    int row_step = (int)(font_px * 1.32f);
    int block_h = line_count * row_step;
    int bottom_margin = osd_visible ? 330 : 76;
    int start_y = 1080 - bottom_margin - block_h;
    if (start_y < 140) start_y = 140;

    /* Clean cinema subtitles: NO background box, Noto Sans Arabic Medium with baked dark outline */
    SDL_Color white = { 255, 255, 255, 255 };
    for (int i = 0; i < line_count; i++) {
        text_draw_w(te, lines[i], 960, start_y + i * row_step, font_px,
                    TEXT_WEIGHT_MEDIUM, white, TEXT_ALIGN_CENTER, 1728, 1);
    }
}
