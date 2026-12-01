#pragma once

// The cursor's GL program and uniform upload. Needs a current GLES 3 context; knows nothing about Hyprland.

#include "Scene.hpp"

#include <GLES3/gl32.h>

namespace blobgl {

  struct SProg {
    GLuint prog   = 0;
    GLuint vao    = 0;
    bool   failed = false;
    GLint  proj = -1, quad = -1, pointer = -1, unit = -1, dir = -1, warp = -1, ftab = -1, smoothK = -1, stroke = -1, s0 = -1, s1 = -1,
           fillCol = -1, strokeCol = -1;
  };

  struct SDraw {
    double       px = 0, py = 0; // hot spot in target pixels
    double       unit       = 7; // px per rest radius
    double       stroke     = 1; // px
    float        fill[4]    = {1, 1, 1, 1};
    float        outline[4] = {0.12f, 0.12f, 0.12f, 0.94f};
    blob::SScene scene;
    double       qx = 0, qy = 0, qw = 0, qh = 0; // the quad
  };

  bool ensureProgram(SProg& p);
  void releaseProgram(SProg& p);
  // glUseProgram + all uniforms except `proj`
  void setUniforms(const SProg& p, const SDraw& d);
} // namespace blobgl
