#include "Scene.hpp"

#include <algorithm>
#include <cmath>

namespace blob {

  namespace {
    constexpr double PI = M_PI;
  }

  double teardropHalfWidth(const SMotion& m, double x) {
    const double s    = m.s;
    const double cx0  = -(s - 1.0);
    const double xp   = (x - cx0) / s;
    const double rhoE = m.b * std::sqrt(std::max(1.0 - xp * xp, 0.0));
    if (m.dropW <= 0.0)
      return rhoE;
    const double rh = m.rHead, rt = m.rTail;
    const double xh = 1.0 - rh;              // head circle centre
    const double xt = -(2.0 * s - 1.0) + rt; // tail circle centre
    const double h  = xh - xt;
    if (h <= std::abs(rh - rt) + 1e-3)
      return rhoE;
    const double bb = (rt - rh) / h;
    const double aa = std::sqrt(std::max(1.0 - bb * bb, 0.0));
    const double ax = x - xt;
    double       lat;
    if (ax < rt * bb)
      lat = std::sqrt(std::max(rt * rt - ax * ax, 0.0));
    else if (ax > h + rh * bb)
      lat = std::sqrt(std::max(rh * rh - (ax - h) * (ax - h), 0.0));
    else
      lat = (rt - bb * ax) / aa;
    return rhoE + (lat - rhoE) * m.dropW;
  }

  double warpFactor(const SMotion& m, double x) {
    const double s    = m.s;
    const double cx0  = -(s - 1.0);
    const double tx   = cx0 - s;
    const double eps  = 1e-3 * (1.0 - tx);
    x                 = std::clamp(x, tx + eps, 1.0 - eps);
    const double xp   = (x - cx0) / s;
    const double rho0 = std::sqrt(std::max(1.0 - xp * xp, 0.0));
    const double rho  = teardropHalfWidth(m, x);
    return std::clamp(rho0 / std::max(rho, 1e-6), 0.05, 8.0);
  }

  SScene makeScene(const SMotion& m, const CMorph& morph, const SMorphParams& mp) {
    SScene sc;
    sc.dirx     = m.cosA;
    sc.diry     = m.sinA;
    sc.squeeze  = m.squeeze;
    sc.a        = m.s;
    sc.cx0      = -(m.s - 1.0);
    sc.tx       = sc.cx0 - m.s;
    double fmin = 1e9;
    for (int i = 0; i <= NTAB; i++) {
      const double x = sc.tx + (1.0 - sc.tx) * i / NTAB;
      const double f = warpFactor(m, x);
      sc.f[i]        = (float)f;
      fmin           = std::min(fmin, f);
    }
    sc.k = std::max(morph.globals()[G_K], 0.02);

    for (int i = 0; i < K; i++) {
      const auto&  e  = morph.elem(i).v;
      const double rr = std::max(e[P_RAD], 0.0);
      const double fl = std::clamp(e[P_FILL], 0.0, 1.0);
      sc.s0[i][0]     = (float)(e[P_RHO] * std::cos(e[P_THETA]));
      sc.s0[i][1]     = (float)(e[P_RHO] * std::sin(e[P_THETA]));
      sc.s0[i][2]     = (float)e[P_ROT];
      sc.s0[i][3]     = (float)std::clamp(e[P_BEND], 0.05, PI);
      sc.s1[i][0]     = (float)std::max(e[P_LEN], 0.0);
      sc.s1[i][1]     = (float)e[P_RAD];
      sc.s1[i][2]     = (float)(std::clamp(e[P_ROUND], 0.05, 1.0) * rr);
      sc.s1[i][3]     = (float)(mp.wall * std::min(1.0, rr) + (1.5 * rr - mp.wall * std::min(1.0, rr)) * fl);
    }

    // bounding box in the motion frame, then rotated into screen axes
    const double re = morph.reach();
    const double x0 = sc.cx0 - m.s * re, x1 = std::max(1.0, re);
    const double ym = re / std::clamp(std::min(fmin, 1.0), 0.05, 1.0);
    const double hx = std::max(std::abs(x0 * sc.dirx), std::abs(x1 * sc.dirx)) + ym * std::abs(sc.diry);
    const double hy = std::max(std::abs(x0 * sc.diry), std::abs(x1 * sc.diry)) + ym * std::abs(sc.dirx);
    sc.hx           = hx;
    sc.hy           = hy;
    return sc;
  }

  double worstCaseHalfSize(double reach, double s) {
    s = std::max(s, 1.0);
    // along the motion: the tail of the stretched shape; across: the lateral widening; the box is a
    // square around the pointer, so the diagonal of that rectangle is what it has to cover
    return std::hypot(std::max(reach * s + (s - 1.0), reach), 2.2 * reach);
  }
} // namespace blob
