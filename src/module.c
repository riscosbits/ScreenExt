#include "platform.h"
#include "modhead.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    SsOutput output;
    SsSurface staging;
    SsMonitor monitor;
    int owner, busy, cleanup_failed, confirmed_hdmi0, mirror;
} Workspace;

static Workspace workspace;

#ifdef SS_SWI_CHUNK
static _kernel_oserror unavailable = {0, "SecondScreen: HDMI1 is unavailable"};
static _kernel_oserror denied = {0, "SecondScreen: use an active Wimp task and claim HDMI1"};
static _kernel_oserror bad_frame = {0, "SecondScreen: invalid pixel buffer or pitch"};
static _kernel_oserror wrong_mode = {0, "SecondScreen: use the frame call for the current claim"};
static _kernel_oserror io_error = {0, "SecondScreen: display operation failed"};
static _kernel_oserror no_memory = {0, "SecondScreen: unable to allocate a frame"};
static _kernel_oserror mirror_memory = {0, "SecondScreen: unable to allocate two native-size mirror buffers"};
static _kernel_oserror mirror_settings = {0, "SecondScreen: could not start mirroring with the selected image settings"};
static _kernel_oserror bad_settings = {0, "SecondScreen: invalid mirror resolution or colour depth"};
static _kernel_oserror unsupported_mode = {0, "The Pi sets HDMI1's signal resolution and refresh rate at startup."};
static _kernel_oserror bad_init = {0, "SecondScreen: expected the optional hdmi0-confirmed parameter"};
#endif
static _kernel_oserror busy = {0, "SecondScreen: HDMI1 is already claimed or busy"};
static _kernel_oserror cleanup = {0, "SecondScreen: cleanup failed; restart RISC OS"};

static int release(Workspace *ws)
{
    if (ws->owner) {
        ws->busy = 1;
        ws->cleanup_failed = !ss_output_close(&ws->output);
        if (!ws->cleanup_failed)
            ws->output.failed = 0;
        free(ws->staging.pixels);
        ws->staging.pixels = NULL;
        ws->owner = 0;
        ws->mirror = 0;
        ws->busy = 0;
    }
    return !ws->cleanup_failed;
}

_kernel_oserror *module_init(const char *tail, int podule, void *pw)
{
    (void)pw;
    if (podule)
        return &busy;
    memset(&workspace, 0, sizeof(workspace));
#ifdef SS_SWI_CHUNK
    if (tail) {
        static const char confirmation[] = "hdmi0-confirmed";
        tail += strspn(tail, " \t");
        if (*tail && *tail != '\r') {
            if (strncmp(tail, confirmation, sizeof(confirmation) - 1))
                return &bad_init;
            tail += sizeof(confirmation) - 1;
            tail += strspn(tail, " \t");
            if (*tail && *tail != '\r')
                return &bad_init;
            workspace.confirmed_hdmi0 = 1;
        }
    }
#else
    (void)tail;
#endif
    return NULL;
}

_kernel_oserror *module_final(int fatal, int podule, void *pw)
{
    Workspace *ws = &workspace;
    (void)podule;
    (void)pw;
    if (ws->busy && !fatal)
        return &busy;
    if (!release(ws) && !fatal)
        return &cleanup;
    if (!ss_monitor_close(&ws->monitor) && !fatal)
        return &cleanup;
    return NULL;
}

void module_service(int service, _kernel_swi_regs *r, void *pw)
{
    Workspace *ws = &workspace;
    (void)pw;
    if (service == 0x46 && ws->mirror)
        ws->output.modes_checked = 0; /* Service_ModeChange */
    if (ws->owner && service == 0x53 && r->r[0] == 0 && ws->owner == r->r[2] && !ws->busy)
        release(ws);
}

_kernel_oserror *module_command(const char *tail, int argc, int number, void *pw)
{
    SsProbe probe;
    int ok = ss_native_probe(&probe);
    (void)tail;
    (void)argc;
    (void)number;
    (void)pw;
    printf("Board &%08lx firmware &%08lx displays %lu: %lu, %lu\n",
           (unsigned long)probe.board, (unsigned long)probe.firmware,
           (unsigned long)probe.count, (unsigned long)probe.first,
           (unsigned long)probe.second);
    if (workspace.confirmed_hdmi0)
        ok = ss_probe_has_hdmi_pair(&probe);
    printf("Last tag &%08lx status &%08lx/&%08lx; HDMI1 %s\n",
           (unsigned long)probe.last_tag, (unsigned long)probe.message_status,
           (unsigned long)probe.tag_status, ok ? "candidate" : "unavailable");
    if (workspace.confirmed_hdmi0)
        puts("Operator confirmed the desktop is on HDMI0 for this module load.");
    return NULL;
}

#ifdef SS_SWI_CHUNK
static int monitor_status(Workspace *ws, void *pw)
{
    _kernel_swi_regs time = {{0}};
    if (ws->cleanup_failed || ws->output.failed || _kernel_swi(0x42, &time, &time))
        return SS_MONITOR_UNAVAILABLE;
    if (ws->busy)
        return SS_MONITOR_BUSY;
    return ss_monitor_poll(&ws->monitor,pw,(uint32_t)time.r[0],ws->confirmed_hdmi0);
}

static int current_task(void)
{
    _kernel_swi_regs r = {{0}};
    r.r[0] = 5;
    return _kernel_swi(0x400f2, &r, &r) ? 0 : r.r[0];
}

static _kernel_oserror *claim(Workspace *ws, _kernel_swi_regs *r, int task, void *pw)
{
    SsOutput *out = &ws->output;
    SsSurface *frame = &ws->staging;
    int sized = (uint32_t)r->r[0] == SS_CLAIM_SIZED_VIEWPORT;
    int opened, viewport = sized || (uint32_t)r->r[0] == SS_CLAIM_VIEWPORT;
    if (ws->owner)
        return &busy;
    if (viewport || (uint32_t)r->r[0] == SS_CLAIM_CHECK_CONNECTION) {
        int route = monitor_status(ws,pw);
        /* A positive answer belongs only to this sized desktop claim. Never
           set confirmed_hdmi0 or relax checks for a later or shared client. */
        if (route != SS_MONITOR_READY &&
            !(route == SS_MONITOR_MATCH_BOTH && !ws->monitor.phase && sized &&
              (uint32_t)r->r[3] == SS_VIEWPORT_CONFIRM_HDMI0))
            return &unavailable;
        ws->busy = 1;
        opened = viewport ? ss_output_open_viewport(out, pw, sized ? (unsigned)r->r[1] : 0,
                                                    sized ? (unsigned)r->r[2] : 0) :
                            ss_output_open_routed(out, pw);
    } else {
        ws->busy = 1;
        opened = ws->confirmed_hdmi0 ? ss_output_open_confirmed(out, pw) : ss_output_open(out, pw);
    }
    if (!opened) {
        ws->busy = 0;
        ws->cleanup_failed = out->cleanup_failed;
        return ws->cleanup_failed ? &cleanup : &unavailable;
    }
    ws->owner = task;
    frame->width = out->width;
    frame->height = out->height;
    frame->pitch = out->pitch;
    frame->bytes = (size_t)frame->pitch * frame->height;
    frame->order = SS_RGB_BYTES;
    frame->pixels = viewport ? NULL : calloc(1, frame->bytes);
    if (!viewport && !frame->pixels) {
        release(ws);
        return &no_memory;
    }
    ws->busy = 0;
    r->r[0] = (int)frame->width;
    r->r[1] = (int)frame->height;
    if (viewport)
        r->r[2] = (int)out->upload_rows;
    return NULL;
}

static _kernel_oserror *claim_mirror(Workspace *ws, _kernel_swi_regs *r, int task, void *pw,
                                    const SsMirrorOptions *options)
{
    SsOutput *out = &ws->output;
    SsMirrorAllocation allocation;
    int async_capture = (uint32_t)r->r[0] == SS_MIRROR_ASYNC_CAPTURE;
    int pipeline = async_capture || (uint32_t)r->r[0] == SS_MIRROR_PIPELINE;
    int allow_rgb565 = (uint32_t)r->r[0] == SS_MIRROR_ALLOW_RGB565;
    SsMirrorFormat format = SS_MIRROR_ABGR8888;
    int allocated;
    if (ws->owner)
        return &busy;
    if (monitor_status(ws, pw) != SS_MONITOR_READY)
        return &unavailable;

    ws->busy = 1;
    if (!ss_output_open_mirror(out, pw, async_capture)) {
        ws->busy = 0;
        ws->cleanup_failed = out->cleanup_failed;
        return ws->cleanup_failed ? &cleanup : &unavailable;
    }
    if (pipeline)
        allocated = ss_output_mirror_pipeline(out, &format, options);
    else
        allocated = ss_output_mirror_allocate(out, out->source_width, out->source_height, format, &allocation);
    if (!allocated && allow_rgb565 && !out->transport_failed && !out->resource[0] && !out->resource[1]) {
        format = SS_MIRROR_RGB565;
        allocated = ss_output_mirror_allocate(out, out->source_width, out->source_height, format, &allocation);
    }
    if (!allocated) {
        uint32_t command = out->last_command;
        ws->cleanup_failed = !ss_output_close(out);
        out->last_command = command;
        ws->busy = 0;
        if (ws->cleanup_failed)
            return &cleanup;
        if (options)
            return &mirror_settings;
        return pipeline ? &unavailable : &mirror_memory;
    }

    ws->owner = task;
    ws->mirror = 1;
    ws->busy = 0;
    r->r[0] = (int)out->display_width;
    r->r[1] = (int)out->display_height;
    r->r[2] = (int)out->source_width;
    r->r[3] = (int)out->source_height;
    if (allow_rgb565 || pipeline)
        r->r[4] = format;
    if (pipeline) {
        r->r[5] = (int)out->notify_word;
        r->r[6] = (int)ws->monitor.refresh_hz;
    }
    if (options) {
        r->r[7] = (int)out->width;
        r->r[8] = (int)out->height;
    }
    return NULL;
}

static _kernel_oserror *check_hdmi1_mode(Workspace *ws, _kernel_swi_regs *r, void *pw)
{
    SsHdmiMode mode = {(uint32_t)r->r[0], (uint32_t)r->r[1], (uint32_t)r->r[2]};
    SsModeResult result;

    if (ws->owner)
        return &busy;
    if ((!mode.width != !mode.height) || mode.width > 2560 || mode.height > 1440 ||
        mode.refresh_hz > 240)
        return &unsupported_mode;
    ws->busy = 1;
    result = ss_hdmi1_check_mode(&ws->monitor, pw, &mode);
    ws->busy = 0;
    switch (result) {
    case SS_MODE_OK:
        r->r[0] = (int)mode.width;
        r->r[1] = (int)mode.height;
        r->r[2] = (int)mode.refresh_hz;
        return NULL;
    case SS_MODE_UNSUPPORTED:
        return &unsupported_mode;
    case SS_MODE_CLEANUP_FAILED:
        ws->cleanup_failed = 1;
        return &cleanup;
    default:
        return &unavailable;
    }
}

static int readable(uint32_t address, uint32_t bytes)
{
    int carry;
    uint32_t offset, slot;
    _kernel_swi_regs r = {{0}};
    if (address < 0x8000 || !bytes || bytes > UINT32_MAX - address)
        return 0;

    /* Only buffers in the active Wimp task's application slot are accepted. */
    r.r[0] = r.r[1] = -1;
    if (_kernel_swi(0x400ec, &r, &r))
        return 0;
    slot = (uint32_t)r.r[0];
    offset = address - 0x8000;
    if (offset >= slot || bytes > slot - offset)
        return 0;

    r.r[0] = (int)address;
    r.r[1] = (int)(address + bytes);
    return !_kernel_swi_c(0x3a, &r, &r, &carry) && !carry;
}

static _kernel_oserror *show(Workspace *ws, int blank, _kernel_swi_regs *r)
{
    SsSurface *frame = &ws->staging;
    SsRect rect = {0, 0, frame->width, frame->height};
    int ok;
    if (blank) {
        ss_fill(frame, rect, 0);
    } else {
        SsSurface source;
        source.pixels = (uint8_t *)r->r[0];
        source.pitch = (uint32_t)r->r[1];
        source.bytes = (uint32_t)r->r[2];
        source.order = (SsPixelOrder)r->r[3];
        source.width = frame->width;
        source.height = frame->height;
        if (!ss_surface_valid(&source) ||
            !readable((uint32_t)source.pixels, source.pitch * source.height) ||
            !ss_blit(frame, rect, &source))
            return &bad_frame;
    }
    ws->busy = 1;
    ok = ss_output_present(&ws->output, frame);
    ws->busy = 0;
    return ok ? NULL : &io_error;
}

static _kernel_oserror *viewport_step(Workspace *ws, _kernel_swi_regs *r)
{
    SsSurface source = ws->staging;
    int result;

    if (ws->mirror || source.pixels)
        return &wrong_mode;
    source.pixels = (uint8_t *)r->r[0];
    if ((uint32_t)r->r[1] != source.pitch || (uint32_t)r->r[2] < source.bytes ||
        !readable((uint32_t)source.pixels, (uint32_t)source.bytes))
        return &bad_frame;
    ws->busy = 1;
    result = ss_output_viewport_step(&ws->output, &source);
    ws->busy = 0;
    r->r[0] = result;
    return result < 0 ? &io_error : NULL;
}

_kernel_oserror *module_swi(int reason, _kernel_swi_regs *r, void *pw)
{
    Workspace *ws = &workspace;
    int task, ok;
    if (reason < 0 || reason > 16)
        return error_BAD_SWI;
    if (reason == 0) {
        if ((uint32_t)r->r[0] == SS_STATUS_SIZED_SNAPSHOT) {
            r->r[5] = (int)SS_STATUS_SIZED_SNAPSHOT;
            r->r[6] = (int)SS_STATUS_LARGE_VIEWPORT;
            r->r[7] = (int)SS_VIEWPORT_CONFIRM_HDMI0;
        }
        r->r[0] = 1; /* ABI version */
        r->r[1] = ws->cleanup_failed ? 3 : ws->output.failed ? 2 : ws->owner ? 1 : 0;
        r->r[2] = (int)ws->output.last_command;
        r->r[3] = ws->owner;
        r->r[4] = (int)SS_CLAIM_SIZED_VIEWPORT; /* Supported optional claim form. */
        return NULL;
    }
    if (reason == 5) {
        if ((uint32_t)r->r[0] == SS_AVAILABILITY_REFRESH && !ws->owner && !ws->busy) {
            ws->monitor.next_check = 0;
            ws->monitor.status = SS_MONITOR_CHECKING;
        }
        r->r[0] = monitor_status(ws,pw);
        if (r->r[0] == SS_MONITOR_MATCH_BOTH) {
            r->r[0] = SS_MONITOR_NO_ROUTE;
            r->r[4] = (int)SS_VIEWPORT_CONFIRM_HDMI0;
        }
        r->r[1] = ws->owner;
        r->r[2] = (int)ws->monitor.width;
        r->r[3] = (int)ws->monitor.height;
        return NULL;
    }
    if (ws->cleanup_failed)
        return &cleanup;
    if (ws->busy)
        return &busy;
    task = current_task();
    if (!task)
        return &denied;
    if (reason == 1)
        return claim(ws, r, task, pw);
    if (reason == 6)
        return claim_mirror(ws, r, task, pw, 0);
    if (reason == 12)
        return check_hdmi1_mode(ws, r, pw);
    if (reason == 11) {
        r->r[0] = (int)SS_MIRROR_ASYNC_CAPTURE;
        return claim_mirror(ws, r, task, pw, NULL);
    }
    if (reason == 13 || reason == 14) {
        SsMirrorOptions options = {0, 0, (unsigned)r->r[0]};
        if (reason == 14) {
            options.width = (uint32_t)r->r[1];
            options.height = (uint32_t)r->r[2];
        }
        if ((options.depth != 16 && options.depth != 32 && (options.depth || reason == 13)) ||
            ((options.width == 0) != (options.height == 0)) ||
            options.width > 2560 || options.height > 1440)
            return &bad_settings;
        r->r[0] = (int)SS_MIRROR_ASYNC_CAPTURE;
        return claim_mirror(ws, r, task, pw, &options);
    }
    if (task != ws->owner)
        return &denied;
    if (reason == 2)
        return release(ws) ? NULL : &cleanup;
    if (reason == 3 || reason == 4)
        return ws->mirror || !ws->staging.pixels ? &wrong_mode : show(ws, reason == 4, r);
    if (reason == 15)
        return viewport_step(ws, r);
    if (reason == 16) {
        unsigned capture_cs;

        if (ws->mirror || ws->staging.pixels)
            return &wrong_mode;
        ws->busy = 1;
        r->r[0] = ss_output_snapshot_step(&ws->output, &capture_cs);
        ws->busy = 0;
        r->r[1] = (int)capture_cs;
        r->r[2] = (ws->output.viewport_notifications > 0) |
                  (ws->output.viewport_direct > 0 ? (ws->output.viewport_direct << 2) | 2 : 0);
        r->r[3] = r->r[0] == 0 && ws->output.queued_update ? (int)ws->output.notify_word : 0;
        r->r[4] = ws->output.band_frame != NULL;
        return r->r[0] == -1 ? &io_error : NULL;
    }
    if (reason >= 7) {
        if (!ws->mirror || (reason == 7 && ws->output.notify_service) ||
            (reason == 10 && !ws->output.notify_service))
            return &wrong_mode;
        ws->busy = 1;
        if (reason == 10) {
            ok = ss_output_mirror_poll(&ws->output);
            r->r[0] = ws->output.queued_update ? SS_MIRROR_UPDATE_PENDING : 0;
            if (ws->output.async_capture) {
                if (ws->output.capture_waiting)
                    r->r[0] |= SS_MIRROR_CAPTURE_PENDING;
                if (ws->output.mirror_pending)
                    r->r[0] |= SS_MIRROR_CAPTURE_READY;
            }
            r->r[1] = (int)ws->output.confirmed_frames;
        } else if (reason == 8)
            ok = ss_output_mirror_capture(&ws->output);
        else if (reason == 9)
            ok = ss_output_mirror_commit(&ws->output);
        else
            ok = ss_output_mirror_frame(&ws->output);
        ws->busy = 0;
        return ok ? NULL : &io_error;
    }
    return error_BAD_SWI;
}
#endif
