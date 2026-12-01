#pragma once

// Cursor shape morphing. No Hyprland dependencies.
//
// A shape is NOT a picture: it is a TARGET VECTOR of fixed structure, K slot elements with NP
// parameters each, plus a few global parameters. Every parameter of every slot is driven by its own
// damped spring towards the target. A transition is nothing but a change of the target vector, so
// any shape can flow into any other shape (and into a half finished transition of another one)
// without a per-pair description.
//
// One element is a "bent capsule" (see the shader): a joint at a point, two arms of length `len`
// leaving it symmetrically about the direction `rot`, opening angle `bend` (pi = straight pill,
// less = chevron), half thickness `rad`, corner roundness `round` (1 = round ends, small = square
// box) and `fill` (1 = solid, 0 = hollow wall). len = 0 is a circle / rounded square.
//
// An inactive element is a point of negative radius hidden in the body centre.
//
// Which slot flies to which target element is decided automatically at the moment the shape changes
// (optimal assignment on the parameter distance), see CMorph::setShape.

#include <array>
#include <string>

namespace blob {

  constexpr int K = 6; // wait needs the most: body + 5 balls

  enum EParam {
    P_RHO = 0, // distance of the joint from the body centre, rest radii
    P_THETA,   // direction of the joint from the body centre, rad (screen coordinates, y down)
    P_ROT,     // direction the joint "points" (chevron apex), rad
    P_LEN,     // arm length
    P_BEND,    // opening angle between the arms, (0, pi]
    P_RAD,     // half thickness; negative = hidden
    P_ROUND,   // corner radius as a fraction of rad, (0, 1]
    P_FILL,    // 1 solid .. 0 hollow
    NP
  };

  struct SElem {
    std::array<double, NP> v{};
  };

  // Global parameters (also springs)
  enum EGlobal {
    G_K = 0, // smooth union strength, rest radii
    G_GAIN,  // how much of the motion stretch this shape accepts (rigid shapes: less)
    NG
  };

  constexpr double HIDDEN_RAD = -0.2;

  enum class EKind {
    Default,
    Text,
    Pointer,
    Grab,
    Grabbing,
    Wait,
    Progress,
    NotAllowed,
    Crosshair,
    Move,
    Resize,
    Help,
    ContextMenu,
    Copy,
    Alias,
    Cell
  };

  struct SShapeDesc {
    EKind  kind  = EKind::Default;
    double angle = 0; // resize: direction of the "head" chevron (screen, y down); the other one is opposite
    int    sides = 0; // resize: 0 = both ends are chevrons, 1 = only the head one
  };

  struct SNamedShape {
    const char* name;
    SShapeDesc  desc;
  };

  // Name table: cursor-shape-v1 names, Hyprland's own xcursor-style names, and a few extras.
  // Anything not listed here is the default shape.
  const SNamedShape* shapeTable(int& count);
  SShapeDesc         shapeForName(const std::string& name);
  const char*        kindName(EKind k);
  bool               knownShapeName(const std::string& name);

  struct SMorphParams {
    double stiffness        = 420.0; // 1/s^2: ~135 ms to reach the target, ~10% overshoot with the damping below
    double damping          = 25.0;  // 1/s
    double waitPeriodMs     = 1600.0;
    double progressPeriodMs = 1200.0;
    double wall             = 0.63; // hollow wall thickness in rest radii (set from the stroke width)
  };

  // The target vector of a shape at animation time t (seconds since the shape was set), in "role
  // order": role 0 is the main body element, the rest follow, unused roles are hidden.
  struct STarget {
    std::array<SElem, K>   e;
    std::array<double, NG> g{};
    bool                   animated = false;
  };
  STarget buildTarget(const SShapeDesc& d, double t, const SMorphParams& prm);

  class CMorph {
  public:
    // Snap to a shape without animating (start, hidden cursor).
    void reset(const SShapeDesc& d, double nowSec, const SMorphParams& prm);
    // Retarget. Re-assigns slots to target roles optimally; the current state is untouched.
    void setShape(const SShapeDesc& d, double nowSec, const SMorphParams& prm);
    // Advance. dtFallback is used after sleeping.
    void step(double nowSec, double dtFallback, const SMorphParams& prm);

    // true when every spring is at its target and the target does not move: no frames needed
    bool settled() const { return m_settled; }
    void sleep() { m_idle = true; }
    bool idle() const { return m_idle; }
    bool animated() const { return m_animated; }
    // farthest point any element (now or at its target) can reach from the body centre, rest radii
    double reach() const { return m_reach; }

    const SElem&                  elem(int i) const { return m_x[i]; }
    const std::array<double, NG>& globals() const { return m_g; }
    const SShapeDesc&             shape() const { return m_desc; }
    // the assignment: slot i currently aims at target role role(i)
    int role(int i) const { return m_role[i]; }
    // current target of slot i (animated shapes: at the last step)
    const SElem& target(int i) const { return m_tgt[i]; }

  private:
    void updateReach();

    SShapeDesc             m_desc;
    double                 m_t0 = 0, m_last = 0;
    bool                   m_init = false, m_idle = true, m_settled = true, m_animated = false;
    std::array<SElem, K>   m_x, m_v, m_tgt;
    std::array<double, NG> m_g{}, m_gv{}, m_gt{};
    std::array<int, K>     m_role{};
    double                 m_reach = 1;
  };

  // Extent of an element from the body centre.
  double elemReach(const SElem& e);

} // namespace blob
