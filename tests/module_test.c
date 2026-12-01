#include "client.h"
#include "kernel.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int status(int *checksum)
{
    _kernel_swi_regs r = {{0}};
    r.r[1] = (int)"SecondScreen_Status";
    if (_kernel_swi(0x39, &r, &r) || _kernel_swi(r.r[0], &r, &r))
        return -1;
    if (checksum)
        *checksum = r.r[2];
    return r.r[1];
}

int main(int argc, char **argv)
{
    _kernel_swi_regs r = {{0}};
    SsClient client, other;
    SsMirrorClient mirror, second_mirror;
    SsSurface frame;
    SsRect whole;
    int task, first = 0, second = 0, ok = 0;
    int cleanup_ok;
    _kernel_oserror *error;
    if (argc == 2 && !freopen(argv[1], "w", stdout))
        return 1;

    r.r[0] = 310;
    r.r[1] = 0x4b534154;
    r.r[2] = (int)"SecondScreen module test";
    error = _kernel_swi(0x400c0, &r, &r);
    if (error) {
        printf("Wimp_Initialise: %s\n", error->errmess);
        return 1;
    }
    task = r.r[1];
    if (status(NULL) != 0 || !ss_client_open(&client) || status(NULL) != 1 ||
        ss_client_open(&other)) {
        fputs("Claim or duplicate claim check failed\n", stdout);
        goto close_task;
    }

    frame.width = client.width;
    frame.height = client.height;
    frame.pitch = frame.width * 4 + 16;
    frame.bytes = (size_t)frame.pitch * frame.height;
    frame.order = SS_BGR_BYTES;
    frame.pixels = calloc(1, frame.bytes);
    if (!frame.pixels)
        goto close_task;
    whole.x = whole.y = 0;
    whole.width = frame.width;
    whole.height = frame.height;
    if (!ss_fill(&frame, whole, 0xff2000) || !ss_client_present(&client, &frame)) {
        _kernel_swi_regs frame_regs = {{0}};
        _kernel_oserror *present_error;
        frame_regs.r[0] = (int)frame.pixels;
        frame_regs.r[1] = (int)frame.pitch;
        frame_regs.r[2] = (int)frame.bytes;
        frame_regs.r[3] = SS_BGR_BYTES;
        present_error = _kernel_swi(client.present, &frame_regs, &frame_regs);
        printf("Present failed: %s\n", present_error ? present_error->errmess : "no error");
    } else if (status(&first) != 1 || (uint32_t)first != 0xc3efa6c5u) {
        printf("Present checksum failed: %08lx\n", (unsigned long)(uint32_t)first);
    } else if (!ss_client_blank(&client) || status(&second) != 1 ||
               (uint32_t)second != 0x42d919c5u) {
        printf("Blank checksum failed: %08lx\n", (unsigned long)(uint32_t)second);
    } else {
        ok = ss_client_close(&client) && status(NULL) == 0 && ss_client_open(&client);
        if (!ok)
            puts("Release/reclaim failed");
    }
    if (ok) {
        _kernel_swi_regs invalid = {{0}};
        invalid.r[0] = 1;
        invalid.r[1] = (int)frame.pitch;
        invalid.r[2] = (int)frame.bytes;
        invalid.r[3] = SS_BGR_BYTES;
        ok = _kernel_swi(client.present, &invalid, &invalid) != NULL;
        if (!ok) puts("Invalid pointer was accepted");
    }
    free(frame.pixels);
    if (ok) {
        _kernel_swi_regs blank = {{0}};
        int owner;
        int blank_swi = client.blank;
        ok = ss_client_close(&client) && ss_client_refresh_availability(&owner) == SS_MONITOR_CHECKING &&
             ss_client_availability(&owner) == SS_MONITOR_READY && !owner &&
             !ss_client_open_mirror(&mirror) && mirror.source_width == 96 && mirror.source_height == 54 &&
             mirror.width == 64 && mirror.height == 36 && status(NULL) == 1 &&
             !ss_client_open(&other) && ss_client_open_mirror(&second_mirror) &&
             _kernel_swi(blank_swi, &blank, &blank) && !ss_client_mirror_frame(&mirror) &&
             !ss_client_mirror_frame(&mirror) && status(&second) == 1 && second == 2;
        puts(ok ? "Native-size mirror claim, mutual exclusion and capture passed"
                : "Mirror SWI check failed");
    }
    if (ok) {
        ok = ss_client_close_mirror(&mirror) && status(NULL) == 0 &&
             !ss_client_open_mirror_split(&mirror) && mirror.format == SS_MIRROR_ABGR8888 &&
             ss_client_mirror_commit(&mirror) && !ss_client_mirror_capture(&mirror) &&
             status(&first) == 1 && first == 0 && ss_client_mirror_capture(&mirror) &&
             !ss_client_mirror_commit(&mirror) && status(&second) == 1 && second == 1 &&
             !ss_client_mirror_capture(&mirror);
        puts(ok ? "Split mirror capture and update passed" : "Split mirror SWI check failed");
    }
    if (ok) {
        int pending;
        unsigned confirmed;
        ok = ss_client_close_mirror(&mirror) && status(NULL) == 0 &&
             !ss_client_open_mirror_pipeline(&mirror) && !ss_client_mirror_capture(&mirror) &&
             !ss_client_mirror_commit(&mirror) && !ss_client_mirror_capture(&mirror) &&
             ss_client_mirror_commit(&mirror) && !ss_client_mirror_poll(&mirror, &pending, &confirmed) &&
             !pending && confirmed == 1 && !ss_client_mirror_commit(&mirror);
        puts(ok ? "Pipelined frame confirmation and queued update passed" : "Pipelined mirror SWI check failed");
    }
    if (ok) {
        int flags;
        unsigned confirmed;
        ok = ss_client_close_mirror(&mirror) && status(NULL) == 0 &&
             !ss_client_open_mirror_async(&mirror) && !ss_client_mirror_capture(&mirror) &&
             ss_client_mirror_commit(&mirror) && !ss_client_mirror_poll(&mirror, &flags, &confirmed) &&
             flags == SS_MIRROR_CAPTURE_READY && !confirmed && !ss_client_mirror_commit(&mirror) &&
             !ss_client_mirror_poll(&mirror, &flags, &confirmed) && !flags && confirmed == 1 &&
             !ss_client_mirror_capture(&mirror);
        puts(ok ? "Capture notification and close with a pending capture passed" : "Async capture SWI check failed");
    }
    if (ok) {
        SsHdmiMode mode = {1280, 720, 50};
        SsMirrorOptions scaled = {64, 36, 16};
        int owner;
        ok = ss_client_set_hdmi1_mode(&mode) && ss_client_close_mirror(&mirror) &&
             ss_client_set_hdmi1_mode(&mode);
        memset(&mode, 0, sizeof(mode));
        ok = ok && !ss_client_set_hdmi1_mode(&mode) && mode.width == 1920 && mode.height == 1080 &&
             mode.refresh_hz == 60 && ss_client_availability(&owner) == SS_MONITOR_CHECKING &&
             ss_client_availability(&owner) == SS_MONITOR_READY &&
             ss_client_open_mirror_depth(&mirror, 8) &&
             !ss_client_open_mirror_scaled(&mirror, &scaled) && mirror.format == SS_MIRROR_RGB565 &&
             mirror.capture_width == 64 && mirror.capture_height == 36 && mirror.source_width == 96 &&
             mirror.refresh_hz == 60 && ss_client_close_mirror(&mirror) &&
             !ss_client_open_mirror_depth(&mirror, 32) && mirror.format == SS_MIRROR_ABGR8888 &&
             ss_client_close_mirror(&mirror) && status(NULL) == 0;
        puts(ok ? "Read-only timing, ownership, GPU capture scaling and both colour depths passed"
                : "HDMI1 timing or scaled mirror check failed");
    }
    if (ok) {
        unsigned row;
        int prior, checksum;

        ok = ss_client_open_viewport(&client) && status(&prior) == 1 && !ss_client_open(&other);
        if (ok) {
            frame.width = whole.width = client.width;
            frame.height = whole.height = client.height;
            frame.pitch = client.width * 4;
            frame.bytes = (size_t)frame.pitch * frame.height;
            frame.order = SS_RGB_BYTES;
            frame.pixels = malloc(frame.bytes);
            ok = frame.pixels && ss_fill(&frame, whole, 0xff2000) &&
                 !ss_client_present(&client, &frame);
            for (row = 0; ok && row < frame.height; row += client.upload_rows) {
                ok = ss_client_viewport_step(&client, &frame) == 0 &&
                     status(&checksum) == 1 && checksum == prior;
            }
            ok = ok && ss_client_viewport_step(&client, &frame) == 1 &&
                 status(&checksum) == 1 && (uint32_t)checksum == 0xc3efa6c5u &&
                 ss_client_viewport_step(&client, &frame) == 0;
            ok = ss_client_close(&client) && status(NULL) == 0 && ok;
            free(frame.pixels);
        }
        puts(ok ? "Banded viewport publishes only complete frames and releases a partial frame"
                : "Banded viewport SWI check failed");
    }

close_task:
    memset(&r, 0, sizeof(r));
    r.r[0] = task;
    r.r[1] = 0x4b534154;
    cleanup_ok = !_kernel_swi(0x400dd, &r, &r) && status(NULL) == 0;
    if (ok && cleanup_ok)
        puts("SecondScreen module SWIs and Wimp owner cleanup passed");
    else if (!cleanup_ok)
        puts("Wimp owner cleanup check failed");
    return !(ok && cleanup_ok);
}
