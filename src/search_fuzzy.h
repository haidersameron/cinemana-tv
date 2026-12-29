#ifndef CINEMANA_SEARCH_FUZZY_H
#define CINEMANA_SEARCH_FUZZY_H

#include <stddef.h>
#include <stdint.h>

/* Normalize Arabic & English UTF-8 string for tolerant matching:
 * - Arabic: strips tashkeel/tatweel, maps أ/إ/آ/ٱ->ا, ة->ه, ى->ي, ک->ك, ی->ي, ٠-٩/۰-۹->0-9
 * - English: lowercases ASCII A-Z, turns punctuation into spaces, collapses whitespace */
void fuzzy_normalize_utf8(const char *src, char *out, size_t cap);

/* Damerau-Levenshtein edit distance on Unicode codepoint arrays (handles typos & swaps). */
int fuzzy_damerau_levenshtein(const uint32_t *a, int na, const uint32_t *b, int nb);

/* Score how well query matches candidate title (0 = no match, up to 1000 = exact match).
 * Tolerates spelling typos, Arabic letter variants, and spacing differences. */
int fuzzy_match_score(const char *query, const char *candidate);

/* Percent-encode UTF-8 string for URL query parameters. */
void fuzzy_url_encode(const char *src, char *out, size_t cap);

/* Remove the last UTF-8 codepoint from a mutable string (for system keyboard Backspace). */
void utf8_pop_char(char *s);

#endif
