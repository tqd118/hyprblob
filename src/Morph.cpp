#include "Morph.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace blob {

  namespace {
    constexpr double PI = M_PI;

    constexpr double wrapPi(double a) {
      // to (-pi, pi]
      a = a - 2.0 * PI * std::floor((a + PI) / (2.0 * PI));
      return a;
    }

    double smooth01(double a, double b, double x) {
      const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
      return t * t * (3.0 - 2.0 * t);
    }

    SElem E(double rho, double theta, double rot, double len, double bend, double rad, double round, double fill) {
      SElem e;
      e.v = {rho, theta, rot, len, bend, rad, round, fill};
      return e;
    }
    SElem hidden() {
      return E(0, 0, 0, 0, PI, HIDDEN_RAD, 1, 1);
    }
    SElem body(double r = 1.0) {
      return E(0, 0, 0, 0, PI, r, 1, 1);
    }
    SElem ball(double rho, double theta, double r) {
      return E(rho, theta, 0, 0, PI, r, 1, 1);
    }

    constexpr double D45 = PI / 4;
    constexpr double D90 = PI / 2;

    // Resize chevron: apex outward at distance rho along `dir`, arms swept back.
    SElem chevron(double dir) {
      return E(1.3, dir, dir, 0.85, D90, 0.32, 1, 1);
    }

    // Name table: cursor-shape-v1 names first, then Hyprland's xcursor-style names
    // (window edges, dnd, ...), then a few extras.
    constexpr SNamedShape TABLE[] = {
      // default
      {"default", {EKind::Default}},
      {"left_ptr", {EKind::Default}},
      {"arrow", {EKind::Default}},
      {"zoom-in", {EKind::Default}},
      {"zoom-out", {EKind::Default}},
      {"dnd-ask", {EKind::Default}},
      {"vertical-text", {EKind::Default}},
      // text
      {"text", {EKind::Text}},
      {"xterm", {EKind::Text}},
      {"ibeam", {EKind::Text}},
      // pointer
      {"pointer", {EKind::Pointer}},
      {"hand", {EKind::Pointer}},
      {"hand1", {EKind::Pointer}},
      {"hand2", {EKind::Pointer}},
      {"pointing_hand", {EKind::Pointer}},
      // grab
      {"grab", {EKind::Grab}},
      {"openhand", {EKind::Grab}},
      {"grabbing", {EKind::Grabbing}},
      {"closedhand", {EKind::Grabbing}},
      // wait / progress
      {"wait", {EKind::Wait}},
      {"watch", {EKind::Wait}},
      {"progress", {EKind::Progress}},
      {"left_ptr_watch", {EKind::Progress}},
      // not-allowed
      {"not-allowed", {EKind::NotAllowed}},
      {"no-drop", {EKind::NotAllowed}},
      {"crossed_circle", {EKind::NotAllowed}},
      {"dnd-none", {EKind::NotAllowed}},
      // crosshair
      {"crosshair", {EKind::Crosshair}},
      {"cross", {EKind::Crosshair}},
      // move
      {"move", {EKind::Move}},
      {"all-scroll", {EKind::Move}},
      {"all-resize", {EKind::Move}},
      {"fleur", {EKind::Move}},
      {"size_all", {EKind::Move}},
      {"dnd-move", {EKind::Move}},
      // resize, both ends
      {"ew-resize", {EKind::Resize, 0, 0}},
      {"col-resize", {EKind::Resize, 0, 0}},
      {"sb_h_double_arrow", {EKind::Resize, 0, 0}},
      {"left_side", {EKind::Resize, 0, 0}},
      {"right_side", {EKind::Resize, 0, 0}},
      {"ns-resize", {EKind::Resize, -D90, 0}},
      {"row-resize", {EKind::Resize, -D90, 0}},
      {"sb_v_double_arrow", {EKind::Resize, -D90, 0}},
      {"top_side", {EKind::Resize, -D90, 0}},
      {"bottom_side", {EKind::Resize, -D90, 0}},
      {"nesw-resize", {EKind::Resize, -D45, 0}},
      {"bd_double_arrow", {EKind::Resize, -D45, 0}},
      {"top_right_corner", {EKind::Resize, -D45, 0}},
      {"bottom_left_corner", {EKind::Resize, -D45, 0}},
      {"nwse-resize", {EKind::Resize, D45, 0}},
      {"fd_double_arrow", {EKind::Resize, D45, 0}},
      {"top_left_corner", {EKind::Resize, D45, 0}},
      {"bottom_right_corner", {EKind::Resize, D45, 0}},
      // resize, one end
      {"e-resize", {EKind::Resize, 0, 1}},
      {"w-resize", {EKind::Resize, PI, 1}},
      {"n-resize", {EKind::Resize, -D90, 1}},
      {"s-resize", {EKind::Resize, D90, 1}},
      {"ne-resize", {EKind::Resize, -D45, 1}},
      {"nw-resize", {EKind::Resize, -3 * D45, 1}},
      {"se-resize", {EKind::Resize, D45, 1}},
      {"sw-resize", {EKind::Resize, 3 * D45, 1}},
      // help / context-menu
      {"help", {EKind::Help}},
      {"question_arrow", {EKind::Help}},
      {"context-menu", {EKind::ContextMenu}},
      // copy / alias
      {"copy", {EKind::Copy}},
      {"dnd-copy", {EKind::Copy}},
      {"alias", {EKind::Alias}},
      {"dnd-link", {EKind::Alias}},
      // cell
      {"cell", {EKind::Cell}},
      {"plus", {EKind::Cell}},
    };
  } // namespace

  const SNamedShape* shapeTable(int& count) {
    count = (int)(sizeof(TABLE) / sizeof(TABLE[0]));
    return TABLE;
  }

  const char* kindName(EKind k) {
    switch (k) {
      case EKind::Default:
        return "default";
      case EKind::Text:
        return "text";
      case EKind::Pointer:
        return "pointer";
      case EKind::Grab:
        return "grab";
      case EKind::Grabbing:
        return "grabbing";
      case EKind::Wait:
        return "wait";
      case EKind::Progress:
        return "progress";
      case EKind::NotAllowed:
        return "not-allowed";
      case EKind::Crosshair:
        return "crosshair";
      case EKind::Move:
        return "move";
      case EKind::Resize:
        return "resize";
      case EKind::Help:
        return "help";
      case EKind::ContextMenu:
        return "context-menu";
      case EKind::Copy:
        return "copy";
      case EKind::Alias:
        return "alias";
      case EKind::Cell:
        return "cell";
    }
    return "?";
  }

  bool knownShapeName(const std::string& name) {
    for (const auto& s : TABLE)
      if (name == s.name)
        return true;
    return false;
  }

  SShapeDesc shapeForName(const std::string& name) {
    for (const auto& s : TABLE)
      if (name == s.name)
        return s.desc;
    return {};
  }

  STarget buildTarget(const SShapeDesc& d, double t, const SMorphParams& prm) {
    STarget out;
    for (auto& e : out.e)
      e = hidden();
    out.g   = {0.1, 1.0};
    auto& e = out.e;

    switch (d.kind) {
      case EKind::Default:
        e[0] = body();
        break;
      case EKind::Text:
        e[0]          = E(0, 0, 0, 1.0, PI, 0.36, 1, 1); // vertical pill: arms along +-y
        out.g[G_GAIN] = 0.85;
        break;
      case EKind::Pointer:
        e[0] = E(0, 0, 0, 0, PI, 0.94, 1, 0);
        break;
      case EKind::Grab:
        e[0]          = E(0, 0, 0, 0, PI, 0.82, 0.42, 1);
        out.g[G_GAIN] = 0.8;
        break;
      case EKind::Grabbing:
        e[0]          = E(0, 0, 0, 0, PI, 0.70, 0.42, 1);
        out.g[G_GAIN] = 0.8;
        break;
      case EKind::Wait: {
        out.animated      = true;
        const double u    = std::fmod(t * 1000.0 / std::max(prm.waitPeriodMs, 50.0), 1.0);
        const double out_ = smooth01(0.0, 0.22, u) * (1.0 - smooth01(0.78, 1.0, u)); // 0 inside, 1 on the ring
        const double orb  = 2.0 * PI * smooth01(0.2, 0.8, u);
        e[0]              = body(1.0 - 0.1 * out_);
        for (int i = 0; i < 5; i++)
          e[1 + i] = ball(2.0 * out_, -D90 + 2.0 * PI * i / 5.0 + orb, 0.4);
        out.g[G_K] = 0.3;
        break;
      }
      case EKind::Progress: {
        out.animated   = true;
        const double w = 2.0 * PI * t * 1000.0 / std::max(prm.progressPeriodMs, 50.0);
        e[0]           = body();
        e[1]           = ball(1.8, -D90 + w, 0.46);
        e[2]           = ball(1.8, -D90 + w + PI, 0.46);
        out.g[G_K]     = 0.3;
        break;
      }
      case EKind::NotAllowed: {
        constexpr double RO = 1.3, RB = 0.26;
        const double     len = RO - 0.5 * prm.wall - RB;
        e[0]                 = E(0, 0, 0, 0, PI, RO, 1, 0);
        e[1]                 = E(0, 0, D45, len, PI, RB, 1, 1);
        e[2]                 = E(0, 0, -D45, len, PI, RB, 1, 1);
        out.g                = {0.12, 0.75};
        break;
      }
      case EKind::Crosshair:
        e[0]  = E(0, 0, 0, 1.65, PI, 0.28, 1, 1);
        e[1]  = E(0, 0, D90, 1.65, PI, 0.28, 1, 1);
        out.g = {0.3, 0.7};
        break;
      case EKind::Move:
        e[0] = body(0.9);
        for (int i = 0; i < 4; i++)
          e[1 + i] = ball(1.4, D90 * i, 0.6);
        out.g[G_K] = 0.95;
        break;
      case EKind::Resize:
        e[0]       = chevron(d.angle);
        e[1]       = d.sides == 0 ? chevron(d.angle + PI) : ball(1.3, d.angle + PI, 0.55);
        out.g[G_K] = 0.3;
        break;
      case EKind::Help:
        e[0]       = body();
        e[1]       = ball(1.85, -D45, 0.45);
        out.g[G_K] = 0.3;
        break;
      case EKind::ContextMenu:
        e[0] = body();
        for (int i = 0; i < 3; i++)
          e[1 + i] = ball(1.95 + 0.8 * i, 0.0, 0.3);
        out.g[G_K] = 0.1;
        break;
      case EKind::Copy:
        e[0]       = body();
        e[1]       = ball(1.3, D45, 0.5);
        out.g[G_K] = 0.55;
        break;
      case EKind::Alias:
        e[0]       = body();
        e[1]       = E(1.6, D45, 0, 0, PI, 0.9, 1, 0);
        out.g[G_K] = 0.45;
        break;
      case EKind::Cell:
        e[0]          = E(0, 0, 0, 0, PI, 1.05, 0.3, 0);
        out.g[G_GAIN] = 0.8;
        break;
    }
    return out;
  }

  double elemReach(const SElem& e) {
    return std::abs(e.v[P_RHO]) + std::max(e.v[P_LEN], 0.0) + std::max(e.v[P_RAD], 0.0);
  }

  namespace {
    // Distance between the current state of a slot and a target element, in rest radii.
    double cost(const SElem& a, const SElem& b) {
      const double ax = a.v[P_RHO] * std::cos(a.v[P_THETA]), ay = a.v[P_RHO] * std::sin(a.v[P_THETA]);
      const double bx = b.v[P_RHO] * std::cos(b.v[P_THETA]), by = b.v[P_RHO] * std::sin(b.v[P_THETA]);
      double       c = std::hypot(ax - bx, ay - by);
      c += 1.0 * std::abs(std::max(a.v[P_RAD], HIDDEN_RAD) - std::max(b.v[P_RAD], HIDDEN_RAD));
      c += 0.4 * std::abs(a.v[P_LEN] - b.v[P_LEN]);
      c += 0.5 * std::abs(a.v[P_FILL] - b.v[P_FILL]);
      c += 0.3 * std::abs(a.v[P_ROUND] - b.v[P_ROUND]);
      // orientation only matters for elements that are not round
      const double elong = std::min(1.0, std::max(a.v[P_LEN], b.v[P_LEN]) + (1.0 - std::min(a.v[P_ROUND], b.v[P_ROUND])));
      c += 0.3 * elong * std::abs(wrapPi(a.v[P_ROT] - b.v[P_ROT]));
      c += 0.3 * std::min(1.0, std::max(a.v[P_LEN], b.v[P_LEN])) * std::abs(a.v[P_BEND] - b.v[P_BEND]) / PI;
      return c;
    }

    // Optimal assignment of K slots to K roles (minimum total cost), DP over bitmasks.
    std::array<int, K> assign(const std::array<SElem, K>& cur, const std::array<SElem, K>& tgt) {
      double c[K][K];
      for (int i = 0; i < K; i++)
        for (int j = 0; j < K; j++)
          c[i][j] = cost(cur[i], tgt[j]) + (i == j ? 0.0 : 1e-3); // ties keep identity
      constexpr int         N = 1 << K;
      std::array<double, N> best;
      std::array<int8_t, N> from;
      best.fill(std::numeric_limits<double>::infinity());
      from.fill(-1);
      best[0] = 0;
      for (int m = 0; m < N - 1; m++) {
        if (!std::isfinite(best[m]))
          continue;
        const int i = __builtin_popcount(m); // next slot to assign
        for (int j = 0; j < K; j++) {
          if (m & (1 << j))
            continue;
          const int    nm = m | (1 << j);
          const double v  = best[m] + c[i][j];
          if (v < best[nm]) {
            best[nm] = v;
            from[nm] = (int8_t)j;
          }
        }
      }
      std::array<int, K> role{};
      int                m = N - 1;
      for (int i = K - 1; i >= 0; i--) {
        const int j = from[m];
        role[i]     = j;
        m &= ~(1 << j);
      }
      return role;
    }

    bool sameShape(const SShapeDesc& a, const SShapeDesc& b) {
      return a.kind == b.kind && a.sides == b.sides && std::abs(wrapPi(a.angle - b.angle)) < 1e-9;
    }
  } // namespace

  void CMorph::reset(const SShapeDesc& d, double nowSec, const SMorphParams& prm) {
    m_desc       = d;
    m_t0         = nowSec;
    m_last       = nowSec;
    const auto t = buildTarget(d, 0, prm);
    for (int i = 0; i < K; i++) {
      m_role[i] = i;
      m_x[i]    = t.e[i];
      m_tgt[i]  = t.e[i];
      m_v[i]    = {};
    }
    m_g        = t.g;
    m_gt       = t.g;
    m_gv       = {};
    m_animated = t.animated;
    m_settled  = !t.animated;
    m_idle     = true;
    m_init     = true;
    updateReach();
  }

  void CMorph::setShape(const SShapeDesc& d, double nowSec, const SMorphParams& prm) {
    if (!m_init) {
      reset(d, nowSec, prm);
      return;
    }
    if (sameShape(d, m_desc))
      return;
    const auto t = buildTarget(d, 0, prm);
    m_role       = assign(m_x, t.e);
    m_desc       = d;
    m_t0         = nowSec;
    m_animated   = t.animated;
    m_settled    = false;
    for (int i = 0; i < K; i++)
      m_tgt[i] = t.e[m_role[i]];
    m_gt = t.g;

    // A hidden slot becoming a twin of a visible element (same size, thickness, roundness, fill
    // and opening; only another place / direction — the two chevrons of a resize cursor, the two
    // bars of the crosshair) is born as a copy of that sibling so a split stays symmetric.
    for (int i = 0; i < K; i++) {
      if (m_x[i].v[P_RAD] > 0.02 || m_tgt[i].v[P_RAD] <= 0.02)
        continue;
      for (int j = 0; j < K; j++) {
        if (j == i || m_x[j].v[P_RAD] < 0.2 || m_tgt[j].v[P_RAD] <= 0.02)
          continue;
        bool twin = true;
        for (int p : {P_LEN, P_BEND, P_RAD, P_ROUND, P_FILL})
          twin = twin && std::abs(m_tgt[i].v[p] - m_tgt[j].v[p]) < 1e-3;
        if (!twin)
          continue;
        m_x[i] = m_x[j];
        m_v[i] = m_v[j];
        // born in the body centre looking the way its own target looks: it must not inherit the
        // sibling's place and direction (the other half of a split starts on the other side)
        m_x[i].v[P_RHO]   = 0;
        m_v[i].v[P_RHO]   = 0;
        m_x[i].v[P_THETA] = m_tgt[i].v[P_THETA];
        m_v[i].v[P_THETA] = 0;
        m_x[i].v[P_ROT]   = m_tgt[i].v[P_ROT];
        m_v[i].v[P_ROT]   = 0;
        break;
      }
    }

    // An element whose orientation cannot be seen (hidden, or a plain circle) takes the
    // direction of its target at once, so it does not spin on the way to a pose.
    for (int i = 0; i < K; i++) {
      const auto& x        = m_x[i].v;
      const auto& r        = m_tgt[i].v;
      const bool  tgtBlind = r[P_RAD] <= 0.0 || (r[P_LEN] < 0.02 && r[P_ROUND] > 0.98);
      // A straight pill looks the same turned by a half circle, a rounded square by a quarter: at
      // this very instant the element may be re-expressed in the equivalent direction nearest to
      // its target (it only matters once the opening closes into a chevron).
      if (!tgtBlind && x[P_RAD] > 0.0) {
        double sym = 0;
        if (std::abs(x[P_LEN]) < 0.02 && x[P_ROUND] <= 0.98)
          sym = PI / 2;
        else if (x[P_LEN] >= 0.02 && x[P_BEND] > PI - 0.05)
          sym = PI;
        if (sym > 0)
          m_x[i].v[P_ROT] += sym * std::round((r[P_ROT] - x[P_ROT]) / sym);
      }
      if (x[P_RAD] <= 0.0 || (std::abs(x[P_LEN]) < 0.02 && x[P_ROUND] > 0.98)) {
        if (!tgtBlind) { // a blind target has no direction to take: keep the one we have
          m_x[i].v[P_ROT] = m_tgt[i].v[P_ROT];
          m_v[i].v[P_ROT] = 0;
        }
        if (std::abs(x[P_RHO]) < 0.02 && std::abs(r[P_RHO]) >= 0.02) {
          m_x[i].v[P_THETA] = m_tgt[i].v[P_THETA];
          m_v[i].v[P_THETA] = 0;
        }
      }
    }
    updateReach();
  }

  void CMorph::updateReach() {
    double r = 1.0;
    for (int i = 0; i < K; i++)
      r = std::max({r, elemReach(m_x[i]), elemReach(m_tgt[i])});
    m_reach = r + 0.25 * std::max(m_g[G_K], m_gt[G_K]) + 0.05;
  }

  void CMorph::step(double nowSec, double dtFallback, const SMorphParams& prm) {
    if (!m_init || (m_settled && !m_animated)) {
      m_last = nowSec;
      return;
    }
    double dt = m_idle ? dtFallback : nowSec - m_last;
    dt        = std::clamp(dt, 1e-4, 0.05);
    m_idle    = false;
    m_last    = nowSec;

    const auto t = buildTarget(m_desc, nowSec - m_t0, prm);
    for (int i = 0; i < K; i++)
      m_tgt[i] = t.e[m_role[i]];
    m_gt       = t.g;
    m_animated = t.animated;

    // Directions (joint polar angle, apex direction) are not ordinary parameters: a turn should
    // only be visible when something is actually turning.
    //  - the target is moved to the nearest equivalent of the current value (shortest way).
    //    Equivalence includes the target's symmetry: a round or hidden target has no direction
    //    (the element keeps its own, so it does not twirl while collapsing into the body), a
    //    rounded square repeats every quarter turn, a straight pill every half turn.
    //  - an element that currently shows little of its direction (short, round, or thin) takes
    //    the target direction in proportion to how invisible it is, so a half-collapsed or
    //    interrupted transition does not swing around the body.
    std::array<SElem, K> tg = m_tgt;
    for (int i = 0; i < K; i++) {
      auto&       x = m_x[i].v;
      auto&       v = m_v[i].v;
      auto&       g = tg[i].v;
      const auto& r = m_tgt[i].v;

      // --- apex direction
      {
        double     period   = 2.0 * PI;
        const bool tgtBlind = r[P_RAD] <= 0.0 || (r[P_LEN] < 0.02 && r[P_ROUND] > 0.98);
        if (tgtBlind)
          period = 0.0;
        else if (r[P_LEN] < 0.02)
          period = PI / 2;
        else if (r[P_BEND] > PI - 0.02)
          period = PI;
        g[P_ROT] = period == 0.0 ? x[P_ROT] : r[P_ROT] + period * std::round((x[P_ROT] - r[P_ROT]) / period);
        // how much of its own direction the element shows now
        const double shown = smooth01(0.02, 0.25, std::max(x[P_LEN], 0.0)) * smooth01(0.05, 0.2, x[P_RAD]);
        const double w     = 1.0 - shown;
        if (w > 0.0 && period != 0.0) {
          // a plain circle may take any direction, a rounded square only a quarter turn of it
          const double sym   = (x[P_RAD] <= 0.0 || x[P_ROUND] > 0.98) ? 0.0 : PI / 2;
          const double ideal = sym == 0.0 ? r[P_ROT] + 2.0 * PI * std::round((x[P_ROT] - r[P_ROT]) / (2.0 * PI))
                                          : r[P_ROT] + sym * std::round((x[P_ROT] - r[P_ROT]) / sym);
          const double pull  = 1.0 - std::exp(-40.0 * w * dt);
          x[P_ROT] += (ideal - x[P_ROT]) * pull;
          v[P_ROT] *= 1.0 - w;
          g[P_ROT] = r[P_ROT] + period * std::round((x[P_ROT] - r[P_ROT]) / period);
        }
      }
      // --- direction of the joint from the body centre
      {
        const bool tgtAtCentre = std::abs(r[P_RHO]) < 0.02;
        g[P_THETA]             = tgtAtCentre ? x[P_THETA] : r[P_THETA] + 2.0 * PI * std::round((x[P_THETA] - r[P_THETA]) / (2.0 * PI));
        const double w         = 1.0 - smooth01(0.02, 0.5, std::abs(x[P_RHO])) * smooth01(0.05, 0.2, x[P_RAD]);
        if (w > 0.0 && !tgtAtCentre) {
          const double ideal = r[P_THETA] + 2.0 * PI * std::round((x[P_THETA] - r[P_THETA]) / (2.0 * PI));
          x[P_THETA] += (ideal - x[P_THETA]) * (1.0 - std::exp(-40.0 * w * dt));
          v[P_THETA] *= 1.0 - w;
          g[P_THETA] = r[P_THETA] + 2.0 * PI * std::round((x[P_THETA] - r[P_THETA]) / (2.0 * PI));
        }
      }
    }

    const double k    = std::clamp(prm.stiffness, 10.0, 20000.0);
    const double c    = std::clamp(prm.damping, 0.0, 1000.0);
    double       left = dt;
    while (left > 1e-9) {
      const double h = std::min(left, 1.0 / 240.0);
      for (int i = 0; i < K; i++)
        for (int p = 0; p < NP; p++) {
          m_v[i].v[p] += (k * (tg[i].v[p] - m_x[i].v[p]) - c * m_v[i].v[p]) * h;
          m_x[i].v[p] += m_v[i].v[p] * h;
        }
      for (int p = 0; p < NG; p++) {
        m_gv[p] += (k * (m_gt[p] - m_g[p]) - c * m_gv[p]) * h;
        m_g[p] += m_gv[p] * h;
      }
      left -= h;
    }

    bool bad = false;
    for (int i = 0; i < K; i++)
      for (int p = 0; p < NP; p++)
        bad |= !std::isfinite(m_x[i].v[p]) || !std::isfinite(m_v[i].v[p]);
    for (int p = 0; p < NG; p++)
      bad |= !std::isfinite(m_g[p]);
    if (bad) { // never let a NaN reach the screen: snap to the target
      for (int i = 0; i < K; i++) {
        m_x[i] = tg[i];
        m_v[i] = {};
      }
      m_g  = m_gt;
      m_gv = {};
    }

    bool done = !m_animated;
    if (done) {
      for (int i = 0; i < K && done; i++)
        for (int p = 0; p < NP; p++)
          if (std::abs(tg[i].v[p] - m_x[i].v[p]) > 2e-3 || std::abs(m_v[i].v[p]) > 0.1) {
            done = false;
            break;
          }
      for (int p = 0; p < NG && done; p++)
        if (std::abs(m_gt[p] - m_g[p]) > 2e-3 || std::abs(m_gv[p]) > 0.1)
          done = false;
    }
    if (done) {
      for (int i = 0; i < K; i++) {
        m_x[i] = tg[i];
        m_v[i] = {};
      }
      m_g       = m_gt;
      m_gv      = {};
      m_settled = true;
    }
    updateReach();
  }

} // namespace blob
