#include "surface.h"
#include "probe.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t board, count, first, second, damaged_tag;
    unsigned calls;
} Mock;

static int firmware(uint32_t *packet, void *opaque)
{
    Mock *mock = opaque;
    assert(packet[0] == 28 && packet[1] == 0 && packet[3] == 4 &&
           packet[4] == 0 && packet[6] == 0);
    ++mock->calls;
    packet[1] = 0x80000000u;
    packet[4] = packet[2] == mock->damaged_tag ? 0x80000003u : 0x80000004u;
    switch (packet[2]) {
    case SS_BOARD_REVISION: packet[5] = mock->board; break;
    case SS_FIRMWARE_REVISION: packet[5] = 123; break;
    case SS_DISPLAY_COUNT: packet[5] = mock->count; break;
    case SS_DISPLAY_ID: packet[5] = packet[5] == 0 ? mock->first : mock->second; break;
    default: assert(0); /* The probe must never select or modify a display. */
    }
    return 1;
}

static void probe_cases(void)
{
    Mock mock = {0xa03111, 2, 2, 7, 0, 0};
    SsProbe probe;
    assert(ss_probe(&probe, firmware, &mock) && mock.calls == 5);
    assert(probe.board == mock.board && probe.firmware == 123 && probe.count == 2);
    mock.board = 0xa03140;
    assert(ss_probe(&probe, firmware, &mock));
    mock.board = 0xc03130;
    assert(ss_probe(&probe, firmware, &mock));
    mock.first = 7;
    mock.second = 2;
    assert(!ss_probe(&probe, firmware, &mock));
    assert(ss_probe_has_hdmi_pair(&probe));
    mock.count = 1;
    assert(!ss_probe(&probe, firmware, &mock) && probe.first == 7 && probe.second == 0);
    assert(!ss_probe_has_hdmi_pair(&probe));
    mock.count = 2;
    mock.first = 2;
    mock.second = 7;
    mock.damaged_tag = SS_DISPLAY_ID;
    assert(!ss_probe(&probe, firmware, &mock) && probe.last_tag == SS_DISPLAY_ID &&
           probe.tag_status == 0x80000003u);
    assert(!ss_probe_has_hdmi_pair(&probe));
    mock.calls = 0;
    mock.board = 0xa02082;
    assert(!ss_probe(&probe, firmware, &mock) && mock.calls == 1);
}

static int framebuffer_firmware(uint32_t *packet, void *opaque)
{
    uint32_t reply_length = *(const uint32_t *)opaque;
    assert(packet[0] == 88 && packet[1] == 0 && packet[2] == SS_DISPLAY_SETTINGS &&
           packet[3] == 64 && packet[4] == 0 && packet[5] == 1 && packet[21] == 0);
    packet[1] = 0x80000000u;
    packet[4] = 0x80000000u | reply_length;
    packet[9] = 7680;
    packet[11] = 1080;
    packet[14] = 0xc2000000u;
    return 1;
}

static void route_cases(void)
{
    SsProbe probe = {.count = 2, .first = SS_HDMI1, .second = SS_HDMI0};
    SsFramebuffer framebuffers[2] = {{.valid = 1}};
    uint32_t length = 64;

    framebuffers[1] = ss_framebuffer_settings(framebuffer_firmware, &length, 1);
    assert(framebuffers[1].valid && framebuffers[1].pitch == 7680 &&
           framebuffers[1].virtual_height == 1080);
    assert(ss_desktop_display(&probe, framebuffers, 0x02001000) == SS_HDMI0);
    assert(!ss_desktop_display(&probe, framebuffers, 0x03000000));

    framebuffers[0] = framebuffers[1];
    framebuffers[0].bus_address = 0x42000000;
    assert(!ss_desktop_display(&probe, framebuffers, 0x02001000));
    framebuffers[0].bus_address = 0x41000000;
    assert(ss_desktop_display(&probe, framebuffers, 0x01001000) == SS_HDMI1);
    assert(ss_desktop_display(&probe, framebuffers, 0x02001000) == SS_HDMI0);

    framebuffers[0].pitch = UINT32_MAX;
    assert(!ss_desktop_display(&probe, framebuffers, 0x02001000));
    framebuffers[0].valid = 0;
    assert(!ss_desktop_display(&probe, framebuffers, 0x02001000));
    length = 36;
    assert(!ss_framebuffer_settings(framebuffer_firmware, &length, 1).valid);
    length = 40;
    assert(ss_framebuffer_settings(framebuffer_firmware, &length, 1).valid);
}

static void pixel_cases(void)
{
    uint8_t source_data[8] = {10, 20, 30, 40, 50, 60, 70, 80};
    uint8_t data[24];
    SsSurface surface = {data, sizeof(data), 2, 2, 12, SS_BGR_BYTES};
    SsSurface source = {source_data, sizeof(source_data), 2, 1, 8, SS_RGB_BYTES};
    SsRect all = {0, 0, 2, 2};
    SsRect corner = {1, 1, 1, 1};
    SsRect oob = {1, 1, 2, 1};
    const uint8_t expected[] = {30, 20, 10, 255, 70, 60, 50, 255};

    memset(data, 0xab, sizeof(data));
    assert(ss_fill(&surface, corner, 0xfedcba));
    assert(data[16] == 0xba && data[17] == 0xdc && data[18] == 0xfe && data[19] == 255);
    assert(data[15] == 0xab && data[20] == 0xab);
    assert(!ss_fill(&surface, oob, 0));
    assert(ss_blit(&surface, all, &source));
    assert(!memcmp(data, expected, 8) && !memcmp(data + 12, expected, 8));
    assert(data[8] == 0xab && data[23] == 0xab);
    surface.bytes--;
    assert(!ss_surface_valid(&surface));
    surface.bytes++;
    surface.pitch = 0;
    assert(!ss_surface_valid(&surface));
}

static void aspect_cases(void)
{
    SsRect rect;
    assert(ss_fit(4, 3, 1920, 1080, &rect));
    assert(rect.width == 1440 && rect.height == 1080 && rect.x == 240 && rect.y == 0);
    assert(ss_fit(16, 9, 1920, 1200, &rect));
    assert(rect.width == 1920 && rect.height == 1080 && rect.x == 0 && rect.y == 60);
    assert(!ss_fit(0, 2, 1, 1, &rect));
    assert(!ss_fit(1, UINT32_MAX, 1, 1, &rect));
}

int main(void)
{
    probe_cases();
    route_cases();
    pixel_cases();
    aspect_cases();
    puts("SecondScreen core tests passed");
    return 0;
}
