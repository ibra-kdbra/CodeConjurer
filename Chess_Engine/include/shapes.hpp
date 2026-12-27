#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

/*
  Smooth drawing without any library. Everything is an outline, or a line with a certain width:
  a pixel is colored by its distance from it, so it looks sharp at any size.
*/

namespace Chess
{

struct Rgb {
   uint8_t r, g, b;
};

// 4 bytes for each pixel (red, green, blue, opacity), row by row from the top
struct Bitmap {
   int width = 0, height = 0;
   std::vector<uint8_t> rgba;

   const uint8_t* pixel(int x, int y) const { return &rgba[4 * (size_t(y) * width + x)]; }
};

struct Point {
   double x, y; // y grows downwards
};

using Outline = std::vector<Point>;

class Path {
public:
   Path(double x, double y) : points_{ { x, y } } {}

   Path& line(double x, double y);
   //! A cubic Bezier curve with two control points.
   Path& curve(double x1, double y1, double x2, double y2, double x, double y);
   //! A part of an ellipse, joined to the path by a line. The angles are in degrees, clockwise from the right.
   Path& arc(double x, double y, double rx, double ry, double from, double to);

   const Outline& points() const { return points_; }
   //! The path and its reflection to the right of a vertical axis: only the left half has to be written.
   Outline mirrored(double axis) const;

private:
   Outline points_;
};

Outline ellipse(double x, double y, double rx, double ry);

class Shape {
public:
   static Shape filled(const Outline& outline) { return Shape{ outline, true, 0 }; }
   static Shape line(const Outline& points, double width) { return Shape{ points, false, width }; }

   //! The distance of a point from the border, negative inside.
   double distance(Point p) const;

   double left = 1e9, right = -1e9, top = 1e9, bottom = -1e9;

private:
   Shape(const Outline& points, bool closed, double width);

   struct Edge {
      Point from;
      double dx, dy, inverse_length2;
   };
   std::vector<Edge> edges_;
   bool closed_;
   double half_width_;
};

//! How much of a pixel is covered, from 0 to 1, given the distance of its center from the border in pixels.
double coverage(double distance);

class Canvas {
public:
   Canvas(int width, int height);

   //! Paint a pixel over what is already there, `opacity` goes from 0 to 1.
   void blend(int x, int y, Rgb color, double opacity);
   //! Pixels that were never painted get an invisible color.
   Bitmap bitmap(Rgb invisible) const;

private:
   struct Pixel {
      double r = 0, g = 0, b = 0, opacity = 0;
   };
   int width_, height_;
   std::vector<Pixel> pixels_;
};

} // namespace Chess
