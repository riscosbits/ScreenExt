#include "platform.h"
#include "kernel.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Exercise the RISC OS backend with two firmware IDs in reversed order. */
enum { PROPERTY = 0x100, INIT, CONNECT, SERVICE, QUEUE, DEQUEUE, BULK, CLOSE,
       DISCONNECT, DMA_ALLOC, DMA_FREE, BULK_READ };
enum { MODE_WIDTH = 1440, MODE_HEIGHT = 900 };
enum { SOURCE_WIDTH = 1366, SOURCE_HEIGHT = 768, SOURCE_HANDLE = 4 };
static const char *const swi_names[] = {
    "BCMSupport_SendTempPropertyBuffer", "VCHIQ_Initialise", "VCHIQ_Connect",
    "VCHIQ_ServiceOpen", "VCHIQ_MsgQueue", "VCHIQ_MsgDequeue", "VCHIQ_BulkQueueTransmit",
    "VCHIQ_ServiceClose", "VCHIQ_Disconnect", "PCI_RAMAlloc", "PCI_RAMFree", "VCHIQ_BulkQueueReceive"
};
static uint32_t callback_instruction, last_command;
static uint32_t width = 192, height = 96, inset = 16;
static uint32_t uploaded_rows, transfer_rows, max_rows = (64 * 1024) / (192 * 4);
static const uint8_t *expected_pixels;
static uint8_t gpu_band[64 * 1024], scratch[64 * 1024];
static uint8_t *dma;
static int area_number;
static int opened, added, changed, removed, freed, dma_freed, corrupt_readback;
static int mirror, snapshots, resources, fail_snapshot, fail_allocate;
static uint32_t mode_handle, open_port, snapshot_resource, closed_displays;
static uint32_t capture_width = SOURCE_WIDTH, capture_height = SOURCE_HEIGHT;
static uint32_t capture_format = 15;
static uint32_t deleted_mirror_resources;
static uint32_t mirror_now, mirror_mode_queries;
static int pipeline, notify_ready, notify_closed;
static int snapshot_ready;
static uint32_t notify_callback_code[6];
static int notify_freed;
static uint32_t expected_capture;
static int tv, tv_connected, tv_duplicate, tv_wrong_primary, tv_wait, tv_close_fails;
static int tv_single, tv_primary_off, tv_bad_edid, tv_spaced, tv_reverse;
static unsigned tv_primary_serial, tv_other_serial;
static uint32_t tv_port, tv_width = MODE_WIDTH;
static int tv_mode_test;
static const char panel_name[] = "Primary", audience_name[] = "Audience";
static const char panel_vendor[] = "PNL", audience_vendor[] = "SND";
static _kernel_oserror unavailable = {1, "No TV-service reply"};

static void make_edid(uint8_t *data, int audience)
{
    const char *vendor = audience ? audience_vendor : panel_vendor;
    const char *name = audience ? audience_name : tv_spaced ? "Same panel" : panel_name;
    unsigned sum = 0, i;
    unsigned id = ((unsigned)(vendor[0] - '@') << 10) |
                  ((unsigned)(vendor[1] - '@') << 5) | (unsigned)(vendor[2] - '@');
    memset(data, 0, 128);
    memset(data + 1, 255, 6);
    data[8] = (uint8_t)(id >> 8);
    data[9] = (uint8_t)id;
    data[12] = tv_primary_serial;
    data[57] = 0xfc;
    memcpy(data + 59, name, strlen(name));
    data[59 + strlen(name)] = '\n';
    for (i = 0; i < 127; ++i)
        sum += data[i];
    data[127] = (uint8_t)(0u - sum + tv_bad_edid);
}

extern void ss_dma_copy(void *destination, const void *source, size_t bytes);

_kernel_oserror *ss_test_swi(int number, _kernel_swi_regs *input, _kernel_swi_regs *output)
{
    _kernel_swi_regs area = {{0}};
    uint32_t *words;
    unsigned i;

    assert(input == output);
    switch (number) {
    case 0x39:
        for (i = 0; i < sizeof(swi_names) / sizeof(*swi_names); ++i)
            if (!strcmp((const char *)input->r[1], swi_names[i])) {
                output->r[0] = (int)i + PROPERTY;
                return NULL;
            }
        assert(0);
        break;
    case 0x1e:
        if (input->r[0] == 6) {
            if (pipeline && input->r[3] == sizeof(notify_callback_code))
                output->r[2] = (int)notify_callback_code;
            else
                output->r[2] = (int)&callback_instruction;
        } else if (pipeline && input->r[2] == (int)notify_callback_code) {
            assert(input->r[0] == 7 && notify_closed == pipeline);
            ++notify_freed;
        }
        else {
            assert(input->r[0] == 7 && input->r[2] == (int)&callback_instruction);
            assert(removed > freed);
            freed++;
        }
        break;
    case 0x6e:
        if (pipeline && input->r[1] == (int)notify_callback_code) {
            assert(input->r[0] == 1 && input->r[2] == (int)(notify_callback_code + 3) &&
                   notify_callback_code[4] == (uint32_t)(notify_callback_code + 5) && !notify_callback_code[5]);
            break;
        }
        assert(input->r[0] == 1 && input->r[1] == (int)&callback_instruction &&
               input->r[2] == (int)&callback_instruction && callback_instruction == 0xe12fff1eu);
        break;
    case 0x42:
        assert(mirror || tv_mode_test);
        output->r[0] = (int)(tv_mode_test ? mirror_now++ : mirror_now);
        break;
    case PROPERTY:
        words = (uint32_t *)input->r[0];
        words[1] = 0x80000000u;
        words[4] = 0x80000004u;
        switch (words[2]) {
        case SS_BOARD_REVISION: words[5] = 0xc03112; break;
        case SS_FIRMWARE_REVISION: words[5] = 0x65e07795; break;
        case SS_DISPLAY_COUNT: words[5] = tv_single ? 1 : 2; break;
        case SS_DISPLAY_ID: words[5] = (words[5] ^ tv_reverse) ? SS_HDMI0 : SS_HDMI1; break;
        case 0x00030020:
            assert(tv && words[3] == 136 && words[5] == 0 && !words[39]);
            words[4] = 0x80000088u;
            make_edid((uint8_t *)(words + 7), tv_wrong_primary);
            break;
        default: assert(0); /* No mailbox selector changes. */
        }
        break;
    case INIT:
        opened++;
        output->r[0] = 1;
        break;
    case SERVICE:
        words = (uint32_t *)input->r[1];
        if (tv)
            assert(words[0] == 1 && words[1] == 1 && words[2] == 0x54565356u && words[6]);
        else if (pipeline && words[2] == 0x55504448u) {
            assert(words[6] == (uint32_t)notify_callback_code);
            output->r[0] = 6;
            break;
        } else
            assert(words[2] == 0x44495350u && words[6] ==
                   (pipeline == 2 ? (uint32_t)notify_callback_code : (uint32_t)&callback_instruction));
        output->r[0] = 2;
        break;
    case QUEUE:
        words = (uint32_t *)input->r[1];
        last_command = words[0] & 0x7fffffffu;
        if (tv) {
            /* Even a request for a different active timing must stay read-only. */
            assert(input->r[2] == 8 && input->r[3] == 4 &&
                   words[0] >> 31 && (last_command == 23 || last_command == 25));
            assert(words[1] == SS_HDMI0 || words[1] == SS_HDMI1);
            tv_port = words[1];
            break;
        }
        if (last_command == 8) {
            open_port = words[1];
            assert(open_port == SS_HDMI1 || (mirror && open_port == SS_HDMI0));
        }
        if (last_command == 14) {
            mode_handle = words[1];
            if (mirror)
                ++mirror_mode_queries;
        }
        if (last_command == 3 && mirror) {
            assert(words[1] == capture_format);
            assert(words[2] == capture_width && words[3] == capture_height);
            ++resources;
        } else if (last_command == 3) {
            assert(words[2] == width && words[3] == height);
        }
        if (last_command == 27) {
            transfer_rows = height - uploaded_rows;
            if (transfer_rows > max_rows)
                transfer_rows = max_rows;
            assert(transfer_rows && words[2] == uploaded_rows && words[3] == transfer_rows * width * 4);
        }
        if (last_command == 28) {
            assert(input->r[2] == 16 && words[2] == uploaded_rows - transfer_rows);
            assert(words[3] == transfer_rows * width * 4);
        }
        if (!mirror && (last_command == 19 || last_command == 22)) {
            assert(uploaded_rows == height);
            uploaded_rows = 0;
        }
        if (mirror && last_command == 30) {
            assert(input->r[2] == 16 && words[1] == SOURCE_HANDLE && words[3] == 0);
            assert(words[2] == (pipeline ? expected_capture : snapshots % 2 ? 5u : 6u));
            snapshot_resource = words[2];
            ++snapshots;
        }
        if (last_command == 19) {
            assert(words[2] == 3 && words[3] > 2000);
            if (mirror) {
                assert(!words[4] && words[5] == 45 && words[6] == MODE_WIDTH && words[7] == 809);
                assert(words[8] == snapshot_resource && words[11] == capture_width * 65536u &&
                       words[12] == capture_height * 65536u);
            } else {
                assert(words[4] == inset && words[5] == inset && words[6] == width && words[7] == height);
            }
            added++;
        }
        if (last_command == 21)
            removed++;
        if (last_command == 22) {
            if (mirror)
                assert(words[3] == snapshot_resource);
            changed++;
        }
        if (mirror && last_command == 15)
            closed_displays |= 1u << words[1];
        if (mirror && last_command == 5)
            deleted_mirror_resources |= 1u << words[1];
        if (pipeline && last_command == 17)
            assert(words[0] >> 31 && input->r[2] == 12 && words[1] == 3 && words[2] == 1);
        break;
    case DEQUEUE:
        words = (uint32_t *)input->r[1];
        memset(words, 0, (size_t)input->r[2]);
        if (pipeline && input->r[0] == 6) {
            assert(!input->r[3]);
            if (!notify_ready)
                return &unavailable;
            words[0] = 3;
            output->r[2] = 4;
            notify_ready = 0;
            break;
        }
        if (tv) {
            assert(input->r[3] == 0);
            if (tv_wait)
                return &unavailable;
            if (last_command == 23) {
                words[0] = words[1] = (tv_port == SS_HDMI1 ? !tv_connected : tv_primary_off) ? 1 : 8;
                words[2] = tv_width;
                words[3] = MODE_HEIGHT;
                words[4] = 60;
                output->r[2] = 44;
            } else {
                int audience = tv_port == SS_HDMI1 && !tv_duplicate;
                strcpy((char *)words, audience ? audience_vendor : panel_vendor);
                strcpy((char *)words + 4, audience ? audience_name : tv_spaced ? "Same_panel" : panel_name);
                words[5] = tv_port == SS_HDMI0 ? tv_primary_serial : tv_other_serial;
                output->r[2] = 24;
            }
            break;
        }
        if (last_command == 14) {
            words[1] = mode_handle == SOURCE_HANDLE ? SOURCE_WIDTH : MODE_WIDTH;
            words[2] = mode_handle == SOURCE_HANDLE ? SOURCE_HEIGHT : MODE_HEIGHT;
        } else if (mirror && last_command == 8) {
            words[0] = open_port == SS_HDMI0 ? SOURCE_HANDLE : 3;
        } else if (mirror && last_command == 3) {
            words[0] = fail_allocate && resources == 2 ? UINT32_MAX : (uint32_t)(4 + resources);
        } else if (mirror && last_command == 30) {
            if (pipeline == 2 && !snapshot_ready)
                return &unavailable;
            if (pipeline == 2)
                snapshot_ready = 0;
            words[0] = fail_snapshot;
        } else if (last_command == 8 || last_command == 3 || last_command == 16 || last_command == 19) {
            words[0] = 3;
        }
        break;
    case BULK:
        assert((uint8_t *)input->r[1] == dma && input->r[3] == 16 && !input->r[4]);
        assert(input->r[2] == (int)(width * transfer_rows * 4));
        ss_dma_copy(gpu_band, dma, input->r[2]);
        assert(!memcmp(gpu_band, expected_pixels + uploaded_rows * width * 4, input->r[2]));
        uploaded_rows += transfer_rows;
        break;
    case BULK_READ:
        assert((uint8_t *)input->r[1] == dma && input->r[3] == 1 && !input->r[4]);
        assert(input->r[2] == (int)(width * transfer_rows * 4));
        ss_dma_copy(scratch, dma, 1);
        assert(scratch[0] == 0xa5);
        if (corrupt_readback)
            gpu_band[42] ^= 0xff;
        ss_dma_copy(dma, gpu_band, input->r[2]);
        break;
    case DMA_ALLOC:
        assert(!mirror);
        assert(input->r[0] == (int)(width * max_rows * 4));
        assert(input->r[1] == 4096 && !input->r[2]);
        assert(!dma);
        area.r[1] = area.r[3] = -1;
        area.r[2] = area.r[5] = sizeof(gpu_band);
        area.r[4] = 2; /* Match the PCI pool's supervisor-only access. */
        area.r[8] = (int)"SecondScreen DMA test";
        assert(!_kernel_swi(0x66, &area, &area));
        area_number = area.r[1];
        dma = (uint8_t *)area.r[3];
        assert(dma && !((uint32_t)dma & 4095u));
        output->r[0] = (int)dma;
        break;
    case DMA_FREE:
        assert((uint8_t *)input->r[0] == dma);
        area.r[0] = 1;
        area.r[1] = area_number;
        assert(!_kernel_swi(0x66, &area, &area));
        dma = NULL;
        dma_freed++;
        break;
    case CONNECT:
        break;
    case CLOSE:
        if (tv && tv_close_fails)
            return &unavailable;
        if (pipeline && input->r[0] == 6)
            ++notify_closed;
        break;
    case DISCONNECT:
        break;
    default:
        assert(0);
    }
    return NULL;
}

static int monitor_check(SsMonitor *monitor, uint32_t now)
{
    ss_monitor_poll(monitor, monitor, now, 0);
    ss_monitor_poll(monitor, monitor, now + 15, 0);
    ss_monitor_poll(monitor, monitor, now + 30, 0);
    ss_monitor_poll(monitor, monitor, now + 45, 0);
    return ss_monitor_poll(monitor, monitor, now + 60, 0);
}

static void validate_monitor(void)
{
    SsMonitor monitor = {0};
    tv = 1;
    assert(monitor_check(&monitor, 0) == SS_MONITOR_DISCONNECTED);
    tv_connected = 1;
    assert(monitor_check(&monitor, 200) == SS_MONITOR_READY);
    assert(monitor.width == MODE_WIDTH && monitor.height == MODE_HEIGHT && monitor.refresh_hz == 60);
    tv_duplicate = 1;
    assert(monitor_check(&monitor, 400) == SS_MONITOR_MATCH_BOTH);
    tv_duplicate = 0;
    tv_wrong_primary = 1;
    assert(monitor_check(&monitor, 600) == SS_MONITOR_NO_ROUTE);
    tv_wrong_primary = 0;
    tv_width = 3840;
    assert(monitor_check(&monitor, 800) == SS_MONITOR_UNAVAILABLE);
    tv_width = MODE_WIDTH;
    tv_wait = tv_close_fails = 1;
    assert(ss_monitor_poll(&monitor, &monitor, 1000, 0) == SS_MONITOR_UNAVAILABLE);
    assert(ss_monitor_poll(&monitor, &monitor, 1160, 0) == SS_MONITOR_UNAVAILABLE && monitor.reset_pending);
    assert(ss_monitor_poll(&monitor, &monitor, 1300, 0) == SS_MONITOR_UNAVAILABLE && monitor.reset_pending);
    tv_wait = tv_close_fails = 0;
    assert(monitor_check(&monitor, 1500) == SS_MONITOR_READY);
    tv_connected = 0;
    assert(monitor_check(&monitor, 1700) == SS_MONITOR_DISCONNECTED);
    assert(ss_monitor_close(&monitor) && !monitor.service && !monitor.instance);
    puts("TV-service hotplug, EDID routing, resolution limits and timeout recovery passed");

    tv_connected = tv_duplicate = tv_reverse = tv_spaced = 1;
    tv_primary_serial = tv_other_serial = 42;
    assert(monitor_check(&monitor, 1900) == SS_MONITOR_MATCH_BOTH);
    tv_other_serial = 43;
    assert(monitor_check(&monitor, 2100) == SS_MONITOR_READY);
    tv_other_serial = 0;
    assert(monitor_check(&monitor, 2300) == SS_MONITOR_MATCH_BOTH);
    tv_primary_off = 1;
    assert(monitor_check(&monitor, 2500) == SS_MONITOR_NO_ROUTE);
    tv_primary_off = 0;
    tv_single = 1;
    assert(monitor_check(&monitor, 2700) == SS_MONITOR_NO_ROUTE);
    tv_single = 0;
    tv_bad_edid = 1;
    assert(monitor_check(&monitor, 2900) == SS_MONITOR_NO_ROUTE);
    tv_bad_edid = 0;
    tv_wrong_primary = 1;
    assert(monitor_check(&monitor, 3100) == SS_MONITOR_NO_ROUTE);
    tv_wrong_primary = tv_spaced = tv_reverse = 0;
    tv_primary_serial = tv_other_serial = 0;
    assert(ss_monitor_close(&monitor));
    puts("Identical display detection, distinct serials, active HDMI0 and invalid EDID guards passed");

    {
        SsHdmiMode mode = {1280, 720, 50};
        tv_mode_test = tv_connected = tv_duplicate = 1;
        assert(ss_hdmi1_check_mode(&monitor, &monitor, &mode) == SS_MODE_UNAVAILABLE);
        tv_duplicate = 0;
        assert(ss_hdmi1_check_mode(&monitor, &monitor, &mode) == SS_MODE_UNSUPPORTED);
        memset(&mode, 0, sizeof(mode));
        assert(ss_hdmi1_check_mode(&monitor, &monitor, &mode) == SS_MODE_OK &&
               mode.width == MODE_WIDTH && mode.height == MODE_HEIGHT && mode.refresh_hz == 60 &&
               !monitor.service && !monitor.instance);
        puts("HDMI1 timing readback and rejection without a mode write passed");
    }
}

int main(void)
{
    static uint8_t pixels[MODE_WIDTH * MODE_HEIGHT * 4];
    SsSurface marker = {pixels, 192 * 96 * 4, 192, 96, 192 * 4, SS_RGB_BYTES};
    SsSurface full = {pixels, sizeof(pixels), MODE_WIDTH, MODE_HEIGHT, MODE_WIDTH * 4, SS_RGB_BYTES};
    SsOutput output;
    SsReadback readback;
    SsMirrorAllocation allocation;
    SsMirrorFormat format;
    SsMirrorOptions scaled = {683, 384, 16};

    expected_pixels = pixels;
    assert(!ss_output_open(&output, NULL) && !opened);
    assert(ss_output_open_marker(&output) && opened == 1);
    assert(output.display_width == MODE_WIDTH && output.display_height == MODE_HEIGHT);
    assert(ss_output_present(&output, &marker) && added == 1);
    assert(ss_output_close(&output) && removed == 1 && freed == 1 && dma_freed == 1);
    width = MODE_WIDTH;
    height = MODE_HEIGHT;
    inset = 0;
    max_rows = (64 * 1024) / (MODE_WIDTH * 4);
    assert(ss_colour_bars(&full));
    assert(ss_output_open_confirmed(&output, NULL) && opened == 2);
    assert(output.width == MODE_WIDTH && output.height == MODE_HEIGHT);
    assert(ss_output_present_verified(&output, &full, scratch, &readback) && added == 2 && changed == 0);
    assert(readback.bytes_checked == full.bytes && !readback.mismatch);
    assert(ss_checkerboard(&full));
    assert(ss_output_present_verified(&output, &full, scratch, &readback) && added == 2 && changed == 1);
    assert(readback.bytes_checked == full.bytes && !readback.mismatch);
    corrupt_readback = 1;
    assert(!ss_output_present_verified(&output, &full, scratch, &readback) && added == 2 && changed == 1);
    assert(readback.mismatch && readback.bytes_checked == 42 && readback.expected == pixels[42]);
    assert(readback.received == (uint8_t)(pixels[42] ^ 0xff));
    assert(ss_output_close(&output) && removed == 2 && freed == 2 && dma_freed == 2);
    puts("HDMI1 guard, DMA buffers, pixel readback, full-screen updates and cleanup passed");
    mirror = 1;
    assert(ss_output_open_mirror(&output, NULL, 0) && resources == 0 && mirror_mode_queries == 2);
    fail_allocate = 1;
    assert(!ss_output_mirror_allocate(&output, SOURCE_WIDTH, SOURCE_HEIGHT, SS_MIRROR_ABGR8888, &allocation));
    assert(allocation.created == 1 && allocation.reply_received && allocation.reply == UINT32_MAX);
    assert(!output.resource[0] && !output.resource[1] && deleted_mirror_resources == (1u << 5));
    resources = fail_allocate = 0;
    assert(ss_output_mirror_allocate(&output, SOURCE_WIDTH, SOURCE_HEIGHT, SS_MIRROR_ABGR8888, &allocation));
    assert(allocation.created == 2 && ss_output_mirror_free(&output));
    assert(!output.resource[0] && !output.resource[1] && deleted_mirror_resources == ((1u << 5) | (1u << 6)));
    resources = 0;
    capture_width = 1280;
    capture_height = 720;
    capture_format = 1;
    assert(ss_output_mirror_allocate(&output, capture_width, capture_height, SS_MIRROR_RGB565, &allocation));
    assert(!ss_output_mirror_commit(&output));
    assert(ss_output_mirror_capture(&output) && output.mirror_pending && added == 2);
    assert(!ss_output_mirror_capture(&output) && !output.failed);
    assert(ss_output_mirror_commit(&output) && !output.mirror_pending && added == 3);
    assert(mirror_mode_queries == 4);
    mirror_now = 24;
    assert(ss_output_mirror_frame(&output) && changed == 2);
    assert(mirror_mode_queries == 4);
    mirror_now = 25;
    fail_snapshot = 1;
    assert(!ss_output_mirror_frame(&output) && added == 3 && changed == 2);
    assert(mirror_mode_queries == 5);
    assert(ss_output_close(&output) && removed == 3 && freed == 3 && dma_freed == 2);
    assert(snapshots == 3 && resources == 2 && closed_displays == ((1u << 3) | (1u << SOURCE_HANDLE)));
    pipeline = 1;
    fail_snapshot = resources = 0;
    capture_width = SOURCE_WIDTH;
    capture_height = SOURCE_HEIGHT;
    capture_format = 15;
    assert(ss_output_open_mirror(&output, NULL, 0) && ss_output_mirror_pipeline(&output, &format, 0));
    assert(resources == 3 && format == SS_MIRROR_ABGR8888 && output.notify_service == 6);
    expected_capture = 6;
    assert(ss_output_mirror_capture(&output) && ss_output_mirror_commit(&output));
    assert(output.queued_update && output.front == 0 && ss_output_mirror_poll(&output));
    assert(output.queued_update && !output.confirmed_frames);
    expected_capture = 7;
    assert(ss_output_mirror_capture(&output) && !ss_output_mirror_commit(&output));
    notify_ready = 1;
    notify_callback_code[5] = 1;
    assert(ss_output_mirror_poll(&output) && output.confirmed_frames == 1 && output.front == 1);
    assert(!notify_callback_code[5]);
    assert(ss_output_mirror_commit(&output) && output.queued_index == 2);
    assert(ss_output_close(&output) && removed == 4 && notify_closed == 1 && notify_freed == 1);
    assert(deleted_mirror_resources == ((1u << 5) | (1u << 6) | (1u << 7)));
    pipeline = 2;
    expected_capture = 6;
    resources = 0;
    capture_width = scaled.width;
    capture_height = scaled.height;
    capture_format = 1;
    assert(ss_output_open_mirror(&output, NULL, 1) && ss_output_mirror_pipeline(&output, &format, &scaled));
    assert(format == SS_MIRROR_RGB565 && output.width == 683 && output.height == 384);
    assert(ss_output_mirror_capture(&output) && output.capture_waiting && !ss_output_mirror_commit(&output));
    assert(ss_output_mirror_poll(&output) && output.capture_waiting);
    snapshot_ready = 1;
    assert(ss_output_mirror_poll(&output) && !output.capture_waiting && output.mirror_pending);
    assert(ss_output_mirror_commit(&output) && output.queued_update);
    expected_capture = 7;
    assert(ss_output_mirror_capture(&output) && output.capture_waiting);
    snapshot_ready = 1;
    assert(ss_output_close(&output) && removed == 5 && notify_closed == 2 && notify_freed == 2);
    pipeline = 0;
    mirror = 0;
    puts("HDMI0 mirror allocation, scaling, pipeline fences and cleanup passed");
    validate_monitor();
    return 0;
}
