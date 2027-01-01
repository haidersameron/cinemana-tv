#include "../src/arabic.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

static void test_arabic_shaping(void) {
    /* 1. Pure English stays unchanged */
    char out[256];
    int changed = arabic_shape_line_utf8("Inception 2010", out, sizeof(out));
    assert(changed == 0);
    assert(strcmp(out, "Inception 2010") == 0);

    /* 2. Arabic contextual joining + RTL reversal: "مرحبا" */
    changed = arabic_shape_line_utf8("مرحبا", out, sizeof(out));
    assert(changed == 1);
    /* Verify first visual codepoint is final Alef (U+FE8E) and last is initial Meem (U+FEE3) */
    const char *p = out;
    uint32_t cps[16];
    int n = 0;
    while (*p && n < 16) cps[n++] = utf8_next(&p);
    assert(n == 5);
    assert(cps[0] == 0xFE8E); /* final Alef (leftmost visually) */
    assert(cps[1] == 0xFE92); /* medial Beh (connects to Hah and Alef) */
    assert(cps[2] == 0xFEA3); /* initial Hah (after non-connecting Reh) */
    assert(cps[3] == 0xFEAE); /* final Reh (connects to Meem) */
    assert(cps[4] == 0xFEE3); /* initial Meem (rightmost visually) */

    /* 3. Lam-Alef ligature: "لا" -> U+FEFB */
    changed = arabic_shape_line_utf8("لا", out, sizeof(out));
    assert(changed == 1);
    p = out;
    assert(utf8_next(&p) == 0xFEFB);
    assert(utf8_next(&p) == 0);

    /* 4. Embedded number/Latin run stays LTR inside Arabic sentence */
    changed = arabic_shape_line_utf8("فيلم 2025 HD", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "2025 HD") != NULL);

    /* 5. Numbers, dates, and percentages inside Arabic stay LTR */
    changed = arabic_shape_line_utf8("تمت المشاهدة بنسبة 85% في 26-12-2026", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "85%") != NULL || strstr(out, "85") != NULL);
    assert(strstr(out, "26-12-2026") != NULL || strstr(out, "2026") != NULL);

    /* 6. Parentheses mirroring in RTL context */
    changed = arabic_shape_line_utf8("العنوان (مترجم)", out, sizeof(out));
    assert(changed == 1);
    assert(strchr(out, '(') != NULL && strchr(out, ')') != NULL);

    /* 7. Sentence starting with English word + Arabic */
    changed = arabic_shape_line_utf8("Netflix مسلسل جديد", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "Netflix") != NULL);

    /* 8. Timestamp inside Arabic string (Spec #3) */
    changed = arabic_shape_line_utf8("الوقت المتبقي 01:25:43 دقيقة", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "01:25:43") != NULL);

    /* 9. Foreign name inside Arabic subtitle (Spec #6) */
    changed = arabic_shape_line_utf8("قال John Wick إنه سيعود قريباً!", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "John Wick") != NULL);

    printf("  PASS: Arabic contextual shaping, Lam-Alef ligature, and RTL/LTR BiDi edge cases\n");
}

static void verify_noto_weight(const char *path, const char *shaped) {
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = (unsigned char *)malloc((size_t)sz);
    assert(buf && (long)fread(buf, 1, (size_t)sz, f) == sz);
    fclose(f);

    stbtt_fontinfo font;
    assert(stbtt_InitFont(&font, buf, stbtt_GetFontOffsetForIndex(buf, 0)));

    /* Test small (48px), medium (60px), and large (72px) em subtitle rasterization */
    const float sizes[3] = { 48.0f, 60.0f, 72.0f };
    for (int s = 0; s < 3; s++) {
        float scale = stbtt_ScaleForMappingEmToPixels(&font, sizes[s]);
        const char *p = shaped;
        int glyphs = 0;
        while (*p) {
            uint32_t cp = utf8_next(&p);
            int g = stbtt_FindGlyphIndex(&font, (int)cp);
            assert(g > 0);
            int w = 0, h = 0, x0 = 0, y0 = 0;
            unsigned char *bmp = stbtt_GetGlyphBitmapSubpixel(&font, scale, scale, 0.25f, 0.0f, g, &w, &h, &x0, &y0);
            assert(bmp != NULL && w > 0 && h > 0);
            stbtt_FreeBitmap(bmp, NULL);
            glyphs++;
        }
        assert(glyphs == 5);
    }
    free(buf);
}

static void test_cp1256_and_ttf_glyphs(void) {
    /* CP1256 bytes for "مرحبا": E3 D1 CD C8 C7 */
    const unsigned char raw[] = { 0xE3, 0xD1, 0xCD, 0xC8, 0xC7 };
    char *utf8 = arabic_decode_text_auto(raw, sizeof(raw));
    assert(utf8 != NULL);
    assert(strcmp(utf8, "مرحبا") == 0);

    char shaped[128];
    assert(arabic_shape_line_utf8(utf8, shaped, sizeof(shaped)) == 1);
    free(utf8);

    verify_noto_weight("assets/NotoSansArabic-Regular.ttf", shaped);
    verify_noto_weight("assets/NotoSansArabic-Medium.ttf", shaped);
    verify_noto_weight("assets/NotoSansArabic-Bold.ttf", shaped);
    printf("  PASS: CP1256 decoding + Noto Sans Arabic em-scaling (48/60/72px) subpixel rasterization\n");
}

#include "../src/progress.h"
#include "../src/player_ui.h"
#include <unistd.h>

static void test_progress_persistence(void) {
    const char *path = "/tmp/cinemana-native-test-progress.json";
    unlink(path);
    progress_init(path);

    ProgressEntry e;
    assert(progress_get("999", &e) == 0);

    progress_save("999", 420.0, 1000.0);
    assert(progress_get("999", &e) == 1);
    assert(e.current_sec == 420.0 && e.percent == 42);

    /* Reload from disk to verify atomic persistence */
    progress_init(path);
    assert(progress_get("999", &e) == 1);
    assert(e.current_sec == 420.0 && e.percent == 42);

    /* >= 93% clears saved progress */
    progress_save("999", 950.0, 1000.0);
    assert(progress_get("999", &e) == 0);

    unlink(path);
    printf("  PASS: Atomic playback progress save, reload, and >=93%% clear\n");
}

static void test_player_ui_layout_and_scroll(void) {
    /* 1. Geometry invariants */
    SDL_Rect back = pui_back_btn_rect();
    assert(back.x == 96 && back.y == 54 && back.w == 80 && back.h == 80);

    SDL_Rect c0 = pui_center_btn_rect(0);
    SDL_Rect c1 = pui_center_btn_rect(1);
    SDL_Rect c2 = pui_center_btn_rect(2);
    assert(c0.w == 112 && c0.h == 112);
    assert(c1.w == 160 && c1.h == 160);
    assert(c2.w == 112 && c2.h == 112);
    assert(c1.x - (c0.x + c0.w) == 80);
    assert(c2.x - (c1.x + c1.w) == 80);

    SDL_Rect tl = pui_timeline_hit_rect();
    assert(tl.x == 96 && tl.w == 1728);

    SDL_Rect tb0 = pui_tool_btn_rect(0);
    assert(tb0.y == 934 && tb0.h == 80);

    /* 2. Duplicate subtitle track labeling */
    const char *raw_subs[4] = { "Arabic", "Arabic", "English", "Arabic" };
    char out_subs[4][64];
    pui_format_sub_labels(raw_subs, 4, out_subs);
    assert(strcmp(out_subs[0], "Arabic 1") == 0);
    assert(strcmp(out_subs[1], "Arabic 2") == 0);
    assert(strcmp(out_subs[2], "English") == 0);
    assert(strcmp(out_subs[3], "Arabic 3") == 0);

    /* 3. Scrollable 640px side panel with >8 tracks (no 8-item truncation) */
    PlayerUiModel m;
    memset(&m, 0, sizeof(m));
    m.popup = PUI_POPUP_SUBTITLES;
    m.sub_track_count = 14;
    for (int i = 0; i < 14; i++) m.sub_track_labels[i] = "Arabic";
    SDL_Rect box = pui_popup_box(&m);
    assert(box.w == 640 && box.h == 1080);

    int total_items = pui_popup_item_count(&m);
    assert(total_items == 18); /* 1 Off + 14 tracks + 3 sizes */
    int max_s = pui_popup_max_scroll(&m);
    assert(max_s > 0);
    int scrolled = pui_popup_ensure_visible(&m, total_items - 1, 0);
    assert(scrolled > 0 && scrolled <= max_s);

    m.popup_scroll_y = scrolled;
    SDL_Rect last_r = pui_popup_item_rect_scrolled(&m, total_items - 1);
    assert(last_r.h == 80);
    assert(pui_hit_test_popup(&m, last_r.x + 20, last_r.y + 20) == total_items - 1);

    printf("  PASS: Player UI geometry, duplicate track labels, and 640px panel scrolling (>8 items)\n");
}

#include "../src/catalog.h"
#include "../src/home_ui.h"
#include "../src/search_fuzzy.h"

static void test_continue_watching_and_fuzzy_search(void) {
    /* 1. Continue Watching metadata + MRU 10-item list */
    const char *path = "/tmp/cinemana-native-test-cw.json";
    unlink(path);
    progress_init(path);
    for (int i = 1; i <= 12; i++) {
        char id[16], title[32];
        snprintf(id, sizeof(id), "%d", 100 + i);
        snprintf(title, sizeof(title), "Movie %d", i);
        progress_save_meta(id, title, "https://example.com/p.jpg", "2025", (i % 2) ? 1 : 2,
                           120.0 + i * 10.0, 1000.0);
    }
    ProgressEntry rec[10];
    int n = progress_list_recent(rec, 10);
    assert(n == 10);
    assert(strcmp(rec[0].id, "112") == 0);
    assert(strcmp(rec[0].title, "Movie 12") == 0);
    assert(rec[0].kind == 2);
    assert(rec[0].percent > 0);
    progress_clear_all();
    assert(progress_list_recent(rec, 10) == 0);
    unlink(path);

    /* 2. Arabic + English normalization & typo-tolerant fuzzy matching */
    char norm[128];
    fuzzy_normalize_utf8("الإنتقامُ السَريع 2025", norm, sizeof(norm));
    assert(strstr(norm, "الانتقام") != NULL);

    assert(fuzzy_match_score("incepton", "Inception") > 500);
    assert(fuzzy_match_score("breking bad", "Breaking Bad") > 400);
    assert(fuzzy_match_score("سبايدر مان", "سبايدرمان") > 700);
    assert(fuzzy_match_score("ماتركس", "ماتريكس") > 500);
    assert(fuzzy_match_score("احمد", "أحمد") == 1000);
    assert(fuzzy_match_score("zzzzz", "Inception") == 0);

    char u8[32] = "أحمد";
    utf8_pop_char(u8);
    assert(strcmp(u8, "أحم") == 0);

    /* 3. 3-Capsule Floating Glass Top Bar (5 RTL items) & Search/Settings UI geometry */
    assert(hui_sidebar_width(0.0f) == 0);
    SDL_Rect r_home   = hui_sidebar_item_rect(0, 0.0f);
    SDL_Rect r_movies = hui_sidebar_item_rect(1, 0.0f);
    SDL_Rect r_series = hui_sidebar_item_rect(2, 0.0f);
    SDL_Rect r_srch   = hui_sidebar_item_rect(3, 0.0f);
    SDL_Rect r_set    = hui_sidebar_item_rect(4, 0.0f);
    SDL_Rect r_brand  = hui_topbar_brand_rect();
    SDL_Rect r_center = hui_topbar_center_rect();
    assert(r_center.w == 756);
    assert(r_home.x == r_brand.x && r_home.y == r_brand.y && r_home.w == r_brand.w && r_home.w == 224);
    assert(r_movies.w == 240 && r_series.w == 240 && r_srch.w == 240);
    /* RTL order: Brand/Home (right) > Movies > Series > Search > Settings (left) */
    assert(r_home.x > r_movies.x && r_movies.x > r_series.x && r_series.x > r_srch.x && r_srch.x > r_set.x);
    assert(r_set.x == 48 && r_set.y == 16 && r_set.w == r_brand.w && r_set.h == r_brand.h);
    assert(hui_hit_test_sidebar(r_home.x + 20,   r_home.y + 20,   0.0f) == 0); /* Brand/Home */
    assert(hui_hit_test_sidebar(r_movies.x + 20, r_movies.y + 20, 0.0f) == 1); /* Movies */
    assert(hui_hit_test_sidebar(r_series.x + 20, r_series.y + 20, 0.0f) == 2); /* Series */
    assert(hui_hit_test_sidebar(r_srch.x + 20,   r_srch.y + 20,   0.0f) == 3); /* Search */
    assert(hui_hit_test_sidebar(r_set.x + 20,    r_set.y + 20,    0.0f) == 4); /* Settings */
    assert(hui_hit_test_sidebar(r_set.x + r_set.w - 20, r_set.y + 20, 0.0f) == 4); /* Settings wide pill */
    assert(hui_hit_test_topbar_brand(r_brand.x + 20, r_brand.y + 20) == 1);
    assert(hui_search_filter_rect(0).h == 72);
    assert(hui_settings_row_rect(0).h == 80);
    assert(hui_retry_btn_rect().w == 360 && hui_retry_btn_rect().h == 80);

    printf("  PASS: Continue Watching (10 MRU), Arabic/English fuzzy search, and 5-item RTL Top Bar\n");
}

static void test_growable_catalog_and_seasons(void) {
    /* 1. Growable CatalogList scales smoothly past 150 items with deduplication */
    CatalogList cl;
    catalog_list_init(&cl);
    for (int i = 1; i <= 160; i++) {
        CatalogItem it;
        memset(&it, 0, sizeof(it));
        snprintf(it.id, sizeof(it.id), "%d", 1000 + i);
        snprintf(it.title, sizeof(it.title), "Item %d", i);
        it.kind = (i % 2) ? 1 : 2;
        assert(catalog_list_push_dedup(&cl, &it) == 1);
    }
    assert(cl.count == 160);
    assert(cl.capacity >= 160);

    /* Duplicate IDs must be rejected */
    CatalogItem dup = cl.items[42];
    assert(catalog_list_push_dedup(&cl, &dup) == 0);
    assert(cl.count == 160);

    /* Infinite-scroll grid scroll target for item #125 (>100 items) */
    float sy125 = hui_browse_target_scroll_y(125, 136);
    assert(sy125 > 10000.0f);

    catalog_list_free(&cl);

    /* 2. Series Seasons & Episodes grouping + filtering */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    int season_pattern[7] = { 2, 1, 3, 1, 2, 1, 2 };
    int ep_pattern[7]     = { 3, 2, 1, 1, 1, 3, 2 };
    for (int i = 0; i < 7; i++) {
        CatalogItem ep;
        memset(&ep, 0, sizeof(ep));
        snprintf(ep.id, sizeof(ep.id), "ep_%d", i);
        snprintf(ep.title, sizeof(ep.title), "Episode %d", ep_pattern[i]);
        ep.kind = 2;
        ep.season_num = season_pattern[i];
        ep.episode_num = ep_pattern[i];
        assert(catalog_list_push_dedup(&sd.episodes, &ep) == 1);
    }
    series_detail_rebuild_seasons(&sd);
    assert(sd.season_count == 3);
    assert(sd.seasons[0] == 1 && sd.seasons[1] == 2 && sd.seasons[2] == 3);

    sd.active_season_idx = 0; /* Season 1: episodes 1, 2, 3 */
    int out_idx[16];
    int n1 = series_detail_filter_episodes(&sd, out_idx, 16);
    assert(n1 == 3);
    assert(sd.episodes.items[out_idx[0]].episode_num == 1);
    assert(sd.episodes.items[out_idx[1]].episode_num == 2);
    assert(sd.episodes.items[out_idx[2]].episode_num == 3);

    sd.active_season_idx = 1; /* Season 2: episodes 1, 2, 3 */
    int n2 = series_detail_filter_episodes(&sd, out_idx, 16);
    assert(n2 == 3);
    assert(sd.episodes.items[out_idx[0]].episode_num == 1);
    assert(sd.episodes.items[out_idx[2]].episode_num == 3);

    catalog_list_free(&sd.episodes);

    /* 3. Universal Detail Page geometry (Play CTA + scrollable 12 seasons) */
    SDL_Rect play_r = hui_sd_play_rect();
    assert(play_r.w == 380 && play_r.h == 80);
    assert(hui_sd_target_season_scroll_x(10, 12) > 0.0f);
    SDL_Rect tab0 = hui_sd_season_tab_rect(0, 0.0f);
    SDL_Rect tab1 = hui_sd_season_tab_rect(1, 0.0f);
    assert(tab0.x > tab1.x && tab0.h == 68);

    printf("  PASS: Growable CatalogList (160 items), Seasons/Episodes, and Universal Detail Page geometry\n");
}

#include "../src/settings.h"
#include "../src/subtitles.h"
#include "../third_party/cJSON.h"

static void test_subtitle_millisecond_parsing(void) {
    const char *srt =
        "1\n"
        "00:01:02,005 --> 00:01:05,050\n"
        "مرحباً بالعالم\n\n"
        "2\n"
        "00:02:00.5 --> 00:02:03.25\n"
        "سطر ثاني\n\n";
    SubtitleTrack st;
    subs_init(&st);
    int n = subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt));
    assert(n == 2);
    assert(fabs(st.cues[0].start - 62.005) < 0.0005);
    assert(fabs(st.cues[0].end - 65.050) < 0.0005);
    assert(fabs(st.cues[1].start - 120.500) < 0.0005);
    assert(fabs(st.cues[1].end - 123.250) < 0.0005);
    subs_clear(&st);
    printf("  PASS: Subtitle SRT/VTT fractional millisecond timestamp parsing (,005 / ,050 / .5 / .25)\n");
}

static void test_settings_persistence_and_sanitize(void) {
    const char *path = "/tmp/cinemana-native-test-settings.json";
    unlink(path);
    settings_init(path);

    AppSettings s;
    settings_get(&s);
    assert(s.preferred_quality[0] == '\0');
    assert(strcmp(s.preferred_sub_lang, "ar") == 0);
    assert(s.sub_enabled == 1);
    assert(s.sub_size_level == 1);
    assert(s.seek_step_sec == 10);
    assert(s.auto_play_next_episode == 1);
    assert(s.video_scale_mode == 0);
    assert(s.show_dev_hud == 0);

    /* Save custom valid values and reload from disk */
    snprintf(s.preferred_quality, sizeof(s.preferred_quality), "720p");
    snprintf(s.preferred_sub_lang, sizeof(s.preferred_sub_lang), "EN ");
    s.sub_enabled = 0;
    s.sub_size_level = 2;
    s.seek_step_sec = 30;
    s.auto_play_next_episode = 0;
    s.video_scale_mode = 1;
    s.show_dev_hud = 1;
    settings_save(&s);

    settings_init(path);
    settings_get(&s);
    assert(strcmp(s.preferred_quality, "720p") == 0);
    assert(strcmp(s.preferred_sub_lang, "en") == 0);
    assert(s.sub_enabled == 0);
    assert(s.sub_size_level == 2);
    assert(s.seek_step_sec == 30);
    assert(s.auto_play_next_episode == 0);
    assert(s.video_scale_mode == 1);
    assert(s.show_dev_hud == 1);

    /* Sanitize out-of-range fields */
    s.preferred_sub_lang[0] = '\0';
    s.sub_size_level = 99;
    s.seek_step_sec = 25;
    s.video_scale_mode = 5;
    s.sub_enabled = 42;
    s.auto_play_next_episode = -3;
    s.show_dev_hud = 7;
    settings_save(&s);

    settings_init(path);
    settings_get(&s);
    assert(strcmp(s.preferred_sub_lang, "ar") == 0);
    assert(s.sub_size_level == 1);
    assert(s.seek_step_sec == 10);
    assert(s.video_scale_mode == 0);
    assert(s.sub_enabled == 1);
    assert(s.auto_play_next_episode == 1);
    assert(s.show_dev_hud == 1);

    /* Single-field setter round-trip */
    settings_set_preferred_quality("1080p");
    settings_set_preferred_sub_lang("ar");
    settings_init(path);
    settings_get(&s);
    assert(strcmp(s.preferred_quality, "1080p") == 0);
    assert(strcmp(s.preferred_sub_lang, "ar") == 0);

    unlink(path);
    printf("  PASS: Settings atomic save, reload, sanitize, and setter round-trip\n");
}

static void test_phase1_api_parsers(void) {
    /* 1. introSkipping parsing with string + numeric values and invalid filtering */
    const char *intro_json =
        "{"
        "  \"hasIntroSkipping\": true,"
        "  \"introSkipping\": ["
        "    {\"start\": \"12.5\", \"end\": \"90.25\"},"
        "    {\"start\": 120, \"end\": 180},"
        "    {\"start\": -5, \"end\": 20},"
        "    {\"start\": 50, \"end\": 40},"
        "    {\"start\": \"abc\", \"end\": \"100\"}"
        "  ]"
        "}";
    cJSON *info = cJSON_Parse(intro_json);
    assert(info != NULL);
    int has_intro = 0;
    IntroSkipSegment segs[MAX_INTRO_SKIPS];
    int sc = catalog_parse_intro_skips(info, &has_intro, segs, MAX_INTRO_SKIPS);
    assert(has_intro == 1);
    assert(sc == 2);
    assert(fabs(segs[0].start_sec - 12.5) < 0.001);
    assert(fabs(segs[0].end_sec - 90.25) < 0.001);
    assert(fabs(segs[1].start_sec - 120.0) < 0.001);
    assert(fabs(segs[1].end_sec - 180.0) < 0.001);
    cJSON_Delete(info);

    /* 2. VideosGroupApi groupsID (fallback id) + hasPagination */
    const char *grp1_json = "{\"groupsID\": 42, \"id\": 99, \"title\": \"Trending\", \"hasPagination\": true}";
    const char *grp2_json = "{\"id\": \"legacy-7\", \"ar_title\": \"أحدث الأفلام\", \"hasPagination\": 0}";
    cJSON *g1 = cJSON_Parse(grp1_json);
    cJSON *g2 = cJSON_Parse(grp2_json);
    char gid[32], gtitle[128];
    int has_pag = -1;
    assert(catalog_parse_group_meta(g1, gid, sizeof(gid), gtitle, sizeof(gtitle), &has_pag) == 1);
    assert(strcmp(gid, "42") == 0);
    assert(strcmp(gtitle, "Trending") == 0);
    assert(has_pag == 1);
    assert(catalog_parse_group_meta(g2, gid, sizeof(gid), gtitle, sizeof(gtitle), &has_pag) == 1);
    assert(strcmp(gid, "legacy-7") == 0);
    assert(strcmp(gtitle, "أحدث الأفلام") == 0);
    assert(has_pag == 0);
    cJSON_Delete(g1);
    cJSON_Delete(g2);

    /* 3. TranscodeFileApi MP4 container preference */
    int sc_mp4_container = catalog_score_stream_quality("1080p", "https://cdn.example.com/stream?token=1", "MP4");
    int sc_mkv_container = catalog_score_stream_quality("1080p", "https://cdn.example.com/stream.mkv", "mkv");
    int sc_mp4_url       = catalog_score_stream_quality("1080p", "https://cdn.example.com/video.mp4?sig=x", "");
    assert(sc_mp4_container == 450);
    assert(sc_mkv_container == 400);
    assert(sc_mp4_url == 450);
    assert(sc_mp4_container > sc_mkv_container);

    /* 4. Embedded subtitle deduplication + preferred language scoring */
    const char *subs_json =
        "{"
        "  \"translations\": ["
        "    {\"file\": \"https://cdn/en1.ass\", \"name\": \"English ASS\", \"type\": \"en\", \"extention\": \"ass\"},"
        "    {\"file\": \"https://cdn/ar1.srt\", \"name\": \"Arabic SRT\", \"type\": \"ar\", \"extention\": \"srt\"},"
        "    {\"file\": \"https://cdn/ar1.srt\", \"name\": \"Duplicate AR\", \"type\": \"ar\", \"extension\": \"srt\"},"
        "    {\"file\": \"https://cdn/en2.vtt\", \"name\": \"English VTT\", \"type\": \"en\", \"extension\": \"vtt\"}"
        "  ],"
        "  \"arTranslationFilePath\": \"https://cdn/ar1.srt\","
        "  \"enTranslationFilePath\": \"https://cdn/en_legacy.srt\""
        "}";
    cJSON *sinfo = cJSON_Parse(subs_json);
    assert(sinfo != NULL);
    EmbeddedSubTrack emb[MAX_EMBEDDED_SUBS];
    int en_ar = catalog_collect_embedded_subs(sinfo, "ar", emb, MAX_EMBEDDED_SUBS);
    assert(en_ar == 4); /* ar1.srt deduped from translations x2 + arTranslationFilePath */
    assert(strcmp(emb[0].url, "https://cdn/ar1.srt") == 0);
    assert(strcmp(emb[0].lang, "ar") == 0);
    assert(emb[0].score == 140); /* +120 lang + 20 srt */

    int en_en = catalog_collect_embedded_subs(sinfo, "en", emb, MAX_EMBEDDED_SUBS);
    assert(en_en == 4);
    assert(strcmp(emb[0].lang, "en") == 0);
    assert(emb[0].score == 140); /* en2.vtt or en_legacy.srt (+120 en + 20 vtt/srt) */
    assert(strcmp(emb[2].url, "https://cdn/en1.ass") == 0);
    assert(emb[2].score == 130); /* +120 en + 10 ass */
    cJSON_Delete(sinfo);

    /* 5. series_detail_clear_meta clears metadata while preserving series id and seq */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    sd.seq = 77;
    snprintf(sd.series.id, sizeof(sd.series.id), "12345");
    snprintf(sd.directors, sizeof(sd.directors), "Dir");
    snprintf(sd.writers, sizeof(sd.writers), "Wrt");
    snprintf(sd.language, sizeof(sd.language), "Arabic");
    snprintf(sd.root_series_id, sizeof(sd.root_series_id), "100");
    snprintf(sd.trailer_url, sizeof(sd.trailer_url), "https://t");
    sd.use_parent_img = 1;
    sd.has_intro_skipping = 1;
    sd.intro_skip_count = 2;
    sd.staff_count = 3;
    sd.embedded_sub_count = 2;
    sd.info_ready = 1;
    series_detail_clear_meta(&sd);
    assert(sd.seq == 77);
    assert(strcmp(sd.series.id, "12345") == 0);
    assert(sd.directors[0] == '\0' && sd.writers[0] == '\0' && sd.language[0] == '\0');
    assert(sd.root_series_id[0] == '\0' && sd.trailer_url[0] == '\0');
    assert(sd.use_parent_img == 0 && sd.has_intro_skipping == 0);
    assert(sd.intro_skip_count == 0 && sd.staff_count == 0 && sd.embedded_sub_count == 0);
    assert(sd.info_ready == 0);

    printf("  PASS: introSkipping, VideosGroupApi, TranscodeFileApi MP4, embedded subs dedup/scoring, and clear_meta\n");
}

static void test_phase3_discovery_and_nav(void) {
    /* 1. Recommendations JSON parsing (object, dedup, bounded max_items, root array) */
    const char *rec_json =
        "{"
        "  \"recommendations\": ["
        "    {\"nb\": \"101\", \"ar_title\": \"فيلم اول\", \"year\": 2024, \"stars\": \"8.1\", \"kind\": 1, \"imgMediumThumbObjUrl\": \"https://cdn/1.jpg\"},"
        "    {\"video_id\": 102, \"en_title\": \"Second Movie\", \"year\": \"2023\", \"stars\": 7.5, \"kind\": 1, \"imgObjUrl\": \"https://cdn/2.jpg\"},"
        "    {\"nb\": \"101\", \"ar_title\": \"Duplicate\", \"kind\": 1},"
        "    {\"id\": \"103\", \"title\": \"Third Series\", \"kind\": 2}"
        "  ]"
        "}";
    cJSON *rroot = cJSON_Parse(rec_json);
    assert(rroot != NULL);
    CatalogList recs;
    catalog_list_init(&recs);
    int added = catalog_parse_recommendations(rroot, &recs, 2);
    assert(added == 2 && recs.count == 2);
    assert(strcmp(recs.items[0].id, "101") == 0);
    assert(strcmp(recs.items[0].title, "فيلم اول") == 0);
    assert(strcmp(recs.items[0].year, "2024") == 0);
    assert(strcmp(recs.items[0].stars, "8.1") == 0);
    assert(strcmp(recs.items[1].id, "102") == 0);
    assert(strcmp(recs.items[1].poster_url, "https://cdn/2.jpg") == 0);
    catalog_list_reset(&recs);
    assert(catalog_parse_recommendations(rroot, &recs, MAX_RECOMMENDATIONS) == 3);
    assert(recs.items[2].kind == 2);
    catalog_list_free(&recs);
    cJSON_Delete(rroot);

    /* 2. CollectionItemApi parsing (display_name preference, artwork order, inline content) */
    const char *col_json =
        "["
        "  {"
        "    \"id\": 55, \"groupsID\": \"g55\","
        "    \"title\": \"Raw Name\", \"display_name\": \"سلسلة جون ويك\","
        "    \"imgMediumThumbObjUrl\": \"https://cdn/med.jpg\","
        "    \"imgObjUrl\": \"https://cdn/full.jpg\","
        "    \"content\": ["
        "      {\"nb\": \"201\", \"en_title\": \"John Wick\", \"kind\": 1},"
        "      {\"nb\": \"202\", \"en_title\": \"John Wick 2\", \"kind\": 1}"
        "    ]"
        "  },"
        "  {"
        "    \"id\": \"56\", \"title\": \"Fallback Title\","
        "    \"imgThumbObjUrl\": \"https://cdn/thumb.jpg\""
        "  },"
        "  { \"title\": \"Missing ID\" }"
        "]";
    cJSON *croot = cJSON_Parse(col_json);
    assert(croot != NULL);
    CollectionItemApi cols[4];
    memset(cols, 0, sizeof(cols));
    int cn = catalog_parse_collections(croot, cols, 4);
    assert(cn == 2);
    assert(strcmp(cols[0].id, "55") == 0);
    assert(strcmp(cols[0].groups_id, "g55") == 0);
    assert(strcmp(cols[0].title, "سلسلة جون ويك") == 0);
    assert(strcmp(cols[0].poster_url, "https://cdn/med.jpg") == 0);
    assert(cols[0].inline_items.count == 2);
    assert(strcmp(cols[0].inline_items.items[1].id, "202") == 0);
    assert(strcmp(cols[1].id, "56") == 0);
    assert(strcmp(cols[1].title, "Fallback Title") == 0);
    assert(strcmp(cols[1].poster_url, "https://cdn/thumb.jpg") == 0);
    assert(cols[1].inline_items.count == 0);
    for (int i = 0; i < cn; i++) catalog_collection_free(&cols[i]);
    cJSON_Delete(croot);

    /* 3. StatusApi degraded-component detection */
    const char *st_ok = "{\"components\":[{\"name\":\"API\",\"status\":\"operational\"},{\"name\":\"CDN\",\"status\":\"operational\"}]}";
    const char *st_bad = "{\"components\":[{\"name\":\"API\",\"status\":\"operational\"},{\"name\":\"Video Streaming\",\"status\":\"partial_outage\"}]}";
    cJSON *j_ok = cJSON_Parse(st_ok);
    cJSON *j_bad = cJSON_Parse(st_bad);
    char comp[128] = "";
    assert(catalog_parse_statuspage_degraded(j_ok, comp, sizeof(comp)) == 0);
    assert(comp[0] == '\0');
    assert(catalog_parse_statuspage_degraded(j_bad, comp, sizeof(comp)) == 1);
    assert(strcmp(comp, "Video Streaming") == 0);
    cJSON_Delete(j_ok);
    cJSON_Delete(j_bad);

    /* 4. Bounded navigation stack push/pop and oldest-entry eviction (NAV_STACK_MAX = 8) */
    NavStack ns;
    nav_stack_init(&ns);
    NavStackEntry popped;
    assert(nav_stack_pop(&ns, &popped) == 0);
    for (int i = 0; i < NAV_STACK_MAX + 2; i++) {
        NavStackEntry e;
        memset(&e, 0, sizeof(e));
        e.screen = HUI_SCREEN_SERIES_DETAIL;
        snprintf(e.detail_item.id, sizeof(e.detail_item.id), "item_%d", i);
        assert(nav_stack_push(&ns, &e) == 1);
    }
    assert(ns.depth == NAV_STACK_MAX);
    assert(nav_stack_pop(&ns, &popped) == 1);
    assert(strcmp(popped.detail_item.id, "item_9") == 0);
    for (int expected = 8; expected >= 2; expected--) {
        char buf[16];
        snprintf(buf, sizeof(buf), "item_%d", expected);
        assert(nav_stack_pop(&ns, &popped) == 1);
        assert(strcmp(popped.detail_item.id, buf) == 0);
    }
    assert(nav_stack_pop(&ns, &popped) == 0);

    NavStackEntry tmp_e;
    memset(&tmp_e, 0, sizeof(tmp_e));
    tmp_e.screen = HUI_SCREEN_HOME;
    nav_stack_push(&ns, &tmp_e);
    nav_stack_clear(&ns);
    assert(ns.depth == 0);

    /* 5. Phase 3 UI layout invariants (Show More hit-test, 5-item RTL topbar) */
    assert(HUI_SIDEBAR_COUNT == 5);
    assert(hui_grid_back_rect().w == 176 && hui_grid_back_rect().h == 68);
    assert(hui_sd_target_rec_scroll_x(10, 12) > 0.0f);
    assert(hui_sd_target_scroll_y_ex(5, 0, 12) > 0.0f);

    HuiModel hm;
    memset(&hm, 0, sizeof(hm));
    hm.home_row_count = 1;
    hm.home_stage_row = 0;
    hm.home_rows[0].count = 1;
    hm.home_rows[0].has_more = 1;
    hm.home_row_uk[0] = 1.0f;
    hm.home_row_fc[0] = 0.0f;
    int hr = -1, hc_idx = -1;
    /* In Unfold RTL stage row 0: card 0 is 1180x360 at right edge (692..1872), card 1 ("Show More") is 240x360 to its left (430..670), y = 170..530 */
    SDL_Rect c0 = hui_unfold_card_rect(&hm, 0, 0);
    SDL_Rect c1 = hui_unfold_card_rect(&hm, 0, 1);
    assert(c0.w == UF_UW && c0.h == UF_SH);
    assert(c1.w == UF_SW && c1.h == UF_SH && c1.x < c0.x);
    assert(hui_hit_test_home_row_card(&hm, c1.x + 20, c1.y + 40, &hr, &hc_idx) == 1);
    assert(hr == 0 && hc_idx == 1);

    printf("  PASS: Phase 3 recommendations, collections, Statuspage, NavStack (depth 8), and UI geometry\n");
}

#ifdef CINEMANA_HOST_TEST
/* Minimal link stubs for render-only calls (not invoked by geometry/logic tests) */
void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 f, int a, int w, int h) { (void)r;(void)f;(void)a;(void)w;(void)h; return NULL; }
int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *r, const void *p, int pitch) { (void)t;(void)r;(void)p;(void)pitch; return 0; }
int SDL_SetTextureBlendMode(SDL_Texture *t, SDL_BlendMode b) { (void)t;(void)b; return 0; }
int SDL_SetTextureColorMod(SDL_Texture *t, Uint8 r, Uint8 g, Uint8 b) { (void)t;(void)r;(void)g;(void)b; return 0; }
int SDL_SetTextureAlphaMod(SDL_Texture *t, Uint8 a) { (void)t;(void)a; return 0; }
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_Rect *d) { (void)r;(void)t;(void)s;(void)d; return 0; }
int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) { (void)r;(void)cr;(void)cg;(void)cb;(void)ca; return 0; }
int SDL_RenderFillRect(SDL_Renderer *r, const SDL_Rect *rect) { (void)r;(void)rect; return 0; }
int SDL_RenderSetClipRect(SDL_Renderer *r, const SDL_Rect *rect) { (void)r;(void)rect; return 0; }
int SDL_SetRenderDrawBlendMode(SDL_Renderer *r, SDL_BlendMode b) { (void)r;(void)b; return 0; }
int SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
int text_draw_w(TextEngine *te, const char *u, int x, int y, int px, TextWeight w, SDL_Color c, TextAlign a, int mw, int sh) { (void)te;(void)u;(void)x;(void)y;(void)px;(void)w;(void)c;(void)a;(void)mw;(void)sh; return 0; }
int text_draw_mid_w(TextEngine *te, const char *u, int x, int cy, int px, TextWeight w, SDL_Color c, TextAlign a, int mw, int sh) { (void)te;(void)u;(void)x;(void)cy;(void)px;(void)w;(void)c;(void)a;(void)mw;(void)sh; return 0; }
#endif

static void test_phase2_player_controls_and_cross_season(void) {
    /* 1. Cross-season Next/Prev episode resolution & boundary conditions */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    CatalogItem eps[5] = {
        { .id = "s2e2", .title = "Ep 2", .kind = 1, .season_num = 2, .episode_num = 2 },
        { .id = "s1e2", .title = "Ep 2", .kind = 1, .season_num = 1, .episode_num = 2 },
        { .id = "s1e1", .title = "Ep 1", .kind = 1, .season_num = 1, .episode_num = 1 },
        { .id = "s2e1", .title = "Ep 1", .kind = 1, .season_num = 2, .episode_num = 1 },
        { .id = "s3e1", .title = "Ep 1", .kind = 1, .season_num = 3, .episode_num = 1 }
    };
    for (int i = 0; i < 5; i++) catalog_list_push_dedup(&sd.episodes, &eps[i]);
    series_detail_rebuild_seasons(&sd);
    assert(sd.season_count == 3);
    assert(sd.seasons[0] == 1 && sd.seasons[1] == 2 && sd.seasons[2] == 3);

    CatalogItem adj;
    /* S1E1 boundary: no prev, next = S1E2 */
    assert(series_detail_find_adjacent_episode(&sd, 1, 1, -1, &adj) == 0);
    assert(series_detail_find_adjacent_episode(&sd, 1, 1, +1, &adj) == 1);
    assert(strcmp(adj.id, "s1e2") == 0);

    /* S1E2 -> cross-season next = S2E1, prev = S1E1 */
    assert(series_detail_find_adjacent_episode(&sd, 1, 2, +1, &adj) == 1);
    assert(strcmp(adj.id, "s2e1") == 0);
    assert(series_detail_find_adjacent_episode(&sd, 1, 2, -1, &adj) == 1);
    assert(strcmp(adj.id, "s1e1") == 0);

    /* S2E1 -> cross-season prev = S1E2, next = S2E2 */
    assert(series_detail_find_adjacent_episode(&sd, 2, 1, -1, &adj) == 1);
    assert(strcmp(adj.id, "s1e2") == 0);
    assert(series_detail_find_adjacent_episode(&sd, 2, 1, +1, &adj) == 1);
    assert(strcmp(adj.id, "s2e2") == 0);

    /* S3E1 final boundary: prev = S2E2, no next */
    assert(series_detail_find_adjacent_episode(&sd, 3, 1, -1, &adj) == 1);
    assert(strcmp(adj.id, "s2e2") == 0);
    assert(series_detail_find_adjacent_episode(&sd, 3, 1, +1, &adj) == 0);
    catalog_list_free(&sd.episodes);

    /* 2. Phase 2 series 5-button center & 4-button tool bar geometry + hit tests */
    SDL_Rect sc0 = pui_center_btn_rect_ex(0, 1);
    SDL_Rect sc2 = pui_center_btn_rect_ex(2, 1);
    SDL_Rect sc4 = pui_center_btn_rect_ex(4, 1);
    assert(sc0.w == 96 && sc2.w == 160 && sc4.w == 96);
    assert(pui_hit_test_center_ex(sc0.x + 10, sc0.y + 10, 1) == 0);
    assert(pui_hit_test_center_ex(sc4.x + 10, sc4.y + 10, 1) == 4);

    SDL_Rect st3 = pui_tool_btn_rect_ex(3, 1);
    assert(st3.w > 0 && st3.x + st3.w <= 1920 - 96);
    assert(pui_hit_test_tools_ex(st3.x + 10, st3.y + 10, 1) == 3);

    PlayerUiModel pm;
    memset(&pm, 0, sizeof(pm));
    pm.popup = PUI_POPUP_SETTINGS;
    assert(pui_popup_item_count(&pm) == 4);
    pm.popup = PUI_POPUP_EPISODES;
    pm.ep_count = 12;
    assert(pui_popup_item_count(&pm) == 12);

    printf("  PASS: Phase 2 cross-season Next/Prev episode resolution and series player layout\n");
}

static void test_search_bilingual_and_stable_sort(void) {
    const char *json =
        "{\"nb\":\"101\",\"ar_title\":\"استهلال\",\"en_title\":\"Inception\",\"kind\":1}";
    cJSON *obj = cJSON_Parse(json);
    assert(obj != NULL);
    CatalogItem it;
    assert(catalog_parse_item(obj, 1, &it) == 1);
    assert(strcmp(it.title, "استهلال") == 0);
    assert(strcmp(it.alt_title, "Inception") == 0);
    cJSON_Delete(obj);

    int s1 = fuzzy_match_score("Inception", it.title);
    int s2 = fuzzy_match_score("Inception", it.alt_title);
    assert((s1 > s2 ? s1 : s2) == 1000);

    CatalogList cl;
    catalog_list_init(&cl);
    CatalogItem a = {0}, b = {0}, c = {0};
    strcpy(a.id, "1"); a.match_score = 0; a.server_order = 2;
    strcpy(b.id, "2"); b.match_score = 0; b.server_order = 0;
    strcpy(c.id, "3"); c.match_score = 0; c.server_order = 1;
    catalog_list_push_dedup(&cl, &a);
    catalog_list_push_dedup(&cl, &b);
    catalog_list_push_dedup(&cl, &c);
    catalog_list_sort_by_score(&cl);
    assert(strcmp(cl.items[0].id, "2") == 0);
    assert(strcmp(cl.items[1].id, "3") == 0);
    assert(strcmp(cl.items[2].id, "1") == 0);
    catalog_list_free(&cl);
    printf("  PASS: Bilingual title parsing (alt_title) and stable server_order score tie-breaking\n");
}

static void test_subtitle_sanitize_and_glyph_guard(void) {
    int stripped = 0;

    /* 1. RLE + "والت". + PDF */
    char s1[128] = "\xE2\x80\xAB\"والت\".\xE2\x80\xAC";
    subs_sanitize_utf8_inplace(s1, &stripped);
    assert(strcmp(s1, "\"والت\".") == 0);
    assert(stripped == 2);

    /* 2. BOM + RLM + LRM + CRLF */
    char s2[128] = "\xEF\xBB\xBF\xE2\x80\x8F\"والت\".\xE2\x80\x8E\r\n";
    subs_sanitize_utf8_inplace(s2, &stripped);
    assert(strcmp(s2, "\"والت\".") == 0);
    assert(stripped == 4);

    /* 3. RLI + PDI */
    char s3[128] = "\xE2\x81\xA7\"والت\".\xE2\x81\xA9";
    subs_sanitize_utf8_inplace(s3, &stripped);
    assert(strcmp(s3, "\"والت\".") == 0);
    assert(stripped == 2);

    /* 4. ALM + ZWSP + SHY + WJ */
    char s4[128] = "\xD8\x9C \xE2\x80\x8B\"والت\".\xC2\xAD \xE2\x81\xA0";
    subs_sanitize_utf8_inplace(s4, &stripped);
    assert(strcmp(s4, "\"والت\".") == 0);
    assert(stripped == 4);

    /* 5. Multi-line with NBSP + RLE/PDF + CRLF */
    char s5[256] = "\xE2\x80\xABمرحباً\xC2\xA0بك\xE2\x80\xAC\r\n\xE2\x80\xABيا والت\xE2\x80\xAC";
    subs_sanitize_utf8_inplace(s5, &stripped);
    assert(strcmp(s5, "مرحباً بك\nيا والت") == 0);
    assert(stripped == 5);

    /* 6. Invalid lone UTF-8 bytes */
    char s6[128] = "\xFF\"والت\".\xFE";
    subs_sanitize_utf8_inplace(s6, &stripped);
    assert(strcmp(s6, "\"والت\".") == 0);
    assert(stripped == 2);

    /* 7. Punctuation fallback mapping */
    assert(text_fallback_punct_cp(0x201C) == '"');
    assert(text_fallback_punct_cp(0x2013) == '-');
    assert(text_fallback_punct_cp(0x2026) == '.');
    assert(text_fallback_punct_cp(0x0648) == 0);

    /* 8. Full SRT parse + HTML entity decoding + Layer 2 Arabic shaping strip check */
    const char *srt =
        "1\r\n"
        "00:09:38,000 --> 00:09:40,000\r\n"
        "\xE2\x80\xAB&quot;والت&quot;.\xE2\x80\xAC\r\n\r\n";
    SubtitleTrack st;
    subs_init(&st);
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 1);
    assert(strcmp(st.cues[0].text, "\"والت\".") == 0);
    subs_clear(&st);

    char shaped[128];
    assert(arabic_shape_line_utf8("\xE2\x80\xAB\"والت\".\xE2\x80\xAC", shaped, sizeof(shaped)) == 1);
    const char *p = shaped;
    while (*p) {
        uint32_t cp = utf8_next(&p);
        assert(!text_is_ignorable_cp(cp));
    }

    printf("  PASS: Subtitle UTF-8 sanitizer (BiDi/BOM/invalid bytes), HTML entities, and glyph fallback guard\n");
}

static void test_sidebar_no_categories(void) {
    assert(HUI_SIDEBAR_COUNT == 5);
    assert(hui_sidebar_screen_for_index(0) == HUI_SCREEN_HOME);
    assert(hui_sidebar_screen_for_index(1) == HUI_SCREEN_MOVIES);
    assert(hui_sidebar_screen_for_index(2) == HUI_SCREEN_SERIES);
    assert(hui_sidebar_screen_for_index(3) == HUI_SCREEN_SEARCH);
    assert(hui_sidebar_screen_for_index(4) == HUI_SCREEN_SETTINGS);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_HOME) == 0);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_MOVIES) == 1);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_SERIES) == 2);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_SEARCH) == 3);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_SETTINGS) == 4);
    printf("  PASS: 5-item RTL Top Bar mapping (Home/Brand, Movies, Series, Search, Settings)\n");
}

static void test_v046_hardening_and_edge_cases(void) {
    /* 1. subs_load_bytes(): numeric HTML entities (&#8207;, &#x200E;, &#34;, &#160;) + preserving x < 5 & <3 */
    const char *srt =
        "1\r\n"
        "00:00:01,000 --> 00:00:04,000\r\n"
        "&#8207;&#34;مرحباً&#160;بكم&#34;&#x200E;\r\n\r\n"
        "2\r\n"
        "00:00:05,000 --> 00:00:08,000\r\n"
        "<i>x < 5</i> and <3 {plain} {\\an8}OK\r\n\r\n"
        "3\r\n"
        "00:00:10,000 --> 00:00:15,000\r\n"
        "Longer\r\n\r\n"
        "4\r\n"
        "00:00:10,000 --> 00:00:12,000\r\n"
        "Shorter\r\n\r\n";
    SubtitleTrack st;
    subs_init(&st);
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 4);
    assert(strcmp(st.cues[0].text, "\"مرحباً بكم\"") == 0);
    assert(strcmp(st.cues[1].text, "x < 5 and <3 {plain} OK") == 0);
    /* Verify equal start time tie-breaks by end time */
    assert(strcmp(st.cues[2].text, "Shorter") == 0);
    assert(strcmp(st.cues[3].text, "Longer") == 0);
    subs_clear(&st);

    /* 2. arabic_shape_line_utf8(): contractions like It's 2025 / Don't stay LTR inside Arabic lines */
    char shaped[256];
    assert(arabic_shape_line_utf8("فيلم It's 2025 رائع", shaped, sizeof(shaped)) == 1);
    assert(strstr(shaped, "It's 2025") != NULL);

    assert(arabic_shape_line_utf8("قال Don't stop الآن", shaped, sizeof(shaped)) == 1);
    assert(strstr(shaped, "Don't stop") != NULL);

    assert(arabic_shape_line_utf8("فيلم It\xE2\x80\x99s 2025 رائع", shaped, sizeof(shaped)) == 1);
    assert(strstr(shaped, "It\xE2\x80\x99s 2025") != NULL);

    /* 3. fuzzy_normalize_utf8(): strips U+200F / U+200B and normalizes U+00A0 to ASCII space */
    char norm[128];
    fuzzy_normalize_utf8("\xE2\x80\x8Fسبايدر\xC2\xA0مان\xE2\x80\x8B", norm, sizeof(norm));
    assert(strcmp(norm, "سبايدر مان") == 0);
    fuzzy_normalize_utf8("\xE2\x80\x8F" "Breaking" "\xC2\xA0\xE2\x80\x8B" "Bad", norm, sizeof(norm));
    assert(strcmp(norm, "breaking bad") == 0);

    printf("  PASS: v0.4.6 numeric HTML entities, tag hardening, BiDi contractions, and fuzzy BiDi/NBSP normalization\n");
}

static int is_valid_utf8_str(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p < 0x80) {
            p++;
        } else if ((*p & 0xE0) == 0xC0) {
            if ((p[1] & 0xC0) != 0x80) return 0;
            p += 2;
        } else if ((*p & 0xF0) == 0xE0) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) return 0;
            p += 3;
        } else if ((*p & 0xF8) == 0xF0) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 || (p[3] & 0xC0) != 0x80) return 0;
            p += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

static void test_v046_player_and_stream_hardening(void) {
    /* 1. UTF-8-safe subtitle label truncation (unique >63B and duplicate >50B with multibyte Arabic/emoji) */
    const char *raw_subs[4] = {
        "الترجمة العربية الكاملة والمعدلة للفيلم مع تفاصيل إضافية طويلة جداً للغاية",
        "الترجمة العربية المكررة الطويلة جداً لاختبار الترقيم التلقائي",
        "الترجمة العربية المكررة الطويلة جداً لاختبار الترقيم التلقائي",
        "English 🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬"
    };
    char fmt_subs[4][64];
    pui_format_sub_labels(raw_subs, 4, fmt_subs);
    for (int i = 0; i < 4; i++) {
        assert(strlen(fmt_subs[i]) < 64);
        assert(is_valid_utf8_str(fmt_subs[i]));
    }
    /* Duplicates must keep clean " 1" and " 2" suffixes without splitting UTF-8 codepoints */
    assert(strlen(fmt_subs[1]) >= 2 && strcmp(fmt_subs[1] + strlen(fmt_subs[1]) - 2, " 1") == 0);
    assert(strlen(fmt_subs[2]) >= 2 && strcmp(fmt_subs[2] + strlen(fmt_subs[2]) - 2, " 2") == 0);

    /* 2. pui_skip_intro_btn_rect(0) clearance above large bottom subtitles (y=816..890) */
    SDL_Rect r_no_osd = pui_skip_intro_btn_rect(0);
    SDL_Rect r_osd = pui_skip_intro_btn_rect(1);
    assert(r_no_osd.y >= 800 && r_no_osd.y + r_no_osd.h <= 900);
    assert(r_no_osd.y == 816 && r_no_osd.y + r_no_osd.h == 890);
    assert(r_osd.y == 736 && r_osd.y + r_osd.h <= r_no_osd.y);

    /* 3. Quality resolution parsing: "4K"/"4k" -> 2160 ("2160p"), numeric 1080 -> 1080 ("1080p") */
    char lbl[32];
    cJSON *j_4k_up = cJSON_Parse("{\"resolution\":\"4K\"}");
    cJSON *j_4k_lo = cJSON_Parse("{\"resolution\":\"4k\"}");
    cJSON *j_2160  = cJSON_Parse("{\"resolution\":\"2160p\"}");
    cJSON *j_num   = cJSON_Parse("{\"resolution\":1080}");
    cJSON *j_720   = cJSON_Parse("{\"resolution\":720}");
    cJSON *j_hd    = cJSON_Parse("{\"resolution\":\"HD\"}");
    cJSON *j_empty = cJSON_Parse("{}");
    assert(j_4k_up && j_4k_lo && j_2160 && j_num && j_720 && j_hd && j_empty);

    assert(catalog_parse_resolution(j_4k_up, "resolution", lbl, sizeof(lbl)) == 2160);
    assert(strcmp(lbl, "2160p") == 0);
    assert(catalog_parse_resolution(j_4k_lo, "resolution", lbl, sizeof(lbl)) == 2160);
    assert(strcmp(lbl, "2160p") == 0);
    assert(catalog_parse_resolution(j_2160, "resolution", lbl, sizeof(lbl)) == 2160);
    assert(strcmp(lbl, "2160p") == 0);
    assert(catalog_parse_resolution(j_num, "resolution", lbl, sizeof(lbl)) == 1080);
    assert(strcmp(lbl, "1080p") == 0);
    assert(catalog_parse_resolution(j_720, "resolution", lbl, sizeof(lbl)) == 720);
    assert(strcmp(lbl, "720p") == 0);
    assert(catalog_parse_resolution(j_hd, "resolution", lbl, sizeof(lbl)) == 0);
    assert(strcmp(lbl, "HD") == 0);
    assert(catalog_parse_resolution(j_empty, "resolution", lbl, sizeof(lbl)) == 0);
    assert(strcmp(lbl, "HD") == 0);

    int sc_4k_up = catalog_score_stream_quality("4K", "https://cdn.example/v.mp4", "mp4");
    int sc_4k_lo = catalog_score_stream_quality("4k", "https://cdn.example/v.mp4", "mp4");
    int sc_2160  = catalog_score_stream_quality("2160p", "https://cdn.example/v.mp4", "mp4");
    int sc_1080  = catalog_score_stream_quality("1080p", "https://cdn.example/v.mp4", "mp4");
    int sc_480   = catalog_score_stream_quality("480p", "https://cdn.example/v.mp4", "mp4");
    assert(sc_4k_up == sc_4k_lo && sc_4k_up == sc_2160 && sc_4k_up == 350);
    assert(sc_1080 == 450 && sc_4k_up > sc_480);

    cJSON_Delete(j_4k_up);
    cJSON_Delete(j_4k_lo);
    cJSON_Delete(j_2160);
    cJSON_Delete(j_num);
    cJSON_Delete(j_720);
    cJSON_Delete(j_hd);
    cJSON_Delete(j_empty);

    printf("  PASS: v0.4.6 UTF-8-safe truncation, Skip Intro subtitle clearance, and 4K/numeric resolution parsing\n");
}

static void test_v100_regression_fixes(void) {
    /* 1-3. Non-standard height stream scoring must never beat 720p/1080p */
    assert(catalog_score_stream_quality("360p", "https://x/v.mp4", "mp4") <
           catalog_score_stream_quality("720p", "https://x/v.mp4", "mp4"));
    assert(catalog_score_stream_quality("540p", "https://x/v.mp4", "mp4") <
           catalog_score_stream_quality("1080p", "https://x/v.mp4", "mp4"));
    assert(catalog_score_stream_quality("1440p", "https://x/v.mp4", "mp4") <
           catalog_score_stream_quality("1080p", "https://x/v.mp4", "mp4"));

    /* 4. series_detail_filter_episodes() with out-of-bounds active_season_idx=99 clamps to season 0 */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    CatalogItem e1 = { .id = "s1e1", .title = "Ep 1", .kind = 1, .season_num = 1, .episode_num = 1 };
    CatalogItem e2 = { .id = "s2e1", .title = "Ep 1", .kind = 1, .season_num = 2, .episode_num = 1 };
    catalog_list_push_dedup(&sd.episodes, &e1);
    catalog_list_push_dedup(&sd.episodes, &e2);
    series_detail_rebuild_seasons(&sd);
    sd.active_season_idx = 99;
    int idxs[8];
    int n = series_detail_filter_episodes(&sd, idxs, 8);
    assert(n == 1 && strcmp(sd.episodes.items[idxs[0]].id, "s1e1") == 0);
    catalog_list_free(&sd.episodes);

    /* 5. fuzzy_normalize_utf8() keeps text following 4-byte UTF-8 emojis */
    char norm[128];
    fuzzy_normalize_utf8("🎬 Spider Man", norm, sizeof(norm));
    assert(strstr(norm, "spider man") != NULL);

    /* 6. subs_load_bytes() strips >48-char HTML tags and parses whole-second timestamps without ms */
    const char *srt =
        "1\r\n"
        "00:00:01 --> 00:00:03\r\n"
        "<font color=\"#ffffff\" size=\"24\" face=\"Noto Sans Arabic\">Hi</font>\r\n\r\n";
    SubtitleTrack st;
    subs_init(&st);
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 1);
    assert(strcmp(st.cues[0].text, "Hi") == 0);
    assert(st.cues[0].start == 1.0 && st.cues[0].end == 3.0);
    subs_clear(&st);

    /* 7. arabic_shape_line_utf8() on non-Arabic 4-byte emojis truncates safely without splitting UTF-8 */
    char tiny_buf[6];
    assert(arabic_shape_line_utf8("🎬🎬🎬", tiny_buf, sizeof(tiny_buf)) == 0);
    assert(is_valid_utf8_str(tiny_buf) == 1);
    assert(strlen(tiny_buf) == 4);

    printf("  PASS: v1.0.0 stream scoring, season bounds, 4-byte fuzzy/truncation, and subtitle tag/ts regression tests\n");
}

static void test_v101_webos_luna_subscribe_and_seek(void) {
    VideoStatus st;

    /* 1. sourceInfo direct duration AND nested programInfo[0].duration */
    video_test_reset_session(1, VIDEO_STATE_LOADING, 0.0, 0.0);
    video_test_apply_subscribe_json("{\"sourceInfo\":{\"duration\":3311000}}");
    video_get_status(&st);
    assert(st.duration_sec == 3311.0);

    video_test_reset_session(1, VIDEO_STATE_LOADING, 0.0, 0.0);
    video_test_apply_subscribe_json("{\"sourceInfo\":{\"numPrograms\":1,\"programInfo\":[{\"duration\":4200000}]}}");
    video_get_status(&st);
    assert(st.duration_sec == 4200.0);

    /* 2. Nested AND flat currentTime payloads */
    video_test_apply_subscribe_json("{\"currentTime\":{\"currentTime\":578000}}");
    video_get_status(&st);
    assert(st.current_sec == 578.0);

    video_test_apply_subscribe_json("{\"currentTime\":612000}");
    video_get_status(&st);
    assert(st.current_sec == 612.0);

    /* 3. videoInfo width/height */
    video_test_apply_subscribe_json("{\"videoInfo\":{\"width\":1920,\"height\":1080}}");
    video_get_status(&st);
    assert(st.video_w == 1920 && st.video_h == 1080);

    /* 4. {"seekDone":{}} clears VIDEO_STATE_SEEKING cleanly */
    video_test_reset_session(1, VIDEO_STATE_PLAYING, 100.0, 3311.0);
    video_test_set_seeking(500.0, 2000);
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_SEEKING);
    video_test_apply_subscribe_json("{\"seekDone\":{}}");
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_PLAYING && st.playing == 1);

    /* 5. {"playing":{}} clears VIDEO_STATE_SEEKING even if seekDone was missed */
    video_test_reset_session(1, VIDEO_STATE_PLAYING, 100.0, 3311.0);
    video_test_set_seeking(800.0, 2000);
    video_test_apply_subscribe_json("{\"playing\":{}}");
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_PLAYING && st.playing == 1);

    /* 6. Expired seek guard auto-clears VIDEO_STATE_SEEKING even with no seekDone/playing */
    video_test_reset_session(1, VIDEO_STATE_PLAYING, 100.0, 3311.0);
    video_test_set_seeking(900.0, -10);
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_PLAYING && st.playing == 1);

    printf("  PASS: v1.0.1 webOS Luna nested JSON (sourceInfo/programInfo/currentTime) and seekDone/playing recovery\n");
}

#include "../src/ui_fx.h"

static void fill_solid_rgba(unsigned char *buf, int w, int h,
                            unsigned char r, unsigned char g, unsigned char b) {
    for (int i = 0; i < w * h; i++) {
        buf[i * 4 + 0] = r;
        buf[i * 4 + 1] = g;
        buf[i * 4 + 2] = b;
        buf[i * 4 + 3] = 255;
    }
}

static void test_origin_ui_fx_and_unfold(void) {
    /* 1. ui_palette_from_rgba() extracts expected hue for solid red / blue / gold buffers */
    const int pw = 64, ph = 64;
    unsigned char *buf = (unsigned char *)malloc((size_t)pw * (size_t)ph * 4);
    assert(buf != NULL);

    fill_solid_rgba(buf, pw, ph, 230, 30, 30); /* Red */
    uint32_t c_red = ui_palette_from_rgba(buf, pw, ph);
    int rr = (int)((c_red >> 16) & 0xFFu), rg = (int)((c_red >> 8) & 0xFFu), rb = (int)(c_red & 0xFFu);
    assert(rr > rg + 60 && rr > rb + 60);

    fill_solid_rgba(buf, pw, ph, 28, 70, 235); /* Blue */
    uint32_t c_blue = ui_palette_from_rgba(buf, pw, ph);
    int br = (int)((c_blue >> 16) & 0xFFu), bg = (int)((c_blue >> 8) & 0xFFu), bb = (int)(c_blue & 0xFFu);
    assert(bb > br + 60 && bb > bg + 40);

    fill_solid_rgba(buf, pw, ph, 235, 190, 24); /* Gold */
    uint32_t c_gold = ui_palette_from_rgba(buf, pw, ph);
    int gr = (int)((c_gold >> 16) & 0xFFu), gg = (int)((c_gold >> 8) & 0xFFu), gb = (int)(c_gold & 0xFFu);
    assert(gr > gb + 60 && gg > gb + 40 && gr >= gg);

    /* Fallback on pure black or NULL */
    fill_solid_rgba(buf, pw, ph, 2, 2, 2);
    assert(ui_palette_from_rgba(buf, pw, ph) == UI_ACCENT_FALLBACK_RGB);
    assert(ui_palette_from_rgba(NULL, 0, 0) == UI_ACCENT_FALLBACK_RGB);

    /* 2. ui_fx_make_frost_rgba() produces valid blurred 96x54 output without OOB/ASan errors */
    for (int y = 0; y < ph; y++) {
        for (int x = 0; x < pw; x++) {
            unsigned char *p = buf + ((size_t)y * (size_t)pw + (size_t)x) * 4;
            p[0] = (x < pw / 2) ? 240 : 20;
            p[1] = (y < ph / 2) ? 180 : 40;
            p[2] = 100;
            p[3] = 255;
        }
    }
    unsigned char *frost = ui_fx_make_frost_rgba(buf, pw, ph);
    assert(frost != NULL);
    /* Verify center pixel blends left (240) and right (20) smoothly due to 2-pass box blur */
    const unsigned char *mid_px = frost + ((size_t)(UI_FROST_H / 2) * (size_t)UI_FROST_W + (size_t)(UI_FROST_W / 2)) * 4;
    assert(mid_px[0] > 60 && mid_px[0] < 200);
    assert(mid_px[3] == 255);
    free(frost);

    /* Tiny 1x1 edge-case input must not OOB */
    unsigned char one[4] = { 120, 80, 200, 255 };
    unsigned char *frost1 = ui_fx_make_frost_rgba(one, 1, 1);
    assert(frost1 != NULL && frost1[0] == 120 && frost1[1] == 80 && frost1[2] == 200 && frost1[3] == 255);
    free(frost1);
    free(buf);

    /* 3. UiTween reaches exact targets under UI_EASE_EMPH and UI_EASE_ROW (+ adaptive rapid-press switch) */
    UiTween tw;
    ui_tween_set(&tw, 0.0f);
    ui_tween_to(&tw, 100.0f, 0.41f, UI_EASE_EMPH);
    assert(tw.on == 1 && tw.ease == UI_EASE_EMPH);
    for (int i = 0; i < 60; i++) ui_tween_tick(&tw, 0.016f);
    assert(tw.on == 0 && fabsf(tw.v - 100.0f) < 1e-5f);

    ui_tween_to(&tw, 250.0f, 0.28f, UI_EASE_ROW);
    assert(tw.on == 1 && tw.ease == UI_EASE_ROW);
    ui_tween_tick(&tw, 0.05f);
    assert(tw.on == 1 && tw.v > 100.0f && tw.v < 250.0f);
    /* Mid-flight interruption switches to UI_EASE_OUT for rapid-press fluidity */
    ui_tween_to(&tw, 400.0f, 0.28f, UI_EASE_ROW);
    assert(tw.on == 1 && tw.ease == UI_EASE_OUT);
    for (int i = 0; i < 60; i++) ui_tween_tick(&tw, 0.016f);
    assert(tw.on == 0 && fabsf(tw.v - 400.0f) < 1e-5f);

    /* 4. Zero-jitter invariant: u(k) + u(k+1) == 1.0f for any fc.v in [k, k+1] when uk.v == 1.0f */
    for (int k = 0; k < 5; k++) {
        for (int step = 0; step <= 20; step++) {
            float fc = (float)k + (float)step / 20.0f;
            float uk = ui_unfold_open_factor(k, fc, 1.0f);
            float uk1 = ui_unfold_open_factor(k + 1, fc, 1.0f);
            assert(fabsf((uk + uk1) - 1.0f) < 1e-5f);
            if (k > 0) assert(ui_unfold_open_factor(k - 1, fc, 1.0f) == 0.0f);
            assert(ui_unfold_open_factor(k + 2, fc, 1.0f) == 0.0f);
        }
    }
    /* Verify neighbor card 3 stays at exact same X across transition fc: 0.0 -> 1.0 (zero jitter) */
    HuiModel um;
    memset(&um, 0, sizeof(um));
    um.home_row_count = 1;
    um.home_stage_row = 0;
    um.home_rows[0].count = 6;
    um.home_row_uk[0] = 1.0f;
    um.home_row_fc[0] = 0.0f;
    SDL_Rect n3_start = hui_unfold_card_rect(&um, 0, 3);
    um.home_row_fc[0] = 0.37f;
    SDL_Rect n3_mid = hui_unfold_card_rect(&um, 0, 3);
    um.home_row_fc[0] = 1.0f;
    SDL_Rect n3_end = hui_unfold_card_rect(&um, 0, 3);
    assert(n3_start.x == n3_mid.x && n3_mid.x == n3_end.x);

    /* 5. Pointer tremor filter: blocks jitter within 350ms / < 32px, wakes at >= 32px */
    UiPtr ptr;
    ui_ptr_init(&ptr);
    ui_ptr_on_arrow_key(&ptr, 1000);
    assert(ptr.active == 0);
    /* Motion inside 350ms window is blocked even if large */
    assert(ui_ptr_on_motion(&ptr, 500, 500, 1200, 0) == 0);
    assert(ptr.active == 0);
    /* First motion after 350ms sets anchor and still stays blocked */
    assert(ui_ptr_on_motion(&ptr, 500, 500, 1360, 0) == 0);
    /* Tremor < 32px from anchor stays blocked */
    assert(ui_ptr_on_motion(&ptr, 520, 510, 1400, 0) == 0);
    assert(ptr.active == 0);
    /* Genuine travel >= 32px wakes pointer mode */
    assert(ui_ptr_on_motion(&ptr, 535, 500, 1420, 0) == 1);
    assert(ptr.active == 1);
    /* Click / OK dedupe within 150ms */
    assert(ui_ptr_dedupe_event(&ptr, 1, 2000) == 1);
    assert(ui_ptr_dedupe_event(&ptr, 0, 2080) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 2200) == 1);
    /* Timeline click marks last_btn_ms directly and still blocks paired OK within 150ms */
    ptr.last_btn_ms = 2500;
    ptr.last_ok_ms = 0;
    assert(ui_ptr_dedupe_event(&ptr, 0, 2580) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 2660) == 1);
    /* Wheel rate limit (70ms) */
    assert(ui_ptr_wheel_allow(&ptr, 3000) == 1);
    assert(ui_ptr_wheel_allow(&ptr, 3040) == 0);
    assert(ui_ptr_wheel_allow(&ptr, 3080) == 1);
    /* Player exception never suppresses motion even right after arrow key */
    ui_ptr_on_arrow_key(&ptr, 4000);
    assert(ui_ptr_on_motion(&ptr, 200, 880, 4050, 1) == 1);

    printf("  PASS: Origin ui_fx (HSL palette, 96x54 frost blur, UiTween curves, Unfold zero-jitter, UiPtr tremor filter)\n");
}

#include "../src/http.h"
#ifndef CINEMANA_HTTP_LINKED
#include "../src/http.c"
#endif

static void test_v110_liquid_glass_and_pipeline(void) {
    /* 1. Timeline click vs Magic Remote paired OK dedupe (150ms window) */
    UiPtr ptr;
    ui_ptr_init(&ptr);
    ptr.last_btn_ms = 5000;
    assert(ui_ptr_dedupe_event(&ptr, 0, 5050) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 5149) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 5150) == 1);
    assert(ui_ptr_dedupe_event(&ptr, 1, 5200) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 1, 5350) == 1);

    /* 2. PlayerUiModel.accent_rgb field contract */
    PlayerUiModel pm;
    memset(&pm, 0, sizeof(pm));
    assert(pm.accent_rgb == 0);
    pm.accent_rgb = 0x3A86FFu;
    assert(pm.accent_rgb == 0x3A86FFu);

    /* 3. HuiCardView.tex_alpha field contract (0 defaults to 255 in renderer) */
    HuiCardView cv;
    memset(&cv, 0, sizeof(cv));
    assert(cv.tex_alpha == 0);
    cv.tex_alpha = 180;
    assert(cv.tex_alpha == 180);

    /* 4. ui_fx_draw_vscrim linkage + NULL-renderer safety */
    ui_fx_draw_vscrim(NULL, (SDL_Rect){ 0, 0, 1920, 360 }, (SDL_Color){ 14, 15, 20, 255 }, 0);
    ui_fx_draw_vscrim(NULL, (SDL_Rect){ 0, 0, 1920, 360 }, (SDL_Color){ 14, 15, 20, 255 }, 1);

    /* 5. http_begin_shutdown() linkage + safe pre-init invocation */
    http_begin_shutdown();
    http_global_cleanup();

    printf("  PASS: v1.1.0 Liquid Glass & Shutdown (timeline/OK dedupe, accent_rgb, tex_alpha, ui_fx_draw_vscrim, http_begin_shutdown)\n");
}

static void test_v112_banner_keys_and_visible_range(void) {
    /* 1. catalog_parse_item extracts alternate banner keys and normalizes // and / URLs */
    {
        cJSON *o1 = cJSON_Parse("{\"nb\":\"501\",\"ar_title\":\"فيلم 1\",\"bannerObjUrl\":\"//cdn.shabakaty.com/b1.jpg\"}");
        assert(o1 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o1, 1, &it) == 1);
        assert(strcmp(it.poster_url, "https://cdn.shabakaty.com/b1.jpg") == 0);
        cJSON_Delete(o1);
    }
    {
        cJSON *o2 = cJSON_Parse("{\"id\":\"502\",\"title\":\"Banner 2\",\"bannerImg\":\"/uploads/b2.webp\"}");
        assert(o2 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o2, 1, &it) == 1);
        assert(strcmp(it.poster_url, "https://cinemana.shabakaty.com/uploads/b2.webp") == 0);
        cJSON_Delete(o2);
    }
    {
        cJSON *o3 = cJSON_Parse("{\"video_id\":\"503\",\"en_title\":\"Nested\",\"banner\":{\"url\":\"//img.test/n3.jpg\"}}");
        assert(o3 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o3, 1, &it) == 1);
        assert(strcmp(it.poster_url, "https://img.test/n3.jpg") == 0);
        cJSON_Delete(o3);
    }
    {
        cJSON *o4 = cJSON_Parse("{\"id\":504,\"title\":\"Video Nested\",\"video\":{\"imgMediumThumbObjUrl\":\"/m/p4.jpg\"}}");
        assert(o4 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o4, 2, &it) == 1);
        assert(strcmp(it.poster_url, "https://cinemana.shabakaty.com/m/p4.jpg") == 0);
        cJSON_Delete(o4);
    }

    /* 2. Compact row visible range for scroll_x = 152, col = 5, count = 11 covers 0..10 */
    {
        float scroll_x = 152.0f;
        int col = 5;
        int count = 11;
        int pitch = UF_CW + UF_CGAP;
        int vlo = (int)floorf(scroll_x / (float)pitch) - 1;
        int vhi = (int)ceilf((scroll_x + 1824.0f) / (float)pitch) + 1;
        if (col - 1 < vlo) vlo = col - 1;
        if (col + 2 > vhi) vhi = col + 2;
        if (vlo < 0) vlo = 0;
        if (vhi >= count) vhi = count - 1;
        assert(vlo == 0);
        assert(vhi == 10);

        /* Verify against actual hui_unfold_card_rect() layout for a compact row */
        HuiModel hm;
        memset(&hm, 0, sizeof(hm));
        HuiCardView items[11];
        memset(items, 0, sizeof(items));
        hm.home_row_count = 2;
        hm.home_stage_row = 0;
        hm.home_rows[1].items = items;
        hm.home_rows[1].count = count;
        hm.home_row_uk[1] = 0.0f;
        hm.home_row_fc[1] = (float)col;
        hm.home_row_scroll[1] = scroll_x;
        for (int c = 0; c < count; c++) {
            SDL_Rect cr = hui_unfold_card_rect(&hm, 1, c);
            if (cr.x + cr.w >= 48 && cr.x <= 1872) {
                assert(c >= vlo && c <= vhi);
            }
        }
    }

    printf("  PASS: v1.1.2 Banner Keys, URL Normalization & Compact Row Visible Range (0..10)\n");
}

#include "../src/util.h"
#include "../src/poster_cache.h"

static void test_v120_console_mode_and_optimizations(void) {
    /* 1. util.c FNV-1a, trim, cpu cores, and atomic file I/O round-trip */
    assert(util_fnv1a_64("hello") != util_fnv1a_64("world"));
    assert(util_fnv1a_64("abc") == util_fnv1a_64_bytes("abc", 3, 14695981039346656037ULL));
    assert(util_cpu_cores() >= 1);
    char tbuf[32] = "  \t cinemana \r\n ";
    util_trim_ascii(tbuf);
    assert(strcmp(tbuf, "cinemana") == 0);
    const char *utmp = "/tmp/cinemana-v120-util-test.txt";
    unlink(utmp);
    assert(util_atomic_write_file(utmp, "v1.2.0-ok", 9, 0) == 1);
    size_t rlen = 0;
    char *rtxt = util_read_file_text(utmp, 1024, &rlen);
    assert(rtxt != NULL && rlen == 9 && strcmp(rtxt, "v1.2.0-ok") == 0);
    free(rtxt);
    unlink(utmp);

    /* 2. Async progress writer: generation bump, unchanged-second skip, sync flush & reload */
    const char *ppath = "/tmp/cinemana-v120-async-prog.json";
    unlink(ppath);
    progress_init(ppath);
    uint32_t g0 = progress_generation();
    progress_save_meta("vid900", "Async Test", "https://img/a.jpg", "2026", 1, 120.2, 1000.0);
    uint32_t g1 = progress_generation();
    assert(g1 > g0);
    /* Same integer second & metadata must skip redundant write/bump */
    progress_save_meta("vid900", "Async Test", "https://img/a.jpg", "2026", 1, 120.8, 1000.0);
    assert(progress_generation() == g1);
    progress_flush_sync();
    progress_init(ppath);
    ProgressEntry pe;
    assert(progress_get("vid900", &pe) == 1);
    assert(pe.percent == 12);
    progress_shutdown();
    unlink(ppath);

    /* 3. Pre-normalized fuzzy search & rolling 3-row bounded Damerau-Levenshtein */
    const uint32_t cp_a[6] = { 'b', 'a', 't', 'm', 'a', 'n' };
    const uint32_t cp_b[6] = { 'b', 'a', 't', 'a', 'm', 'n' }; /* adjacent swap m<->a: dist = 1 */
    const uint32_t cp_c[10] = { 'v', 'e', 'r', 'y', 'l', 'o', 'n', 'g', 's', 't' };
    assert(fuzzy_damerau_levenshtein(cp_a, 6, cp_b, 6) == 1);
    assert(fuzzy_damerau_levenshtein_bounded(cp_a, 6, cp_b, 6, 2) == 1);
    assert(fuzzy_damerau_levenshtein_bounded(cp_a, 6, cp_c, 10, 2) > 2);
    FuzzyQuery fq;
    fuzzy_prepare_query("باتمان", &fq);
    assert(fq.norm_len > 0);
    assert(fuzzy_match_score_prenorm(&fq, "فيلم باتمان الجديد") == fuzzy_match_score("باتمان", "فيلم باتمان الجديد"));
    assert(fuzzy_match_score_prenorm(&fq, "باتمان") >= 1000);

    /* 4. Subtitle String Arena + active-cue hash window cache */
    SubtitleTrack st;
    subs_init(&st);
    const char *srt =
        "1\n00:00:02,000 --> 00:00:05,000\nمرحباً بالعالم\n\n"
        "2\n00:00:08,000 --> 00:00:11,000\nالسطر الثاني\n";
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 2);
    assert(st.arena != NULL);
    uint64_t h_gap0 = subs_active_hash(&st, 0.5);
    uint64_t h_cue1a = subs_active_hash(&st, 2.5);
    uint64_t h_cue1b = subs_active_hash(&st, 4.5);
    uint64_t h_gap1 = subs_active_hash(&st, 6.0);
    uint64_t h_cue2 = subs_active_hash(&st, 9.0);
    assert(h_gap0 == 0 && h_gap1 == 0);
    assert(h_cue1a != 0 && h_cue1a == h_cue1b);
    assert(h_cue2 != 0 && h_cue2 != h_cue1a);
    subs_clear(&st);

    /* 5. SeriesDetailState cached active-season episode index array */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    for (int i = 0; i < 6; i++) {
        CatalogItem ep;
        memset(&ep, 0, sizeof(ep));
        snprintf(ep.id, sizeof(ep.id), "ep%d", i);
        ep.season_num = (i < 3) ? 1 : 2;
        ep.episode_num = (i < 3) ? (3 - i) : (6 - i);
        catalog_list_push_dedup(&sd.episodes, &ep);
    }
    series_detail_rebuild_seasons(&sd);
    const int *cidx = NULL;
    int cn = series_detail_get_cached_episodes(&sd, &cidx);
    assert(cn == 3 && cidx != NULL);
    assert(sd.episodes.items[cidx[0]].episode_num == 1);
    assert(sd.episodes.items[cidx[2]].episode_num == 3);
    sd.active_season_idx = 1;
    cn = series_detail_get_cached_episodes(&sd, &cidx);
    assert(cn == 3 && sd.episodes.items[cidx[0]].season_num == 2);
    catalog_list_free(&sd.episodes);

    /* 6. ui_fx 128-entry Bezier LUTs, ui_ambient_tick convergence, and unified icons/scrim */
    assert(ui_ease_eval(UI_EASE_EMPH, 0.0f) == 0.0f);
    assert(ui_ease_eval(UI_EASE_EMPH, 1.0f) == 1.0f);
    assert(ui_ease_eval(UI_EASE_ROW, 0.5f) > 0.7f && ui_ease_eval(UI_EASE_ROW, 0.5f) < 0.99f);
    UiAmbient amb = {0};
    ui_ambient_set_target(&amb, 0xFF4B33u);
    assert(ui_ambient_tick(&amb, 0.016f) == 0); /* already at initial target */
    ui_ambient_set_target(&amb, 0x2080FFu);
    assert(ui_ambient_tick(&amb, 0.016f) == 1); /* moving toward new target */
    for (int k = 0; k < 200; k++) ui_ambient_tick(&amb, 0.05f);
    assert(ui_ambient_tick(&amb, 0.05f) == 0); /* settled */
    ui_fx_draw_rounded_bottom_scrim(NULL, (SDL_Rect){ 0, 0, 240, 360 }, 16, 120, (SDL_Color){ 12, 13, 18, 232 });
    ui_fx_draw_icon(NULL, UI_ICON_STAR, 100, 100, 24, (SDL_Color){ 255, 255, 255, 255 });

    /* 7. Fixed-point 16.16 poster downscale + baked AA rounded corners + .cimg disk cache round-trip */
    unsigned char *src = (unsigned char *)malloc(480u * 720u * 4u);
    assert(src != NULL);
    for (size_t i = 0; i < 480u * 720u; i++) {
        src[i * 4 + 0] = 60;
        src[i * 4 + 1] = 140;
        src[i * 4 + 2] = 220;
        src[i * 4 + 3] = 255;
    }
    unsigned char *thumb = poster_downscale_rgba_fp(src, 480, 720, POSTER_W, POSTER_H);
    free(src);
    assert(thumb != NULL);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 0] == 60);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 1] == 140);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 2] == 220);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 3] == 255);

    unsigned char *frost = ui_fx_make_frost_rgba(thumb, POSTER_W, POSTER_H);
    assert(frost != NULL);
    poster_bake_rounded_alpha(thumb, POSTER_W, POSTER_H, POSTER_CORNER_RAD);
    /* Outer corner pixel (0,0) must be fully transparent; center must remain opaque */
    assert(thumb[3] == 0);
    assert(thumb[((POSTER_H - 1) * POSTER_W + (POSTER_W - 1)) * 4 + 3] == 0);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 3] == 255);

    const char *cpath = "/tmp/cinemana-v120-test.cimg";
    unlink(cpath);
    assert(poster_cimg_write_file(cpath, thumb, POSTER_W, POSTER_H, frost, 0x3C8CDCu) == 1);
    unsigned char *rthumb = NULL, *rfrost = NULL;
    int rw = 0, rh = 0;
    uint32_t racc = 0;
    assert(poster_cimg_read_file(cpath, &rthumb, &rw, &rh, &rfrost, &racc) == 1);
    assert(rw == POSTER_W && rh == POSTER_H && racc == 0x3C8CDCu);
    assert(rthumb != NULL && rfrost != NULL);
    assert(memcmp(thumb, rthumb, (size_t)POSTER_W * (size_t)POSTER_H * 4u) == 0);
    assert(memcmp(frost, rfrost, (size_t)UI_FROST_W * (size_t)UI_FROST_H * 4u) == 0);
    free(thumb);
    free(frost);
    free(rthumb);
    free(rfrost);
    unlink(cpath);

    printf("  PASS: v1.2.0 Console Mode (util, async progress, prenorm fuzzy, sub arena+hash, Bezier LUT, FP16.16 downscale, baked corners, .cimg)\n");
}

static void test_v130_categories_sort_and_rtl(void) {
    /* 1. Home parity & browse capacity limits */
    assert(MAX_HOME_GROUPS >= 24);
    assert(MAX_BROWSE_CATS >= 32);
    assert(HUI_MAX_HOME_ROWS >= 32);
    assert(COLLECTION_MODE_CATEGORY == 4);

    /* 2. Server-side sortParam strings & Arabic dropdown/pill labels */
    assert(SORT_MODE_COUNT == 7);
    assert(strcmp(catalog_sort_param(SORT_ADDED_DESC),   "desc") == 0);
    assert(strcmp(catalog_sort_param(SORT_RELEASE_DESC), "r_desc") == 0);
    assert(strcmp(catalog_sort_param(SORT_RELEASE_ASC),  "r_asc") == 0);
    assert(strcmp(catalog_sort_param(SORT_STARS_DESC),   "stars_desc") == 0);
    assert(strcmp(catalog_sort_param(SORT_VIEWS_DESC),   "views_desc") == 0);
    assert(strcmp(catalog_sort_param(SORT_AR_TITLE_ASC), "ar_title_asc") == 0);
    assert(strcmp(catalog_sort_param(SORT_EN_TITLE_ASC), "en_title_asc") == 0);
    assert(strcmp(catalog_sort_param((CatalogSortMode)99), "desc") == 0);
    for (int i = 0; i < SORT_MODE_COUNT; i++) {
        assert(catalog_sort_label_ar((CatalogSortMode)i)[0] != '\0');
        assert(catalog_sort_short_label_ar((CatalogSortMode)i)[0] != '\0');
    }

    /* 3. catalog_parse_categories(): nb/id, arTitle/enTitle fallbacks, skip invalid & duplicates */
    const char *cats_json =
        "["
        "{\"nb\": 1, \"arTitle\": \"أكشن\", \"enTitle\": \"Action\"},"
        "{\"nb\": \"2\", \"enTitle\": \"Comedy\"},"
        "{\"id\": 3, \"ar_title\": \"دراما\"},"
        "{\"nb\": 1, \"arTitle\": \"مكرر\"},"
        "{\"nb\": \"\", \"arTitle\": \"بدون معرف\"},"
        "{\"nb\": 9, \"arTitle\": \"   \"},"
        "{\"nb\": 4, \"title\": \"رعب\"}"
        "]";
    cJSON *croot = cJSON_Parse(cats_json);
    assert(croot != NULL);
    CatalogCategory cats[8];
    int ccnt = catalog_parse_categories(croot, cats, 8);
    cJSON_Delete(croot);
    assert(ccnt == 4);
    assert(strcmp(cats[0].id, "1") == 0 && strcmp(cats[0].title, "أكشن") == 0);
    assert(strcmp(cats[1].id, "2") == 0 && strcmp(cats[1].title, "Comedy") == 0);
    assert(strcmp(cats[2].id, "3") == 0 && strcmp(cats[2].title, "دراما") == 0);
    assert(strcmp(cats[3].id, "4") == 0 && strcmp(cats[3].title, "رعب") == 0);

    /* Wrapper { "data": [...] } fallback */
    cJSON *wroot = cJSON_Parse("{\"data\":[{\"nb\":7,\"arTitle\":\"خيال علمي\"}]}");
    assert(wroot != NULL);
    assert(catalog_parse_categories(wroot, cats, 8) == 1);
    assert(strcmp(cats[0].id, "7") == 0 && strcmp(cats[0].title, "خيال علمي") == 0);
    cJSON_Delete(wroot);

    /* 4. View All RTL Back (right), Sort Button (left), and Sort Dropdown safe bounds */
    SDL_Rect back_r = hui_grid_back_rect();
    SDL_Rect sort_r = hui_grid_sort_rect();
    assert(back_r.x > 1600 && back_r.w == 176 && back_r.h == 68);
    assert(sort_r.x == 48 && sort_r.w == 300 && sort_r.h == 68);

    SDL_Rect dd_top = hui_sort_dropdown_rect(sort_r);
    assert(dd_top.x >= 48 && dd_top.x <= 1532);
    assert(dd_top.w == 340 && dd_top.h == 452);
    assert(dd_top.y == sort_r.y + sort_r.h + 10);
    assert(hui_hit_test_sort_dropdown(sort_r, dd_top.x + 50, dd_top.y + 20) == 0);
    assert(hui_hit_test_sort_dropdown(sort_r, dd_top.x + 50, dd_top.y + dd_top.h - 20) == SORT_MODE_COUNT - 1);
    assert(hui_hit_test_sort_dropdown(sort_r, dd_top.x + dd_top.w + 50, dd_top.y + 20) == -1);

    /* Anchor near bottom-right: clamps X <= 1532 and flips Y above anchor */
    SDL_Rect low_anchor = { 1700, 820, 240, 120 };
    SDL_Rect dd_low = hui_sort_dropdown_rect(low_anchor);
    assert(dd_low.x >= 48 && dd_low.x <= 1532);
    assert(dd_low.y + dd_low.h <= low_anchor.y);
    assert(dd_low.y >= 104);

    /* 5. RTL 5-Column Grid hit-test: col 0 on the right (x > 1500), col 4 on the left (x == 48) */
    HuiModel gm;
    memset(&gm, 0, sizeof(gm));
    gm.grid_count = 5;
    gm.grid_scroll_y = 0.0f;
    assert(hui_hit_test_browse_grid(&gm, 1560, 240) == 0);
    assert(hui_hit_test_browse_grid(&gm, 60,   240) == 4);

    /* 6. RTL Detail Episodes (4-col) & Similar Titles hit-test */
    gm.sd_series.kind = 2;
    gm.sd_season_count = 1;
    gm.sd_episode_count = 4;
    gm.sd_scroll_y = 0.0f;
    assert(hui_hit_test_sd_episodes(&gm, 1700, 690) == 0);
    assert(hui_hit_test_sd_episodes(&gm, 200,  690) == 3);

    gm.sd_series.kind = 1;
    gm.sd_season_count = 0;
    gm.sd_episode_count = 0;
    gm.sd_rec_count = 3;
    gm.sd_rec_scroll_x = 0.0f;
    assert(hui_hit_test_sd_recs(&gm, 1700, 660) == 0);
    assert(hui_hit_test_sd_recs(&gm, 1450, 660) == 1);

    /* 7. Unfold category row: single merged View All + Sort tile at index count (no separate count + 1 slot) */
    HuiModel um;
    memset(&um, 0, sizeof(um));
    um.home_row_count = 1;
    um.home_stage_row = 0;
    um.home_rows[0].count = 1;
    um.home_rows[0].has_more = 1;
    um.home_rows[0].has_sort = 1;
    um.home_rows[0].sort_label = "الأحدث";
    um.home_row_uk[0] = 1.0f;
    um.home_row_fc[0] = 0.0f;
    SDL_Rect r_more = hui_unfold_card_rect(&um, 0, 1);
    SDL_Rect r_none = hui_unfold_card_rect(&um, 0, 2);
    assert(r_more.w == UF_SW && r_more.h == UF_SH);
    assert(r_none.w == 0 && r_none.h == 0);
    int hr = -1, hc = -1;
    assert(hui_hit_test_home_row_card(&um, r_more.x + 20, r_more.y + 40, &hr, &hc) == 1);
    assert(hr == 0 && hc == 1);
    /* Expanded merged tile exposes distinct RTL View All (right) & Sort (left) button rects */
    um.home_row_fc[0] = 1.0f;
    SDL_Rect r_exp = hui_unfold_card_rect(&um, 0, 1);
    assert(r_exp.w == UF_UW && r_exp.h == UF_SH);
    SDL_Rect b_all  = hui_unfold_merged_viewall_rect(r_exp);
    SDL_Rect b_sort = hui_unfold_merged_sort_rect(r_exp);
    assert(b_all.w > 0 && b_sort.w > 0 && b_sort.x + b_sort.w < b_all.x);
    assert(b_sort.x >= r_exp.x && b_all.x + b_all.w <= r_exp.x + r_exp.w);

    printf("  PASS: v1.3.1 categories, sortParam v5.3.3, Sort Dropdown safe bounds, merged View All+Sort tile, and RTL grids\n");
}

int main(void) {
    printf("Running native C unit tests (ASan + UBSan)...\n");
    test_arabic_shaping();
    test_cp1256_and_ttf_glyphs();
    test_progress_persistence();
    test_player_ui_layout_and_scroll();
    test_continue_watching_and_fuzzy_search();
    test_growable_catalog_and_seasons();
    test_subtitle_millisecond_parsing();
    test_settings_persistence_and_sanitize();
    test_phase1_api_parsers();
    test_phase2_player_controls_and_cross_season();
    test_phase3_discovery_and_nav();
    test_search_bilingual_and_stable_sort();
    test_subtitle_sanitize_and_glyph_guard();
    test_sidebar_no_categories();
    test_v046_hardening_and_edge_cases();
    test_v046_player_and_stream_hardening();
    test_v100_regression_fixes();
    test_v101_webos_luna_subscribe_and_seek();
    test_origin_ui_fx_and_unfold();
    test_v110_liquid_glass_and_pipeline();
    test_v112_banner_keys_and_visible_range();
    test_v120_console_mode_and_optimizations();
    test_v130_categories_sort_and_rtl();
    printf("All native C unit tests passed cleanly.\n");
    return 0;
}
