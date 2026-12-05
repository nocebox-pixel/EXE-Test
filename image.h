// image.h - a simple in-memory image and the functions that work on it.
//
// A .h file is the "menu": it tells other .c files what exists (types and
// function signatures). The actual code lives in image.c.

#ifndef IMAGE_H     // "include guard": stops this file being pasted in twice
#define IMAGE_H

#include <stdint.h>
#include <wchar.h>

// Pixels are stored row by row, top row first.
// Each pixel is one 32-bit number laid out as 0x00RRGGBB, which is exactly
// the layout Windows expects for 32-bit bitmaps, so we can draw it directly.
typedef struct {
    int w, h;
    uint32_t *px;   // w*h pixels, or NULL when empty
} Image;

// Call once at program start / end (starts and stops GDI+, the image decoder).
int      image_system_start(void);
void     image_system_stop(void);

// Load a PNG, JPG, BMP, GIF or TIFF file. Returns 1 on success, 0 on failure.
int      image_load(Image *img, const wchar_t *path);

// Allocate a blank w x h image (frees whatever img held before).
int      image_alloc(Image *img, int w, int h);
void     image_free(Image *img);

// Make dst a resized copy of src.
int      image_resize(const Image *src, Image *dst, int w, int h);

// Read the colour at a fractional position, blending the 4 nearest pixels.
uint32_t image_sample(const Image *img, float x, float y);

// Blend two colours: t = 0 gives a, t = 1 gives b.
uint32_t mix_rgb(uint32_t a, uint32_t b, float t);

#endif
