/* The staging recipe puts this after wideview.c to call its actual crop routine. */
int main(void)
{
    uint32_t source[12] = {1, 2, 3, 4, 99, 99, 5, 6, 7, 8, 99, 99};
    uint32_t pixels[24] = {0}, expected[24] = {0};
    Screen screen = {0};
    SsSurface frame = {(uint8_t *)pixels, sizeof(pixels), 6, 4, 24, SS_RGB_BYTES};

    screen.draw = (uintptr_t)source;
    screen.width = 4;
    screen.height = 2;
    screen.pitch = 24;
    expected[8] = 3;
    expected[9] = 4;
    expected[14] = 7;
    expected[15] = 8;
    if (copy_right(&frame, &screen, 2, 0) != VIEWPORT_COPIED ||
        memcmp(pixels, expected, sizeof(pixels)))
        return 1;

    source[0] = 31; /* HDMI0 pixels may change with no HDMI1 update. */
    source[10] = 43; /* Padding is outside either viewport. */
    if (copy_right(&frame, &screen, 2, 1) != VIEWPORT_UNCHANGED ||
        memcmp(pixels, expected, sizeof(pixels)))
        return 1;

    source[9] = 88;
    expected[15] = 88;
    if (copy_right(&frame, &screen, 2, 1) != VIEWPORT_COPIED ||
        memcmp(pixels, expected, sizeof(pixels)))
        return 1;
    if (copy_right(&frame, &screen, 4, 1) != VIEWPORT_ERROR)
        return 1;

    puts("PASS: native viewport first frame, unchanged crop, pixel change and invalid split.");
    screen.flags = MODE_WORD_XRGB;
    source[2] = 0x43ff0000u; /* Red in the native &xRGB word format. */
    source[3] = 0x430000ffu; /* Blue. */
    source[8] = 0x4300ff00u; /* Green. */
    source[9] = 0x43123456u;
    expected[8] = 0x430000ffu;
    expected[9] = 0x43ff0000u;
    expected[14] = 0x4300ff00u;
    expected[15] = 0x43563412u;
    if (screen_pixel_order(&screen) != SS_BGR_BYTES ||
        copy_right(&frame, &screen, 2, 0) != VIEWPORT_COPIED ||
        memcmp(pixels, expected, sizeof(pixels)) ||
        copy_right(&frame, &screen, 2, 1) != VIEWPORT_UNCHANGED)
        return 1;

    source[9] = 0x43123478u;
    expected[15] = 0x43783412u;
    if (copy_right(&frame, &screen, 2, 1) != VIEWPORT_COPIED ||
        memcmp(pixels, expected, sizeof(pixels)))
        return 1;

    puts("PASS: native red, green and blue byte order and unchanged converted pixels.");

    screen.flags = 0;
    source[0] = 0x43030201u;
    source[1] = 0x43060504u;
    if (copy_viewport_rows(&frame, &screen, 0, 2, 1, 0, 2, 0) != VIEWPORT_COPIED ||
        pixels[8] != 0x43020103u || pixels[9] != 0x43050406u ||
        copy_viewport_rows(&frame, &screen, 0, 2, 1, 0, 2, 1) != VIEWPORT_UNCHANGED)
        return 1;
    puts("PASS: left viewport and literal BRG byte order.");

    {
        SnapshotActivity activity = {0};

        if (!snapshot_due(&activity, 0, 100, 100) ||
            !snapshot_due(&activity, 0, 124, 124) ||
            snapshot_due(&activity, 0, 125, 124) ||
            !snapshot_due(&activity, 0, 129, 124) ||
            !snapshot_due(&activity, 1, 130, 129) ||
            !snapshot_due(&activity, 1, 154, 154) ||
            snapshot_due(&activity, 1, 155, 154) ||
            !snapshot_due(&activity, 1, 229, 224) ||
            snapshot_due(&activity, 1, 230, 224) ||
            !snapshot_due(&activity, 1, 232, 224) ||
            !snapshot_due(&activity, 2, 233, 232))
            return 1;

        activity = (SnapshotActivity){0};
        if (!snapshot_due(&activity, 0, (unsigned)-30, (unsigned)-30) ||
            snapshot_due(&activity, 0, 1, (unsigned)-1) ||
            !snapshot_due(&activity, 0, 4, (unsigned)-1))
            return 1;
        puts("PASS: stationary capture floor, immediate motion and clock wrap.");
    }

    {
        const uint32_t seed = 2166136261u;
        int pointer[3] = {63, 12, 4};
        uint32_t inside;

        if (snapshot_pointer_signature(seed, pointer, 1, 32, 32) != seed)
            return 1;
        pointer[0] = 64;
        inside = snapshot_pointer_signature(seed, pointer, 1, 32, 32);
        if (inside == seed)
            return 1;
        ++pointer[1];
        if (snapshot_pointer_signature(seed, pointer, 1, 32, 32) == inside ||
            snapshot_pointer_signature(seed, pointer, 1, 0, 32) != seed)
            return 1;
        pointer[0] = 63;
        if (snapshot_pointer_signature(seed, pointer, 1, 32, 32) != seed ||
            snapshot_pointer_signature(seed, pointer, 1, 0, 32) == seed)
            return 1;
        pointer[0] = -1;
        if (snapshot_pointer_signature(seed, pointer, 1, 0, 32) != seed)
            return 1;
        puts("PASS: pointer wakes capture only within the HDMI1 viewport, on either side.");
    }

    return 0;
}
