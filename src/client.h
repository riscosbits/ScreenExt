#ifndef SECOND_SCREEN_CLIENT_H
#define SECOND_SCREEN_CLIENT_H
#include "availability.h"
#include "surface.h"

typedef struct {
    int claim, release, present, blank, viewport_step;
    uint32_t width, height, upload_rows;
} SsClient;

typedef struct {
    int release, frame, capture, commit, poll;
    uint32_t width, height, source_width, source_height;
    uint32_t capture_width, capture_height;
    uint32_t refresh_hz;
    SsMirrorFormat format;
    const volatile uint32_t *pollword;
} SsMirrorClient;

int ss_client_open(SsClient *client);
int ss_client_open_checked(SsClient *client);
int ss_client_open_viewport(SsClient *client);
int ss_client_open_sized_viewport(SsClient *client, unsigned width, unsigned height);
int ss_client_open_confirmed_viewport(SsClient *client, unsigned width, unsigned height);
int ss_client_availability(int *owner);
int ss_client_refresh_availability(int *owner);
int ss_client_present(const SsClient *client, const SsSurface *surface);
int ss_client_viewport_step(const SsClient *client, const SsSurface *surface);
int ss_client_blank(const SsClient *client);
int ss_client_close(SsClient *client);
const char *ss_client_open_mirror(SsMirrorClient *client);
const char *ss_client_open_mirror_split(SsMirrorClient *client);
const char *ss_client_open_mirror_pipeline(SsMirrorClient *client);
const char *ss_client_open_mirror_async(SsMirrorClient *client);
const char *ss_client_open_mirror_depth(SsMirrorClient *client, unsigned depth);
const char *ss_client_open_mirror_scaled(SsMirrorClient *client, const SsMirrorOptions *options);
const char *ss_client_set_hdmi1_mode(SsHdmiMode *mode);
const char *ss_client_mirror_frame(const SsMirrorClient *client);
const char *ss_client_mirror_capture(const SsMirrorClient *client);
const char *ss_client_mirror_commit(const SsMirrorClient *client);
const char *ss_client_mirror_poll(const SsMirrorClient *client, int *pending, unsigned *confirmed);
int ss_client_close_mirror(SsMirrorClient *client);

#endif
