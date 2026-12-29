#ifndef CINEMANA_ARABIC_H
#define CINEMANA_ARABIC_H

#include <stddef.h>
#include <stdint.h>

/* Decode next UTF-8 codepoint from *p, advancing *p. Returns 0 on NUL. */
uint32_t utf8_next(const char **p);

/* Encode a single Unicode codepoint into UTF-8. Returns bytes written (1..4). */
int utf8_encode(uint32_t cp, char *out);

/* Copy up to max_bytes (or cap-1 if max_bytes==0) without slicing a UTF-8 sequence. */
void utf8_copy_trunc(char *dst, size_t cap, const char *src, size_t max_bytes);

/* Returns 1 if cp is an invisible control/BiDi/format/replacement codepoint that
 * must be stripped from subtitles and never rasterized as a .notdef box. */
int text_is_ignorable_cp(uint32_t cp);

/* Normalize exotic Unicode spaces/separators to standard ASCII space/newline. */
uint32_t text_normalize_space_cp(uint32_t cp);

/* ASCII fallback ONLY when stbtt_FindGlyphIndex(font, cp) == 0. */
uint32_t text_fallback_punct_cp(uint32_t cp);

/* Returns 1 if the UTF-8 string contains any Arabic codepoint. */
int arabic_contains(const char *utf8);

/* Convert a logical-order UTF-8 line into visual-order UTF-8 with Arabic
 * Presentation Forms-B contextual shaping (isolated/initial/medial/final +
 * Lam-Alef ligatures) and RTL visual ordering (keeping Latin/digit runs LTR).
 * Returns 1 if reshaped/reordered, 0 if copied unchanged. */
int arabic_shape_line_utf8(const char *in, char *out, size_t out_cap);

/* Convert Windows-1256 (Arabic ANSI) bytes into newly-allocated UTF-8 string.
 * Caller must free() the returned pointer. */
char *arabic_cp1256_to_utf8(const unsigned char *bytes, size_t len);

/* Auto-detect UTF-8 (with optional BOM) vs Windows-1256 and return a freshly
 * allocated UTF-8 string. Caller must free(). */
char *arabic_decode_text_auto(const unsigned char *bytes, size_t len);

#endif
