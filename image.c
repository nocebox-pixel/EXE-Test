// image.c - loading, resizing and sampling images.

#include <windows.h>
#include <stdlib.h>
#include "image.h"

// ---------------------------------------------------------------------------
// GDI+ (gdiplus.dll) ships with every version of Windows and can decode
// PNG, JPEG, BMP, GIF and TIFF. Its official header is C++, but the DLL also
// exports plain C functions (the "flat API"). We only need five of them, so
// we declare them here ourselves and link with -lgdiplus.
// ---------------------------------------------------------------------------
typedef struct {
    UINT32 GdiplusVersion;
    void  *DebugEventCallback;
    BOOL   SuppressBackgroundThread;
    BOOL   SuppressExternalCodecs;
} GdiplusStartupInput;

int  WINAPI GdiplusStartup(ULONG_PTR *token, const GdiplusStartupInput *input, void *output);
void WINAPI GdiplusShutdown(ULONG_PTR token);
int  WINAPI GdipCreateBitmapFromFile(const WCHAR *filename, void **bitmap);
int  WINAPI GdipCreateHBITMAPFromBitmap(void *bitmap, HBITMAP *hbm, DWORD background);
int  WINAPI GdipDisposeImage(void *image);

static ULONG_PTR gdiplus_token;

int image_system_start(void)
{
    GdiplusStartupInput in = {1, NULL, FALSE, FALSE};
    return GdiplusStartup(&gdiplus_token, &in, NULL) == 0;   // 0 means "Ok"
}

void image_system_stop(void)
{
    GdiplusShutdown(gdiplus_token);
}

int image_alloc(Image *img, int w, int h)
{
    image_free(img);
    img->px = malloc((size_t)w * h * sizeof(uint32_t));
    if (!img->px) return 0;
    img->w = w;
    img->h = h;
    return 1;
}

void image_free(Image *img)
{
    free(img->px);          // free(NULL) is allowed and does nothing
    img->px = NULL;
    img->w = img->h = 0;
}

int image_load(Image *img, const wchar_t *path)
{
    void   *gpbmp = NULL;   // the GDI+ bitmap
    HBITMAP hbm = NULL;     // the same picture as a normal Windows bitmap
    BITMAP  info;
    int     ok = 0;

    if (GdipCreateBitmapFromFile(path, &gpbmp) != 0)
        return 0;

    // Convert to a Windows bitmap (transparent areas become white),
    // then copy its pixels out into our own buffer with GetDIBits.
    if (GdipCreateHBITMAPFromBitmap(gpbmp, &hbm, 0xFFFFFFFF) == 0 &&
        GetObjectW(hbm, sizeof info, &info) &&
        image_alloc(img, info.bmWidth, info.bmHeight))
    {
        BITMAPINFO bi = {0};
        bi.bmiHeader.biSize        = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth       = img->w;
        bi.bmiHeader.biHeight      = -img->h;   // negative = top row first
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;

        HDC dc = GetDC(NULL);
        ok = GetDIBits(dc, hbm, 0, img->h, img->px, &bi, DIB_RGB_COLORS) != 0;
        ReleaseDC(NULL, dc);
        if (!ok) image_free(img);
    }

    if (hbm) DeleteObject(hbm);
    GdipDisposeImage(gpbmp);
    return ok;
}

uint32_t mix_rgb(uint32_t a, uint32_t b, float t)
{
    int ra = (a >> 16) & 255, ga = (a >> 8) & 255, ba = a & 255;
    int rb = (b >> 16) & 255, gb = (b >> 8) & 255, bb = b & 255;
    int r = (int)(ra + (rb - ra) * t + 0.5f);
    int g = (int)(ga + (gb - ga) * t + 0.5f);
    int bl = (int)(ba + (bb - ba) * t + 0.5f);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

uint32_t image_sample(const Image *img, float x, float y)
{
    // Keep the position inside the image.
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > img->w - 1) x = (float)(img->w - 1);
    if (y > img->h - 1) y = (float)(img->h - 1);

    int x0 = (int)x, y0 = (int)y;
    int x1 = (x0 + 1 < img->w) ? x0 + 1 : x0;
    int y1 = (y0 + 1 < img->h) ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;     // how far between the pixels we are

    const uint32_t *row0 = img->px + y0 * img->w;
    const uint32_t *row1 = img->px + y1 * img->w;
    uint32_t top    = mix_rgb(row0[x0], row0[x1], fx);
    uint32_t bottom = mix_rgb(row1[x0], row1[x1], fx);
    return mix_rgb(top, bottom, fy);
}

int image_resize(const Image *src, Image *dst, int w, int h)
{
    if (!image_alloc(dst, w, h))
        return 0;

    int shrinking = (src->w >= w && src->h >= h);

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint32_t c;
            if (shrinking) {
                // Average the whole block of source pixels this pixel covers.
                // (Just picking one pixel would look grainy for big photos.)
                int sx0 = x * src->w / w, sx1 = (x + 1) * src->w / w;
                int sy0 = y * src->h / h, sy1 = (y + 1) * src->h / h;
                if (sx1 <= sx0) sx1 = sx0 + 1;
                if (sy1 <= sy0) sy1 = sy0 + 1;
                unsigned r = 0, g = 0, b = 0, n = 0;
                for (int sy = sy0; sy < sy1; sy++) {
                    for (int sx = sx0; sx < sx1; sx++) {
                        uint32_t p = src->px[sy * src->w + sx];
                        r += (p >> 16) & 255;
                        g += (p >> 8) & 255;
                        b += p & 255;
                        n++;
                    }
                }
                c = ((r / n) << 16) | ((g / n) << 8) | (b / n);
            } else {
                // Enlarging: blend the nearest source pixels.
                float sx = (w > 1) ? x * (src->w - 1) / (float)(w - 1) : 0;
                float sy = (h > 1) ? y * (src->h - 1) / (float)(h - 1) : 0;
                c = image_sample(src, sx, sy);
            }
            dst->px[y * w + x] = c;
        }
    }
    return 1;
}
