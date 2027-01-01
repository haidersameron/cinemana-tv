#include "catalog.h"
#include "arabic.h"
#include "util.h"
#include "../third_party/cJSON.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void catalog_list_init(CatalogList *cl) {
    if (!cl) return;
    memset(cl, 0, sizeof(*cl));
    cl->has_more = 1;
}

void catalog_list_reset(CatalogList *cl) {
    if (!cl) return;
    free(cl->items);
    free(cl->hash_slots);
    cl->items = NULL;
    cl->hash_slots = NULL;
    cl->count = 0;
    cl->capacity = 0;
    cl->hash_cap = 0;
    cl->next_page = 0;
    cl->next_offset = 0;
    cl->has_more = 1;
    cl->loading = 0;
    cl->failed = 0;
    cl->err_msg[0] = '\0';
}

void catalog_list_free(CatalogList *cl) {
    if (!cl) return;
    free(cl->items);
    free(cl->hash_slots);
    memset(cl, 0, sizeof(*cl));
}

static int catalog_list_rehash(CatalogList *cl, int min_cap) {
    int ncap = 64;
    while (ncap < min_cap) ncap <<= 1;
    int *nslots = (int *)calloc((size_t)ncap, sizeof(int));
    if (!nslots) return 0;
    int mask = ncap - 1;
    for (int i = 0; i < cl->count; i++) {
        uint64_t h = util_fnv1a_64(cl->items[i].id);
        int pos = (int)(h & (uint64_t)mask);
        while (nslots[pos] != 0) pos = (pos + 1) & mask;
        nslots[pos] = i + 1;
    }
    free(cl->hash_slots);
    cl->hash_slots = nslots;
    cl->hash_cap = ncap;
    return 1;
}

static int catalog_list_find_id(const CatalogList *cl, const char *id) {
    if (cl->hash_slots && cl->hash_cap > 0) {
        int mask = cl->hash_cap - 1;
        int pos = (int)(util_fnv1a_64(id) & (uint64_t)mask);
        while (cl->hash_slots[pos] != 0) {
            int idx = cl->hash_slots[pos] - 1;
            if (strcmp(cl->items[idx].id, id) == 0) return idx;
            pos = (pos + 1) & mask;
        }
        return -1;
    }
    for (int i = 0; i < cl->count; i++) {
        if (strcmp(cl->items[i].id, id) == 0) return i;
    }
    return -1;
}

int catalog_list_push_dedup(CatalogList *cl, const CatalogItem *item) {
    if (!cl || !item || !item->id[0]) return 0;
    int existing = catalog_list_find_id(cl, item->id);
    if (existing >= 0) {
        if (item->match_score > cl->items[existing].match_score) {
            cl->items[existing].match_score = item->match_score;
        }
        if (!cl->items[existing].alt_title[0] && item->alt_title[0]) {
            snprintf(cl->items[existing].alt_title, sizeof(cl->items[existing].alt_title),
                     "%s", item->alt_title);
        }
        return 0;
    }
    if (cl->count >= cl->capacity) {
        int new_cap = (cl->capacity <= 0) ? 32 : (cl->capacity * 2);
        CatalogItem *grown = (CatalogItem *)realloc(cl->items, (size_t)new_cap * sizeof(CatalogItem));
        if (!grown) return 0;
        cl->items = grown;
        cl->capacity = new_cap;
    }
    int idx = cl->count++;
    cl->items[idx] = *item;

    /* Lazily build / grow open-addressed hash table once list exceeds 16 items */
    if (!cl->hash_slots && cl->count >= 16) {
        catalog_list_rehash(cl, cl->count * 2);
    } else if (cl->hash_slots) {
        if ((cl->count + 1) * 10 >= cl->hash_cap * 7) {
            catalog_list_rehash(cl, cl->hash_cap * 2);
        } else {
            int mask = cl->hash_cap - 1;
            int pos = (int)(util_fnv1a_64(item->id) & (uint64_t)mask);
            while (cl->hash_slots[pos] != 0) pos = (pos + 1) & mask;
            cl->hash_slots[pos] = idx + 1;
        }
    }
    return 1;
}

static int cmp_score_desc(const void *a, const void *b) {
    const CatalogItem *ia = (const CatalogItem *)a;
    const CatalogItem *ib = (const CatalogItem *)b;
    if (ib->match_score > ia->match_score) return 1;
    if (ib->match_score < ia->match_score) return -1;
    if (ia->server_order < ib->server_order) return -1;
    if (ia->server_order > ib->server_order) return 1;
    return 0;
}

void catalog_list_sort_by_score(CatalogList *cl) {
    if (!cl || cl->count <= 1 || !cl->items) return;
    qsort(cl->items, (size_t)cl->count, sizeof(CatalogItem), cmp_score_desc);
    if (cl->hash_slots && cl->hash_cap > 0) {
        catalog_list_rehash(cl, cl->hash_cap);
    }
}

void series_detail_clear_meta(SeriesDetailState *sd) {
    if (!sd) return;
    sd->story[0] = '\0';
    sd->genres[0] = '\0';
    sd->actors[0] = '\0';
    sd->directors[0] = '\0';
    sd->writers[0] = '\0';
    sd->language[0] = '\0';
    sd->root_series_id[0] = '\0';
    sd->trailer_url[0] = '\0';
    sd->age_rating[0] = '\0';
    sd->use_parent_img = 0;
    sd->duration_min = 0;
    sd->has_intro_skipping = 0;
    memset(sd->intro_skips, 0, sizeof(sd->intro_skips));
    sd->intro_skip_count = 0;
    memset(sd->staff, 0, sizeof(sd->staff));
    sd->staff_count = 0;
    memset(sd->embedded_subs, 0, sizeof(sd->embedded_subs));
    sd->embedded_sub_count = 0;
    sd->info_loading = 0;
    sd->info_ready = 0;
    sd->ep_cache_valid = 0;
    sd->cached_ep_count = 0;
}

void series_detail_rebuild_seasons(SeriesDetailState *sd) {
    if (!sd) return;
    sd->season_count = 0;
    sd->ep_cache_valid = 0;
    sd->cached_ep_count = 0;
    for (int i = 0; i < sd->episodes.count; i++) {
        int s = sd->episodes.items[i].season_num;
        if (s <= 0) s = 1;
        int found = 0;
        for (int k = 0; k < sd->season_count; k++) {
            if (sd->seasons[k] == s) { found = 1; break; }
        }
        if (!found && sd->season_count < MAX_SERIES_SEASONS) {
            /* Insert in ascending order */
            int pos = sd->season_count++;
            while (pos > 0 && sd->seasons[pos - 1] > s) {
                sd->seasons[pos] = sd->seasons[pos - 1];
                pos--;
            }
            sd->seasons[pos] = s;
        }
    }
    if (sd->active_season_idx < 0 || sd->active_season_idx >= sd->season_count) {
        sd->active_season_idx = 0;
    }
}

typedef struct {
    int idx;
    int ep_num;
} EpSortPair;

static int cmp_ep_pair_asc(const void *a, const void *b) {
    const EpSortPair *pa = (const EpSortPair *)a;
    const EpSortPair *pb = (const EpSortPair *)b;
    if (pa->ep_num != pb->ep_num) return (pa->ep_num < pb->ep_num) ? -1 : 1;
    return (pa->idx < pb->idx) ? -1 : (pa->idx > pb->idx ? 1 : 0);
}

int series_detail_filter_episodes(const SeriesDetailState *sd, int *out_indices, int max_out) {
    if (!sd || !out_indices || max_out <= 0 || sd->season_count <= 0) return 0;
    int sidx = sd->active_season_idx;
    if (sidx < 0 || sidx >= sd->season_count) sidx = 0;
    return series_detail_filter_episodes_by_season(sd, sd->seasons[sidx], out_indices, max_out);
}

int series_detail_filter_episodes_by_season(const SeriesDetailState *sd, int season_num,
                                            int *out_indices, int max_out) {
    if (!sd || !out_indices || max_out <= 0) return 0;
    int target_s = (season_num > 0) ? season_num : 1;
    EpSortPair pairs[512];
    int cap = max_out < 512 ? max_out : 512;
    int n = 0;
    int sorted = 1;
    int prev_ep = -1;
    for (int i = 0; i < sd->episodes.count && n < cap; i++) {
        int s = sd->episodes.items[i].season_num;
        if (s <= 0) s = 1;
        if (s == target_s) {
            int ep = sd->episodes.items[i].episode_num;
            if (n > 0 && ep < prev_ep) sorted = 0;
            prev_ep = ep;
            pairs[n].idx = i;
            pairs[n].ep_num = ep;
            n++;
        }
    }
    if (n > 1 && !sorted) {
        qsort(pairs, (size_t)n, sizeof(EpSortPair), cmp_ep_pair_asc);
    }
    for (int i = 0; i < n; i++) out_indices[i] = pairs[i].idx;
    return n;
}

int series_detail_get_cached_episodes(SeriesDetailState *sd, const int **out_indices) {
    if (out_indices) *out_indices = NULL;
    if (!sd || sd->season_count <= 0) return 0;
    int sidx = sd->active_season_idx;
    if (sidx < 0 || sidx >= sd->season_count) sidx = 0;
    int season_num = sd->seasons[sidx];
    if (!sd->ep_cache_valid || sd->cached_ep_season != season_num) {
        sd->cached_ep_count = series_detail_filter_episodes_by_season(
            sd, season_num, sd->cached_ep_indices, 512);
        sd->cached_ep_season = season_num;
        sd->ep_cache_valid = 1;
    }
    if (out_indices) *out_indices = sd->cached_ep_indices;
    return sd->cached_ep_count;
}

int series_detail_find_adjacent_episode(const SeriesDetailState *sd,
                                        int cur_season, int cur_ep, int dir,
                                        CatalogItem *out) {
    if (!sd || sd->episodes.count <= 0 || sd->season_count <= 0 || (dir != 1 && dir != -1)) {
        return 0;
    }
    int s_cur = (cur_season > 0) ? cur_season : 1;
    int cur_s_idx = -1;
    for (int i = 0; i < sd->season_count; i++) {
        if (sd->seasons[i] == s_cur) {
            cur_s_idx = i;
            break;
        }
    }
    if (cur_s_idx < 0) return 0;

    int idxs[512];
    int n = series_detail_filter_episodes_by_season(sd, s_cur, idxs, 512);
    if (n <= 0) return 0;

    int cur_pos = -1;
    for (int i = 0; i < n; i++) {
        if (sd->episodes.items[idxs[i]].episode_num == cur_ep) {
            cur_pos = i;
            break;
        }
    }

    if (dir > 0) {
        if (cur_pos >= 0 && cur_pos + 1 < n) {
            if (out) *out = sd->episodes.items[idxs[cur_pos + 1]];
            return 1;
        }
        if (cur_pos < 0) {
            for (int i = 0; i < n; i++) {
                if (sd->episodes.items[idxs[i]].episode_num > cur_ep) {
                    if (out) *out = sd->episodes.items[idxs[i]];
                    return 1;
                }
            }
        }
        if (cur_s_idx + 1 < sd->season_count) {
            int next_s = sd->seasons[cur_s_idx + 1];
            int n2 = series_detail_filter_episodes_by_season(sd, next_s, idxs, 512);
            if (n2 > 0) {
                if (out) *out = sd->episodes.items[idxs[0]];
                return 1;
            }
        }
    } else {
        if (cur_pos > 0) {
            if (out) *out = sd->episodes.items[idxs[cur_pos - 1]];
            return 1;
        }
        if (cur_pos < 0) {
            for (int i = n - 1; i >= 0; i--) {
                if (sd->episodes.items[idxs[i]].episode_num < cur_ep) {
                    if (out) *out = sd->episodes.items[idxs[i]];
                    return 1;
                }
            }
        }
        if (cur_s_idx - 1 >= 0) {
            int prev_s = sd->seasons[cur_s_idx - 1];
            int n2 = series_detail_filter_episodes_by_season(sd, prev_s, idxs, 512);
            if (n2 > 0) {
                if (out) *out = sd->episodes.items[idxs[n2 - 1]];
                return 1;
            }
        }
    }
    return 0;
}

double catalog_json_double(const cJSON *obj, const char *key, double def_val) {
    return util_json_double(obj, key, def_val);
}

int catalog_json_bool(const cJSON *obj, const char *key, int def_val) {
    return util_json_bool(obj, key, def_val);
}

int catalog_parse_group_meta(const cJSON *grp,
                             char *id_out, size_t id_cap,
                             char *title_out, size_t title_cap,
                             int *has_pagination_out) {
    if (!grp || !cJSON_IsObject(grp)) return 0;

    if (id_out && id_cap > 0) {
        id_out[0] = '\0';
        util_json_copy_id(grp, "groupsID", id_out, id_cap);
        util_json_copy_id(grp, "id", id_out, id_cap);
    }

    if (title_out && title_cap > 0) {
        const char *gt = util_json_str(grp, "title");
        if (!gt) gt = util_json_str(grp, "ar_title");
        if (!gt) gt = util_json_str(grp, "en_title");
        snprintf(title_out, title_cap, "%s", gt ? gt : "مختارات");
    }

    if (has_pagination_out) {
        *has_pagination_out = util_json_bool(grp, "hasPagination", 0);
    }
    return 1;
}

int catalog_parse_intro_skips(const cJSON *info,
                              int *has_intro_out,
                              IntroSkipSegment *out, int max_out) {
    if (has_intro_out) *has_intro_out = 0;
    if (!info || !cJSON_IsObject(info)) return 0;

    const cJSON *has_item = cJSON_GetObjectItemCaseSensitive(info, "hasIntroSkipping");
    int has_flag = util_json_bool(info, "hasIntroSkipping", 0);

    int count = 0;
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(info, "introSkipping");
    if (cJSON_IsArray(arr) && out && max_out > 0) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, arr) {
            if (count >= max_out) break;
            if (!cJSON_IsObject(el)) continue;
            double s = util_json_double(el, "start", -1.0);
            double e = util_json_double(el, "end", -1.0);
            if (s >= 0.0 && e > s) {
                out[count].start_sec = s;
                out[count].end_sec = e;
                count++;
            }
        }
    }
    if (has_intro_out) {
        *has_intro_out = has_item ? has_flag : (count > 0 ? 1 : 0);
    }
    return count;
}

static int parse_res_height_str(const char *s) {
    if (!s) return 0;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    if (!*s) return 0;
    if (strcasecmp(s, "4k") == 0 || util_str_icontains(s, "4k") || util_str_icontains(s, "uhd")) {
        return 2160;
    }
    int v = atoi(s);
    return v > 0 ? v : 0;
}

int catalog_parse_resolution(const cJSON *obj, const char *key,
                             char *label_out, size_t label_cap) {
    if (label_out && label_cap > 0) snprintf(label_out, label_cap, "HD");
    if (!obj || !cJSON_IsObject(obj) || !key) return 0;

    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return 0;

    if (cJSON_IsNumber(it) && isfinite(it->valuedouble) && it->valuedouble > 0.0) {
        int h = (int)(it->valuedouble + 0.5);
        if (h > 0) {
            if (label_out && label_cap > 0) snprintf(label_out, label_cap, "%dp", h);
            return h;
        }
        return 0;
    }

    if (cJSON_IsString(it) && it->valuestring) {
        const char *s = it->valuestring;
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
        size_t len = strlen(s);
        while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                           s[len - 1] == '\r' || s[len - 1] == '\n')) {
            len--;
        }
        if (len == 0) return 0;

        char trimmed[32];
        if (len >= sizeof(trimmed)) len = sizeof(trimmed) - 1;
        memcpy(trimmed, s, len);
        trimmed[len] = '\0';

        int h = parse_res_height_str(trimmed);
        if (h > 0) {
            if (label_out && label_cap > 0) {
                snprintf(label_out, label_cap, "%dp", h);
            }
            return h;
        }
        if (label_out && label_cap > 0) {
            snprintf(label_out, label_cap, "%s", trimmed);
        }
    }
    return 0;
}

int catalog_score_stream_quality(const char *res_str, const char *url, const char *container) {
    int v = parse_res_height_str(res_str);
    int score = 0;
    if (v >= 2160)      score = 300;
    else if (v >= 1440) score = 320;
    else if (v >= 1080) score = 400;
    else if (v >= 720)  score = 350;
    else if (v >= 480)  score = 200;
    else if (v > 0)     score = 100 + (v / 10);

    if ((container && strcasecmp(container, "mp4") == 0) ||
        (url && util_str_icontains(url, ".mp4"))) {
        score += 50;
    }
    return score;
}

void catalog_infer_sub_lang(const char *type, const char *name, const char *url,
                            char *lang_out, size_t lang_cap) {
    if (!lang_out || lang_cap == 0) return;
    lang_out[0] = '\0';

    static const struct { const char *code; const char *sub; } kLangs[] = {
        { "ar", "arab" }, { "en", "engl" }, { "ku", "kurd" },
        { "fr", "fren" }, { "es", "span" }, { "tr", "turk" }
    };

    if (type && type[0]) {
        if (arabic_contains(type)) { snprintf(lang_out, lang_cap, "ar"); return; }
        for (size_t i = 0; i < sizeof(kLangs) / sizeof(kLangs[0]); i++) {
            if (strncasecmp(type, kLangs[i].code, 2) == 0 || util_str_icontains(type, kLangs[i].sub)) {
                snprintf(lang_out, lang_cap, "%s", kLangs[i].code);
                return;
            }
        }
    }

    if (name && name[0]) {
        if (arabic_contains(name)) { snprintf(lang_out, lang_cap, "ar"); return; }
        if (strcasecmp(name, "en") == 0) { snprintf(lang_out, lang_cap, "en"); return; }
        for (size_t i = 0; i < sizeof(kLangs) / sizeof(kLangs[0]); i++) {
            if (util_str_icontains(name, kLangs[i].sub)) {
                snprintf(lang_out, lang_cap, "%s", kLangs[i].code);
                return;
            }
        }
    }

    if (url && url[0]) {
        if (util_str_icontains(url, "_ar.") || util_str_icontains(url, ".ar.") ||
            util_str_icontains(url, "-ar.") || util_str_icontains(url, "/ar.")) {
            snprintf(lang_out, lang_cap, "ar");
        } else if (util_str_icontains(url, "_en.") || util_str_icontains(url, ".en.") ||
                   util_str_icontains(url, "-en.") || util_str_icontains(url, "/en.")) {
            snprintf(lang_out, lang_cap, "en");
        }
    }
}

int catalog_score_sub_track(const char *lang, const char *type, const char *name,
                            const char *ext, const char *url, const char *preferred_lang) {
    char pref[16];
    snprintf(pref, sizeof(pref), "%s", (preferred_lang && preferred_lang[0]) ? preferred_lang : "ar");

    char norm_lang[16] = "";
    if (lang && lang[0]) {
        snprintf(norm_lang, sizeof(norm_lang), "%s", lang);
    } else {
        catalog_infer_sub_lang(type, name, url, norm_lang, sizeof(norm_lang));
    }

    int score = 0;
    size_t plen = strlen(pref);
    if (norm_lang[0] && (strcasecmp(norm_lang, pref) == 0 ||
                         (plen >= 2 && strncasecmp(norm_lang, pref, plen) == 0))) {
        score += 120;
    }

    if ((ext && (util_str_icontains(ext, "srt") || util_str_icontains(ext, "vtt"))) ||
        (url && (util_str_icontains(url, ".srt") || util_str_icontains(url, ".vtt")))) {
        score += 20;
    } else if ((ext && util_str_icontains(ext, "ass")) || (url && util_str_icontains(url, ".ass"))) {
        score += 10;
    }
    return score;
}

int catalog_merge_embedded_sub(EmbeddedSubTrack *tracks, int *count, int max_tracks,
                               const char *url, const char *label, const char *lang, int score) {
    if (!tracks || !count || max_tracks <= 0 || !url || !url[0]) return 0;
    for (int i = 0; i < *count; i++) {
        if (strcmp(tracks[i].url, url) == 0) {
            if (score > tracks[i].score) {
                tracks[i].score = score;
            }
            if (!tracks[i].lang[0] && lang && lang[0]) {
                snprintf(tracks[i].lang, sizeof(tracks[i].lang), "%s", lang);
            }
            return 0;
        }
    }
    if (*count >= max_tracks) return 0;
    EmbeddedSubTrack *dst = &tracks[*count];
    memset(dst, 0, sizeof(*dst));
    snprintf(dst->url, sizeof(dst->url), "%s", url);
    snprintf(dst->label, sizeof(dst->label), "%s", (label && label[0]) ? label : "Track");
    snprintf(dst->lang, sizeof(dst->lang), "%s", (lang && lang[0]) ? lang : "");
    dst->score = score;
    (*count)++;
    return 1;
}

void catalog_sort_embedded_subs(EmbeddedSubTrack *tracks, int count) {
    if (!tracks || count <= 1) return;
    /* Stable insertion sort descending by score (small N <= 32) */
    for (int i = 1; i < count; i++) {
        EmbeddedSubTrack key = tracks[i];
        int j = i - 1;
        while (j >= 0 && tracks[j].score < key.score) {
            tracks[j + 1] = tracks[j];
            j--;
        }
        tracks[j + 1] = key;
    }
}

int catalog_collect_embedded_subs(const cJSON *info, const char *preferred_lang,
                                  EmbeddedSubTrack *out, int max_out) {
    if (!info || !cJSON_IsObject(info) || !out || max_out <= 0) return 0;
    int count = 0;

    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(info, "translations");
    if (cJSON_IsArray(arr)) {
        const cJSON *it = NULL;
        cJSON_ArrayForEach(it, arr) {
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
            if (name && name[0]) {
                snprintf(label, sizeof(label), "%s", name);
            } else if (strcmp(lang, "ar") == 0) {
                snprintf(label, sizeof(label), "عربي %d", count + 1);
            } else if (strcmp(lang, "en") == 0) {
                snprintf(label, sizeof(label), "English %d", count + 1);
            } else if (type && type[0]) {
                snprintf(label, sizeof(label), "%s", type);
            } else {
                snprintf(label, sizeof(label), "Track %d", count + 1);
            }
            catalog_merge_embedded_sub(out, &count, max_out, file, label, lang, score);
        }
    }

    const char *ar_legacy = util_json_str(info, "arTranslationFilePath");
    if (ar_legacy) {
        int score = catalog_score_sub_track("ar", "ar", "عربي", NULL, ar_legacy, preferred_lang);
        catalog_merge_embedded_sub(out, &count, max_out, ar_legacy, "عربي", "ar", score);
    }

    const char *en_legacy = util_json_str(info, "enTranslationFilePath");
    if (en_legacy) {
        int score = catalog_score_sub_track("en", "en", "English", NULL, en_legacy, preferred_lang);
        catalog_merge_embedded_sub(out, &count, max_out, en_legacy, "English", "en", score);
    }

    catalog_sort_embedded_subs(out, count);
    return count;
}

void catalog_collection_free(CollectionItemApi *c) {
    if (!c) return;
    catalog_list_free(&c->inline_items);
    memset(c, 0, sizeof(*c));
}

static int normalize_poster_url(const char *raw, char *out, size_t cap) {
    if (!raw || !out || cap == 0) return 0;
    while (*raw == ' ' || *raw == '\t' || *raw == '\r' || *raw == '\n') raw++;
    size_t len = strlen(raw);
    while (len > 0 && (raw[len - 1] == ' ' || raw[len - 1] == '\t' ||
                       raw[len - 1] == '\r' || raw[len - 1] == '\n')) {
        len--;
    }
    if (len == 0) {
        out[0] = '\0';
        return 0;
    }
    if (len >= 2 && raw[0] == '/' && raw[1] == '/') {
        snprintf(out, cap, "https:%.*s", (int)len, raw);
    } else if (raw[0] == '/') {
        snprintf(out, cap, "https://cinemana.shabakaty.com%.*s", (int)len, raw);
    } else {
        snprintf(out, cap, "%.*s", (int)len, raw);
    }
    return out[0] != '\0';
}

int catalog_extract_poster_url(const cJSON *el, char *out, size_t cap) {
    if (!cJSON_IsObject(el) || !out || cap == 0) return 0;
    out[0] = '\0';

    static const char *const direct_keys[] = {
        "imgMediumThumbObjUrl", "imgThumbObjUrl", "imgObjUrl", "img",
        "posterObjUrl", "posterUrl", "poster",
        "bannerThumbObjUrl", "bannerObjUrl", "imgBannerObjUrl", "imgBanner",
        "bannerImg", "banner_img", "banner",
        "mobileImg", "coverObjUrl", "cover",
        "imageObjUrl", "imageUrl", "image", "thumb"
    };
    const int n_direct = (int)(sizeof(direct_keys) / sizeof(direct_keys[0]));
    for (int i = 0; i < n_direct; i++) {
        const char *v = util_json_str(el, direct_keys[i]);
        if (v && normalize_poster_url(v, out, cap)) return 1;
    }

    static const char *const nested_objs[] = { "img", "image", "poster", "banner", "video" };
    static const char *const nested_keys[] = {
        "imgMediumThumbObjUrl", "imgThumbObjUrl", "imgObjUrl", "url", "img"
    };
    const int n_objs = (int)(sizeof(nested_objs) / sizeof(nested_objs[0]));
    const int n_nkeys = (int)(sizeof(nested_keys) / sizeof(nested_keys[0]));
    for (int oi = 0; oi < n_objs; oi++) {
        const cJSON *sub = cJSON_GetObjectItemCaseSensitive(el, nested_objs[oi]);
        if (!cJSON_IsObject(sub)) continue;
        for (int ki = 0; ki < n_nkeys; ki++) {
            const char *v = util_json_str(sub, nested_keys[ki]);
            if (v && normalize_poster_url(v, out, cap)) return 1;
        }
    }
    return 0;
}

int catalog_parse_item(const cJSON *el, int default_kind, CatalogItem *out) {
    if (!cJSON_IsObject(el) || !out) return 0;
    memset(out, 0, sizeof(*out));

    util_json_copy_id(el, "nb", out->id, sizeof(out->id));
    util_json_copy_id(el, "video_id", out->id, sizeof(out->id));
    util_json_copy_id(el, "id", out->id, sizeof(out->id));
    if (!out->id[0]) return 0;

    const char *c_ar = util_json_str(el, "custom_ar_title");
    const char *ar   = util_json_str(el, "ar_title");
    const char *c_en = util_json_str(el, "custom_en_title");
    const char *en   = util_json_str(el, "en_title");
    const char *ti   = util_json_str(el, "title");

    const char *display_ar = ar ? ar : c_ar;
    const char *display_en = en ? en : c_en;
    const char *primary = display_ar ? display_ar
                        : (display_en ? display_en : (ti ? ti : "Untitled"));
    snprintf(out->title, sizeof(out->title), "%s", primary);

    const char *alt = NULL;
    if (display_ar && display_en && strcasecmp(display_ar, display_en) != 0) {
        alt = display_en;
    } else if (ti && strcasecmp(primary, ti) != 0) {
        alt = ti;
    } else if (c_ar && ar && strcasecmp(c_ar, ar) != 0) {
        alt = c_ar;
    }
    if (alt) {
        snprintf(out->alt_title, sizeof(out->alt_title), "%s", alt);
    }

    const char *yr = util_json_str(el, "year");
    if (yr) {
        snprintf(out->year, sizeof(out->year), "%s", yr);
    } else {
        int yv = util_json_int(el, "year", 0);
        if (yv > 0) snprintf(out->year, sizeof(out->year), "%d", yv);
    }

    const cJSON *st = cJSON_GetObjectItemCaseSensitive(el, "stars");
    if (cJSON_IsString(st) && st->valuestring && st->valuestring[0]) {
        snprintf(out->stars, sizeof(out->stars), "%.4s", st->valuestring);
        size_t slen = strlen(out->stars);
        if (slen > 0 && out->stars[slen - 1] == '.') out->stars[slen - 1] = '\0';
    } else if (cJSON_IsNumber(st) && isfinite(st->valuedouble) && st->valuedouble > 0.0) {
        snprintf(out->stars, sizeof(out->stars), "%.1f", st->valuedouble);
    }

    catalog_extract_poster_url(el, out->poster_url, sizeof(out->poster_url));

    int kind = util_json_int(el, "kind", default_kind);
    if (kind != 1 && kind != 2) kind = (default_kind == 2) ? 2 : 1;
    out->kind = kind;
    out->season_num = util_json_int(el, "season", 0);
    out->episode_num = util_json_int(el, "episodeNummer", 0);
    if (out->episode_num <= 0) out->episode_num = util_json_int(el, "episodeNumber", 0);
    return 1;
}

int catalog_parse_recommendations(const cJSON *root, CatalogList *out, int max_items) {
    if (!root || !out || max_items <= 0) return 0;
    const cJSON *arr = cJSON_IsObject(root)
        ? cJSON_GetObjectItemCaseSensitive(root, "recommendations")
        : root;
    if (!cJSON_IsArray(arr) && cJSON_IsObject(root)) {
        arr = cJSON_GetObjectItemCaseSensitive(root, "data");
    }
    if (!cJSON_IsArray(arr)) return 0;

    int added = 0;
    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, arr) {
        if (out->count >= max_items) break;
        CatalogItem it;
        if (catalog_parse_item(el, 1, &it)) {
            if (catalog_list_push_dedup(out, &it)) added++;
        }
    }
    return added;
}

int catalog_parse_collections(const cJSON *root, CollectionItemApi *out, int max_out) {
    if (!root || !out || max_out <= 0) return 0;
    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(arr) && cJSON_IsObject(root)) {
        arr = cJSON_GetObjectItemCaseSensitive(root, "collections");
    }
    if (!cJSON_IsArray(arr)) return 0;

    int count = 0;
    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, arr) {
        if (count >= max_out) break;
        if (!cJSON_IsObject(el)) continue;

        CollectionItemApi *c = &out[count];
        memset(c, 0, sizeof(*c));
        catalog_list_init(&c->inline_items);
        c->inline_items.has_more = 0;

        util_json_copy_id(el, "id", c->id, sizeof(c->id));
        util_json_copy_id(el, "nb", c->id, sizeof(c->id));
        util_json_copy_id(el, "groupsID", c->groups_id, sizeof(c->groups_id));
        util_json_copy_id(el, "groups_id", c->groups_id, sizeof(c->groups_id));
        if (!c->id[0] && c->groups_id[0]) {
            snprintf(c->id, sizeof(c->id), "%s", c->groups_id);
        }

        const char *dn = util_json_str(el, "display_name");
        if (!dn) dn = util_json_str(el, "title");
        if (!dn) dn = util_json_str(el, "ar_title");
        if (!dn) dn = util_json_str(el, "en_title");
        if (!c->id[0] || !dn) {
            catalog_collection_free(c);
            continue;
        }
        snprintf(c->title, sizeof(c->title), "%s", dn);

        catalog_extract_poster_url(el, c->poster_url, sizeof(c->poster_url));

        const cJSON *content = cJSON_GetObjectItemCaseSensitive(el, "content");
        if (cJSON_IsArray(content)) {
            const cJSON *ce = NULL;
            cJSON_ArrayForEach(ce, content) {
                if (c->inline_items.count >= MAX_COLLECTION_INLINE) break;
                CatalogItem it;
                if (catalog_parse_item(ce, 1, &it)) {
                    catalog_list_push_dedup(&c->inline_items, &it);
                }
            }
        }
        count++;
    }
    return count;
}

int catalog_parse_statuspage_degraded(const cJSON *root, char *comp_name_out, size_t cap) {
    if (comp_name_out && cap > 0) comp_name_out[0] = '\0';
    if (!root || !cJSON_IsObject(root)) return 0;
    const cJSON *comps = cJSON_GetObjectItemCaseSensitive(root, "components");
    if (!cJSON_IsArray(comps)) return 0;

    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, comps) {
        if (!cJSON_IsObject(el)) continue;
        const char *st = util_json_str(el, "status");
        if (st && strcasecmp(st, "operational") != 0) {
            const char *nm = util_json_str(el, "name");
            if (comp_name_out && cap > 0) {
                snprintf(comp_name_out, cap, "%s", nm ? nm : "service");
            }
            return 1;
        }
    }
    return 0;
}

void nav_stack_init(NavStack *ns) {
    if (!ns) return;
    memset(ns, 0, sizeof(*ns));
}

void nav_stack_clear(NavStack *ns) {
    if (!ns) return;
    ns->depth = 0;
}

int nav_stack_push(NavStack *ns, const NavStackEntry *entry) {
    if (!ns || !entry) return 0;
    if (ns->depth >= NAV_STACK_MAX) {
        memmove(&ns->entries[0], &ns->entries[1],
                (NAV_STACK_MAX - 1) * sizeof(NavStackEntry));
        ns->depth = NAV_STACK_MAX - 1;
    }
    ns->entries[ns->depth++] = *entry;
    return 1;
}

int nav_stack_pop(NavStack *ns, NavStackEntry *out) {
    if (!ns || ns->depth <= 0) return 0;
    ns->depth--;
    if (out) *out = ns->entries[ns->depth];
    return 1;
}

const char *catalog_sort_param(CatalogSortMode mode) {
    switch (mode) {
        case SORT_ADDED_DESC:   return "desc";
        case SORT_RELEASE_DESC: return "r_desc";
        case SORT_RELEASE_ASC:  return "r_asc";
        case SORT_STARS_DESC:   return "stars_desc";
        case SORT_VIEWS_DESC:   return "views_desc";
        case SORT_AR_TITLE_ASC: return "ar_title_asc";
        case SORT_EN_TITLE_ASC: return "en_title_asc";
        default:                return "desc";
    }
}

const char *catalog_sort_label_ar(CatalogSortMode mode) {
    switch (mode) {
        case SORT_ADDED_DESC:   return "الأحدث إضافةً";
        case SORT_RELEASE_DESC: return "الأحدث إصداراً";
        case SORT_RELEASE_ASC:  return "الأقدم إصداراً";
        case SORT_STARS_DESC:   return "الأعلى تقييماً";
        case SORT_VIEWS_DESC:   return "الأكثر مشاهدة";
        case SORT_AR_TITLE_ASC: return "الاسم (أ - ي)";
        case SORT_EN_TITLE_ASC: return "الاسم (A - Z)";
        default:                return "الأحدث إضافةً";
    }
}

const char *catalog_sort_short_label_ar(CatalogSortMode mode) {
    switch (mode) {
        case SORT_ADDED_DESC:   return "الأحدث";
        case SORT_RELEASE_DESC: return "الأحدث إصداراً";
        case SORT_RELEASE_ASC:  return "الأقدم";
        case SORT_STARS_DESC:   return "الأعلى تقييماً";
        case SORT_VIEWS_DESC:   return "الأكثر مشاهدة";
        case SORT_AR_TITLE_ASC: return "أ - ي";
        case SORT_EN_TITLE_ASC: return "A - Z";
        default:                return "الأحدث";
    }
}

static int trim_copy_nonempty(const char *src, char *dst, size_t cap) {
    if (!src || !dst || cap == 0) return 0;
    while (*src == ' ' || *src == '\t' || *src == '\r' || *src == '\n') src++;
    size_t len = strlen(src);
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t' ||
                       src[len - 1] == '\r' || src[len - 1] == '\n')) {
        len--;
    }
    if (len == 0) {
        dst[0] = '\0';
        return 0;
    }
    if (len >= cap) len = cap - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
    return 1;
}

int catalog_parse_categories(const cJSON *root, CatalogCategory *out, int max_out) {
    if (!root || !out || max_out <= 0) return 0;
    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(arr) && cJSON_IsObject(root)) {
        arr = cJSON_GetObjectItemCaseSensitive(root, "categories");
    }
    if (!cJSON_IsArray(arr)) return 0;

    int count = 0;
    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, arr) {
        if (count >= max_out) break;
        if (!cJSON_IsObject(el)) continue;

        char raw_id[32] = "";
        util_json_copy_id(el, "nb", raw_id, sizeof(raw_id));
        util_json_copy_id(el, "id", raw_id, sizeof(raw_id));

        char id[32] = "";
        if (!trim_copy_nonempty(raw_id, id, sizeof(id))) continue;

        const char *t = util_json_str(el, "arTitle");
        if (!t) t = util_json_str(el, "ar_title");
        if (!t) t = util_json_str(el, "enTitle");
        if (!t) t = util_json_str(el, "en_title");
        if (!t) t = util_json_str(el, "title");

        char title[128] = "";
        if (!trim_copy_nonempty(t, title, sizeof(title))) continue;

        int dup = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(out[i].id, id) == 0) {
                dup = 1;
                break;
            }
        }
        if (dup) continue;

        memset(&out[count], 0, sizeof(out[count]));
        snprintf(out[count].id, sizeof(out[count].id), "%s", id);
        snprintf(out[count].title, sizeof(out[count].title), "%s", title);
        count++;
    }
    return count;
}
