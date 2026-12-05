// main.c - the window: load two images, place matching pins on them,
// and watch them morph into each other with the slider.

#define UNICODE             // use the wide-character (W) versions of Windows functions
#define _UNICODE
#include <windows.h>
#include <windowsx.h>       // GET_X_LPARAM / GET_Y_LPARAM
#include <commctrl.h>       // the slider ("trackbar") control
#include <commdlg.h>        // the Open File dialog
#include <math.h>
#include <wchar.h>
#include "image.h"
#include "morph.h"

// ---- Layout, in pixels ----
#define PANEL     380                   // max width/height of each image panel
#define GAP       10
#define BAR_H     44                    // button bar at the top
#define LABEL_H   22                    // panel titles
#define SLIDER_H  36
#define PANEL_Y   (BAR_H + LABEL_H)
#define CLIENT_W  (4 * GAP + 3 * PANEL)
#define CLIENT_H  (PANEL_Y + PANEL + GAP + SLIDER_H + GAP)

#define MAX_PINS  99
#define MAX_PTS   (MAX_PINS + 4)        // pins + 4 fixed corners
#define MAX_TRIS  (2 * MAX_PTS)
#define PIN_R     6                     // drawn radius of a pin
#define HIT_R     10                    // how close a click must be to grab a pin

#define BG_COLOR   RGB(40, 40, 44)
#define TEXT_COLOR RGB(220, 220, 220)

enum { ID_OPEN_A = 101, ID_OPEN_B, ID_CLEAR, ID_MESH, ID_SLIDER };
enum { SIDE_A = 0, SIDE_M = 1, SIDE_B = 2 };    // also each panel's column

// Pins are stored as fractions of the image size (0..1), so they stay in the
// right place even if an image is swapped for one of a different size.
typedef struct { float ax, ay, bx, by; } Pin;

static Image  srcA, srcB;           // images as loaded from disk (full size)
static Image  imgA, imgB, imgM;     // display-size copies, and the morph result
static int    W, H;                 // display size (0 while nothing is loaded)
static Pin    pins[MAX_PINS];
static int    npins;
static Vec2   ptsA[MAX_PTS], ptsB[MAX_PTS];  // corners + pins, in pixels
static Tri    tris[MAX_TRIS];
static int    ntris;
static float  t = 0.5f;             // morph amount: 0 = all A, 1 = all B
static int    show_mesh;
static int    drag_pin = -1, drag_side;
static HWND   slider, mesh_box;
static HFONT  font;
static HBRUSH bg_brush;

static int panel_x(int col) { return GAP + col * (PANEL + GAP); }

// ---------------------------------------------------------------------------
// Keeping the morph up to date
// ---------------------------------------------------------------------------

// Recompute everything that depends on the pins: point lists, mesh, morph.
static void rebuild(void)
{
    if (!W) return;

    // The 4 corners act as fixed pins so the whole image is always covered.
    const float cx[4] = {0, 1, 1, 0}, cy[4] = {0, 0, 1, 1};
    int n = 0;
    for (int i = 0; i < 4; i++, n++) {
        ptsA[n].x = ptsB[n].x = cx[i] * (W - 1);
        ptsA[n].y = ptsB[n].y = cy[i] * (H - 1);
    }
    for (int i = 0; i < npins; i++, n++) {
        ptsA[n].x = pins[i].ax * (W - 1);  ptsA[n].y = pins[i].ay * (H - 1);
        ptsB[n].x = pins[i].bx * (W - 1);  ptsB[n].y = pins[i].by * (H - 1);
    }

    // Build the mesh from the halfway positions, then reuse that same mesh
    // at every slider position, so triangles don't suddenly flip while sliding.
    Vec2 mid[MAX_PTS];
    for (int i = 0; i < n; i++) {
        mid[i].x = (ptsA[i].x + ptsB[i].x) / 2;
        mid[i].y = (ptsA[i].y + ptsB[i].y) / 2;
    }
    ntris = triangulate(mid, n, tris, MAX_TRIS);

    if (imgA.px && imgB.px)
        morph_images(&imgA, &imgB, &imgM, ptsA, ptsB, tris, ntris, t);
}

// Pick the display size from image A (or B if A isn't loaded yet), then make
// resized copies of whichever images are loaded. Morphing needs both images
// the same size, so B gets stretched to A's shape if they differ.
static void update_working_images(void)
{
    const Image *ref = srcA.px ? &srcA : &srcB;
    if (!ref->px) return;

    float s = fminf((float)PANEL / ref->w, (float)PANEL / ref->h);
    W = (int)(ref->w * s + 0.5f);
    H = (int)(ref->h * s + 0.5f);
    if (W < 1) W = 1;
    if (H < 1) H = 1;

    if (srcA.px) image_resize(&srcA, &imgA, W, H);
    if (srcB.px) image_resize(&srcB, &imgB, W, H);
    image_alloc(&imgM, W, H);
    rebuild();
}

static void open_image(HWND hwnd, int side)
{
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff\0All files\0*.*\0";
    ofn.lpstrFile   = path;
    ofn.nMaxFile    = MAX_PATH;
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;    // user pressed Cancel

    Image tmp = {0};
    if (!image_load(&tmp, path)) {
        MessageBoxW(hwnd, L"Couldn't read that image.", L"Morpher", MB_ICONWARNING);
        return;
    }
    Image *dst = (side == SIDE_A) ? &srcA : &srcB;
    image_free(dst);
    *dst = tmp;
    update_working_images();
    InvalidateRect(hwnd, NULL, FALSE);
}

// ---------------------------------------------------------------------------
// Mouse helpers
// ---------------------------------------------------------------------------

// Which image (SIDE_A or SIDE_B) is the mouse over? -1 if neither.
// Also gives the mouse position in that image's pixel coordinates.
static int panel_at(int mx, int my, float *ix, float *iy)
{
    const int sides[2] = {SIDE_A, SIDE_B};
    for (int k = 0; k < 2; k++) {
        int s = sides[k];
        const Image *img = (s == SIDE_A) ? &imgA : &imgB;
        int x = mx - panel_x(s), y = my - PANEL_Y;
        if (img->px && x >= 0 && y >= 0 && x < W && y < H) {
            *ix = (float)x;
            *iy = (float)y;
            return s;
        }
    }
    return -1;
}

// Which pin is at (x, y) on this side? -1 if none.
static int pin_at(int side, float x, float y)
{
    for (int i = npins - 1; i >= 0; i--) {      // topmost (drawn last) first
        Vec2 p = (side == SIDE_A) ? ptsA[4 + i] : ptsB[4 + i];
        float dx = p.x - x, dy = p.y - y;
        if (dx * dx + dy * dy <= HIT_R * HIT_R) return i;
    }
    return -1;
}

// Pins must stay strictly inside the image (the corners are already taken).
static float clamp_inside(float v) { return v < 0.005f ? 0.005f : v > 0.995f ? 0.995f : v; }

static void move_pin(int i, int side, float x, float y)
{
    float u = clamp_inside(x / (W - 1)), v = clamp_inside(y / (H - 1));
    if (side == SIDE_A) { pins[i].ax = u; pins[i].ay = v; }
    else                { pins[i].bx = u; pins[i].by = v; }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

static void draw_text(HDC dc, int x, int y, const wchar_t *s)
{
    TextOutW(dc, x, y, s, (int)wcslen(s));
}

static void draw_image(HDC dc, const Image *img, int x, int y)
{
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize        = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth       = img->w;
    bi.bmiHeader.biHeight      = -img->h;   // top row first
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(dc, x, y, img->w, img->h, 0, 0, img->w, img->h,
                  img->px, &bi, DIB_RGB_COLORS, SRCCOPY);
}

static void draw_placeholder(HDC dc, int x, const wchar_t *msg)
{
    RECT r = {x, PANEL_Y, x + PANEL, PANEL_Y + PANEL};
    HBRUSH frame = CreateSolidBrush(RGB(90, 90, 96));
    FrameRect(dc, &r, frame);
    DeleteObject(frame);
    DrawTextW(dc, msg, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_mesh(HDC dc, int x0, int y0, const Vec2 *pts)
{
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 255, 160));
    HGDIOBJ old = SelectObject(dc, pen);
    for (int k = 0; k < ntris; k++) {
        const Vec2 *a = &pts[tris[k].a], *b = &pts[tris[k].b], *c = &pts[tris[k].c];
        MoveToEx(dc, x0 + (int)a->x, y0 + (int)a->y, NULL);
        LineTo  (dc, x0 + (int)b->x, y0 + (int)b->y);
        LineTo  (dc, x0 + (int)c->x, y0 + (int)c->y);
        LineTo  (dc, x0 + (int)a->x, y0 + (int)a->y);
    }
    SelectObject(dc, old);
    DeleteObject(pen);
}

static COLORREF pin_color(int i)
{
    static const COLORREF c[] = {
        RGB(255, 80, 80), RGB(80, 200, 255), RGB(255, 210, 60),
        RGB(120, 230, 120), RGB(230, 120, 255), RGB(255, 150, 60)
    };
    return c[i % 6];
}

static void draw_pins(HDC dc, int x0, int y0, int side)
{
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(WHITE_PEN));
    for (int i = 0; i < npins; i++) {
        Vec2 p = (side == SIDE_A) ? ptsA[4 + i] : ptsB[4 + i];
        int px = x0 + (int)(p.x + 0.5f), py = y0 + (int)(p.y + 0.5f);
        int r = (i == drag_pin) ? PIN_R + 2 : PIN_R;

        HBRUSH b = CreateSolidBrush(pin_color(i));
        HGDIOBJ old_brush = SelectObject(dc, b);
        Ellipse(dc, px - r, py - r, px + r + 1, py + r + 1);
        SelectObject(dc, old_brush);
        DeleteObject(b);

        wchar_t num[8];
        wsprintfW(num, L"%d", i + 1);
        draw_text(dc, px + r + 2, py - r - 6, num);
    }
    SelectObject(dc, old_pen);
}

static void paint(HDC dc, const RECT *rc)
{
    FillRect(dc, rc, bg_brush);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, TEXT_COLOR);
    HGDIOBJ old_font = SelectObject(dc, font);

    draw_text(dc, 476, 15, L"Click A or B to add a pin.  Drag pins onto matching "
                           L"features.  Right-click deletes.");

    wchar_t label[64];
    int pct = (int)(t * 100 + 0.5f);
    wsprintfW(label, L"Morph:  %d%% A  /  %d%% B", 100 - pct, pct);
    draw_text(dc, panel_x(SIDE_A), BAR_H + 2, L"Image A");
    draw_text(dc, panel_x(SIDE_M), BAR_H + 2, label);
    draw_text(dc, panel_x(SIDE_B), BAR_H + 2, L"Image B");

    // In-between pin positions, for drawing the mesh on the morph panel.
    Vec2 cur[MAX_PTS];
    for (int i = 0; i < 4 + npins; i++) {
        cur[i].x = ptsA[i].x + (ptsB[i].x - ptsA[i].x) * t;
        cur[i].y = ptsA[i].y + (ptsB[i].y - ptsA[i].y) * t;
    }

    for (int col = 0; col < 3; col++) {
        int x = panel_x(col);
        const Image *img = (col == SIDE_A) ? &imgA : (col == SIDE_B) ? &imgB : &imgM;
        int ready = (col == SIDE_M) ? (imgA.px && imgB.px) : (img->px != NULL);

        if (!ready) {
            draw_placeholder(dc, x, col == SIDE_M ? L"Load both images" : L"No image loaded");
            continue;
        }
        draw_image(dc, img, x, PANEL_Y);
        if (show_mesh)
            draw_mesh(dc, x, PANEL_Y, col == SIDE_A ? ptsA : col == SIDE_B ? ptsB : cur);
        if (col != SIDE_M)
            draw_pins(dc, x, PANEL_Y, col);
    }
    SelectObject(dc, old_font);
}

// ---------------------------------------------------------------------------
// The window procedure: Windows calls this for every event on our window.
// ---------------------------------------------------------------------------

static HWND add_control(HWND parent, const wchar_t *cls, const wchar_t *text,
                        DWORD style, int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowW(cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                           parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    return c;
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        add_control(hwnd, L"BUTTON", L"Open image A...", BS_PUSHBUTTON, 10, 10, 120, 26, ID_OPEN_A);
        add_control(hwnd, L"BUTTON", L"Open image B...", BS_PUSHBUTTON, 140, 10, 120, 26, ID_OPEN_B);
        add_control(hwnd, L"BUTTON", L"Clear pins", BS_PUSHBUTTON, 270, 10, 90, 26, ID_CLEAR);
        mesh_box = add_control(hwnd, L"BUTTON", L"Show mesh", BS_AUTOCHECKBOX, 372, 10, 90, 26, ID_MESH);
        slider = add_control(hwnd, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS,
                             GAP, PANEL_Y + PANEL + GAP, CLIENT_W - 2 * GAP, SLIDER_H, ID_SLIDER);
        SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
        SendMessageW(slider, TBM_SETPAGESIZE, 0, 50);
        SendMessageW(slider, TBM_SETPOS, TRUE, 500);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_OPEN_A: open_image(hwnd, SIDE_A); break;
        case ID_OPEN_B: open_image(hwnd, SIDE_B); break;
        case ID_CLEAR:
            npins = 0;
            rebuild();
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case ID_MESH:
            show_mesh = (SendMessageW(mesh_box, BM_GETCHECK, 0, 0) == BST_CHECKED);
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        }
        return 0;

    case WM_HSCROLL:                    // the slider moved
        if ((HWND)lp == slider) {
            t = (float)SendMessageW(slider, TBM_GETPOS, 0, 0) / 1000.0f;
            rebuild();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_LBUTTONDOWN: {
        float x = 0, y = 0;
        int side = panel_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), &x, &y);
        if (side < 0 || W < 2 || H < 2) return 0;

        int i = pin_at(side, x, y);
        if (i < 0) {                    // empty spot: make a new pin pair
            if (npins >= MAX_PINS) return 0;
            i = npins++;
            move_pin(i, SIDE_A, x, y);  // starts at the same spot in both images
            move_pin(i, SIDE_B, x, y);
        }
        drag_pin = i;
        drag_side = side;
        SetCapture(hwnd);               // keep getting mouse moves even outside the window
        rebuild();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_MOUSEMOVE:
        if (drag_pin >= 0) {
            float x = (float)(GET_X_LPARAM(lp) - panel_x(drag_side));
            float y = (float)(GET_Y_LPARAM(lp) - PANEL_Y);
            move_pin(drag_pin, drag_side, x, y);
            rebuild();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_LBUTTONUP:
        if (drag_pin >= 0) {
            drag_pin = -1;
            ReleaseCapture();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_CAPTURECHANGED:
        drag_pin = -1;
        return 0;

    case WM_RBUTTONDOWN: {
        float x = 0, y = 0;
        int side = panel_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), &x, &y);
        if (side < 0) return 0;
        int i = pin_at(side, x, y);
        if (i >= 0) {                   // delete it by shifting the rest down
            for (int k = i; k < npins - 1; k++) pins[k] = pins[k + 1];
            npins--;
            rebuild();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_CTLCOLORSTATIC:             // give the checkbox and slider our dark background
        SetTextColor((HDC)wp, TEXT_COLOR);
        SetBkColor((HDC)wp, BG_COLOR);
        return (LRESULT)bg_brush;

    case WM_ERASEBKGND:
        return 1;                       // we paint everything ourselves (avoids flicker)

    case WM_PAINT: {
        // Draw into an off-screen bitmap first, then copy it to the window
        // in one go. Drawing straight to the window would flicker.
        PAINTSTRUCT ps;
        HDC wdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HDC dc = CreateCompatibleDC(wdc);
        HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(dc, bmp);

        paint(dc, &rc);
        BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);

        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    (void)prev; (void)cmdline;          // unused

    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    if (!image_system_start()) {
        MessageBoxW(NULL, L"Couldn't start GDI+.", L"Morpher", MB_ICONERROR);
        return 1;
    }
    bg_brush = CreateSolidBrush(BG_COLOR);
    font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       CLEARTYPE_QUALITY, 0, L"Segoe UI");

    WNDCLASSW wc = {0};
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hIcon         = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    wc.lpszClassName = L"MorpherWindow";
    RegisterClassW(&wc);

    // Fixed-size window whose inside (client area) is exactly CLIENT_W x CLIENT_H.
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r = {0, 0, CLIENT_W, CLIENT_H};
    AdjustWindowRect(&r, style, FALSE);
    HWND hwnd = CreateWindowW(L"MorpherWindow", L"Morpher", style,
                              CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                              NULL, NULL, inst, NULL);
    ShowWindow(hwnd, show);

    // The message loop: wait for events and hand them to wnd_proc.
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    image_free(&srcA); image_free(&srcB);
    image_free(&imgA); image_free(&imgB); image_free(&imgM);
    DeleteObject(font);
    DeleteObject(bg_brush);
    image_system_stop();
    return 0;
}
