#ifndef SECOND_SCREEN_PLATFORM_H
#define SECOND_SCREEN_PLATFORM_H
#include "probe.h"
#include "surface.h"
#include "availability.h"

typedef struct {
    uint32_t instance, service, display, resource[3], element;
    uint32_t width, height, pitch, upload_rows, front;
    uint32_t viewport_row;
    uint32_t viewport_verify_row;
    uint32_t display_width, display_height, x, y, callback_code;
    uint32_t mirror_source, source_width, source_height;
    uint32_t mode_checked_at[2];
    unsigned modes_checked;
    uint32_t notify_service, capture_index, queued_update, queued_index, queued_at, confirmed_frames;
    uint32_t *notify_code;
    volatile uint32_t *notify_word;
    uint32_t capture_at;
    int async_capture, capture_waiting;
    uint32_t last_command;
    uint8_t *dma_buffer;
    uint8_t *viewport_verify;
    const uint8_t *viewport_snapshot;
    int viewport_notifications;
    int viewport_direct;
    uint32_t viewport_memory[3], viewport_bus[3];
    unsigned viewport_checked, viewport_prepared;
    uint8_t *band_frame;
    unsigned band_stale[2], band_scan_phase;
    int band_initialised, band_writing;
    int failed, transport_failed, cleanup_failed, mirror_pending;
} SsOutput;

typedef struct {
    size_t bytes_checked;
    uint8_t expected, received;
    int mismatch;
} SsReadback;

typedef struct {
    unsigned created;
    uint32_t reply;
    int reply_received;
} SsMirrorAllocation;

typedef struct {
    uint32_t instance, service, pending_since, next_check;
    uint32_t width, height, refresh_hz;
    unsigned phase;
    int status,reset_pending;
    uint8_t hdmi0[24];
} SsMonitor;

typedef enum {
    SS_MODE_OK, SS_MODE_UNAVAILABLE, SS_MODE_UNSUPPORTED, SS_MODE_CLEANUP_FAILED
} SsModeResult;

int ss_native_probe(SsProbe *probe);
int ss_output_open(SsOutput *out, void *private_word);
int ss_output_open_confirmed(SsOutput *out, void *private_word);
int ss_output_open_routed(SsOutput *out, void *private_word);
int ss_output_open_viewport(SsOutput *out, void *private_word, unsigned width, unsigned height);
int ss_output_open_marker(SsOutput *out);
int ss_output_open_mirror(SsOutput *out, void *private_word, int async_capture);
int ss_output_mirror_allocate(SsOutput *out, uint32_t width, uint32_t height,
                              SsMirrorFormat format, SsMirrorAllocation *report);
int ss_output_mirror_pipeline(SsOutput *out, SsMirrorFormat *format, const SsMirrorOptions *options);
int ss_output_mirror_poll(SsOutput *out);
int ss_output_mirror_free(SsOutput *out);
int ss_output_mirror_capture(SsOutput *out);
int ss_output_mirror_commit(SsOutput *out);
int ss_output_mirror_frame(SsOutput *out);
int ss_output_present(SsOutput *out, const SsSurface *frame);
/* Copy one band or publish the completed frame. Returns -1 on error, 0 while uploading, 1 on publish. */
int ss_output_viewport_step(SsOutput *out, const SsSurface *frame);
int ss_output_snapshot_step(SsOutput *out, unsigned *capture_cs);
/* The caller supplies scratch space for out->upload_rows * out->pitch bytes. */
int ss_output_present_verified(SsOutput *out, const SsSurface *frame, uint8_t *scratch,
                               SsReadback *readback);
int ss_output_close(SsOutput *out);
int ss_monitor_poll(SsMonitor *monitor, void *private_word, uint32_t now, int confirmed_hdmi0);
int ss_monitor_close(SsMonitor *monitor);
SsModeResult ss_hdmi1_check_mode(SsMonitor *transport, void *private_word, SsHdmiMode *mode);
#endif
