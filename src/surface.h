#ifndef SECOND_SCREEN_SURFACE_H
#define SECOND_SCREEN_SURFACE_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    SS_RGB_BYTES,
    SS_BGR_BYTES
} SsPixelOrder;

typedef struct {
    uint8_t *pixels;
    size_t bytes;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    SsPixelOrder order;
} SsSurface;

typedef struct {
    uint32_t x, y, width, height;
} SsRect;

int ss_surface_valid(const SsSurface *surface);
int ss_fill(SsSurface *surface, SsRect rect, uint32_t rgb);
int ss_blit(SsSurface *target, SsRect rect, const SsSurface *source);
int ss_fit(uint32_t source_width, uint32_t source_height,
           uint32_t target_width, uint32_t target_height, SsRect *rect);
int ss_colour_bars(SsSurface *surface);
int ss_checkerboard(SsSurface *surface);

#endif
