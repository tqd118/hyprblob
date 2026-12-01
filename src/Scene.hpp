#pragma once

// Everything the shader needs for one frame, computed on the CPU in rest radii (R = 1), plus the
// bounding box. No Hyprland or GL dependencies.

#include "Morph.hpp"
#include "Physics.hpp"

namespace blob {

  constexpr int NTAB = 64; // intervals of the lateral warp table

  struct SScene {
    // motion deformation (see SMotion): dir is the direction of travel
    double dirx = 1, diry = 0;
    double squeeze = 1;
    double cx0 = 0, a = 1; // x' = (x - cx0) / a for x <= 1; identity ahead of the head
    double tx = -1;        // tail end of the deformed rest circle
    float  f[NTAB + 1]{};  // lateral scale y' = y * f(x), sampled over [tx, 1]
    double k = 0.1;        // smooth union strength
    float  s0[K][4]{};     // cx, cy, rot, bend
    float  s1[K][4]{};     // len, rad, cornerRadius, wall
    // half extents, in rest radii, of the box around the pointer that contains the whole shape
    double hx = 1, hy = 1;
  };

  // Half width of the teardrop (ellipse blended with an uneven capsule) at the axis position x.
  double teardropHalfWidth(const SMotion& m, double x);
  // The lateral warp factor at x that maps that profile to the unit circle's.
  double warpFactor(const SMotion& m, double x);

  SScene makeScene(const SMotion& m, const CMorph& morph, const SMorphParams& mp);

  // Conservative half size of the (square) box around the pointer for an element reach `reach`
  // and a worst-case stretch `s`: used for damage before the next frame is known.
  double worstCaseHalfSize(double reach, double s);
} // namespace blob
