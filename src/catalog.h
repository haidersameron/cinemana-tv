#ifndef CINEMANA_CATALOG_H
#define CINEMANA_CATALOG_H

#include <stddef.h>

typedef struct {
    char id[32];
    char title[192];
    char alt_title[192];  /* secondary title (en_title or ar_title) for bilingual search matching */
    char year[16];
    char stars[16];
    char poster_url[512];
    int kind;             /* 1=movie, 2=series, 3=collection/franchise */
    int season_num;       /* >0 for episode items */
    int episode_num;      /* >0 for episode items */
    int progress_percent; /* 0..99 */
    int match_score;      /* fuzzy search ranking */
    int server_order;     /* original server index for stable tie-breaking */
} CatalogItem;

/* Dynamically growable list (no fixed MAX_ITEMS cap; scales to 100s/1000s of items) */
typedef struct {
    CatalogItem *items;
    int count;
    int capacity;
    int *hash_slots;  /* open-addressed dedup index table (item_idx + 1, 0 = empty) */
    int hash_cap;     /* power-of-2 capacity of hash_slots */
    int next_page;    /* 0-based page counter for page-based endpoints */
    int next_offset;  /* offset counter for videosByCategory */
    int has_more;     /* 1 while server may have more pages, 0 when exhausted */
    int loading;      /* 1 while a page fetch is in flight */
    int failed;       /* 1 if last fetch failed */
    char err_msg[160];
    unsigned seq;     /* stale-response cancellation sequence */
} CatalogList;

typedef struct {
    char id[32];
    char title[128];
} CatalogCategory;

typedef enum {
    SORT_ADDED_DESC = 0,  /* "desc"          -> الأحدث إضافةً (الافتراضي) */
    SORT_RELEASE_DESC,    /* "r_desc"        -> الأحدث إصداراً */
    SORT_RELEASE_ASC,     /* "r_asc"         -> الأقدم إصداراً */
    SORT_STARS_DESC,      /* "stars_desc"    -> الأعلى تقييماً */
    SORT_VIEWS_DESC,      /* "views_desc"    -> الأكثر مشاهدة */
    SORT_AR_TITLE_ASC,    /* "ar_title_asc"  -> الاسم (أ - ي) */
    SORT_EN_TITLE_ASC,    /* "en_title_asc"  -> الاسم (A - Z) */
    SORT_MODE_COUNT
} CatalogSortMode;

#define MAX_HOME_GROUPS 24
#define MAX_BROWSE_CATS 32
#define MAX_INTRO_SKIPS 8
#define MAX_STAFF_MEMBERS 12
#define MAX_EMBEDDED_SUBS 16
#define MAX_SEARCH_YEARS 64
#define MAX_RECOMMENDATIONS 24
#define MAX_COLLECTIONS 32
#define MAX_COLLECTION_INLINE 24
#define NAV_STACK_MAX 8

typedef struct {
    char id[32];
    char title[128];
    int has_pagination;
    CatalogList list;
} CatalogGroup;

typedef struct {
    char id[32];
    char groups_id[32];
    char title[128];
    char poster_url[512];
    CatalogList inline_items;
} CollectionItemApi;

typedef enum {
    COLLECTION_MODE_NONE = 0,
    COLLECTION_MODE_GROUP = 1,
    COLLECTION_MODE_FRANCHISE = 2,
    COLLECTION_MODE_STAFF = 3,
    COLLECTION_MODE_CATEGORY = 4
} CollectionMode;

typedef struct {
    int screen; /* HuiScreen value */
    CatalogItem detail_item;
    int sd_zone;
    int sd_ep_sel;
    int sd_staff_sel;
    int sd_rec_sel;
    int sd_active_season_idx;
    float sd_season_scroll_x;
    float sd_scroll_y;
    float sd_staff_scroll_x;
    float sd_rec_scroll_x;
    int col_mode; /* CollectionMode */
    char col_id[32];
    char col_title[128];
    int col_video_kind;
    int col_sort_mode;
    int col_sel;
    float col_scroll_y;
    int home_focus_row;
    float home_scroll_y;
    int search_zone;
    int search_sel;
} NavStackEntry;

/* Bounded navigation history stack (max depth NAV_STACK_MAX; pushing when full
 * drops the oldest entry to retain the most recent navigation trail). */
typedef struct {
    NavStackEntry entries[NAV_STACK_MAX];
    int depth;
} NavStack;

typedef struct {
    double start_sec;
    double end_sec;
} IntroSkipSegment;

typedef struct {
    char id[32];
    char name[96];
    char role[48];
    char thumb_url[256];
} StaffMember;

typedef struct {
    char url[1024];
    char label[64];
    char lang[16];
    int score;
} EmbeddedSubTrack;

#define MAX_SERIES_SEASONS 32

typedef struct {
    CatalogItem series;               /* selected movie or series */
    char story[1024];                 /* ar_content / en_content / story */
    char genres[192];                 /* joined category names */
    char actors[256];                 /* joined actor names */
    char directors[256];              /* joined director names */
    char writers[256];                /* joined writer names */
    char language[64];                /* videoLanguages ar_title / en_title */
    char root_series_id[32];          /* rootSeries id */
    char trailer_url[256];            /* trailer URL */
    char age_rating[32];              /* filmRating / seriesRating / rate / m_age */
    int use_parent_img;               /* useParentImg flag */
    int duration_min;                 /* duration in minutes */
    int has_intro_skipping;           /* hasIntroSkipping flag */
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count;
    StaffMember staff[MAX_STAFF_MEMBERS];
    int staff_count;
    EmbeddedSubTrack embedded_subs[MAX_EMBEDDED_SUBS];
    int embedded_sub_count;
    int info_loading;                 /* 1 while allVideoInfo is loading */
    int info_ready;                   /* 1 once allVideoInfo finished */
    CatalogList episodes;             /* all episodes from videoSeason/id/{id} (series only) */
    CatalogList recommendations;      /* bounded "similar titles" list */
    int seasons[MAX_SERIES_SEASONS];  /* distinct sorted season numbers */
    int season_count;
    int active_season_idx;
    int cached_ep_indices[512];       /* cached filtered+sorted episode indices for active season */
    int cached_ep_count;
    int cached_ep_season;
    int ep_cache_valid;
    unsigned seq;
} SeriesDetailState;

struct cJSON;

void catalog_list_init(CatalogList *cl);
void catalog_list_reset(CatalogList *cl);
void catalog_list_free(CatalogList *cl);
void catalog_collection_free(CollectionItemApi *c);

int catalog_list_push_dedup(CatalogList *cl, const CatalogItem *item);
void catalog_list_sort_by_score(CatalogList *cl);

void series_detail_clear_meta(SeriesDetailState *sd);
void series_detail_rebuild_seasons(SeriesDetailState *sd);
int series_detail_filter_episodes_by_season(const SeriesDetailState *sd, int season_num,
                                            int *out_indices, int max_out);
int series_detail_filter_episodes(const SeriesDetailState *sd, int *out_indices, int max_out);
int series_detail_get_cached_episodes(SeriesDetailState *sd, const int **out_indices);
int series_detail_find_adjacent_episode(const SeriesDetailState *sd,
                                        int cur_season, int cur_ep, int dir,
                                        CatalogItem *out);

double catalog_json_double(const struct cJSON *obj, const char *key, double def_val);
int catalog_json_bool(const struct cJSON *obj, const char *key, int def_val);

/* Shared Cinemana poster URL extractor & normalizer (21 direct keys + nested objects). */
int catalog_extract_poster_url(const struct cJSON *el, char *out, size_t cap);

/* Shared Cinemana catalog item parser (nb / video_id / id, titles, year, stars, poster, kind). */
int catalog_parse_item(const struct cJSON *el, int default_kind, CatalogItem *out);

int catalog_parse_group_meta(const struct cJSON *grp,
                             char *id_out, size_t id_cap,
                             char *title_out, size_t title_cap,
                             int *has_pagination_out);

/* Parse recommendation API response ("recommendations" array or root array) into bounded list. */
int catalog_parse_recommendations(const struct cJSON *root, CatalogList *out, int max_items);

/* Parse collectionsId/level/0 response into CollectionItemApi array (with optional inline content). */
int catalog_parse_collections(const struct cJSON *root, CollectionItemApi *out, int max_out);

/* Scan Statuspage components.json for any component with status != "operational".
 * Returns 1 and writes component name if degraded, 0 otherwise. */
int catalog_parse_statuspage_degraded(const struct cJSON *root, char *comp_name_out, size_t cap);

/* Bounded navigation history stack helpers. */
void nav_stack_init(NavStack *ns);
void nav_stack_clear(NavStack *ns);
int nav_stack_push(NavStack *ns, const NavStackEntry *entry);
int nav_stack_pop(NavStack *ns, NavStackEntry *out);

int catalog_parse_intro_skips(const struct cJSON *info,
                              int *has_intro_out,
                              IntroSkipSegment *out, int max_out);

/* Parse stream resolution from a cJSON object field (string or number; maps 4K/4k -> 2160).
 * Writes a normalized display label (e.g. "2160p", "1080p", "HD") and returns height in pixels. */
int catalog_parse_resolution(const struct cJSON *obj, const char *key,
                             char *label_out, size_t label_cap);

int catalog_score_stream_quality(const char *res_str, const char *url, const char *container);

void catalog_infer_sub_lang(const char *type, const char *name, const char *url,
                            char *lang_out, size_t lang_cap);

int catalog_score_sub_track(const char *lang, const char *type, const char *name,
                            const char *ext, const char *url, const char *preferred_lang);

int catalog_merge_embedded_sub(EmbeddedSubTrack *tracks, int *count, int max_tracks,
                               const char *url, const char *label, const char *lang, int score);
void catalog_sort_embedded_subs(EmbeddedSubTrack *tracks, int count);

int catalog_collect_embedded_subs(const struct cJSON *info, const char *preferred_lang,
                                  EmbeddedSubTrack *out, int max_out);

const char *catalog_sort_param(CatalogSortMode mode);
const char *catalog_sort_label_ar(CatalogSortMode mode);
const char *catalog_sort_short_label_ar(CatalogSortMode mode);
int catalog_parse_categories(const struct cJSON *root, CatalogCategory *out, int max_out);

#endif
