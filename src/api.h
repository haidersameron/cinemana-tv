#ifndef CINEMANA_API_H
#define CINEMANA_API_H

#include "app_state.h"

typedef void (*ApiBenchLogFn)(const char *msg);

/* Initialize / destroy AppDataState and the 4-worker API Thread Pool (512KB stack) */
void api_data_init(AppDataState *data);
void api_data_free(AppDataState *data);

void api_pool_init(AppDataState *data, ApiBenchLogFn bench_cb);
void api_pool_begin_shutdown(void);
void api_pool_shutdown(void);

/* Refresh Continue Watching list from progress.c under data->lock */
void api_refresh_continue_watching_locked(AppDataState *data);

/* Lookup 256-slot summary ring cache under data->lock */
int api_summary_lookup_locked(AppDataState *data, const char *id,
                              const char **out_story, int *out_dur);

/* Non-blocking API Thread Pool triggers (replace all pthread_detach calls) */
void api_trigger_home_load(void);
void api_trigger_categories_load(void);
void api_trigger_category_row_load(int video_kind, int row_idx, CatalogSortMode sort);
void api_trigger_browse_page(HuiScreen target_screen, int reset,
                             CollectionMode col_mode, const char *col_id);
void api_trigger_category_grid_page(int reset, const char *category_id,
                                    int video_kind, CatalogSortMode sort_mode);
void api_trigger_search_page(const char *query, HuiSearchFilter filter, int reset);
void api_trigger_series_detail(const CatalogItem *series);
void api_trigger_summary_fetch(const char *id);

/* Parallel playback stream & subtitle fetches on API Thread Pool */
int  api_trigger_stream_fetch(const char *id, int kind);
int  api_trigger_subtitle_fetch(const char *id, int kind);
int  api_trigger_subtitle_switch(const char *url, int track_idx);

#endif
