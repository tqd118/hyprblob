#include "Physics.hpp"

#include <algorithm>
#include <cmath>

namespace blob {

  namespace {
    constexpr double MIN_DT        = 1e-4;
    constexpr double MAX_DT        = 0.05; // longer gaps are clamped (stall, suspend)
    constexpr double SUBSTEP       = 1.0 / 240.0;
    constexpr double DIR_MIN_SPEED = 20.0;    // px/s; below this the direction is kept
    constexpr double TELEPORT_V    = 20000.0; // px/s; faster than any hand => warp, ignore
    constexpr double MIN_STRETCH   = 0.7;     // lowest factor reached during bounce
    constexpr double EPS_X         = 0.002;
    constexpr double EPS_XV        = 0.05;
    constexpr double EPS_V         = 2.0;
  } // namespace

  void CBlobPhysics::reset(const SVec& p, double nowSec) {
    m_lastPos  = p;
    m_lastTime = nowSec;
    m_vel      = {};
    m_fast     = {};
    m_x        = 0;
    m_xv       = 0;
    m_idle     = true;
    m_init     = true;
  }

  double CBlobPhysics::speed() const {
    return std::hypot(m_vel.x, m_vel.y);
  }

  void CBlobPhysics::click(double nowSec) {
    m_clickT0 = nowSec;
  }

  double CBlobPhysics::squeeze(double nowSec, const SParams& prm) const {
    if (prm.clickStrength <= 0 || prm.clickDuration <= 0)
      return 1.0;
    const double u = (nowSec - m_clickT0) * 1000.0 / prm.clickDuration;
    if (u < 0 || u >= 1.0)
      return 1.0;
    const double s = std::sin(M_PI * u);
    return 1.0 - std::clamp(prm.clickStrength, 0.0, 0.9) * s * s;
  }

  void CBlobPhysics::step(const SVec& p, double nowSec, double dtFallback, const SParams& prm) {
    if (!m_init) {
      reset(p, nowSec);
      return;
    }

    double dt = m_idle ? dtFallback : nowSec - m_lastTime;
    dt        = std::clamp(dt, MIN_DT, MAX_DT);
    m_idle    = false;

    // raw velocity -> smoothed velocity
    SVec raw{(p.x - m_lastPos.x) / dt, (p.y - m_lastPos.y) / dt};
    if (std::hypot(raw.x, raw.y) > TELEPORT_V)
      raw = {};
    const double tau   = std::max(prm.smoothingMs, 0.1) / 1000.0;
    const double alpha = 1.0 - std::exp(-dt / tau);
    m_vel.x += (raw.x - m_vel.x) * alpha;
    m_vel.y += (raw.y - m_vel.y) * alpha;
    // the axis follows a much less smoothed velocity, so on an arc it points where the
    // pointer goes now instead of lagging behind and sticking out of the path
    const double alphaF = 1.0 - std::exp(-dt / (tau * 0.25));
    m_fast.x += (raw.x - m_fast.x) * alphaF;
    m_fast.y += (raw.y - m_fast.y) * alphaF;

    const double spd  = speed();
    const double fspd = std::hypot(m_fast.x, m_fast.y);
    // how far the current heading is from the averaged one: 1 on a straight line, 0 at a
    // right angle or worse. Scales the stretch down on tight turns.
    const double curveAlign =
      (spd > DIR_MIN_SPEED && fspd > DIR_MIN_SPEED) ? std::clamp((m_fast.x * m_vel.x + m_fast.y * m_vel.y) / (fspd * spd), 0.0, 1.0) : 1.0;
    if (fspd > DIR_MIN_SPEED) {
      const SVec nd{m_fast.x / fspd, m_fast.y / fspd};
      // On a sharp turn the old stretch would be carried onto the new axis and the blob
      // would fly sideways. Drop the stretch by how much the direction turned this step.
      const double align = std::clamp(nd.x * m_dir.x + nd.y * m_dir.y, 0.0, 1.0);
      if (m_x > 0) {
        const double keep = align * align;
        m_x *= keep;
        m_xv *= keep;
      }
      m_dir = nd;
    }

    // spring on the stretch excess, semi-implicit Euler with fixed substeps
    const double maxX   = std::max(prm.maxStretch - 1.0, 0.0);
    const double target = std::clamp(prm.sensitivity * spd / 1000.0, 0.0, maxX) * curveAlign * curveAlign;
    double       left   = dt;
    while (left > 1e-9) {
      const double h   = std::min(left, SUBSTEP);
      const double acc = prm.stiffness * (target - m_x) - prm.damping * m_xv;
      m_xv += acc * h;
      m_x += m_xv * h;
      left -= h;
    }
    if (m_x > maxX) {
      m_x  = maxX;
      m_xv = std::min(m_xv, 0.0);
    }
    // The squash phase of the bounce (wider than long) only makes sense when the pointer
    // stops; while it is still moving it reads as an oval flying sideways.
    const bool moving = std::hypot(raw.x, raw.y) > DIR_MIN_SPEED;
    if (moving && m_x < 0) {
      m_x  = 0;
      m_xv = std::max(m_xv, 0.0);
    }
    if (m_x < MIN_STRETCH - 1.0) {
      m_x  = MIN_STRETCH - 1.0;
      m_xv = std::max(m_xv, 0.0);
    }

    if (p.x == m_lastPos.x && p.y == m_lastPos.y && spd < EPS_V && std::abs(m_x) < EPS_X && std::abs(m_xv) < EPS_XV) {
      m_vel  = {};
      m_fast = {};
      m_x    = 0;
      m_xv   = 0;
    }

    m_lastPos  = p;
    m_lastTime = nowSec;
  }

  bool CBlobPhysics::settled(const SVec& p, double nowSec, const SParams& prm) const {
    if (!m_init)
      return true;
    if (p.x != m_lastPos.x || p.y != m_lastPos.y)
      return false;
    if (m_x != 0 || m_xv != 0 || m_vel.x != 0 || m_vel.y != 0)
      return false;
    return squeeze(nowSec, prm) == 1.0;
  }

  SMotion deform(double s, const SParams& prm) {
    SMotion m;
    m.s = std::max(s, MIN_STRETCH);
    m.b = 1.0 / std::pow(m.s, prm.thinning); // deliberately not area-preserving
    // Teardrop: the head keeps the full circle at the pointer, the tail tapers. Faded in over
    // the first bit of stretch so a resting or squashed blob is still a plain circle/ellipse.
    m.dropW = std::clamp(prm.drop, 0.0, 1.0) * std::clamp((m.s - 1.0) / 0.15, 0.0, 1.0);
    m.rHead = m.b + (std::min(1.0, m.s) - m.b) * m.dropW;
    m.rTail = m.b + (m.b / std::pow(std::max(m.s, 1.0), prm.taper) - m.b) * m.dropW;
    return m;
  }

  SMotion CBlobPhysics::motion(double nowSec, const SParams& prm, double gain) const {
    // The squash phase (m_x < 0) only happens after a stop; squash deepens it a little.
    double s    = 1.0 + (m_x < 0 ? m_x * prm.squash : m_x);
    s           = 1.0 + (s - 1.0) * gain;
    SMotion out = deform(s, prm);
    out.cosA    = m_dir.x;
    out.sinA    = m_dir.y;
    out.squeeze = squeeze(nowSec, prm);
    return out;
  }

  SShape CBlobPhysics::shape(const SVec& p, double nowSec, const SParams& prm) const {
    const SMotion m = motion(nowSec, prm);
    const double  r = prm.radius * m.squeeze;
    SShape        out;
    out.a     = r * m.s;
    out.b     = r * m.b;
    out.dropW = m.dropW;
    out.rHead = r * m.rHead;
    out.rTail = r * m.rTail;
    out.cosA  = m.cosA;
    out.sinA  = m.sinA;
    // The leading edge stays where the circle's would be; growth goes to the tail. The
    // pointer (hot spot) is therefore always inside the ellipse: |a - r| < a.
    const double shift = out.a - r;
    out.center         = {p.x - m_dir.x * shift, p.y - m_dir.y * shift};
    return out;
  }

} // namespace blob
