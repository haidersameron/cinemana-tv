#ifndef CINEMANA_VIDEO_WEBOS_H
#define CINEMANA_VIDEO_WEBOS_H

#include <stdint.h>

typedef enum {
    VIDEO_STATE_IDLE = 0,
    VIDEO_STATE_LOADING,
    VIDEO_STATE_BUFFERING,
    VIDEO_STATE_PLAYING,
    VIDEO_STATE_PAUSED,
    VIDEO_STATE_SEEKING,
    VIDEO_STATE_SWITCHING_QUALITY,
    VIDEO_STATE_RECOVERING,
    VIDEO_STATE_COMPLETED,
    VIDEO_STATE_ERROR
} VideoState;

typedef struct {
    VideoState state;
    int active;
    int playing;
    int paused;
    int ended;
    int has_error;
    int simulated;
    double current_sec;
    double duration_sec;
    double play_rate;          /* 0.75 .. 2.0, default 1.0 */
    unsigned play_rate_err_seq;/* increments if Luna rejects setPlayRate */
    int scale_mode;            /* 0=Fit, 1=Zoom */
    int video_w;
    int video_h;
    long load_completed_ms;    /* ms from video_play_url() -> loadCompleted */
    long ttff_ms;              /* ms from video_play_url() -> playing */
    char error_msg[160];
    char status_label[96];
} VideoStatus;

const char *video_state_name(VideoState st);

int video_init(int display_w, int display_h, const char *app_id);
void video_shutdown(void);

/* Play a direct HTTPS MP4 URL, optionally resuming at resume_sec (>= 5.0s). */
int video_play_url(const char *url, double resume_sec);
int video_play_url_ex(const char *url, double resume_sec, VideoState initial_state);
void video_stop(void);
void video_toggle_pause(void);
void video_seek_relative(double delta_sec);
void video_seek_absolute(double target_sec);

/* Set playback rate (0.75, 1.0, 1.25, 1.5, 2.0). Returns 1 if dispatched/applied, 0 otherwise. */
int video_set_play_rate(double rate);

/* Set video viewport scaling mode (0=Fit, 1=Zoom) and apply immediately if playing. */
void video_set_scale_mode(int mode);

/* Lifecycle hooks for LG Home button / app backgrounding */
void video_pause_for_background(void);
void video_notify_foreground(void);

/* Apply deferred SDL exported-window geometry updates on the main thread. */
void video_poll_main_thread(void);

void video_get_status(VideoStatus *out);

#ifdef CINEMANA_HOST_TEST
void video_test_reset_session(int active, VideoState state, double current_sec, double duration_sec);
void video_test_set_seeking(double target_sec, int64_t guard_offset_ms);
void video_test_apply_subscribe_json(const char *json);
#endif

#endif
