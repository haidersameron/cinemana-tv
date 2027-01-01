#ifndef CINEMANA_APP_STATE_H
#define CINEMANA_APP_STATE_H

#include "catalog.h"
#include "home_ui.h"
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>

#define SUMMARY_CACHE_MAX 256
#define MAX_QUALITIES     8
#define MAX_SUB_TRACKS    32

typedef struct {
    char id[32];
    uint64_t id_hash;
    char story[512];
    int duration_min;
    int state; /* 0=empty, 1=fetching, 2=ready, -1=failed */
    uint64_t last_used;
} SummarySlot;

typedef struct {
    char url[2048];
    char label[32];
    char name[64];
    char container[24];
    int height;
    int score;
} StreamQuality;

typedef EmbeddedSubTrack SubTrackOption;

typedef struct {
    int ready;
    int failed;
    StreamQuality qualities[MAX_QUALITIES];
    int quality_count;
    long api_ms;
    char err_msg[160];
} StreamFetchResult;

typedef struct {
    int ready;
    int is_switch;
    int switch_track_idx;
    SubTrackOption tracks[MAX_SUB_TRACKS];
    int track_count;
    int has_intro_skipping;
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count;
    unsigned char *sub_bytes;
    size_t sub_len;
    long fetch_ms;
} SubFetchResult;

typedef struct {
    int kind;      /* 0=CW, 1=group, 2=franchises, 3=featured(hero), 4=newly_added */
    int group_idx;
    int count;
    int has_more;
} HomeRowMeta;

typedef struct {
    char id[32];             /* category nb */
    char title[128];         /* Arabic category title */
    CatalogSortMode sort;    /* per-row active sort mode (default SORT_ADDED_DESC) */
    CatalogList list;        /* holds up to 10 items for this row */
    int loaded;              /* 0=not fetched yet, 1=loaded */
    int loading;             /* 1=in-flight */
    unsigned row_seq;        /* incremented on every in-place re-sort */
} CategoryRowData;

typedef struct {
    int video_kind;          /* 1=Movies, 2=Series */
    CategoryRowData rows[MAX_BROWSE_CATS];
    int row_count;
} BrowseTabData;

typedef struct {
    CatalogItem *items;
    HuiCardView *views;
    int items_cap;
    int views_cap;
    int count;
} ViewBuf;

/* Central mutex-protected application catalog & async fetch state */
typedef struct {
    pthread_mutex_t lock;
    uint32_t data_version; /* atomic bump on every background publish for Demand Rendering */

    CatalogList hero;
    CatalogList cw;
    CatalogList newly_added;
    CatalogGroup home_groups[MAX_HOME_GROUPS];
    int home_group_count;
    unsigned home_seq;
    int home_state; /* 0=loading, 1=loaded, -1=error */
    char home_error[256];
    int home_groups_done;
    int home_banners_done;
    int home_cols_done;
    int home_newly_done;
    int64_t home_t0_ms;

    CollectionItemApi collections[MAX_COLLECTIONS];
    int collection_count;

    CatalogCategory categories[MAX_BROWSE_CATS];
    int category_count;
    int cats_state;          /* 0=idle/loading, 1=loaded, -1=error */
    int cats_loading;        /* 1=in-flight */
    char cats_error[256];
    unsigned cats_seq;
    BrowseTabData movies_tab;
    BrowseTabData series_tab;

    CatalogList search_list;
    SeriesDetailState series_detail;
    CatalogList col_videos;

    SummarySlot summaries[SUMMARY_CACHE_MAX];
    uint64_t summary_clock;

    char active_host[128];

    StreamFetchResult stream_res;
    SubFetchResult sub_res;
    unsigned play_req_seq;
    unsigned stream_req_seq;
    unsigned sub_switch_seq;
    int stream_fetching;
    int sub_fetching;

    int active_has_intro_skipping;
    IntroSkipSegment active_intro_skips[MAX_INTRO_SKIPS];
    int active_intro_skip_count;

    long grid_api_ms;
} AppDataState;

static inline void app_data_bump_version(AppDataState *st) {
    if (st) __atomic_fetch_add(&st->data_version, 1u, __ATOMIC_RELEASE);
}

static inline uint32_t app_data_get_version(const AppDataState *st) {
    return st ? __atomic_load_n(&st->data_version, __ATOMIC_ACQUIRE) : 0u;
}

static inline int viewbuf_ensure(ViewBuf *vb, int needed) {
    if (!vb || needed <= 0) return 1;
    if (needed <= vb->items_cap && needed <= vb->views_cap) return 1;
    int cur = vb->items_cap > vb->views_cap ? vb->items_cap : vb->views_cap;
    int ncap = cur > 0 ? cur * 2 : 64;
    while (ncap < needed) ncap *= 2;
    if (vb->items_cap < ncap) {
        CatalogItem *ni = (CatalogItem *)realloc(vb->items, (size_t)ncap * sizeof(CatalogItem));
        if (!ni) return 0;
        vb->items = ni;
        vb->items_cap = ncap;
    }
    if (vb->views_cap < ncap) {
        HuiCardView *nv = (HuiCardView *)realloc(vb->views, (size_t)ncap * sizeof(HuiCardView));
        if (!nv) return 0;
        vb->views = nv;
        vb->views_cap = ncap;
    }
    return 1;
}

static inline void viewbuf_free(ViewBuf *vb) {
    if (!vb) return;
    free(vb->items);
    free(vb->views);
    vb->items = NULL;
    vb->views = NULL;
    vb->items_cap = 0;
    vb->views_cap = 0;
    vb->count = 0;
}

#endif
