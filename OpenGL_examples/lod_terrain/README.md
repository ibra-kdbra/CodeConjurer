# lod_terrain

A land of ridges, 1024 units wide. Press `X` for the wire frame: the triangles are small near the camera and grow with
the distance, in rings of different colour.

![lod_terrain](../doc/lod_terrain.png)

## How it works

A grid with one point for each unit would have 2097152 triangles, most of them smaller than a pixel. What is far away
can be drawn with larger triangles. The mesh here consists of **square rings** around the camera. The innermost has
cells one unit wide, and the cells of every further ring are twice as wide as the ones before. Seven rings with 45056
triangles reach the end of the land from everywhere. Twice the length of the land costs only one more ring.

The mesh is flat; `rings.vert` reads the height of each corner from a texture. The difficult part is where two rings
meet. If the finer one has a corner in the middle of an edge of the coarser one, there is a crack. Two rules prevent
it (`rings.h`):

1. **A ring moves only in steps of two of its own cells.** So its border always lies on the grid of the next ring.
2. **Towards its border every second corner slides onto its neighbour.** The closer a corner is to the border, the
   further it has moved, and at the border both corners are at the same place. There the ring has exactly the corners
   of the next one.

The second rule has another benefit. When a ring moves on, the corners that appear lie on their neighbours at first,
so nothing jumps. While they slide they stay on the ground, because the height is taken from the finest grid.

**The light** comes from a texture with the normals of the full grid. It does not depend on the triangles, and so it
does not change when they do.

## Worth trying

Turn on the wire frame, look down and fly forward slowly. Then press `F3`: the number of triangles stays the same
wherever you are.

## Start

In the main folder:

```
./build lod_terrain
lod_terrain/build/lod_terrain
```

The options that all examples have are described in the [main text](../README.md#options). The picture above was made by

```
lod_terrain/build/lod_terrain --render doc/lod_terrain.png --size 480x270
```

## Keys

```
Movement
  N         walking
  M         flying (at the start)
Sun
  V         sun moves (at the start)
  B         sun stands still
Triangles
  X         wire frame
  C         surface (at the start)

Camera
  W S A D               forward, back, left, right
  PageUp PageDown       up, down
  I K J L               look up, down, left, right
  Up Down Left Right    look up, down, left, right
  Shift                 five times the speed
  Home                  start view
  left button           drag to turn the view
  wheel                 forward, back

All examples
  Space     stop / go on
  F1        this list
  F2        always show the mode
  F3        pictures per second
  F5        load the shaders again (with --shaders)
  F12       save the picture
  Escape    end
```

## Limits

The outline of distant ridges is made of large triangles and changes a little while the camera comes closer; it does
so gradually. Triangles behind the camera are drawn as well. Hills throw no shadows.

## Literature

- [F. Losasso, H. Hoppe: Geometry clipmaps, 2004](https://doi.org/10.1145/1015706.1015799): nested rings around the camera
- [F. Strugar: Continuous Distance-Dependent Level of Detail for Rendering Heightmaps, 2009](https://doi.org/10.1080/2151237X.2009.10129287): sliding corners
