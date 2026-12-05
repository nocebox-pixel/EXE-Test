# Morpher

A small Windows program written in C that morphs one image into another.
Load two images, place matching pins on both (eye on eye, chin on chin),
and drag the slider to blend between them.

## Build (w64devkit)

Open the w64devkit shell in this folder and run:

```
make
```

That compiles each `.c` file into a `.o` object, then links them into `morpher.exe`.
Run `make` again after editing and it only recompiles the files that changed.
`make clean` deletes the build output.

To do the same steps by hand:

```
gcc -O2 -Wall -c image.c -o image.o
gcc -O2 -Wall -c morph.c -o morph.o
gcc -O2 -Wall -c main.c  -o main.o
gcc main.o image.o morph.o -o morpher.exe -mwindows -lgdiplus -lcomdlg32 -lcomctl32 -lgdi32 -luser32
```

`-mwindows` builds a window app with no console. Each `-l` names a Windows DLL to link against:

| Library   | Used for                                  |
|-----------|-------------------------------------------|
| gdiplus   | decoding PNG / JPG / BMP / GIF / TIFF     |
| comdlg32  | the Open File dialog                      |
| comctl32  | the slider control                        |
| gdi32     | drawing (images, lines, text)             |
| user32    | windows, buttons, mouse and keyboard      |

## Using it

1. **Open image A...** and **Open image B...**
2. Click on either image to add a pin. It appears at the same spot on both images.
3. Drag each pin onto the matching feature in each image.
4. Move the slider. Right-click a pin to delete it. Tick **Show mesh** to see the triangles.

Tips: put more pins around outlines (face edge, eyes, mouth) for smoother results.
Images with the same shape (aspect ratio) work best, because B is stretched to match A.

## Files

| File               | What it does |
|--------------------|--------------|
| `main.c`           | The window: buttons, panels, pins, slider, mouse handling |
| `image.h / image.c`| An `Image` type; loads files via GDI+, resizes, samples colours |
| `morph.h / morph.c`| Pure C: builds a triangle mesh from the pins, warps and blends |
| `Makefile`         | Build instructions for `make` |

## How the morph works

1. The pins plus the four image corners are joined into triangles (Delaunay triangulation, Bowyer-Watson algorithm).
2. For slider value `t`, each pin sits `t` of the way from its position in A to its position in B.
3. Every output pixel finds the triangle it's in and its barycentric weights (how much of each corner it is).
4. The same weights give the matching spot in A's triangle and in B's triangle. Both colours are read and blended: `(1 - t) * A + t * B`.

## Known limits

- Photos are shown as stored, so phone photos may appear sideways (EXIF rotation is ignored).
- Display size is at most 380 x 380 per panel.
- If you cross pins over each other, triangles flip and that area looks scrambled.
