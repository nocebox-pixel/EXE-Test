// morph.h - turning pins into a triangle mesh, and morphing two images.
//
// This part is pure C: no Windows code at all.

#ifndef MORPH_H
#define MORPH_H

#include "image.h"

typedef struct { float x, y; } Vec2;
typedef struct { int a, b, c; } Tri;   // three indexes into a point array

// Build a Delaunay triangle mesh over n points.
// pts[0..3] MUST be the rectangle's corners in order (top-left, top-right,
// bottom-right, bottom-left) and every other point must be strictly inside.
// Writes up to max_tris triangles into tris and returns how many it made.
int triangulate(const Vec2 *in, int n, Tri *tris, int max_tris);

// Morph A into B by amount t (0 = A, 1 = B), writing the result into out.
// ptsA[i] and ptsB[i] are the same feature in each image. A, B and out
// must all be the same size.
void morph_images(const Image *A, const Image *B, Image *out,
                  const Vec2 *ptsA, const Vec2 *ptsB,
                  const Tri *tris, int ntris, float t);

#endif
