#pragma once

// Pure cursor-blob physics. No Hyprland dependencies.
//
// Model: the pointer position is the hot spot. A smoothed velocity drives the target stretch of
// the circle; the actual stretch follows it through a damped spring (so it overshoots a little
// when the pointer stops). The ellipse grows in area while moving (only slightly thinner, see thinning), its leading edge
// stays where the circle's leading edge would be and the tail trails behind the pointer.

namespace blob {

  struct SVec {
    double x = 0, y = 0;
  };

  struct SParams {
    double radius        = 7.0;   // logical px, rest radius (outer edge, includes the stroke)
    double maxStretch    = 3.5;   // upper bound of the long-axis factor
    double sensitivity   = 1.0;   // extra stretch per 1000 px/s of smoothed speed
    double drop          = 1.0;   // 0 = plain ellipse, 1 = teardrop (full head, tapered tail)
    double taper         = 1.0;   // how thin the tail gets: tail radius = b / stretch^taper
    double squash        = 1.2;   // gain on the squash phase of the bounce after a stop (1 = plain spring)
    double thinning      = 0.05;  // 0 = width kept, 1 = constant area; b = r / stretch^thinning
    double smoothingMs   = 60.0;  // time constant of the velocity smoothing
    double stiffness     = 600.0; // spring k (1/s^2)
    double damping       = 18.0;  // spring c (1/s), ~0.37 damping ratio => one small overshoot
    double clickStrength = 0.25;  // 0 disables; fraction the circle shrinks by on press
    double clickDuration = 140.0; // ms
  };

  struct SShape {
    SVec   center;    // ellipse centre, same coordinate space as the pointer
    double a     = 0; // semi-axis along the direction of travel
    double b     = 0; // semi-axis across
    double rHead = 0; // teardrop: head circle radius (front end)
    double rTail = 0; // teardrop: tail circle radius (back end)
    double dropW = 0; // 0 = ellipse, 1 = teardrop; blended in the shader
    double cosA  = 1; // direction of travel (unit vector)
    double sinA  = 0;
  };

  // The deformation of the whole cursor along the motion, in units of the rest radius (r = 1, the
  // pointer is at the origin, +x is the direction of travel). The old ellipse/teardrop is this
  // deformation applied to the rest circle; the shape morphing applies it to every shape.
  struct SMotion {
    double s       = 1; // stretch factor (long axis a = s)
    double b       = 1; // short semi-axis, 1 / s^thinning
    double rHead   = 1; // teardrop head circle radius
    double rTail   = 1; // teardrop tail circle radius
    double dropW   = 0; // 0 = ellipse, 1 = teardrop
    double cosA    = 1; // direction of travel
    double sinA    = 0;
    double squeeze = 1; // click squeeze (scales everything about the pointer)
  };

  // Pure function of the stretch factor: the same numbers shape() has always used.
  SMotion deform(double s, const SParams& prm);

  class CBlobPhysics {
  public:
    // Put the blob at rest at p.
    void reset(const SVec& p, double nowSec);

    // Advance the simulation to nowSec with the pointer at p. dtFallback is used when the
    // blob was idle (no meaningful previous timestamp).
    void step(const SVec& p, double nowSec, double dtFallback, const SParams& prm);

    void click(double nowSec);

    // True when nothing is animating and no more frames are needed.
    bool settled(const SVec& p, double nowSec, const SParams& prm) const;

    SShape shape(const SVec& p, double nowSec, const SParams& prm) const;

    // Stretch factor s (squash phase included) and heading, for the composite renderer. gain
    // scales the deviation from 1 (rigid shapes stretch less).
    SMotion motion(double nowSec, const SParams& prm, double gain = 1.0) const;

    // Marks the blob idle: the next step() uses dtFallback instead of the stale timestamp.
    void sleep() { m_idle = true; }
    bool idle() const { return m_idle; }

    double stretch() const { return 1.0 + m_x; }
    double speed() const;

  private:
    SVec   m_lastPos;
    double m_lastTime = 0;
    bool   m_idle     = true;
    bool   m_init     = false;

    SVec   m_vel;  // smoothed velocity, px/s
    SVec   m_fast; // lightly smoothed velocity, drives the axis direction
    SVec   m_dir{1, 0};
    double m_x  = 0; // stretch excess (stretch - 1)
    double m_xv = 0;

    double m_clickT0 = -1e9;

    double squeeze(double nowSec, const SParams& prm) const;
  };

} // namespace blob
