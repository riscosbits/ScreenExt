#ifndef SECOND_SCREEN_PROBE_H
#define SECOND_SCREEN_PROBE_H
#include <stdint.h>

enum {
    SS_FIRMWARE_REVISION = 0x00000001,
    SS_BOARD_REVISION = 0x00010002,
    SS_DISPLAY_COUNT = 0x00040013,
    SS_DISPLAY_SETTINGS = 0x00040014,
    SS_DISPLAY_ID = 0x00040016,
    SS_HDMI0 = 2,
    SS_HDMI1 = 7
};

typedef struct {
    uint32_t board, firmware, count, first, second;
    uint32_t last_tag, message_status, tag_status;
} SsProbe;

typedef struct {
    uint32_t message_status, tag_status;
    uint32_t bus_address, pitch, virtual_height;
    int valid;
} SsFramebuffer;

typedef int (*SsPropertyCall)(uint32_t *packet, void *opaque);

int ss_probe(SsProbe *probe, SsPropertyCall call, void *opaque);
int ss_supported_board(uint32_t board);
int ss_probe_has_hdmi_pair(const SsProbe *probe);
SsFramebuffer ss_framebuffer_settings(SsPropertyCall call, void *opaque, uint32_t index);
uint32_t ss_desktop_display(const SsProbe *probe, const SsFramebuffer framebuffers[2],
                            uint32_t display_address);
#endif
