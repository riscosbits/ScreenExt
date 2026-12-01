/* Test transport for use in RPCEmu. This never presents to hardware. */
#include "platform.h"
#include "kernel.h"
#include <string.h>

static SsHdmiMode timing = {1920, 1080, 60};

int ss_native_probe(SsProbe *probe)
{
    memset(probe, 0, sizeof(*probe));
    probe->count = 2;
    probe->first = SS_HDMI0;
    probe->second = SS_HDMI1;
    return 1;
}

int ss_output_open(SsOutput *out, void *private_word)
{
    (void)private_word;
    memset(out, 0, sizeof(*out));
    out->display = 1;
    out->width = 64;
    out->height = 36;
    out->pitch = 256;
    return 1;
}

int ss_output_open_confirmed(SsOutput *out, void *private_word)
{
    return ss_output_open(out, private_word);
}

int ss_output_open_routed(SsOutput *out, void *private_word)
{
    return ss_output_open(out, private_word);
}

int ss_output_open_viewport(SsOutput *out, void *private_word, unsigned width, unsigned height)
{
    if (!ss_output_open(out, private_word))
        return 0;
    if (width && height) {
        out->width = width;
        out->height = height;
        out->pitch = width * 4;
    }
    out->upload_rows = 4;
    return 1;
}

int ss_output_open_mirror(SsOutput *out, void *private_word, int async_capture)
{
    (void)private_word;
    memset(out, 0, sizeof(*out));
    out->async_capture = async_capture;
    out->display = 1;
    out->mirror_source = 2;
    out->source_width = 96;
    out->source_height = 54;
    out->display_width = 64;
    out->display_height = 36;
    return 1;
}

int ss_output_mirror_allocate(SsOutput *out, uint32_t width, uint32_t height,
                              SsMirrorFormat format, SsMirrorAllocation *report)
{
    (void)format;
    memset(report, 0, sizeof(*report));
    if (!out->mirror_source || width != out->source_width || height != out->source_height)
        return 0;
    out->width = width;
    out->height = height;
    out->resource[0] = 1;
    out->resource[1] = 2;
    report->created = 2;
    return 1;
}

int ss_output_mirror_pipeline(SsOutput *out, SsMirrorFormat *format, const SsMirrorOptions *options)
{
    SsRect capture = {0, 0, out->source_width, out->source_height};
    *format = options && options->depth == 16 ? SS_MIRROR_RGB565 : SS_MIRROR_ABGR8888;
    if (options && options->width &&
        !ss_fit(out->source_width, out->source_height, options->width, options->height, &capture))
        return 0;
    out->width = capture.width;
    out->height = capture.height;
    out->notify_service = 1;
    out->resource[0] = 1;
    out->resource[1] = 2;
    out->resource[2] = 3;
    return 1;
}

int ss_output_mirror_poll(SsOutput *out)
{
    if (!out->notify_service)
        return 0;
    if (out->capture_waiting) {
        out->capture_waiting = 0;
        out->mirror_pending = 1;
    }
    if (out->queued_update) {
        ++out->confirmed_frames;
        out->queued_update = 0;
    }
    return 1;
}

int ss_output_mirror_capture(SsOutput *out)
{
    if (!out->mirror_source || !out->resource[0] || !out->resource[1] || out->mirror_pending || out->capture_waiting)
        return 0;
    out->mirror_pending = !out->async_capture;
    out->capture_waiting = out->async_capture;
    return 1;
}

int ss_output_mirror_commit(SsOutput *out)
{
    if (!out->mirror_pending || out->queued_update)
        return 0;
    out->mirror_pending = 0;
    ++out->last_command;
    out->front ^= 1;
    if (out->notify_service)
        out->queued_update = 1;
    return 1;
}

int ss_output_mirror_frame(SsOutput *out)
{
    return ss_output_mirror_capture(out) && ss_output_mirror_commit(out);
}

int ss_monitor_poll(SsMonitor *monitor, void *private_word, uint32_t now, int confirmed_hdmi0)
{
    _kernel_swi_regs r = {{0}};
    char value[12];
    (void)private_word;
    (void)now;
    (void)confirmed_hdmi0;
    if (monitor->status == SS_MONITOR_CHECKING && !monitor->phase) {
        monitor->phase = 1;
        return SS_MONITOR_CHECKING;
    }
    monitor->phase = 0;
    r.r[0] = (int)"SecondScreenTest$Monitor";
    r.r[1] = (int)value;
    r.r[2] = sizeof(value)-1;
    if (!_kernel_swi(0x23, &r, &r) && r.r[2] == 3 && !memcmp(value,"off",3)) {
        monitor->status = SS_MONITOR_DISCONNECTED;
        return monitor->status;
    }
    monitor->width = timing.width;
    monitor->height = timing.height;
    monitor->refresh_hz = timing.refresh_hz;
    monitor->status = SS_MONITOR_READY;
    return monitor->status;
}

int ss_monitor_close(SsMonitor *monitor)
{
    memset(monitor,0,sizeof(*monitor));
    return 1;
}

SsModeResult ss_hdmi1_check_mode(SsMonitor *monitor, void *private_word, SsHdmiMode *mode)
{
    (void)private_word;
    ss_monitor_close(monitor);
    if ((mode->width && (mode->width != timing.width || mode->height != timing.height)) ||
        (mode->refresh_hz && mode->refresh_hz != timing.refresh_hz))
        return SS_MODE_UNSUPPORTED;
    *mode = timing;
    return SS_MODE_OK;
}

int ss_output_present(SsOutput *out, const SsSurface *frame)
{
    uint32_t check = 2166136261u, x, y;
    if (!out->display || !ss_surface_valid(frame) || frame->order != SS_RGB_BYTES)
        return 0;
    for (y = 0; y < frame->height; ++y) {
        const uint8_t *row = frame->pixels + y * frame->pitch;
        for (x = 0; x < frame->width; ++x) {
            check = (check ^ row[4 * x]) * 16777619u;
            check = (check ^ row[4 * x + 1]) * 16777619u;
            check = (check ^ row[4 * x + 2]) * 16777619u;
        }
    }
    out->last_command = check;
    out->front ^= 1;
    return 1;
}

int ss_output_viewport_step(SsOutput *out, const SsSurface *frame)
{
    if (out->viewport_row < out->height) {
        out->viewport_row += out->upload_rows;
        return 0;
    }
    out->viewport_row = 0;
    return ss_output_present(out, frame) ? 1 : -1;
}

int ss_output_snapshot_step(SsOutput *out, unsigned *capture_cs)
{
    (void)out;
    *capture_cs = 0;
    return -2;
}

int ss_output_close(SsOutput *out)
{
    memset(out, 0, sizeof(*out));
    return 1;
}
