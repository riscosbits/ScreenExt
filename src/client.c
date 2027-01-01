#include "client.h"
#include "kernel.h"
#include <string.h>

static int resolve(const char *name)
{
    _kernel_swi_regs r = {{0}};
    r.r[1] = (int)name;
    return _kernel_swi(0x39, &r, &r) ? 0 : r.r[0];
}

static int availability(int *owner,uint32_t request)
{
    _kernel_swi_regs r = {{0}};
    int swi = resolve("SecondScreen_Availability");
    *owner = 0;
    if (!swi)
        return resolve("SecondScreen_Status") ? SS_MONITOR_INCOMPATIBLE : SS_MONITOR_MISSING;
    r.r[0] = (int)request;
    if (_kernel_swi(swi, &r, &r) || r.r[0] < SS_MONITOR_CHECKING || r.r[0] > SS_MONITOR_BUSY)
        return SS_MONITOR_UNAVAILABLE;
    *owner = r.r[1];
    if (r.r[0] == SS_MONITOR_NO_ROUTE && (uint32_t)r.r[4] == SS_VIEWPORT_CONFIRM_HDMI0)
        return SS_MONITOR_MATCH_BOTH;
    return r.r[0];
}

int ss_client_availability(int *owner)
{
    return availability(owner,0);
}

int ss_client_refresh_availability(int *owner)
{
    return availability(owner,SS_AVAILABILITY_REFRESH);
}

static int open_display(SsClient *client, uint32_t options, unsigned width, unsigned height)
{
    _kernel_swi_regs r = {{0}};
    int status = resolve("SecondScreen_Status");

    memset(client, 0, sizeof(*client));
    if (!status || _kernel_swi(status, &r, &r) || r.r[0] != 1)
        return 0;
    client->claim = resolve("SecondScreen_Claim");
    client->release = resolve("SecondScreen_Release");
    client->present = resolve("SecondScreen_Present");
    client->blank = resolve("SecondScreen_Blank");
    if (options == SS_VIEWPORT_CONFIRM_HDMI0 || options == SS_CLAIM_VIEWPORT ||
        options == SS_CLAIM_SIZED_VIEWPORT) {
        client->viewport_step = resolve("SecondScreen_ViewportStep");
        if (!client->viewport_step)
            return 0;
    }
    r.r[0] = (int)(options == SS_VIEWPORT_CONFIRM_HDMI0 ? SS_CLAIM_SIZED_VIEWPORT : options);
    r.r[1] = (int)width;
    r.r[2] = (int)height;
    r.r[3] = options == SS_VIEWPORT_CONFIRM_HDMI0 ? (int)SS_VIEWPORT_CONFIRM_HDMI0 : 0;
    if (!client->claim || !client->release || !client->present || !client->blank ||
        _kernel_swi(client->claim, &r, &r))
        return 0;
    client->width = (uint32_t)r.r[0];
    client->height = (uint32_t)r.r[1];
    if (client->viewport_step)
        client->upload_rows = (uint32_t)r.r[2];
    if (!client->width || !client->height ||
        client->width > 2560 || client->height > 1440 ||
        (client->viewport_step && (!client->upload_rows || client->upload_rows > client->height))) {
        _kernel_swi(client->release, &r, &r);
        memset(client, 0, sizeof(*client));
        return 0;
    }
    return 1;
}

int ss_client_open(SsClient *client)
{
    return open_display(client, 0, 0, 0);
}

int ss_client_open_checked(SsClient *client)
{
    return open_display(client, SS_CLAIM_CHECK_CONNECTION, 0, 0);
}

int ss_client_open_viewport(SsClient *client)
{
    return open_display(client, SS_CLAIM_VIEWPORT, 0, 0);
}

int ss_client_open_sized_viewport(SsClient *client, unsigned width, unsigned height)
{
    return open_display(client, SS_CLAIM_SIZED_VIEWPORT, width, height);
}

int ss_client_open_confirmed_viewport(SsClient *client, unsigned width, unsigned height)
{
    return open_display(client, SS_VIEWPORT_CONFIRM_HDMI0, width, height);
}
int ss_client_present(const SsClient *client, const SsSurface *surface)
{
    _kernel_swi_regs r = {{0}};
    if (!client->width || !ss_surface_valid(surface) || surface->width != client->width ||
        surface->height != client->height || surface->bytes > UINT32_MAX)
        return 0;
    r.r[0] = (int)surface->pixels;
    r.r[1] = (int)surface->pitch;
    r.r[2] = (int)surface->bytes;
    r.r[3] = (int)surface->order;
    return _kernel_swi(client->present, &r, &r) == NULL;
}

int ss_client_viewport_step(const SsClient *client, const SsSurface *surface)
{
    _kernel_swi_regs r = {{0}};
    if (!client->viewport_step || !ss_surface_valid(surface) || surface->width != client->width ||
        surface->height != client->height || surface->bytes > UINT32_MAX || surface->order != SS_RGB_BYTES)
        return -1;
    r.r[0] = (int)surface->pixels;
    r.r[1] = (int)surface->pitch;
    r.r[2] = (int)surface->bytes;
    return _kernel_swi(client->viewport_step, &r, &r) ? -1 : r.r[0];
}

int ss_client_blank(const SsClient *client)
{
    _kernel_swi_regs r = {{0}};
    return client->width && _kernel_swi(client->blank, &r, &r) == NULL;
}

int ss_client_close(SsClient *client)
{
    _kernel_swi_regs r = {{0}};
    int ok = !client->width || !_kernel_swi(client->release, &r, &r);
    memset(client, 0, sizeof(*client));
    return ok;
}

static const char *open_mirror(SsMirrorClient *client, uint32_t mode, unsigned depth,
                               const SsMirrorOptions *options)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    int async_capture = mode == SS_MIRROR_ASYNC_CAPTURE;
    int claim = resolve(options ? "SecondScreen_ClaimMirrorScaled" :
                        depth ? "SecondScreen_ClaimMirrorDepth" :
                        async_capture ? "SecondScreen_ClaimMirrorAsync" : "SecondScreen_ClaimMirror");
    int frame = resolve("SecondScreen_MirrorFrame");
    int release = resolve("SecondScreen_Release");
    int capture = mode ? resolve("SecondScreen_MirrorCapture") : 0;
    int commit = mode ? resolve("SecondScreen_MirrorCommit") : 0;
    int poll = async_capture || mode == SS_MIRROR_PIPELINE ? resolve("SecondScreen_MirrorPoll") : 0;

    memset(client, 0, sizeof(*client));
    if (options && !claim)
        return "Load ScreenTwo's bundled SecondScreen module to select a GPU mirror resolution.";
    if (depth && !claim)
        return "Load ScreenTwo's bundled SecondScreen module to select a mirror colour depth.";
    if (async_capture && !claim)
        return "Load SecondScreen 0.12 or later for asynchronous capture.";
    if (!claim || !frame || !release)
        return "Load SecondScreen 0.07 or later for live mirroring.";
    if (mode && (!capture || !commit))
        return "Load SecondScreen 0.08 or later for the 30 fps mirror.";
    if (mode == SS_MIRROR_PIPELINE && !poll)
        return "Load SecondScreen 0.10 or later for pipelined mirroring.";
    r.r[0] = (int)(options ? options->depth : depth ? depth : mode);
    if (options) {
        r.r[1] = (int)options->width;
        r.r[2] = (int)options->height;
    }
    error = _kernel_swi(claim, &r, &r);
    if (error)
        return error->errmess;
    client->frame = frame;
    client->capture = capture;
    client->commit = commit;
    client->poll = poll;
    client->release = release;
    client->width = (uint32_t)r.r[0];
    client->height = (uint32_t)r.r[1];
    client->source_width = (uint32_t)r.r[2];
    client->source_height = (uint32_t)r.r[3];
    client->capture_width = options ? (uint32_t)r.r[7] : client->source_width;
    client->capture_height = options ? (uint32_t)r.r[8] : client->source_height;
    client->format = mode ? (SsMirrorFormat)r.r[4] : SS_MIRROR_ABGR8888;
    client->pollword = poll ? (const volatile uint32_t *)r.r[5] : NULL;
    client->refresh_hz = poll ? (uint32_t)r.r[6] : 0;
    return NULL;
}

const char *ss_client_open_mirror(SsMirrorClient *client)
{
    return open_mirror(client, 0, 0, NULL);
}

const char *ss_client_open_mirror_split(SsMirrorClient *client)
{
    return open_mirror(client, SS_MIRROR_ALLOW_RGB565, 0, NULL);
}

const char *ss_client_open_mirror_pipeline(SsMirrorClient *client)
{
    return open_mirror(client, SS_MIRROR_PIPELINE, 0, NULL);
}

const char *ss_client_open_mirror_async(SsMirrorClient *client)
{
    return open_mirror(client, SS_MIRROR_ASYNC_CAPTURE, 0, NULL);
}

const char *ss_client_open_mirror_depth(SsMirrorClient *client, unsigned depth)
{
    return open_mirror(client, SS_MIRROR_ASYNC_CAPTURE, depth, NULL);
}

const char *ss_client_open_mirror_scaled(SsMirrorClient *client, const SsMirrorOptions *options)
{
    return open_mirror(client, SS_MIRROR_ASYNC_CAPTURE, 0, options);
}

const char *ss_client_set_hdmi1_mode(SsHdmiMode *mode)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    int call = resolve("SecondScreen_HDMI1Mode");
    if (!call)
        return "Load ScreenTwo's bundled SecondScreen module to change the HDMI1 display mode.";
    r.r[0] = (int)mode->width;
    r.r[1] = (int)mode->height;
    r.r[2] = (int)mode->refresh_hz;
    error = _kernel_swi(call, &r, &r);
    if (error)
        return error->errmess;
    mode->width = (uint32_t)r.r[0];
    mode->height = (uint32_t)r.r[1];
    mode->refresh_hz = (uint32_t)r.r[2];
    return NULL;
}

static const char *mirror_swi(int swi)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    if (!swi)
        return "HDMI1 is not claimed for mirroring.";
    error = _kernel_swi(swi, &r, &r);
    return error ? error->errmess : NULL;
}

const char *ss_client_mirror_frame(const SsMirrorClient *client)
{
    return mirror_swi(client->frame);
}

const char *ss_client_mirror_capture(const SsMirrorClient *client)
{
    return mirror_swi(client->capture);
}

const char *ss_client_mirror_commit(const SsMirrorClient *client)
{
    return mirror_swi(client->commit);
}

const char *ss_client_mirror_poll(const SsMirrorClient *client, int *pending, unsigned *confirmed)
{
    _kernel_swi_regs r = {{0}};
    _kernel_oserror *error;
    if (!client->poll)
        return "HDMI1 is not claimed for pipelined mirroring.";
    error = _kernel_swi(client->poll, &r, &r);
    if (error)
        return error->errmess;
    *pending = r.r[0];
    *confirmed = (unsigned)r.r[1];
    return NULL;
}

int ss_client_close_mirror(SsMirrorClient *client)
{
    _kernel_swi_regs r = {{0}};
    int ok = !client->release || !_kernel_swi(client->release, &r, &r);
    memset(client, 0, sizeof(*client));
    return ok;
}
