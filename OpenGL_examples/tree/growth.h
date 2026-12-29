// A tree made by three rules, applied again and again:
//   1. A branch grows in short pieces. Each piece bends a little, thin ones towards the light.
//   2. At its end it splits into two or three thinner and shorter branches, turned around it.
//   3. Thin branches carry leaves.
#pragma once
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>

#include "kit/noise.h"
#include "kit/shapes.h"

struct Piece {
  glm::vec3 from, to;
  float fromRadius, toRadius;
  int parent;  // the piece it grows from, -1 for the first one
  int forks;   // number of forks between it and the root
};

struct Leaf {
  glm::vec3 place;
  glm::vec3 direction;
  float size;
  float moment;  // where in its swing it starts, 0 to 1
};

struct Tree {
  std::vector<Piece> pieces;
  std::vector<Leaf> leaves;
};

class Growth {
 public:
  explicit Growth(unsigned seed) : random_(seed) {}

  Tree grow() {
    branch(-1, glm::vec3(0), glm::normalize(glm::vec3(random_.in(-0.1f, 0.1f), 1, random_.in(-0.1f, 0.1f))),
           random_.in(1.5f, 2.1f), 0, random_.in(0.22f, 0.28f), 0);
    return std::move(tree_);
  }

 private:
  static constexpr int kPieces = 4;      // of a branch
  static constexpr int kMostForks = 7;

  // A direction that leans away from `along` by `angle`, on the side given by `around`.
  static glm::vec3 lean(const glm::vec3& along, float angle, float around) {
    const glm::vec3 helper = std::abs(along.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
    const glm::vec3 a = glm::normalize(glm::cross(along, helper)), b = glm::cross(along, a);
    return glm::normalize(along * std::cos(angle) + (a * std::cos(around) + b * std::sin(around)) * std::sin(angle));
  }

  // `flare` is the radius at the very start: the first piece is a passage from the thicker parent.
  void branch(int parent, glm::vec3 from, glm::vec3 along, float length, float flare, float radius, int forks) {
    const float endRadius = radius * 0.8f;
    for (int i = 0; i < kPieces; ++i) {
      along = lean(along, random_.in(0, 0.16f), random_.in(0, 6.2831853f));
      along = glm::normalize(along + glm::vec3(0, 0.03f * float(forks), 0));
      const glm::vec3 to = from + along * (length / kPieces);
      const float before = i == 0 && flare > 0 ? flare : glm::mix(radius, endRadius, float(i) / kPieces);
      const float after = glm::mix(radius, endRadius, float(i + 1) / kPieces);
      tree_.pieces.push_back({from, to, before, after, parent, forks});
      parent = int(tree_.pieces.size()) - 1;
      from = to;
      if (forks >= kMostForks - 2)
        for (int j = 0; j < 2; ++j) addLeaf(from, along);
    }
    if (forks == kMostForks) return;

    // The cross sections of the children together are as large as that of the parent.
    const int children = random_.in(0, 1) < 0.3f ? 3 : 2;
    const float childRadius = endRadius / std::sqrt(float(children));
    const float first = random_.in(0, 6.2831853f);
    for (int i = 0; i < children; ++i) {
      const float around = first + 6.2831853f * float(i) / float(children) + random_.in(-0.4f, 0.4f);
      branch(parent, from, lean(along, random_.in(0.30f, 0.72f), around), length * random_.in(0.66f, 0.86f),
             endRadius * 0.9f, childRadius, forks + 1);
    }
  }

  void addLeaf(const glm::vec3& place, const glm::vec3& along) {
    const glm::vec3 direction = glm::normalize(along * 0.4f + random_.direction());
    tree_.leaves.push_back({place + direction * 0.02f, direction, random_.in(0.13f, 0.25f), random_.in(0, 1)});
  }

  kit::Random random_;
  Tree tree_;
};

// The surface of all pieces: tubes, and balls that close the gaps at the bends of the thicker ones.
inline kit::MeshData bark(const Tree& tree) {
  kit::MeshData mesh;
  for (const Piece& piece : tree.pieces) {
    const glm::vec3 way = piece.to - piece.from;
    const glm::vec3 up = glm::normalize(way);
    const glm::vec3 helper = std::abs(up.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
    const glm::vec3 side = glm::normalize(glm::cross(helper, up));
    const glm::mat4 stand(glm::vec4(side, 0), glm::vec4(up, 0), glm::vec4(glm::cross(side, up), 0), glm::vec4(piece.from, 1));
    const int segments = piece.forks < 2 ? 14 : piece.forks < 4 ? 8 : piece.forks < 6 ? 5 : 3;
    const glm::vec3 paint = glm::mix(glm::vec3(0.33f, 0.24f, 0.17f), glm::vec3(0.40f, 0.33f, 0.20f), float(piece.forks) / 7);
    mesh.add(kit::cone(piece.fromRadius, piece.toRadius, glm::length(way), segments, false), stand, paint);
    if (piece.forks < 5) mesh.add(kit::sphere(piece.toRadius, segments, segments / 2 + 1), piece.to, paint);
  }
  return mesh;
}
