#include "surface.h"
#include <string.h>

static int rect_valid(const SsSurface *surface, SsRect rect)
{
    return rect.width && rect.height &&
           rect.x < surface->width && rect.width <= surface->width - rect.x &&
           rect.y < surface->height && rect.height <= surface->height - rect.y;
}

int ss_surface_valid(const SsSurface *surface)
{
    return surface && surface->pixels && surface->width && surface->height &&
           (surface->order == SS_RGB_BYTES || surface->order == SS_BGR_BYTES) &&
           surface->width <= surface->pitch / 4 &&
           surface->height <= surface->bytes / surface->pitch;
}

int ss_fill(SsSurface *surface, SsRect rect, uint32_t rgb)
{
    uint32_t y, x;
    uint8_t red = (uint8_t)(rgb >> 16);
    uint8_t green = (uint8_t)(rgb >> 8);
    uint8_t blue = (uint8_t)rgb;
    int red_offset;

    if (!ss_surface_valid(surface) || !rect_valid(surface, rect))
        return 0;

    red_offset = surface->order == SS_RGB_BYTES ? 0 : 2;
    for (y = 0; y < rect.height; ++y) {
        uint8_t *pixel = surface->pixels + (size_t)(rect.y + y) * surface->pitch +
                         (size_t)rect.x * 4;
        for (x = 0; x < rect.width; ++x, pixel += 4) {
            pixel[red_offset] = red;
            pixel[1] = green;
            pixel[2 - red_offset] = blue;
            pixel[3] = 255;
        }
    }
    return 1;
}

/* The source and destination buffers must be disjoint. */
int ss_blit(SsSurface *target, SsRect rect, const SsSurface *source)
{
    uint32_t y, x;
    unsigned swap;

    if (!ss_surface_valid(target) || !ss_surface_valid(source) ||
        !rect_valid(target, rect))
        return 0;

    swap = target->order == source->order ? 0 : 2;
    if (!swap && rect.width == source->width && rect.height == source->height) {
        for (y = 0; y < rect.height; ++y) {
            uint8_t *row = target->pixels + (size_t)(rect.y + y) * target->pitch;
            memcpy(row + (size_t)rect.x * 4, source->pixels + (size_t)y * source->pitch,
                   (size_t)rect.width * 4);
        }
        return 1;
    }
    for (y = 0; y < rect.height; ++y) {
        uint32_t source_y = (uint32_t)((uint64_t)y * source->height / rect.height);
        const uint8_t *row = source->pixels + (size_t)source_y * source->pitch;
        uint8_t *pixel = target->pixels + (size_t)(rect.y + y) * target->pitch +
                         (size_t)rect.x * 4;
        for (x = 0; x < rect.width; ++x, pixel += 4) {
            uint32_t source_x = (uint32_t)((uint64_t)x * source->width / rect.width);
            const uint8_t *sample = row + (size_t)source_x * 4;
            pixel[0] = sample[swap];
            pixel[1] = sample[1];
            pixel[2] = sample[2 - swap];
            pixel[3] = 255;
        }
    }
    return 1;
}

int ss_fit(uint32_t sw, uint32_t sh, uint32_t tw, uint32_t th, SsRect *rect)
{
    if (!sw || !sh || !tw || !th || !rect)
        return 0;

    if ((uint64_t)tw * sh <= (uint64_t)th * sw) {
        rect->width = tw;
        rect->height = (uint32_t)((uint64_t)tw * sh / sw);
    } else {
        rect->width = (uint32_t)((uint64_t)th * sw / sh);
        rect->height = th;
    }
    if (!rect->width || !rect->height)
        return 0;

    rect->x = (tw - rect->width) / 2;
    rect->y = (th - rect->height) / 2;
    return 1;
}

int ss_colour_bars(SsSurface *surface)
{
    static const uint32_t colours[] = {
        0xffffff, 0xffff00, 0x00ffff, 0x00ff00,
        0xff00ff, 0xff0000, 0x0000ff, 0x000000
    };
    unsigned i;

    if (!ss_surface_valid(surface))
        return 0;

    for (i = 0; i < 8; ++i) {
        uint32_t left = (uint32_t)((uint64_t)surface->width * i / 8);
        uint32_t right = (uint32_t)((uint64_t)surface->width * ((uint64_t)i + 1) / 8);
        SsRect rect = {left, 0, right - left, surface->height};
        if (rect.width)
            ss_fill(surface, rect, colours[i]);
    }
    return 1;
}

int ss_checkerboard(SsSurface *surface)
{
    uint32_t x, y, column, row;

    if (!ss_surface_valid(surface))
        return 0;

    for (y = 0, row = 0; y < surface->height; ++row) {
        uint32_t height = surface->height - y;
        if (height > 32)
            height = 32;
        for (x = 0, column = 0; x < surface->width; ++column) {
            uint32_t width = surface->width - x;
            if (width > 32)
                width = 32;
            SsRect rect = {x, y, width, height};
            ss_fill(surface, rect, (row + column) & 1 ? 0xffffff : 0x202020);
            x += width;
        }
        y += height;
    }
    return 1;
}
