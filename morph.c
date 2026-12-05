// morph.c - triangle mesh + image warping.
//
// The idea:
//   1. Join all the pins (plus the 4 corners) into triangles.
//   2. For a slider value t, every pin sits part-way between its spot in A
//      and its spot in B. That gives an "in-between" mesh.
//   3. For each pixel of the output, find which in-between triangle it's in,
//      and where it sits inside that triangle (its barycentric weights).
//   4. Use those same weights in A's triangle and B's triangle to find the
//      matching spots in each image, read both colours, and blend them.

#include <stdlib.h>
#include <math.h>
#include "morph.h"

// ---------------------------------------------------------------------------
// Triangulation (Bowyer-Watson algorithm)
//
// Start with the rectangle split into 2 triangles. Add points one at a time:
// every triangle whose circumcircle (the circle through its 3 corners)
// contains the new point gets removed, leaving a polygon-shaped hole. Then
// the hole is filled by joining each of its edges to the new point.
// The result avoids long thin "sliver" triangles, which warp badly.
// ---------------------------------------------------------------------------

typedef struct { int a, b; } Edge;

// Is p strictly inside the circle passing through a, b and c?
static int in_circumcircle(Vec2 a, Vec2 b, Vec2 c, Vec2 p)
{
    double ax = a.x - p.x, ay = a.y - p.y;
    double bx = b.x - p.x, by = b.y - p.y;
    double cx = c.x - p.x, cy = c.y - p.y;
    double det = (ax * ax + ay * ay) * (bx * cy - cx * by)
               - (bx * bx + by * by) * (ax * cy - cx * ay)
               + (cx * cx + cy * cy) * (ax * by - bx * ay);
    // The sign of det flips depending on whether a,b,c go clockwise or not.
    double orient = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (orient == 0) return 0;
    return orient > 0 ? det > 1e-9 : det < -1e-9;
}

// Keep a list of edges where shared edges cancel out: adding an edge that's
// already there removes it. What's left is the outline of the hole.
static void toggle_edge(Edge *edges, int *n, int a, int b)
{
    for (int i = 0; i < *n; i++) {
        if ((edges[i].a == a && edges[i].b == b) ||
            (edges[i].a == b && edges[i].b == a)) {
            edges[i] = edges[--(*n)];
            return;
        }
    }
    edges[*n].a = a;
    edges[*n].b = b;
    (*n)++;
}

int triangulate(const Vec2 *in, int n, Tri *tris, int max_tris)
{
    if (n < 4 || max_tris < 2) return 0;

    Edge *edges = malloc(3 * max_tris * sizeof *edges);
    char *bad   = malloc(max_tris);
    Vec2 *pts   = malloc(n * sizeof *pts);
    if (!edges || !bad || !pts) { free(edges); free(bad); free(pts); return 0; }

    // Nudge every pin by a different, tiny amount (under 1/100 of a pixel).
    // Mouse clicks land on whole pixels, so 4 pins easily end up exactly on
    // one circle, and then "inside the circle?" has no clear answer, which
    // can produce overlapping triangles. The nudge removes those ties.
    for (int i = 0; i < n; i++) {
        pts[i] = in[i];
        if (i >= 4) {
            double fx = i * 0.6180339887, fy = i * 0.7548776662;
            pts[i].x += (float)((fx - floor(fx) - 0.5) * 0.02);
            pts[i].y += (float)((fy - floor(fy) - 0.5) * 0.02);
        }
    }

    int count = 0;
    tris[count++] = (Tri){0, 1, 2};
    tris[count++] = (Tri){0, 2, 3};

    for (int i = 4; i < n; i++) {
        int nbad = 0, nedges = 0;

        // 1. Find the triangles this point "breaks", and the outline of the hole.
        for (int k = 0; k < count; k++) {
            Tri t = tris[k];
            bad[k] = (char)in_circumcircle(pts[t.a], pts[t.b], pts[t.c], pts[i]);
            if (bad[k]) {
                nbad++;
                toggle_edge(edges, &nedges, t.a, t.b);
                toggle_edge(edges, &nedges, t.b, t.c);
                toggle_edge(edges, &nedges, t.c, t.a);
            }
        }
        // A duplicate point breaks nothing; also stop if we'd run out of room.
        if (nbad == 0 || count - nbad + nedges > max_tris) continue;

        // 2. Remove the broken triangles.
        int kept = 0;
        for (int k = 0; k < count; k++)
            if (!bad[k]) tris[kept++] = tris[k];
        count = kept;

        // 3. Fill the hole: one new triangle per outline edge.
        for (int e = 0; e < nedges; e++)
            tris[count++] = (Tri){edges[e].a, edges[e].b, i};
    }

    free(edges);
    free(bad);
    free(pts);
    return count;
}

// ---------------------------------------------------------------------------
// Warping
// ---------------------------------------------------------------------------

static Vec2 lerp2(Vec2 a, Vec2 b, float t)
{
    Vec2 r = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
    return r;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void morph_images(const Image *A, const Image *B, Image *out,
                  const Vec2 *ptsA, const Vec2 *ptsB,
                  const Tri *tris, int ntris, float t)
{
    int w = out->w, h = out->h;

    // Start with a plain cross-fade, so any pixel that no triangle covers
    // (this can happen if pins are crossed over each other) still shows
    // something sensible instead of garbage.
    for (int i = 0; i < w * h; i++)
        out->px[i] = mix_rgb(A->px[i], B->px[i], t);

    for (int k = 0; k < ntris; k++) {
        int ia = tris[k].a, ib = tris[k].b, ic = tris[k].c;

        // Corners of this triangle in the in-between image.
        Vec2 p0 = lerp2(ptsA[ia], ptsB[ia], t);
        Vec2 p1 = lerp2(ptsA[ib], ptsB[ib], t);
        Vec2 p2 = lerp2(ptsA[ic], ptsB[ic], t);

        float den = (p1.y - p2.y) * (p0.x - p2.x) + (p2.x - p1.x) * (p0.y - p2.y);
        if (fabsf(den) < 1e-6f) continue;   // flat triangle, nothing to draw

        // Only visit pixels in the triangle's bounding box.
        int minx = clampi((int)floorf(fminf(p0.x, fminf(p1.x, p2.x))), 0, w - 1);
        int maxx = clampi((int)ceilf (fmaxf(p0.x, fmaxf(p1.x, p2.x))), 0, w - 1);
        int miny = clampi((int)floorf(fminf(p0.y, fminf(p1.y, p2.y))), 0, h - 1);
        int maxy = clampi((int)ceilf (fmaxf(p0.y, fmaxf(p1.y, p2.y))), 0, h - 1);

        for (int y = miny; y <= maxy; y++) {
            for (int x = minx; x <= maxx; x++) {
                // Barycentric weights: how much of each corner this pixel is.
                // All three >= 0 means the pixel is inside the triangle.
                float l0 = ((p1.y - p2.y) * (x - p2.x) + (p2.x - p1.x) * (y - p2.y)) / den;
                float l1 = ((p2.y - p0.y) * (x - p2.x) + (p0.x - p2.x) * (y - p2.y)) / den;
                float l2 = 1.0f - l0 - l1;
                const float eps = -1e-4f;   // tiny slack so shared edges have no gaps
                if (l0 < eps || l1 < eps || l2 < eps) continue;

                // Same weights inside A's triangle and B's triangle.
                float ax = l0 * ptsA[ia].x + l1 * ptsA[ib].x + l2 * ptsA[ic].x;
                float ay = l0 * ptsA[ia].y + l1 * ptsA[ib].y + l2 * ptsA[ic].y;
                float bx = l0 * ptsB[ia].x + l1 * ptsB[ib].x + l2 * ptsB[ic].x;
                float by = l0 * ptsB[ia].y + l1 * ptsB[ib].y + l2 * ptsB[ic].y;

                out->px[y * w + x] = mix_rgb(image_sample(A, ax, ay),
                                             image_sample(B, bx, by), t);
            }
        }
    }
}
