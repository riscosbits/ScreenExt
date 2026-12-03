#include "probe.h"

static int read_property(SsProbe *probe, SsPropertyCall call, void *opaque,
                         uint32_t tag, uint32_t argument, uint32_t *result)
{
    uint32_t packet[7] = {28, 0, tag, 4, 0, argument, 0};
    int sent = call(packet, opaque);
    probe->last_tag = tag;
    probe->message_status = packet[1];
    probe->tag_status = packet[4];
    if (!sent || packet[0] != sizeof(packet) || packet[1] != 0x80000000u ||
        packet[2] != tag || packet[3] != 4 ||
        packet[4] != 0x80000004u || packet[6] != 0)
        return 0;
    *result = packet[5];
    return 1;
}

int ss_supported_board(uint32_t board)
{
    uint32_t model = (board >> 4) & 255;
    return (board & (1u << 23)) && ((board >> 12) & 15) == 3 &&
           (model == 0x11 || model == 0x13 || model == 0x14);
}

int ss_probe(SsProbe *probe, SsPropertyCall call, void *opaque)
{
    SsProbe empty = {0};
    *probe = empty;
    if (!read_property(probe, call, opaque, SS_BOARD_REVISION, 0, &probe->board))
        return 0;

    if (!ss_supported_board(probe->board))
        return 0;

    if (!read_property(probe, call, opaque, SS_FIRMWARE_REVISION, 0, &probe->firmware) ||
        !read_property(probe, call, opaque, SS_DISPLAY_COUNT, 0, &probe->count) ||
        probe->count == 0 || probe->count > 2 ||
        !read_property(probe, call, opaque, SS_DISPLAY_ID, 0, &probe->first) ||
        probe->count != 2 ||
        !read_property(probe, call, opaque, SS_DISPLAY_ID, 1, &probe->second))
        return 0;

    return probe->first == SS_HDMI0 && probe->second == SS_HDMI1;
}

int ss_probe_has_hdmi_pair(const SsProbe *probe)
{
    return probe->count == 2 &&
           ((probe->first == SS_HDMI0 && probe->second == SS_HDMI1) ||
            (probe->first == SS_HDMI1 && probe->second == SS_HDMI0));
}

SsFramebuffer ss_framebuffer_settings(SsPropertyCall call, void *opaque, uint32_t index)
{
    /* Downstream Linux requests 64 bytes. The first ten words hold the
       display index, geometry and framebuffer bus address on 32-bit ARM. */
    uint32_t packet[22] = {sizeof(packet), 0, SS_DISPLAY_SETTINGS, 64, 0, index};
    SsFramebuffer fb = {0};
    int sent = call(packet, opaque);
    uint32_t length = packet[4] & 0x7fffffffu;
    fb.message_status = packet[1];
    fb.tag_status = packet[4];
    if (!sent || packet[0] != sizeof(packet) || packet[1] != 0x80000000u ||
        packet[2] != SS_DISPLAY_SETTINGS || packet[3] != 64 ||
        !(packet[4] & 0x80000000u) || length < 40 || length > 64 || length % 4 ||
        packet[5] != index || packet[21] != 0)
        return fb;

    fb.pitch = packet[9];
    fb.virtual_height = packet[11];
    fb.bus_address = packet[14];
    fb.valid = 1;
    return fb;
}

uint32_t ss_desktop_display(const SsProbe *probe, const SsFramebuffer framebuffers[2],
                            uint32_t display_address)
{
    const uint32_t video_memory_limit = 0x40000000u;
    const uint32_t ids[2] = {probe->first, probe->second};
    uint32_t matched = 0;
    unsigned i;

    if (!display_address || display_address >= video_memory_limit || !ss_probe_has_hdmi_pair(probe))
        return 0;

    for (i = 0; i < 2; ++i) {
        const SsFramebuffer *fb = &framebuffers[i];
        uint32_t start = fb->bus_address & (video_memory_limit - 1);
        uint64_t bytes = (uint64_t)fb->pitch * fb->virtual_height;
        uint64_t end = (uint64_t)start + bytes;
        if (!fb->valid)
            return 0;
        if (!fb->bus_address)
            continue;
        if (!start || !bytes || end > video_memory_limit)
            return 0;
        if (display_address >= start && display_address < end) {
            if (matched)
                return 0;
            matched = ids[i];
        }
    }
    return matched;
}
