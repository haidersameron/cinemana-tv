#include "arabic.h"

#include <stdlib.h>
#include <string.h>

uint32_t utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)(*p);
    if (!s || !*s) return 0;
    unsigned char c = *s;
    if (c < 0x80) {
        *p = (const char *)(s + 1);
        return c;
    }
    if ((c & 0xE0) == 0xC0 && c >= 0xC2 && (s[1] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
        *p = (const char *)(s + 2);
        return cp;
    }
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c & 0x0F) << 12) |
                      ((uint32_t)(s[1] & 0x3F) << 6) |
                      (uint32_t)(s[2] & 0x3F);
        if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
            *p = (const char *)(s + 3);
            return cp;
        }
    }
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 &&
        (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c & 0x07) << 18) |
                      ((uint32_t)(s[1] & 0x3F) << 12) |
                      ((uint32_t)(s[2] & 0x3F) << 6) |
                      (uint32_t)(s[3] & 0x3F);
        if (cp >= 0x10000 && cp <= 0x10FFFF) {
            *p = (const char *)(s + 4);
            return cp;
        }
    }
    *p = (const char *)(s + 1);
    return 0xFFFD;
}

int utf8_encode(uint32_t cp, char *out) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

void utf8_copy_trunc(char *dst, size_t cap, const char *src, size_t max_bytes) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    size_t limit = cap - 1;
    if (max_bytes > 0 && max_bytes < limit) limit = max_bytes;
    size_t len = strlen(src);
    if (len > limit) {
        len = limit;
        while (len > 0 && (((unsigned char)src[len]) & 0xC0) == 0x80) len--;
    }
    if (len > 0) memcpy(dst, src, len);
    dst[len] = '\0';
}

int text_is_ignorable_cp(uint32_t cp) {
    if (cp < 0x20 && cp != '\n') return 1;        /* C0 controls incl. \r, \v, \f */
    if (cp >= 0x7F && cp <= 0x9F) return 1;       /* DEL + C1 controls */
    if (cp == 0x00AD) return 1;                   /* Soft Hyphen */
    if (cp == 0x061C) return 1;                   /* Arabic Letter Mark (ALM) */
    if (cp >= 0x0600 && cp <= 0x0605) return 1;   /* Arabic format marks */
    if (cp == 0x06DD || cp == 0x070F || cp == 0x08E2) return 1;
    if (cp == 0x180E) return 1;                   /* Mongolian Vowel Separator */
    if (cp >= 0x200B && cp <= 0x200F) return 1;   /* ZWSP, ZWNJ, ZWJ, LRM, RLM */
    if (cp >= 0x202A && cp <= 0x202E) return 1;   /* LRE, RLE, PDF, LRO, RLO */
    if (cp >= 0x2060 && cp <= 0x206F) return 1;   /* WJ, invisible ops, LRI/RLI/FSI/PDI */
    if (cp == 0xFEFF) return 1;                   /* BOM / ZWNBSP */
    if (cp >= 0xFFF9 && cp <= 0xFFFD) return 1;   /* Interlinear, FFFC, FFFD */
    return 0;
}

uint32_t text_normalize_space_cp(uint32_t cp) {
    if (cp == '\t' || cp == 0x00A0 ||
        (cp >= 0x2000 && cp <= 0x200A) ||
        cp == 0x202F || cp == 0x205F || cp == 0x3000) {
        return ' ';
    }
    if (cp == 0x2028 || cp == 0x2029) {
        return '\n';
    }
    return cp;
}

uint32_t text_fallback_punct_cp(uint32_t cp) {
    switch (cp) {
        case 0x201C: case 0x201D: case 0x201E: case 0x201F:
        case 0x00AB: case 0x00BB:
            return '"';
        case 0x2018: case 0x2019: case 0x201A: case 0x201B:
            return '\'';
        case 0x2010: case 0x2011: case 0x2012: case 0x2013:
        case 0x2014: case 0x2015: case 0x2212:
            return '-';
        case 0x2026:
            return '.';
        default:
            return 0;
    }
}

static int is_arabic_cp(uint32_t cp) {
    return (cp >= 0x0600 && cp <= 0x06FF) ||
           (cp >= 0x0750 && cp <= 0x077F) ||
           (cp >= 0xFB50 && cp <= 0xFDFF) ||
           (cp >= 0xFE70 && cp <= 0xFEFC);
}

static int is_tashkeel(uint32_t cp) {
    return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 ||
           (cp >= 0x06D6 && cp <= 0x06ED) ||
           (cp >= 0x0610 && cp <= 0x061A);
}

int arabic_contains(const char *utf8) {
    if (!utf8) return 0;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = utf8_next(&p);
        if (text_is_ignorable_cp(cp)) continue;
        if (is_arabic_cp(cp)) return 1;
    }
    return 0;
}

typedef struct {
    uint16_t base;
    uint16_t isolated;
    uint16_t final_form;
    uint16_t initial_form; /* 0 = right-joining only (does not connect to next) */
    uint16_t medial_form;
} ArabicForm;

/* Direct O(1) LUT for standard Arabic block U+0621..U+064A (42 entries) */
static const ArabicForm kArabicDirectLut[42] = {
    /* 0x0621 */ { 0x0621, 0xFE80, 0x0000, 0x0000, 0x0000 }, /* Hamza */
    /* 0x0622 */ { 0x0622, 0xFE81, 0xFE82, 0x0000, 0x0000 }, /* Alef Madda */
    /* 0x0623 */ { 0x0623, 0xFE83, 0xFE84, 0x0000, 0x0000 }, /* Alef Hamza Above */
    /* 0x0624 */ { 0x0624, 0xFE85, 0xFE86, 0x0000, 0x0000 }, /* Waw Hamza */
    /* 0x0625 */ { 0x0625, 0xFE87, 0xFE88, 0x0000, 0x0000 }, /* Alef Hamza Below */
    /* 0x0626 */ { 0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C }, /* Yeh Hamza */
    /* 0x0627 */ { 0x0627, 0xFE8D, 0xFE8E, 0x0000, 0x0000 }, /* Alef */
    /* 0x0628 */ { 0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92 }, /* Beh */
    /* 0x0629 */ { 0x0629, 0xFE93, 0xFE94, 0x0000, 0x0000 }, /* Teh Marbuta */
    /* 0x062A */ { 0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98 }, /* Teh */
    /* 0x062B */ { 0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C }, /* Theh */
    /* 0x062C */ { 0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0 }, /* Jeem */
    /* 0x062D */ { 0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4 }, /* Hah */
    /* 0x062E */ { 0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8 }, /* Khah */
    /* 0x062F */ { 0x062F, 0xFEA9, 0xFEAA, 0x0000, 0x0000 }, /* Dal */
    /* 0x0630 */ { 0x0630, 0xFEAB, 0xFEAC, 0x0000, 0x0000 }, /* Thal */
    /* 0x0631 */ { 0x0631, 0xFEAD, 0xFEAE, 0x0000, 0x0000 }, /* Reh */
    /* 0x0632 */ { 0x0632, 0xFEAF, 0xFEB0, 0x0000, 0x0000 }, /* Zain */
    /* 0x0633 */ { 0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4 }, /* Seen */
    /* 0x0634 */ { 0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8 }, /* Sheen */
    /* 0x0635 */ { 0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC }, /* Sad */
    /* 0x0636 */ { 0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0 }, /* Dad */
    /* 0x0637 */ { 0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4 }, /* Tah */
    /* 0x0638 */ { 0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8 }, /* Zah */
    /* 0x0639 */ { 0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC }, /* Ain */
    /* 0x063A */ { 0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0 }, /* Ghain */
    /* 0x063B */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063C */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063D */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063E */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063F */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x0640 */ { 0x0640, 0x0640, 0x0640, 0x0640, 0x0640 }, /* Tatweel */
    /* 0x0641 */ { 0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4 }, /* Feh */
    /* 0x0642 */ { 0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8 }, /* Qaf */
    /* 0x0643 */ { 0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC }, /* Kaf */
    /* 0x0644 */ { 0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0 }, /* Lam */
    /* 0x0645 */ { 0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4 }, /* Meem */
    /* 0x0646 */ { 0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8 }, /* Noon */
    /* 0x0647 */ { 0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC }, /* Heh */
    /* 0x0648 */ { 0x0648, 0xFEED, 0xFEEE, 0x0000, 0x0000 }, /* Waw */
    /* 0x0649 */ { 0x0649, 0xFEEF, 0xFEF0, 0x0000, 0x0000 }, /* Alef Maksura */
    /* 0x064A */ { 0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4 }  /* Yeh */
};

/* Persian/Iraqi Arabic letters */
static const ArabicForm kArabicExtForms[6] = {
    { 0x067E, 0xFB56, 0xFB57, 0xFB58, 0xFB59 }, /* Peh */
    { 0x0686, 0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D }, /* Tcheh */
    { 0x0698, 0xFB8A, 0xFB8B, 0x0000, 0x0000 }, /* Jeh */
    { 0x06A9, 0xFB8E, 0xFB8F, 0xFB90, 0xFB91 }, /* Keheh */
    { 0x06AF, 0xFB92, 0xFB93, 0xFB94, 0xFB95 }, /* Gaf */
    { 0x06CC, 0xFBFC, 0xFBFD, 0xFBFE, 0xFBFF }  /* Farsi Yeh */
};

static inline const ArabicForm *lookup_form(uint32_t cp) {
    if (cp >= 0x0621 && cp <= 0x064A) {
        const ArabicForm *f = &kArabicDirectLut[cp - 0x0621];
        return f->base ? f : NULL;
    }
    switch (cp) {
        case 0x067E: return &kArabicExtForms[0];
        case 0x0686: return &kArabicExtForms[1];
        case 0x0698: return &kArabicExtForms[2];
        case 0x06A9: return &kArabicExtForms[3];
        case 0x06AF: return &kArabicExtForms[4];
        case 0x06CC: return &kArabicExtForms[5];
        default: return NULL;
    }
}

static uint32_t mirror_bracket(uint32_t cp) {
    switch (cp) {
        case '(': return ')';
        case ')': return '(';
        case '[': return ']';
        case ']': return '[';
        case '{': return '}';
        case '}': return '{';
        case '<': return '>';
        case '>': return '<';
        case 0x00AB: return 0x00BB; /* « -> » */
        case 0x00BB: return 0x00AB; /* » -> « */
        default: return cp;
    }
}

static int is_ltr_token_char(uint32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
           (cp >= '0' && cp <= '9') ||
           (cp >= 0x0660 && cp <= 0x0669) || /* Arabic-Indic digits */
           (cp >= 0x06F0 && cp <= 0x06F9);   /* Eastern Arabic-Indic digits */
}

static int is_ltr_bridge_char(uint32_t cp) {
    return cp == '.' || cp == ':' || cp == '-' || cp == '/' || cp == '_' || cp == '+' ||
           cp == '\'' || cp == 0x2019;
}

int arabic_shape_line_utf8(const char *in, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    out[0] = '\0';
    if (!in || !*in) return 0;

    if (!arabic_contains(in)) {
        utf8_copy_trunc(out, out_cap, in, 0);
        return 0;
    }

    enum { MAX_CPS = 512 };
    uint32_t raw[MAX_CPS];
    const ArabicForm *forms[MAX_CPS];
    size_t n = 0;
    const char *p = in;
    while (*p && n < MAX_CPS) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        cp = text_normalize_space_cp(cp);
        if (is_tashkeel(cp) || text_is_ignorable_cp(cp)) continue;
        raw[n] = cp;
        forms[n] = lookup_form(cp);
        n++;
    }

    /* Step 1: Contextual Arabic shaping (logical order) using pre-resolved forms */
    uint32_t shaped[MAX_CPS];
    size_t sn = 0;
    for (size_t i = 0; i < n && sn < MAX_CPS; i++) {
        uint32_t cur = raw[i];
        int prev_conn = (i > 0 && forms[i - 1] && forms[i - 1]->initial_form != 0);

        /* Lam + Alef ligatures */
        if (cur == 0x0644 && i + 1 < n) {
            uint32_t nxt = raw[i + 1];
            uint32_t lig_iso = 0, lig_fin = 0;
            if (nxt == 0x0622) { lig_iso = 0xFEF5; lig_fin = 0xFEF6; }
            else if (nxt == 0x0623) { lig_iso = 0xFEF7; lig_fin = 0xFEF8; }
            else if (nxt == 0x0625) { lig_iso = 0xFEF9; lig_fin = 0xFEFA; }
            else if (nxt == 0x0627) { lig_iso = 0xFEFB; lig_fin = 0xFEFC; }
            if (lig_iso) {
                shaped[sn++] = prev_conn ? lig_fin : lig_iso;
                i++; /* consume Alef */
                continue;
            }
        }

        const ArabicForm *f = forms[i];
        if (!f) {
            shaped[sn++] = cur;
            continue;
        }
        int next_conn = (i + 1 < n && forms[i + 1] && forms[i + 1]->final_form != 0);
        if (prev_conn && next_conn && f->medial_form) {
            shaped[sn++] = f->medial_form;
        } else if (prev_conn && f->final_form) {
            shaped[sn++] = f->final_form;
        } else if (next_conn && f->initial_form) {
            shaped[sn++] = f->initial_form;
        } else {
            shaped[sn++] = f->isolated;
        }
    }

    /* Step 2: Reverse full line for RTL visual order, mirroring paired brackets */
    uint32_t visual[MAX_CPS];
    for (size_t i = 0; i < sn; i++) {
        visual[i] = mirror_bracket(shaped[sn - 1 - i]);
    }

    /* Step 3: Re-reverse embedded LTR runs (Latin words & numbers) so e.g. "2025" / "IMDb 8.5" stay readable */
    size_t i = 0;
    while (i < sn) {
        if (is_ltr_token_char(visual[i])) {
            size_t start = i;
            size_t end = i;
            while (i < sn) {
                if (is_ltr_token_char(visual[i])) {
                    end = i;
                    i++;
                } else if ((visual[i] == ' ' || is_ltr_bridge_char(visual[i])) &&
                           i + 1 < sn && is_ltr_token_char(visual[i + 1])) {
                    i++;
                } else {
                    break;
                }
            }
            /* Reverse [start..end] back to LTR */
            size_t lo = start, hi = end;
            while (lo < hi) {
                uint32_t tmp = visual[lo];
                visual[lo] = visual[hi];
                visual[hi] = tmp;
                lo++;
                hi--;
            }
        } else {
            i++;
        }
    }

    /* Step 4: Encode back to UTF-8 */
    size_t pos = 0;
    for (size_t k = 0; k < sn; k++) {
        char tmp[4];
        int w = utf8_encode(visual[k], tmp);
        if (pos + (size_t)w + 1 >= out_cap) break;
        memcpy(out + pos, tmp, (size_t)w);
        pos += (size_t)w;
    }
    out[pos] = '\0';
    return 1;
}

/* Windows-1256 (Arabic ANSI) bytes 0x80..0xFF -> Unicode codepoints */
static const uint16_t kCp1256High[128] = {
    0x20AC,0x067E,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0679,0x2039,0x0152,0x0686,0x0698,0x0688,
    0x06AF,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x06A9,0x2122,0x0691,0x203A,0x0153,0x200C,0x200D,0x06BA,
    0x00A0,0x060C,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x06BE,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
    0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x061B,0x00BB,0x00BC,0x00BD,0x00BE,0x061F,
    0x06C1,0x0621,0x0622,0x0623,0x0624,0x0625,0x0626,0x0627,0x0628,0x0629,0x062A,0x062B,0x062C,0x062D,0x062E,0x062F,
    0x0630,0x0631,0x0632,0x0633,0x0634,0x0635,0x0636,0x00D7,0x0637,0x0638,0x0639,0x063A,0x0640,0x0641,0x0642,0x0643,
    0x00E0,0x0644,0x00E2,0x0645,0x0646,0x0647,0x0648,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x0649,0x064A,0x00EE,0x00EF,
    0x064B,0x064C,0x064D,0x064E,0x00F4,0x064F,0x0650,0x00F7,0x0651,0x00F9,0x0652,0x00FB,0x00FC,0x200E,0x200F,0x06D2
};

char *arabic_cp1256_to_utf8(const unsigned char *bytes, size_t len) {
    char *out = (char *)malloc(len * 3 + 4);
    if (!out) return NULL;
    size_t pos = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char b = bytes[i];
        uint32_t cp = (b < 0x80) ? (uint32_t)b : (uint32_t)kCp1256High[b - 0x80];
        pos += (size_t)utf8_encode(cp, out + pos);
    }
    out[pos] = '\0';
    return out;
}

static int is_valid_utf8(const unsigned char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        unsigned char c = s[i];
        if (c < 0x80) {
            i++;
        } else if ((c & 0xE0) == 0xC0) {
            if (i + 1 >= len || (s[i + 1] & 0xC0) != 0x80 || c < 0xC2) return 0;
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            if (i + 2 >= len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80) return 0;
            if ((c == 0xE0 && s[i + 1] < 0xA0) || (c == 0xED && s[i + 1] >= 0xA0)) return 0;
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            if (i + 3 >= len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80) return 0;
            if ((c == 0xF0 && s[i + 1] < 0x90) || (c == 0xF4 && s[i + 1] >= 0x90) || c > 0xF4) return 0;
            i += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

char *arabic_decode_text_auto(const unsigned char *bytes, size_t len) {
    if (!bytes || len == 0) {
        char *empty = (char *)calloc(1, 1);
        return empty;
    }
    /* Strip UTF-8 BOM if present */
    if (len >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        bytes += 3;
        len -= 3;
    }
    if (is_valid_utf8(bytes, len)) {
        char *out = (char *)malloc(len + 1);
        if (!out) return NULL;
        memcpy(out, bytes, len);
        out[len] = '\0';
        return out;
    }
    return arabic_cp1256_to_utf8(bytes, len);
}
