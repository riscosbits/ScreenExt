#include "platform.h"
#include "kernel.h"
#include <stdlib.h>
#include <string.h>

enum {
    MARKER_WIDTH = 192,
    MARKER_HEIGHT = 96,
    MARKER_INSET = 16,
    DMA_BULK_BYTES = 64 * 1024,
    VIEWPORT_BULK_BYTES = 512 * 1024,
    DMA_ALIGNMENT = 4096,
    OUTPUT_MODE_INTERVAL_CS = 25,
    AUDIENCE_LAYER = 2048, /* Above the native BCMVideo overlay and pointer layers. */
    VCHI_COMPLETE = 1,
    VCHI_QUEUED = 4,
    VCHI_DATA_READ = 16,
    DM_RESOURCE_CREATE = 3,
    DM_RESOURCE_DELETE = 5,
    DM_DISPLAY_OPEN = 8,
    DM_DISPLAY_INFO = 14,
    DM_DISPLAY_CLOSE = 15,
    DM_UPDATE_START = 16,
    DM_UPDATE_SUBMIT = 17,
    DM_UPDATE_SUBMIT_SYNC = 18,
    DM_ELEMENT_ADD = 19,
    DM_ELEMENT_REMOVE = 21,
    DM_ELEMENT_SOURCE = 22,
    DM_BULK_WRITE = 27,
    DM_BULK_READ = 28,
    DM_SNAPSHOT = 30,
    DM_FORMAT_RGB565 = 1,
    DM_FORMAT_ABGR8888 = 15
};
#define DM_NO_REPLY 0x80000000u
#define DISP_SERVICE 0x44495350u
#define UPDATE_SERVICE 0x55504448u /* UPDH */
#ifndef SS_SNAPSHOT_ROWS
#define SS_SNAPSHOT_ROWS 272u
#endif
#define TV_SERVICE 0x54565356u /* TVSV */
#define TV_DISPLAY_STATE (0x80000000u | 23u)
#define TV_DEVICE_ID (0x80000000u | 25u)

enum { HDMI_UNPLUGGED = 1, HDMI_ATTACHED = 2, HDMI_ACTIVE = 12 };

extern void ss_dma_copy(void *destination, const void *source, size_t bytes);

static int native_swi(const char *name, _kernel_swi_regs *regs)
{
    _kernel_swi_regs lookup = {{0}};
    lookup.r[1] = (int)name;
    if (_kernel_swi(0x39, &lookup, &lookup))
        return 0;
    return _kernel_swi(lookup.r[0], regs, regs) == 0;
}

static int property(uint32_t *packet, void *opaque)
{
    _kernel_swi_regs r = {{0}};
    (void)opaque;
    r.r[0] = r.r[1] = (int)packet;
    return native_swi("BCMSupport_SendTempPropertyBuffer", &r);
}

int ss_native_probe(SsProbe *probe)
{
    return ss_probe(probe, property, NULL);
}

static int vchi(const char *name, uint32_t handle)
{
    _kernel_swi_regs r = {{0}};
    r.r[0] = (int)handle;
    return native_swi(name, &r);
}

static void callback(void *context, uint32_t reason, void *handle)
{
    (void)context;
    (void)reason;
    (void)handle;
}

static int open_service(uint32_t instance,uint32_t *service,uint32_t name,uint32_t callback_address)
{
    _kernel_swi_regs r = {{0}};
    uint32_t config[11] = {1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    config[2] = name;
    config[6] = callback_address;
    r.r[0] = (int)instance;
    r.r[1] = (int)config;
    if (!native_swi("VCHIQ_ServiceOpen", &r))
        return 0;
    *service = (uint32_t)r.r[0];
    return 1;
}

static int connect_service(uint32_t *instance,uint32_t *service,void *private_word,
                           uint32_t name,uint32_t callback_address)
{
    _kernel_swi_regs r = {{0}};
    r.r[0] = (int)private_word;
    if (!native_swi("VCHIQ_Initialise", &r))
        return 0;
    *instance = (uint32_t)r.r[0];
    r.r[0] = r.r[1] = 0;
    r.r[2] = (int)*instance;
    if (!native_swi("VCHIQ_Connect", &r))
        return 0;

    return open_service(*instance, service, name, callback_address);
}

static int primary_edid(uint8_t edid[128])
{
    static const uint8_t header[] = {0,255,255,255,255,255,255,0};
    uint32_t packet[40] = {160,0,0x00030020,136,4,0};
    const uint8_t *data = (const uint8_t *)(packet + 7);
    unsigned i, sum = 0;
    if (!property(packet, NULL) || packet[1] != 0x80000000u ||
        packet[4] != 0x80000088u || packet[5] || packet[6] ||
        memcmp(data, header, sizeof(header)))
        return 0;
    for (i = 0; i < 128; ++i)
        sum += data[i];
    if (sum & 255)
        return 0;
    memcpy(edid, data, 128);
    return 1;
}

/* TV_DEVICE_ID_T: vendor[4], name[14], padding and a little-endian serial. */
static int valid_identity(const uint8_t identity[24])
{
    unsigned i;
    for (i = 0; i < 3; ++i)
        if (identity[i] < 'A' || identity[i] > 'Z')
            return 0;
    return !identity[3];
}

static int edid_matches(const uint8_t edid[128],const uint8_t identity[24])
{
    unsigned vendor = (unsigned)edid[8] * 256 + edid[9];
    unsigned i, serial = 0, device_serial = 0;
    size_t length;
    if (identity[0] != 'A' - 1 + (vendor >> 10 & 31) ||
        identity[1] != 'A' - 1 + (vendor >> 5 & 31) ||
        identity[2] != 'A' - 1 + (vendor & 31))
        return 0;
    for (i = 0; i < 4; ++i) {
        serial |= (uint32_t)edid[12+i] << (8*i);
        device_serial |= (uint32_t)identity[20+i] << (8*i);
    }
    if (serial && device_serial && serial != device_serial)
        return 0;
    for (i = 54; i <= 108; i += 18) {
        const uint8_t *name = edid + i + 5;
        if (edid[i] || edid[i+1] || edid[i+2] || edid[i+3] != 0xfc)
            continue;
        for (length = 0; length < 13 && name[length] != '\n' && name[length]; ++length) {}
        while (length && name[length-1] == ' ')
            --length;
        /* The TV service can spell an EDID space as an underscore. */
        for (size_t j = 0; j < length; ++j)
            if (name[j] != identity[4+j] && !(name[j] == ' ' && identity[4+j] == '_'))
                return 0;
        return length &&
               (identity[4+length] == 0 || identity[4+length] == '\n' || identity[4+length] == ' ');
    }
    return serial && serial == device_serial;
}

static int tv_request(SsMonitor *monitor,uint32_t command,uint32_t display,unsigned phase,uint32_t now)
{
    uint32_t words[2] = {command,display};
    _kernel_swi_regs r = {{0}};
    r.r[0] = (int)monitor->service;
    r.r[1] = (int)words;
    r.r[2] = sizeof(words);
    r.r[3] = VCHI_QUEUED;
    if (!native_swi("VCHIQ_MsgQueue", &r))
        return 0;
    monitor->phase = phase;
    monitor->pending_since = now;
    return 1;
}

int ss_monitor_close(SsMonitor *monitor)
{
    if (monitor->service && !vchi("VCHIQ_ServiceClose", monitor->service))
        return 0;
    monitor->service = 0;
    if (monitor->instance && !vchi("VCHIQ_Disconnect", monitor->instance))
        return 0;
    memset(monitor, 0, sizeof(*monitor));
    return 1;
}

static int monitor_result(SsMonitor *monitor,int status,uint32_t now)
{
    monitor->status = status;
    monitor->phase = 0;
    monitor->next_check = now + 100;
    return status;
}

int ss_monitor_poll(SsMonitor *monitor,void *private_word,uint32_t now,int confirmed_hdmi0)
{
    _kernel_swi_regs r = {{0}};
    uint32_t reply[40] = {0};
    uint32_t state;
    if (!monitor->phase) {
        if (monitor->next_check && (int32_t)(now - monitor->next_check) < 0)
            return monitor->status;
        if (monitor->reset_pending && !ss_monitor_close(monitor))
            return monitor_result(monitor, SS_MONITOR_UNAVAILABLE, now);
        if (!monitor->service) {
            SsProbe probe;
            ss_native_probe(&probe);
            if (!ss_supported_board(probe.board))
                return monitor_result(monitor, SS_MONITOR_UNSUPPORTED, now);
            if (monitor->instance && !ss_monitor_close(monitor))
                return monitor_result(monitor, SS_MONITOR_UNAVAILABLE, now);
            if (!connect_service(&monitor->instance, &monitor->service, private_word, TV_SERVICE,
                                 (uint32_t)callback))
                goto fail;
        }
        if (!tv_request(monitor, TV_DISPLAY_STATE, SS_HDMI1, 1, now))
            goto fail;
        return monitor->status;
    }

    r.r[0] = (int)monitor->service;
    r.r[1] = (int)reply;
    r.r[2] = sizeof(reply);
    /* No blocking dequeue. The editor calls again on its Wimp idle tick. */
    if (!native_swi("VCHIQ_MsgDequeue", &r)) {
        if ((uint32_t)(now-monitor->pending_since) < 150u)
            return monitor->status;
        goto fail;
    }
    if (monitor->phase == 1 || (monitor->phase == 2 && confirmed_hdmi0) ||
        monitor->phase == 4) {
        if (r.r[2] < 20)
            goto fail;
        state = reply[0] | reply[1];
        if ((state & HDMI_UNPLUGGED) || !(state & (HDMI_ATTACHED | HDMI_ACTIVE)))
            return monitor_result(monitor, monitor->phase == 1 ? SS_MONITOR_DISCONNECTED : SS_MONITOR_NO_ROUTE, now);
        if (!(state & HDMI_ACTIVE) || !reply[2] || !reply[3])
            return monitor_result(monitor, SS_MONITOR_UNAVAILABLE, now);
        if (monitor->phase == 4)
            return monitor_result(monitor, SS_MONITOR_MATCH_BOTH, now);
        if (monitor->phase == 2)
            return monitor_result(monitor, SS_MONITOR_READY, now);
        if (reply[2] > 2560 || reply[3] > 1440)
            return monitor_result(monitor, SS_MONITOR_UNAVAILABLE, now);
        monitor->width = reply[2];
        monitor->height = reply[3];
        monitor->refresh_hz = reply[4] & 0xffffu;
        if (!tv_request(monitor, confirmed_hdmi0 ? TV_DISPLAY_STATE : TV_DEVICE_ID, SS_HDMI0, 2, now))
            goto fail;
    } else if (monitor->phase == 2) {
        if (r.r[2] != sizeof(monitor->hdmi0))
            goto fail;
        memcpy(monitor->hdmi0, reply, sizeof(monitor->hdmi0));
        if (!tv_request(monitor, TV_DEVICE_ID, SS_HDMI1, 3, now))
            goto fail;
    } else {
        uint8_t edid[128];
        SsProbe probe;
        if (r.r[2] != sizeof(monitor->hdmi0) || !valid_identity(monitor->hdmi0) ||
            !valid_identity((const uint8_t *)reply) || !primary_edid(edid) ||
            !edid_matches(edid, monitor->hdmi0))
            return monitor_result(monitor, SS_MONITOR_NO_ROUTE, now);
        if (!edid_matches(edid, (const uint8_t *)reply))
            return monitor_result(monitor, SS_MONITOR_READY, now);

        /* The firmware's enumeration order does not identify the primary.
           Require both physical ports and active signals before asking. */
        ss_native_probe(&probe);
        if (!ss_probe_has_hdmi_pair(&probe))
            return monitor_result(monitor, SS_MONITOR_NO_ROUTE, now);
        monitor->status = SS_MONITOR_CHECKING;
        if (!tv_request(monitor, TV_DISPLAY_STATE, SS_HDMI0, 4, now))
            goto fail;
    }
    return monitor->status;
fail:
    if (!ss_monitor_close(monitor))
        monitor->reset_pending = 1;
    return monitor_result(monitor, SS_MONITOR_UNAVAILABLE, now);
}

static int read_clock(uint32_t *now)
{
    _kernel_swi_regs time = {{0}};
    if (_kernel_swi(0x42, &time, &time))
        return 0;
    *now = (uint32_t)time.r[0];
    return 1;
}

/* Each TVSV connection has a single request in flight. Discard the connection
   after a missed reply so that a later command cannot consume that reply. */
static unsigned tv_exchange(SsMonitor *tv, const uint32_t *words, unsigned bytes,
                            void *reply, unsigned capacity)
{
    _kernel_swi_regs r = {{0}};
    uint32_t start, now;
    if (tv->reset_pending || !read_clock(&start))
        return 0;
    r.r[0] = (int)tv->service;
    r.r[1] = (int)words;
    r.r[2] = (int)bytes;
    r.r[3] = VCHI_QUEUED;
    if (native_swi("VCHIQ_MsgQueue", &r)) {
        do {
            r.r[0] = (int)tv->service;
            r.r[1] = (int)reply;
            r.r[2] = (int)capacity;
            r.r[3] = 0;
            if (native_swi("VCHIQ_MsgDequeue", &r))
                return (unsigned)r.r[2];
        } while (read_clock(&now) && now - start < 20);
    }
    tv->reset_pending = 1;
    return 0;
}

static int tv_identity(SsMonitor *tv, uint32_t display, uint8_t id[24])
{
    uint32_t query[] = {TV_DEVICE_ID, display};
    return tv_exchange(tv, query, sizeof(query), id, 24) == 24 && valid_identity(id);
}

static int tv_timing(SsMonitor *tv, uint32_t display, SsHdmiMode *mode)
{
    uint32_t query[] = {TV_DISPLAY_STATE, display};
    uint32_t reply[40], state;
    if (tv_exchange(tv, query, sizeof(query), reply, sizeof(reply)) < 20)
        return 0;
    state = reply[0] | reply[1];
    if ((state & HDMI_UNPLUGGED) || !(state & HDMI_ACTIVE))
        return 0;
    mode->width = reply[2];
    mode->height = reply[3];
    mode->refresh_hz = reply[4] & 0xffffu;
    return mode->width && mode->height && mode->refresh_hz;
}

static SsModeResult tv_check_mode(SsMonitor *tv, SsHdmiMode *request)
{
    uint8_t id0[24], id1[24], edid[128];
    SsHdmiMode current;

    if (!tv_identity(tv, SS_HDMI0, id0) || !tv_identity(tv, SS_HDMI1, id1) ||
        !primary_edid(edid) || !edid_matches(edid, id0) || edid_matches(edid, id1) ||
        !tv_timing(tv, SS_HDMI1, &current))
        return SS_MODE_UNAVAILABLE;

    /* TVSV's explicit power-on can drop the live compositor framebuffer.
       Treat the active signal as read-only until a compositor mode API is
       available that preserves scanout on both ports. */
    if ((request->width && (request->width != current.width || request->height != current.height)) ||
        (request->refresh_hz && request->refresh_hz != current.refresh_hz))
        return SS_MODE_UNSUPPORTED;
    *request = current;
    return SS_MODE_OK;
}

SsModeResult ss_hdmi1_check_mode(SsMonitor *tv, void *pw, SsHdmiMode *mode)
{
    SsProbe probe;
    SsModeResult result = SS_MODE_UNAVAILABLE;
    if (!ss_monitor_close(tv))
        return SS_MODE_CLEANUP_FAILED;
    ss_native_probe(&probe);
    if (ss_supported_board(probe.board) &&
        connect_service(&tv->instance, &tv->service, pw, TV_SERVICE, (uint32_t)callback))
        result = tv_check_mode(tv, mode);
    if (!ss_monitor_close(tv))
        return SS_MODE_CLEANUP_FAILED;
    return result;
}

static int claim_callback(SsOutput *out)
{
    _kernel_swi_regs r = {{0}};
    r.r[0] = 6; /* OS_Module: claim RMA */
    r.r[3] = 4;
    if (_kernel_swi(0x1e, &r, &r))
        return 0;

    /* VCHIQ callbacks must remain resident when the Wimp pages this task out. */
    out->callback_code = (uint32_t)r.r[2];
    *(uint32_t *)out->callback_code = 0xe12fff1eu; /* ARM BX LR */
    r.r[0] = 1;
    r.r[1] = r.r[2]; /* Single instruction, inclusive range */
    return !_kernel_swi(0x6e, &r, &r); /* OS_SynchroniseCodeAreas */
}

static int claim_notify_callback(SsOutput *out)
{
    _kernel_swi_regs r = {{0}};
    uint32_t *code;

    r.r[0] = 6; /* Claim a resident callback, literal and Wimp poll word. */
    r.r[3] = 6 * sizeof(*code);
    if (_kernel_swi(0x1e, &r, &r))
        return 0;
    code = out->notify_code = (uint32_t *)r.r[2];
    out->notify_word = code + 5;
    code[0] = 0xe59f1008u; /* LDR r1, [pc, #8] */
    code[1] = 0xe3a02001u; /* MOV r2, #1 */
    code[2] = 0xe5812000u; /* STR r2, [r1] */
    code[3] = 0xe12fff1eu; /* BX lr */
    code[4] = (uint32_t)out->notify_word;
    code[5] = 0;
    r.r[0] = 1;
    r.r[1] = (int)code;
    r.r[2] = (int)(code + 3);
    return !_kernel_swi(0x6e, &r, &r);
}

/* A single command and its reply always use the same private DISP service. */
static int message(SsOutput *out, uint32_t *words, size_t bytes,
                   uint32_t *reply, size_t reply_bytes)
{
    _kernel_swi_regs r = {{0}};
    if (out->transport_failed)
        return 0;
    out->last_command = words[0];
    r.r[0] = (int)out->service;
    r.r[1] = (int)words;
    r.r[2] = (int)bytes;
    r.r[3] = VCHI_QUEUED;
    if (!native_swi("VCHIQ_MsgQueue", &r)) {
        out->transport_failed = 1;
        return 0;
    }
    if (!reply)
        return 1;

    r.r[0] = (int)out->service;
    r.r[1] = (int)reply;
    r.r[2] = (int)reply_bytes;
    r.r[3] = VCHI_COMPLETE;
    if (!native_swi("VCHIQ_MsgDequeue", &r)) {
        out->transport_failed = 1;
        return 0;
    }
    return r.r[2] == (int)reply_bytes;
}

static uint32_t handle_command(SsOutput *out, uint32_t *words, size_t bytes)
{
    uint32_t handle;
    if (!message(out, words, bytes, &handle, sizeof(handle)) || handle == UINT32_MAX)
        return 0;
    return handle;
}

static int status_command(SsOutput *out, uint32_t *words, size_t bytes)
{
    uint32_t status;
    return message(out, words, bytes, &status, sizeof(status)) && status == 0;
}

static int read_mode(SsOutput *out, uint32_t display, uint32_t *width, uint32_t *height)
{
    uint32_t request[2] = {DM_DISPLAY_INFO, display};
    uint32_t mode[5];
    if (!message(out, request, sizeof(request), mode, sizeof(mode)) ||
        mode[0] || mode[3] || !mode[1] || !mode[2] ||
        mode[1] > 2560 || mode[2] > 1440)
        return 0;
    *width = mode[1];
    *height = mode[2];
    return 1;
}

static int create_resources(SsOutput *out, uint32_t width)
{
    uint32_t resource[4] = {DM_RESOURCE_CREATE, DM_FORMAT_ABGR8888, width, out->height};
    out->resource[0] = handle_command(out, resource, sizeof(resource));
    out->resource[1] = handle_command(out, resource, sizeof(resource));
    return out->resource[0] && out->resource[1];
}

static int resource_property(uint32_t tag, uint32_t key, uint32_t *value)
{
    unsigned get_handle = tag == 0x30014u;
    uint32_t bytes = get_handle ? 8u : 4u;
    uint32_t packet[8] = {24u + bytes, 0, tag, bytes, 0, key, 0, 0};

    if (!property(packet, NULL) || packet[1] != 0x80000000u ||
        packet[4] != (0x80000000u | bytes) || (get_handle && packet[5] != 0))
        return 0;
    *value = packet[get_handle ? 6 : 5];
    return 1;
}

static int unlock_viewport_bank(SsOutput *out, unsigned i)
{
    uint32_t status;

    if (!out->viewport_bus[i])
        return 1;
    if (!resource_property(0x3000eu, out->viewport_memory[i], &status) || status)
        return 0;
    out->viewport_bus[i] = out->viewport_memory[i] = 0;
    return 1;
}

static int unlock_viewport(SsOutput *out)
{
    int ok = 1;

    for (unsigned i = 0; i < 3; ++i)
        if (!unlock_viewport_bank(out, i))
            ok = 0;
    return ok;
}

static int lock_viewport_bank(SsOutput *out, unsigned i)
{
    uint32_t address, bytes = out->height * out->pitch;

    if (!resource_property(0x30014u, out->resource[i], &out->viewport_memory[i]) ||
        !out->viewport_memory[i] ||
        !resource_property(0x3000du, out->viewport_memory[i], &out->viewport_bus[i]))
        return 0;
    address = out->viewport_bus[i];
    if ((address & 0xc000003fu) != 0xc0000000u)
        return 0;
    for (unsigned j = 0; j < i; ++j) {
        uint32_t other = out->viewport_bus[j];

        if ((address < other ? other - address : address - other) < bytes)
            return 0;
    }
    return 1;
}

static int lock_viewport(SsOutput *out)
{
    uint32_t resource[4] = {DM_RESOURCE_CREATE, DM_FORMAT_ABGR8888, out->pitch / 4, out->height};

    if (!lock_viewport_bank(out, 0) || !lock_viewport_bank(out, 1))
        return -1;
    out->resource[2] = handle_command(out, resource, sizeof(resource));
    if (out->resource[2]) {
        uint32_t remove[2] = {DM_RESOURCE_DELETE, out->resource[2]};

        if (lock_viewport_bank(out, 2))
            return 3;
        if (!unlock_viewport_bank(out, 2) || !status_command(out, remove, sizeof(remove)))
            return -1;
        out->resource[2] = 0;
    }
    return 2;
}

static int release_resources(SsOutput *out)
{
    unsigned i;
    int ok = 1;
    for (i = 0; i < sizeof(out->resource) / sizeof(*out->resource); ++i) {
        uint32_t remove[2] = {DM_RESOURCE_DELETE, out->resource[i]};
        if (!out->resource[i])
            continue;
        if (status_command(out, remove, sizeof(remove)))
            out->resource[i] = 0;
        else
            ok = 0;
    }
    return ok;
}

static int abort_open(SsOutput *out)
{
    uint32_t command = out->last_command;
    ss_output_close(out);
    out->last_command = command;
    return 0;
}

static int open_output(SsOutput *out, void *private_word, int marker, int confirmed_hdmi0,
                       int verified_route, unsigned bulk_bytes, unsigned width, unsigned height)
{
    _kernel_swi_regs r = {{0}};
    uint32_t open[2] = {DM_DISPLAY_OPEN, SS_HDMI1};
    SsProbe probe;

    memset(out, 0, sizeof(*out));
    if (!ss_native_probe(&probe) && !(confirmed_hdmi0 && ss_probe_has_hdmi_pair(&probe)) &&
        !(verified_route && ss_supported_board(probe.board)))
        return 0;
    if (!private_word && !claim_callback(out))
        goto fail;
    if (!connect_service(&out->instance, &out->service, private_word, DISP_SERVICE,
                         private_word ? (uint32_t)callback : out->callback_code))
        goto fail;
    out->display = handle_command(out, open, sizeof(open));
    if (!out->display || !read_mode(out, out->display, &out->display_width, &out->display_height))
        goto fail;

    out->width = width ? width : out->display_width;
    out->height = height ? height : out->display_height;
    if (marker) {
        if (out->width < MARKER_WIDTH + MARKER_INSET || out->height < MARKER_HEIGHT + MARKER_INSET)
            goto fail;
        out->width = MARKER_WIDTH;
        out->height = MARKER_HEIGHT;
        out->x = out->y = MARKER_INSET;
    }

    /* VideoCore RGB(A) linear image stride is rounded to 32 pixels. */
    out->pitch = ((out->width + 31u) & ~31u) * 4u;
    out->upload_rows = bulk_bytes / out->pitch;
    if (out->upload_rows > out->height)
        out->upload_rows = out->height;

    /* RISC OS VCHIQ translates only the first page and assumes the whole
       bulk buffer is physically contiguous and uncached. */
    r.r[0] = (int)(out->upload_rows * out->pitch);
    r.r[1] = DMA_ALIGNMENT;
    r.r[2] = 0;
    if (!native_swi("PCI_RAMAlloc", &r))
        goto fail;
    out->dma_buffer = (uint8_t *)r.r[0];

    if (create_resources(out, out->pitch / 4))
        return 1;
fail:
    return abort_open(out);
}

int ss_output_open(SsOutput *out, void *private_word)
{
    return open_output(out, private_word, 0, 0, 0, DMA_BULK_BYTES, 0, 0);
}

int ss_output_open_confirmed(SsOutput *out, void *private_word)
{
    return open_output(out, private_word, 0, 1, 0, DMA_BULK_BYTES, 0, 0);
}

int ss_output_open_routed(SsOutput *out,void *private_word)
{
    return open_output(out, private_word, 0, 0, 1, DMA_BULK_BYTES, 0, 0);
}

static int viewport_size_supported(unsigned width, unsigned height)
{
    return width && height && !(width & 31u) &&
           ((width <= 1920 && height <= 1080) ||
            (width == 1920 && height == 1200) ||
            (width == 2048 && height == 1152));
}

int ss_output_open_viewport(SsOutput *out, void *private_word, unsigned width, unsigned height)
{
    if ((width || height) && !viewport_size_supported(width, height))
        return 0;
    if (!open_output(out, private_word, 0, 0, 1, VIEWPORT_BULK_BYTES, width, height))
        return 0;
    out->viewport_verify = malloc((size_t)out->upload_rows * out->pitch);
    return out->viewport_verify ? 1 : abort_open(out);
}

int ss_output_open_marker(SsOutput *out)
{
    return open_output(out, NULL, 1, 1, 0, DMA_BULK_BYTES, 0, 0);
}

int ss_output_open_mirror(SsOutput *out, void *private_word, int async_capture)
{
    uint32_t source[2] = {DM_DISPLAY_OPEN, SS_HDMI0};
    uint32_t target[2] = {DM_DISPLAY_OPEN, SS_HDMI1};
    SsProbe probe;

    memset(out, 0, sizeof(*out));
    out->async_capture = async_capture;
    ss_native_probe(&probe);
    if (!ss_supported_board(probe.board))
        return 0;
    if ((async_capture && !claim_notify_callback(out)) ||
        (!async_capture && !private_word && !claim_callback(out)) ||
        !connect_service(&out->instance, &out->service, private_word, DISP_SERVICE,
                         async_capture ? (uint32_t)out->notify_code :
                         private_word ? (uint32_t)callback : out->callback_code))
        return abort_open(out);

    out->mirror_source = handle_command(out, source, sizeof(source));
    out->display = handle_command(out, target, sizeof(target));
    if (!out->mirror_source || !out->display || out->mirror_source == out->display ||
        !read_mode(out, out->mirror_source, &out->source_width, &out->source_height) ||
        !read_mode(out, out->display, &out->display_width, &out->display_height))
        return abort_open(out);
    return 1;
}

int ss_output_mirror_free(SsOutput *out)
{
    return !out->element && !out->capture_waiting && release_resources(out);
}

static int allocate_mirror(SsOutput *out, uint32_t width, uint32_t height,
                           SsMirrorFormat format, unsigned count, SsMirrorAllocation *report)
{
    uint32_t request[4] = {DM_RESOURCE_CREATE, 0, width, height};

    memset(report, 0, sizeof(*report));
    if (!out->mirror_source || !width || !height || width > out->source_width ||
        height > out->source_height || out->resource[0] || out->resource[1] || out->resource[2] ||
        (format != SS_MIRROR_ABGR8888 && format != SS_MIRROR_RGB565))
        return 0;
    request[1] = format == SS_MIRROR_RGB565 ? DM_FORMAT_RGB565 : DM_FORMAT_ABGR8888;
    for (; report->created < count; ++report->created) {
        report->reply = 0;
        report->reply_received = message(out, request, sizeof(request), &report->reply, sizeof(report->reply));
        if (!report->reply_received || !report->reply || report->reply == UINT32_MAX) {
            ss_output_mirror_free(out);
            out->last_command = DM_RESOURCE_CREATE;
            return 0;
        }
        out->resource[report->created] = report->reply;
    }
    out->width = width;
    out->height = height;
    return 1;
}

int ss_output_mirror_allocate(SsOutput *out, uint32_t width, uint32_t height,
                              SsMirrorFormat format, SsMirrorAllocation *report)
{
    return allocate_mirror(out, width, height, format, 2, report);
}

int ss_output_mirror_pipeline(SsOutput *out, SsMirrorFormat *format, const SsMirrorOptions *options)
{
    SsMirrorAllocation report;
    SsRect capture = {0, 0, out->source_width, out->source_height};
    unsigned depth = options ? options->depth : 0;

    if (options && options->width) {
        uint32_t width = options->width < capture.width ? options->width : capture.width;
        uint32_t height = options->height < capture.height ? options->height : capture.height;
        if (!ss_fit(out->source_width, out->source_height, width, height, &capture))
            return 0;
    }

    /* DispmanX snapshots into the resource size. The scanout scales the
       completed resource to the HDMI1 destination without changing timing. */
    *format = depth == 16 ? SS_MIRROR_RGB565 : SS_MIRROR_ABGR8888;
    if (!allocate_mirror(out, capture.width, capture.height, *format, 3, &report)) {
        if (depth || out->transport_failed || out->resource[0] || out->resource[1] || out->resource[2])
            return 0;
        *format = SS_MIRROR_RGB565;
        if (!allocate_mirror(out, capture.width, capture.height, *format, 3, &report))
            return 0;
    }
    return (out->notify_code || claim_notify_callback(out)) &&
           open_service(out->instance, &out->notify_service, UPDATE_SERVICE, (uint32_t)out->notify_code);
}

static int transfer_band(SsOutput *out, const char *swi, int flags, const uint8_t *buffer,
                         uint32_t *command, size_t size)
{
    _kernel_swi_regs r = {{0}};
    _kernel_swi_regs lookup = {{0}};
    lookup.r[1] = (int)swi;
    if (_kernel_swi(0x39, &lookup, &lookup)) {
        out->last_command = command[0];
        return 0;
    }
    if (!message(out, command, size, NULL, 0))
        return 0;

    r.r[0] = (int)out->service;
    r.r[1] = (int)buffer;
    r.r[2] = (int)command[3];
    r.r[3] = flags;
    if (_kernel_swi(lookup.r[0], &r, &r)) {
        out->transport_failed = 1;
        return 0;
    }
    return 1;
}

static int upload_band(SsOutput *out, uint32_t resource, const SsSurface *frame,
                       uint32_t row, uint32_t rows, uint8_t *scratch, SsReadback *readback)
{
    const uint8_t *source = frame->pixels + (size_t)row * frame->pitch;
    uint32_t bytes = rows * frame->pitch;
    uint32_t upload[5] = {DM_BULK_WRITE | DM_NO_REPLY, resource, row, bytes, DM_FORMAT_ABGR8888};
    uint32_t download[4] = {DM_BULK_READ | DM_NO_REPLY, resource, row, bytes};
    uint32_t i;

    ss_dma_copy(out->dma_buffer, source, bytes);
    if (!transfer_band(out, "VCHIQ_BulkQueueTransmit", VCHI_DATA_READ, out->dma_buffer, upload, sizeof(upload)))
        return 0;
    if (!readback)
        return 1;

    memset(scratch, 0xa5, bytes);
    ss_dma_copy(out->dma_buffer, scratch, bytes);
    if (!transfer_band(out, "VCHIQ_BulkQueueReceive", VCHI_COMPLETE, out->dma_buffer, download, sizeof(download)))
        return 0;
    ss_dma_copy(scratch, out->dma_buffer, bytes);
    for (i = 0; i < bytes; ++i) {
        if (source[i] != scratch[i]) {
            readback->bytes_checked += i;
            readback->expected = source[i];
            readback->received = scratch[i];
            readback->mismatch = 1;
            return 0;
        }
    }
    readback->bytes_checked += bytes;
    return 1;
}

static int show_resource(SsOutput *out, uint32_t next, SsRect dest)
{
    uint32_t start[2] = {DM_UPDATE_START, 0};
    uint32_t submit[2] = {DM_UPDATE_SUBMIT_SYNC, 0};
    uint32_t update = handle_command(out, start, sizeof(start));
    int changed;

    if (!update)
        return 0;
    submit[1] = update;
    if (out->element) {
        uint32_t change[4] = {DM_ELEMENT_SOURCE | DM_NO_REPLY, update,
                              out->element, out->resource[next]};
        changed = message(out, change, sizeof(change), NULL, 0);
    } else {
        uint32_t add[27] = {DM_ELEMENT_ADD, update, out->display, AUDIENCE_LAYER,
                            dest.x, dest.y, dest.width, dest.height, out->resource[next],
                            0, 0, out->width << 16, out->height << 16, 0, 1, 255};
        out->element = handle_command(out, add, sizeof(add));
        changed = out->element != 0;
    }

    if (out->notify_service && changed) {
        _kernel_swi_regs clock = {{0}};
        uint32_t queue[3] = {DM_UPDATE_SUBMIT | DM_NO_REPLY, update, 1};
        if (_kernel_swi(0x42, &clock, &clock)) {
            status_command(out, submit, sizeof(submit));
            return 0;
        }
        *out->notify_word = 0;
        if (!message(out, queue, sizeof(queue), NULL, 0))
            return 0;
        out->queued_update = update;
        out->queued_index = next;
        out->queued_at = (uint32_t)clock.r[0];
        return 1;
    }
    if (!status_command(out, submit, sizeof(submit)) || !changed)
        return 0;
    out->front = next;
    return 1;
}

static int poll_mirror_reply(uint32_t service, uint32_t started, uint32_t *value)
{
    _kernel_swi_regs r = {{0}};
    uint32_t reply[16];
    r.r[0] = (int)service;
    r.r[1] = (int)reply;
    r.r[2] = sizeof(reply);
    if (native_swi("VCHIQ_MsgDequeue", &r)) {
        if (r.r[2] < 4)
            return -1;
        *value = reply[0];
        return 1;
    }
    return !_kernel_swi(0x42, &r, &r) && (uint32_t)r.r[0] - started < 50u ? 0 : -1;
}

static int poll_snapshot(SsOutput *out)
{
    uint32_t status;
    int ready = poll_mirror_reply(out->service, out->capture_at, &status);
    if (ready > 0) {
        out->capture_waiting = 0;
        out->mirror_pending = status == 0;
        return out->mirror_pending;
    }
    return ready == 0;
}

int ss_output_mirror_poll(SsOutput *out)
{
    if (!out->notify_service || out->failed)
        return 0;
    *out->notify_word = 0;
    if (out->capture_waiting && !poll_snapshot(out))
        goto failed;
    if (out->queued_update) {
        uint32_t handle;
        int ready = poll_mirror_reply(out->notify_service, out->queued_at, &handle);
        if (ready < 0 || (ready > 0 && handle != out->queued_update))
            goto failed;
        if (ready > 0) {
            out->front = out->queued_index;
            out->queued_update = 0;
            ++out->confirmed_frames;
        }
    }
    return 1;

failed:
    out->failed = 1;
    return 0;
}

static int mode_matches(SsOutput *out, uint32_t display, uint32_t width, uint32_t height)
{
    uint32_t current_width, current_height;
    return read_mode(out, display, &current_width, &current_height) &&
           current_width == width && current_height == height;
}

static int cached_output_mode_matches(SsOutput *out, unsigned source)
{
    _kernel_swi_regs r = {{0}};
    unsigned mask = 1u << source;
    uint32_t now;

    if (_kernel_swi(0x42, &r, &r))
        return 0;
    now = (uint32_t)r.r[0];
    if ((out->modes_checked & mask) && now - out->mode_checked_at[source] < OUTPUT_MODE_INTERVAL_CS)
        return 1;
    if (!mode_matches(out, source ? out->mirror_source : out->display,
                       source ? out->source_width : out->display_width,
                       source ? out->source_height : out->display_height))
        return 0;
    out->modes_checked |= mask;
    out->mode_checked_at[source] = now;
    return 1;
}

int ss_output_mirror_capture(SsOutput *out)
{
    uint32_t next = out->front ^ 1u;
    uint32_t snapshot[4] = {DM_SNAPSHOT, out->mirror_source, 0, 0};

    if (out->notify_service) {
        for (next = 0; next < 3; ++next)
            if (next != out->front && (!out->queued_update || next != out->queued_index))
                break;
        if (next == 3)
            return 0;
    }

    if (out->failed || out->mirror_pending || out->capture_waiting || !out->mirror_source || !out->resource[next])
        return 0;
    snapshot[2] = out->resource[next];
    if (!cached_output_mode_matches(out, 1))
        goto failed;
    out->capture_index = next;
    if (out->async_capture) {
        _kernel_swi_regs clock = {{0}};
        if (_kernel_swi(0x42, &clock, &clock) || !message(out, snapshot, sizeof(snapshot), NULL, 0))
            goto failed;
        out->capture_at = (uint32_t)clock.r[0];
        out->capture_waiting = 1;
        return 1;
    }
    if (status_command(out, snapshot, sizeof(snapshot))) {
        out->mirror_pending = 1;
        return 1;
    }
failed:
    out->failed = 1;
    return 0;
}

int ss_output_mirror_commit(SsOutput *out)
{
    SsRect dest;

    if (out->failed || !out->mirror_pending || out->queued_update)
        return 0;
    out->mirror_pending = 0;
    if (cached_output_mode_matches(out, 0) &&
        ss_fit(out->source_width, out->source_height, out->display_width, out->display_height, &dest) &&
        show_resource(out, out->capture_index, dest))
        return 1;
    out->failed = 1;
    return 0;
}

int ss_output_mirror_frame(SsOutput *out)
{
    return ss_output_mirror_capture(out) && ss_output_mirror_commit(out);
}

static int can_present(const SsOutput *out, const SsSurface *frame)
{
    return !out->failed && out->display && out->dma_buffer && ss_surface_valid(frame) &&
           frame->width == out->width && frame->height == out->height &&
           frame->pitch == out->pitch && frame->order == SS_RGB_BYTES;
}

int ss_output_viewport_step(SsOutput *out, const SsSurface *frame)
{
    uint32_t row = out->viewport_row, next = out->front ^ 1u;
    SsRect dest;

    if (!can_present(out, frame) || !ss_fit(out->width, out->height, out->display_width, out->display_height, &dest))
        return -1;
    if (!row && !mode_matches(out, out->display, out->display_width, out->display_height))
        goto failed;
    if (row < out->height) {
        uint32_t rows = out->height - row;
        SsReadback readback = {0};

        if (rows > out->upload_rows)
            rows = out->upload_rows;
        if (!upload_band(out, out->resource[next], frame, row, rows, out->viewport_verify,
                         out->viewport_verify ? &readback : NULL))
            goto failed;
        out->viewport_row += rows;
        return 0;
    }
    if (!mode_matches(out, out->display, out->display_width, out->display_height) ||
        !show_resource(out, next, dest))
        goto failed;
    free(out->viewport_verify);
    out->viewport_verify = NULL;
    out->viewport_row = 0;
    return 1;

failed:
    out->failed = 1;
    return -1;
}

static int driver_snapshot(unsigned action, uint32_t target, const uint8_t **pixels)
{
    enum { X = 0x20000, OS_SCREEN_MODE = 0x65, OS_CALL_VECTOR = 0x34,
           GRAPHICS_VECTOR = 0x2a, GRAPHICS_RENDER = 13, SNAPSHOT = 0x53455854 };
    _kernel_swi_regs r = {{0}};

    r.r[0] = 11;
    r.r[1] = -1;
    if (_kernel_swi(OS_SCREEN_MODE | X, &r, &r) || (unsigned)r.r[1] > 255)
        return 0;
    r.r[4] = (int)(((unsigned)r.r[1] << 24) | GRAPHICS_RENDER);
    r.r[0] = 0;
    r.r[1] = SNAPSHOT;
    r.r[2] = (int)action;
    r.r[3] = (int)target;
    r.r[9] = GRAPHICS_VECTOR;
    if (_kernel_swi(OS_CALL_VECTOR | X, &r, &r) || r.r[4])
        return 0;
    if (pixels)
        *pixels = (const uint8_t *)r.r[3];
    return 1;
}

static unsigned inactive_viewport_bank(const SsOutput *out)
{
    if (out->viewport_direct == 2)
        return out->front ^ 1u;
    for (unsigned i = 0; i < (unsigned)out->viewport_direct; ++i) {
        if ((out->element && i == out->front) || (out->queued_update && i == out->queued_index))
            continue;
        if (!out->viewport_verify || !(out->viewport_checked & (1u << i)))
            return i;
    }
    return 3;
}

static int snapshot_canvas_matches(const SsOutput *out)
{
    if (!viewport_size_supported(out->width, out->height) || out->pitch != out->width * 4u)
        return 0;
    if (driver_snapshot(5, (out->height << 16) | out->width, NULL))
        return 1;
    /* Older BCMVideo builds only expose the 1080p capture. */
    return out->width == 1920 && out->height == 1080 && driver_snapshot(2, 0, NULL);
}

/* Full-width bands fit the viewport transport's existing PCI scratch allocation. */
enum { SS_BAND_ROWS = 64, SS_SNAPSHOT_UNCHANGED = 2 };

extern int ss_framebuffer_equal(const uint8_t *source, const uint8_t *reference, unsigned bytes);
extern void ss_framebuffer_copy(uint8_t *target, const uint8_t *source, unsigned bytes);

static const uint8_t *band_framebuffer(const SsOutput *out)
{
    static const int vars[] = {11, 12, 9, 6, 148, 149, -1};
    _kernel_swi_regs r = {{0}};
    uint32_t values[6];
    uint8_t left[2];
    unsigned offset;

    r.r[0] = (int)vars;
    r.r[1] = (int)values;
    if (_kernel_swi(0x31, &r, &r) || values[0] + 1 != 2 * out->width ||
        values[1] + 1 != out->height || values[2] != 5 || values[3] != 2 * out->pitch ||
        !values[4] || values[4] != values[5])
        return NULL;
    r.r[0] = (int)"ScreenTwo$SecondaryLeft";
    r.r[1] = (int)left;
    r.r[2] = sizeof(left);
    r.r[3] = 0;
    r.r[4] = 3;
    if (_kernel_swi(0x23, &r, &r) || r.r[2] != 1 || (left[0] != '0' && left[0] != '1'))
        return NULL;
    offset = left[0] == '1' ? 0 : out->pitch;
    return (const uint8_t *)(values[4] + offset);
}

static int band_sync_graphics(void)
{
    _kernel_swi_regs r = {{0}};
    r.r[0] = 11;
    r.r[1] = -1;
    if (_kernel_swi(0x65, &r, &r) || (unsigned)r.r[1] > 255)
        return 0;
    r.r[4] = (int)(((unsigned)r.r[1] << 24) | 13);
    r.r[0] = 1; /* GraphicsV Render NOP, wait for pending drawing. */
    r.r[1] = 0;
    r.r[9] = 0x2a;
    return !_kernel_swi(0x34, &r, &r) && !r.r[4];
}

static unsigned band_end(const SsOutput *out, unsigned first)
{
    return out->height - first > SS_BAND_ROWS ? first + SS_BAND_ROWS : out->height;
}

static unsigned capture_changed_bands(SsOutput *out, const uint8_t *source)
{
    /* Sample evenly spaced rows, with complete coverage over four passes.
       Keep comparing raw pixels so a sampled change cannot be lost to a hash collision. */
    static const unsigned row_offsets[] = {0, 2, 1, 3};
    const unsigned row_step = sizeof(row_offsets) / sizeof(row_offsets[0]);
    unsigned offset = row_offsets[out->band_scan_phase], dirty = 0;

    out->band_scan_phase = (out->band_scan_phase + 1) % row_step;
    for (unsigned first = 0; first < out->height; first += SS_BAND_ROWS) {
        unsigned end = band_end(out, first), row = first;

        if (out->band_initialised) {
            for (row += offset; row < end; row += row_step) {
                if (!ss_framebuffer_equal(source + (size_t)row * 2 * out->pitch,
                                          out->band_frame + (size_t)row * out->pitch,
                                          out->pitch))
                    break;
            }
        }
        if (row >= end)
            continue;
        for (row = first; row < end; ++row)
            ss_framebuffer_copy(out->band_frame + (size_t)row * out->pitch,
                                source + (size_t)row * 2 * out->pitch, out->pitch);
        dirty |= 1u << (first / SS_BAND_ROWS);
    }
    out->band_initialised = 1;
    return dirty;
}

static int upload_changed_band(SsOutput *out, unsigned next, unsigned first)
{
    unsigned bytes = (band_end(out, first) - first) * out->pitch;
    uint32_t upload[5] = {DM_BULK_WRITE | DM_NO_REPLY, out->resource[next], first,
                          bytes, DM_FORMAT_ABGR8888};

    ss_framebuffer_copy(out->dma_buffer, out->band_frame + (size_t)first * out->pitch, bytes);
    return transfer_band(out, "VCHIQ_BulkQueueTransmit", VCHI_COMPLETE,
                         out->dma_buffer, upload, sizeof(upload));
}

static int read_band_frame(SsOutput *out, unsigned bank, unsigned first, unsigned rows)
{
    unsigned bytes = rows * out->pitch;
    uint32_t download[4] = {DM_BULK_READ | DM_NO_REPLY, out->resource[bank], first, bytes};

    return transfer_band(out, "VCHIQ_BulkQueueReceive", VCHI_COMPLETE,
                         out->dma_buffer, download, sizeof(download)) &&
           ss_framebuffer_equal(out->dma_buffer, out->band_frame + (size_t)first * out->pitch, bytes);
}

static int ss_output_band_step(SsOutput *out, SsRect dest, unsigned *capture_cs)
{
    unsigned next, stale;

    if (out->queued_update) {
        if (!ss_output_mirror_poll(out))
            return -1;
        if (out->queued_update)
            return 0;
    }
    next = out->front ^ 1u;
    if (!out->band_writing) {
        const uint8_t *source = band_framebuffer(out);
        _kernel_swi_regs clock = {{0}};
        unsigned start, changed;

        if (!source || !cached_output_mode_matches(out, 0) || !band_sync_graphics())
            return -1;
        _kernel_swi(0x42, &clock, &clock);
        start = (unsigned)clock.r[0];
        changed = capture_changed_bands(out, source);
        _kernel_swi(0x42, &clock, &clock);
        *capture_cs = (unsigned)clock.r[0] - start;
        if (!changed)
            return SS_SNAPSHOT_UNCHANGED;
        out->band_stale[0] |= changed;
        out->band_stale[1] |= changed;
        out->band_writing = 1;
    }
    stale = out->band_stale[next];
    if (stale) {
        unsigned band = 0;

        while (!(stale & (1u << band)))
            ++band;
        if (!upload_changed_band(out, next, band * SS_BAND_ROWS))
            return -1;
        out->band_stale[next] &= ~(1u << band);
        if (out->band_stale[next])
            return 0;
    }
    if (!(out->viewport_checked & (1u << next))) {
        unsigned first = out->viewport_verify_row, rows = out->height - first;

        if (rows > out->upload_rows)
            rows = out->upload_rows;
        if (!read_band_frame(out, next, first, rows))
            return -1;
        out->viewport_verify_row += rows;
        if (out->viewport_verify_row < out->height)
            return 0;
        out->viewport_verify_row = 0;
        out->viewport_checked |= 1u << next;
    }
    if (!show_resource(out, next, dest))
        return -1;
    if (out->viewport_checked == 3 && !out->viewport_notifications) {
        out->viewport_notifications = claim_notify_callback(out) &&
            open_service(out->instance, &out->notify_service, UPDATE_SERVICE,
                         (uint32_t)out->notify_code) ? 1 : -1;
    }
    out->band_writing = 0;
    return 1;
}

int ss_output_snapshot_step(SsOutput *out, unsigned *capture_cs)
{
    uint32_t row = out->viewport_row, next;
    SsRect dest;

    *capture_cs = 0;
    if (out->failed || !out->display || !out->dma_buffer)
        return -1;
    if (!ss_fit(out->width, out->height, out->display_width, out->display_height, &dest))
        return -1;
    if (!snapshot_canvas_matches(out))
        return row || out->element ? -1 : -2;
    if (!out->viewport_direct &&
        out->height <= 32u * SS_BAND_ROWS && out->upload_rows >= SS_BAND_ROWS &&
        out->pitch % 32 == 0 && band_framebuffer(out) && band_sync_graphics()) {
        out->band_frame = malloc((size_t)out->pitch * out->height);
        if (out->band_frame)
            out->viewport_direct = -1;
    }
    if (out->band_frame) {
        int result = ss_output_band_step(out, dest, capture_cs);

        if (result < 0)
            goto failed;
        return result;
    }
    if (!out->viewport_direct) {
        out->viewport_direct = driver_snapshot(4, 0, NULL) ? lock_viewport(out) : -1;
        if (out->viewport_direct < 0 && !unlock_viewport(out))
            goto failed;
    }
    /* With two buffers the one being replaced remains busy until vblank. */
    if (out->viewport_direct > 0 && out->queued_update) {
        if (!ss_output_mirror_poll(out))
            goto failed;
        if (out->queued_update && out->viewport_direct == 2)
            return 0;
    }
    if (row == 0 && !out->viewport_snapshot && !out->viewport_prepared) {
        _kernel_swi_regs clock = {{0}};
        unsigned start;

        if (!cached_output_mode_matches(out, 0))
            goto failed;
        if (!out->viewport_verify && !out->viewport_notifications) {
            /* The first verified frame uses the synchronous path. For later
               frames, capture can overlap the previous frame's vertical sync. */
            out->viewport_notifications = claim_notify_callback(out) &&
                open_service(out->instance, &out->notify_service, UPDATE_SERVICE,
                             (uint32_t)out->notify_code) ? 1 : -1;
        }
        _kernel_swi(0x42, &clock, &clock);
        start = (unsigned)clock.r[0];
        out->last_command = 0x53455854; /* Driver capture stage in SecondScreen_Status. */
        if ((out->viewport_direct < 0 || out->viewport_verify) &&
            (!driver_snapshot(0, 0, &out->viewport_snapshot) || !out->viewport_snapshot)) {
            if (!out->element)
                return -2;
            goto failed;
        }
        if (out->viewport_direct > 0) {
            next = inactive_viewport_bank(out);
            if (next < 3 && driver_snapshot(3, out->viewport_bus[next], NULL)) {
                out->viewport_prepared = next + 1u;
            } else {
                out->viewport_direct = -1;
                if (!unlock_viewport(out))
                    goto failed;
            }
        }
        _kernel_swi(0x42, &clock, &clock);
        *capture_cs = (unsigned)clock.r[0] - start;
        if (out->viewport_direct < 0 && !out->viewport_snapshot)
            return 0;
    }
    if (out->queued_update) {
        if (!ss_output_mirror_poll(out))
            goto failed;
        if (out->queued_update)
            return 0;
    }
    next = out->viewport_direct > 0 ? out->viewport_prepared - 1u : (out->front == 0);
    if (out->viewport_direct < 0 && row < out->height) {
        uint32_t rows = out->height - row;
        uint32_t upload[5] = {DM_BULK_WRITE | DM_NO_REPLY, out->resource[next], row, 0, DM_FORMAT_ABGR8888};
        const uint8_t *pixels = out->viewport_snapshot + (size_t)row * out->pitch;

        if (rows > SS_SNAPSHOT_ROWS)
            rows = SS_SNAPSHOT_ROWS;
        upload[3] = rows * out->pitch;
        if (!transfer_band(out, "VCHIQ_BulkQueueTransmit", VCHI_COMPLETE, pixels, upload, sizeof(upload)))
            goto failed;
        out->viewport_row += rows;
        if (out->viewport_row < out->height || out->viewport_verify || out->viewport_notifications <= 0)
            return 0;
    }
    if (out->viewport_verify && out->viewport_verify_row < out->height) {
        /* Read back the actual output buffer before showing it. Read in
           small bands to fit the existing PCI scratch allocation. */
        uint32_t row_to_read = out->viewport_verify_row;
        uint32_t rows = out->height - row_to_read;
        uint32_t download[4] = {DM_BULK_READ | DM_NO_REPLY, out->resource[next], row_to_read, 0};
        const uint8_t *pixels = out->viewport_snapshot + (size_t)row_to_read * out->pitch;

        if (rows > out->upload_rows)
            rows = out->upload_rows;
        download[3] = rows * out->pitch;
        if (!transfer_band(out, "VCHIQ_BulkQueueReceive", VCHI_COMPLETE, out->dma_buffer, download, sizeof(download)))
            goto failed;
        if (memcmp(pixels, out->dma_buffer, download[3])) {
            if (out->viewport_direct < 0 || !unlock_viewport(out))
                goto failed;
            out->viewport_direct = -1;
            out->viewport_verify_row = 0;
            out->viewport_prepared = 0;
            return 0;
        }
        out->viewport_verify_row += rows;
        return 0;
    }
    if (!cached_output_mode_matches(out, 0) || !show_resource(out, next, dest))
        goto failed;
    out->viewport_checked |= 1u << next;
    if (out->viewport_direct < 0 || out->viewport_checked == (1u << out->viewport_direct) - 1u) {
        free(out->viewport_verify);
        out->viewport_verify = NULL;
    }
    out->viewport_row = 0;
    out->viewport_verify_row = 0;
    out->viewport_prepared = 0;
    out->viewport_snapshot = NULL;
    return 1;

failed:
    out->failed = 1;
    return -1;
}

static int present(SsOutput *out, const SsSurface *frame, uint8_t *scratch, SsReadback *readback)
{
    uint32_t row, rows, next = out->front ^ 1u;
    SsRect dest = {out->x, out->y, out->width, out->height};

    if (!can_present(out, frame))
        return 0;
    if (!mode_matches(out, out->display, out->display_width, out->display_height))
        goto failed;
    for (row = 0; row < out->height; row += rows) {
        rows = out->height - row;
        if (rows > out->upload_rows)
            rows = out->upload_rows;
        if (!upload_band(out, out->resource[next], frame, row, rows, scratch, readback))
            goto failed;
    }
    if (show_resource(out, next, dest))
        return 1;

failed:
    out->failed = 1;
    return 0;
}

int ss_output_present(SsOutput *out, const SsSurface *frame)
{
    return present(out, frame, NULL, NULL);
}

int ss_output_present_verified(SsOutput *out, const SsSurface *frame, uint8_t *scratch,
                               SsReadback *readback)
{
    memset(readback, 0, sizeof(*readback));
    return present(out, frame, scratch, readback);
}

int ss_output_close(SsOutput *out)
{
    int ok = 1;
    int service_closed = 1;
    int notify_closed = 1;
    int detached = !out->element;

    free(out->viewport_verify);
    out->viewport_verify = NULL;
    free(out->band_frame);
    out->band_frame = NULL;

    while (out->queued_update && out->viewport_notifications > 0 && !out->failed) {
        if (!ss_output_mirror_poll(out)) {
            ok = 0;
            break;
        }
    }

    /* A forced close can arrive while the snapshot reply is still on DISP. */
    while (out->capture_waiting && !out->transport_failed) {
        if (!poll_snapshot(out)) {
            if (out->capture_waiting) {
                out->transport_failed = 1;
                detached = 0;
                ok = 0;
            }
            break;
        }
    }
    if (out->element) {
        uint32_t start[2] = {DM_UPDATE_START, 0};
        uint32_t update = handle_command(out, start, sizeof(start));
        uint32_t remove[3] = {DM_ELEMENT_REMOVE | DM_NO_REPLY, update, out->element};
        uint32_t submit[2] = {DM_UPDATE_SUBMIT_SYNC, update};
        int removed = update && message(out, remove, sizeof(remove), NULL, 0);
        int submitted = update && status_command(out, submit, sizeof(submit));
        detached = removed && submitted;
        if (!detached)
            ok = 0;
    }
    if (out->display) {
        uint32_t close[2] = {DM_DISPLAY_CLOSE | DM_NO_REPLY, out->display};
        if (!message(out, close, sizeof(close), NULL, 0))
            ok = 0;
    }
    if (out->mirror_source && out->mirror_source != out->display) {
        uint32_t close[2] = {DM_DISPLAY_CLOSE | DM_NO_REPLY, out->mirror_source};
        if (!message(out, close, sizeof(close), NULL, 0))
            ok = 0;
    }
    /* A queued asynchronous update may still access these buffers if removal failed. */
    if ((detached || (!out->notify_service && !out->viewport_bus[0] && !out->viewport_bus[1] && !out->viewport_bus[2])) &&
        (!unlock_viewport(out) || !release_resources(out)))
        ok = 0;
    if (out->notify_service && !vchi("VCHIQ_ServiceClose", out->notify_service)) {
        service_closed = 0;
        notify_closed = 0;
        ok = 0;
    }
    if (out->service && !vchi("VCHIQ_ServiceClose", out->service)) {
        service_closed = 0;
        ok = 0;
    }
    if (out->instance && !vchi("VCHIQ_Disconnect", out->instance))
        ok = 0;
    /* An outstanding bulk operation may still access the DMA buffer. */
    if (out->dma_buffer) {
        if (service_closed && !vchi("PCI_RAMFree", (uint32_t)out->dma_buffer))
            ok = 0;
        out->dma_buffer = NULL;
    }
    if (out->callback_code) {
        /* A service that failed to close may still call the resident stub. */
        if (service_closed) {
            _kernel_swi_regs r = {{0}};
            r.r[0] = 7; /* OS_Module: free RMA */
            r.r[2] = (int)out->callback_code;
            if (_kernel_swi(0x1e, &r, &r))
                ok = 0;
        }
        out->callback_code = 0;
    }
    if (out->notify_code && notify_closed && (!out->async_capture || service_closed)) {
        _kernel_swi_regs r = {{0}};
        r.r[0] = 7;
        r.r[2] = (int)out->notify_code;
        if (_kernel_swi(0x1e, &r, &r))
            ok = 0;
    }
    out->instance = out->service = out->display = out->element = out->mirror_source = 0;
    out->mirror_pending = 0;
    out->capture_waiting = 0;
    out->queued_update = out->notify_service = 0;
    out->notify_code = NULL;
    out->notify_word = NULL;
    out->resource[0] = out->resource[1] = out->resource[2] = 0;
    if (!ok)
        out->cleanup_failed = 1;
    return !out->cleanup_failed;
}
