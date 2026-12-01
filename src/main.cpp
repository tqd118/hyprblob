#include "Config.hpp"
#include "BlobElement.hpp"
#include "Morph.hpp"
#include "Physics.hpp"
#include "Scene.hpp"

#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/devices/IPointer.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/pointer/PointerManager.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/ipc/s1/S1.hpp>
#include <hyprland/src/managers/SeatManager.hpp>
#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/config/values/types/BoolValue.hpp>
#include <hyprland/src/config/values/types/ColorValue.hpp>
#include <hyprland/src/config/values/types/FloatValue.hpp>

#include <lua.hpp> // extern "C" wrapper: Hyprland links the C Lua library

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <optional>
#include <string>
#include <unordered_set>

using namespace blob;

namespace {

  // ---- state ------------------------------------------------------------------------------

  struct SState {
    bool                active = false;        // we own the cursor right now
    std::optional<bool> runtimeOverride;       // set by toggle/enable/disable
    bool                lastCfgEnabled = true; // to drop the override when the config value changes

    CBlobPhysics phys;
    CMorph       morph;
    double       lastStepSec = 0;

    std::string                reqName;          // the cursor name the client (or Hyprland) last asked for; "" = an image
    bool                       reqImage = false; // the last request was a client image (no name)
    std::optional<std::string> forced;           // debug: show this shape regardless of the request

    bool   lastBoxValid = false;
    double lastX0 = 0, lastY0 = 0, lastX1 = 0, lastY1 = 0; // global logical
    bool   wasHidden = false;

    bool   haveScene = false; // the scene of the last drawn frame, for captures that ask for the cursor
    SScene lastScene;

    std::unordered_set<Monitor::CMonitor*> locked; // monitors we hold a software-cursor lock on

    // counters for verification (hyprctl hyprblob stats)
    unsigned long long framesAny    = 0; // every frame the compositor rendered (any monitor)
    unsigned long long framesActive = 0; // frames where the blob was simulated/drawn
    unsigned long long damageCalls  = 0; // damageBox calls made by us
    double             damageArea   = 0; // sum of damaged logical px^2
    double             lastDamageW = 0, lastDamageH = 0;
  } g;

  CFunctionHook* g_hookRender  = nullptr;
  CFunctionHook* g_hookMoved   = nullptr;
  CFunctionHook* g_hookName    = nullptr;
  CFunctionHook* g_hookSurface = nullptr;
  CFunctionHook* g_hookMirror  = nullptr;

  CHyprSignalListener g_renderListener, g_buttonListener, g_reloadListener, g_monitorAddedListener, g_monitorRemovedListener,
    g_cursorChangedListener;
  SP<IPC::Socket1::SCommand> g_ctlCommand;

  double nowSec() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }

  // ---- geometry ---------------------------------------------------------------------------

  struct SRect {
    double x0, y0, x1, y1;
  };

  SRect unite(const SRect& a, const SRect& b) {
    return {std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1), std::max(a.y1, b.y1)};
  }

  // Worst case extent of the whole cursor around the hot spot: the farthest element of the current
  // shape (and of the one it is flying to) under the worst stretch the next frame can bring. With
  // a resting pointer the stretch is 1, so wait/progress frames damage only the shape itself.
  SRect conservativeRect(const SVec& p, const SParams& prm, bool pointerMoved) {
    const bool   motion = pointerMoved || g.phys.speed() > 0 || g.phys.stretch() != 1.0;
    const double h      = prm.radius * worstCaseHalfSize(g.morph.reach(), motion ? prm.maxStretch : 1.0) + cfg::strokeWidth() + 3.0;
    return {p.x - h, p.y - h, p.x + h, p.y + h};
  }

  void damageRect(const SRect& r) {
    if (!g_pHyprRenderer)
      return;
    const CBox box{r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0};
    g.damageCalls++;
    g.lastDamageW = box.w;
    g.lastDamageH = box.h;
    g.damageArea += box.w * box.h;
    g_pHyprRenderer->damageBox(box);
  }

  // old position + worst case new one
  void damageAround(const SVec& p, const SParams& prm, bool pointerMoved = false) {
    SRect r = conservativeRect(p, prm, pointerMoved);
    if (g.lastBoxValid)
      r = unite(r, {g.lastX0, g.lastY0, g.lastX1, g.lastY1});
    damageRect(r);
  }

  // ---- cursor state -----------------------------------------------------------------------

  // The app (or the user's config) hid the cursor -> hide ours too. This is the only
  // exception to "always draw the blob".
  bool cursorHidden() {
    if (!g_pHyprRenderer || !Pointer::mgr())
      return true;
    if (!g_pHyprRenderer->shouldRenderCursor())
      return true;
    const auto& img = Pointer::mgr()->currentCursorImage();
    return !img.pBuffer && img.surface.expired();
  }

  void lockMonitor(const PHLMONITOR& m) {
    if (!m || g.locked.contains(m.get()))
      return;
    Pointer::mgr()->lockSoftwareForMonitor(m);
    g.locked.insert(m.get());
  }

  // ---- which shape ------------------------------------------------------------------------

  // forced (debug) > the requested cursor name > default. `shapes = false` is always default.
  SShapeDesc desiredShape() {
    if (!cfg::shapes())
      return {};
    if (g.forced)
      return shapeForName(*g.forced);
    return shapeForName(g.reqName);
  }

  // Retarget the morph if the wanted shape changed; true when it did.
  bool syncShape(double now) {
    if (!g.active)
      return false;
    const auto d   = desiredShape();
    const auto cur = g.morph.shape();
    if (d.kind == cur.kind && d.sides == cur.sides && std::abs(d.angle - cur.angle) < 1e-9)
      return false;
    g.morph.setShape(d, now, cfg::morphParams());
    return true;
  }

  std::string shapeLabel() {
    if (g.forced)
      return "forced:" + *g.forced;
    return g.reqImage ? "(image)" : g.reqName.empty() ? "(none)" : g.reqName;
  }

  // ---- enable / disable -------------------------------------------------------------------

  void applyEnabled(bool on) {
    if (on == g.active)
      return;
    if (!Pointer::mgr())
      return;
    const auto prm = cfg::params();
    const SVec p{Pointer::mgr()->position().x, Pointer::mgr()->position().y};

    if (on) {
      g.active = true; // the render hook starts swallowing the stock cursor from now on
      for (const auto& m : State::monitorState()->monitors())
        lockMonitor(m);
      g.phys.reset(p, nowSec());
      g.morph.reset(desiredShape(), nowSec(), cfg::morphParams());
      g.lastBoxValid = false;
      g.wasHidden    = cursorHidden();
      damageAround(p, prm);
    } else {
      g.active = false; // stock cursor rendering is back immediately
      for (const auto& m : State::monitorState()->monitors())
        if (g.locked.contains(m.get()))
          Pointer::mgr()->unlockSoftwareForMonitor(m);
      g.locked.clear();
      damageAround(p, prm); // erase the blob, reveal the stock cursor
      g.lastBoxValid = false;
    }
  }

  void syncEnabled() {
    const bool cfgOn = cfg::enabled();
    if (cfgOn != g.lastCfgEnabled) { // the user edited the config value: it wins over toggles
      g.lastCfgEnabled = cfgOn;
      g.runtimeOverride.reset();
    }
    applyEnabled(g.runtimeOverride.value_or(cfgOn));
  }

  void setRuntime(std::optional<bool> v) {
    if (v)
      g.runtimeOverride = *v;
    else
      g.runtimeOverride = !g.active;
    syncEnabled();
  }

  // ---- hooks ------------------------------------------------------------------------------

  using renderSoftFn = void (*)(Pointer::CPointerManager*, Render::CRenderContext&, PHLMONITOR, const Time::steady_tp&, CRegion&,
                                std::optional<Vector2D>, bool, bool);
  using movedFn      = void (*)(Pointer::CPointerManager*);
  using nameFn       = void (*)(Render::IHyprRenderer*, const std::string&, bool);
  using surfaceFn    = void (*)(Render::IHyprRenderer*, SP<Desktop::View::CWLSurface>, int, int, bool);

  void shapeRequested() {
    if (!g.active)
      return;
    const auto prm = cfg::params();
    if (syncShape(nowSec()))
      damageAround(SVec{Pointer::mgr()->position().x, Pointer::mgr()->position().y}, prm);
  }

  // The one place where Hyprland says what the cursor should look like by NAME (cursor-shape-v1,
  // its own resize / dnd / move cursors). Observe, then let it through unchanged.
  void hkSetCursorFromName(Render::IHyprRenderer* self, const std::string& name, bool force) {
    g.reqName  = name;
    g.reqImage = false;
    (*(nameFn)g_hookName->m_original)(self, name, force);
    shapeRequested();
  }

  // A client-provided image (wl_surface cursor, XWayland) has no name: default shape.
  // The namespace of the layer-shell surface under the pointer ("" if it is not a layer surface).
  std::string pointerLayerNamespace() {
    if (!g_pSeatManager)
      return {};
    const auto res = g_pSeatManager->m_state.pointerFocus.lock();
    if (!res)
      return {};
    const auto ws = Desktop::View::CWLSurface::fromResource(res);
    if (!ws)
      return {};
    const auto ls = Hyprutils::Memory::dynamicPointerCast<Desktop::View::CLayerSurface>(ws->view());
    return ls ? ls->m_namespace : std::string{};
  }

  // Region pickers (slurp: layer "selection") do not use cursor-shape-v1 but put a plain "crosshair"
  // image on the pointer. The image has no name, so the layer it is shown on stands in for it.
  bool isCrosshairLayer(const std::string& ns) {
    return cfg::layerCrosshair() && ns == "selection";
  }

  void hkSetCursorSurface(Render::IHyprRenderer* self, SP<Desktop::View::CWLSurface> surf, int hx, int hy, bool force) {
    if (surf && isCrosshairLayer(pointerLayerNamespace())) {
      g.reqName  = "crosshair";
      g.reqImage = false;
    } else {
      g.reqName.clear();
      g.reqImage = true;
    }
    (*(surfaceFn)g_hookSurface->m_original)(self, surf, hx, hy, force);
    shapeRequested();
  }

  // The stock software cursor is never drawn while the plugin is on.
  // The element for a pointer at (lpx, lpy) in the target's logical pixels, monitor scale ms.
  CBlobElement::SData blobData(const SScene& sc, double lpx, double lpy, double ms, bool capture) {
    const auto          prm    = cfg::params();
    const double        stroke = cfg::strokeWidth();
    const double        m2     = stroke + 2.5;
    const double        hx = sc.hx * prm.radius + m2, hy = sc.hy * prm.radius + m2;
    CBlobElement::SData d;
    d.scale         = ms;
    d.capture       = capture;
    auto& dr        = d.draw;
    dr.px           = lpx * ms;
    dr.py           = lpy * ms;
    dr.unit         = prm.radius * ms;
    dr.stroke       = stroke * ms;
    dr.scene        = sc;
    const auto fill = cfg::fillColor(), outline = cfg::strokeColor();
    dr.fill[0]    = fill.r;
    dr.fill[1]    = fill.g;
    dr.fill[2]    = fill.b;
    dr.fill[3]    = fill.a;
    dr.outline[0] = outline.r;
    dr.outline[1] = outline.g;
    dr.outline[2] = outline.b;
    dr.outline[3] = outline.a;
    dr.qx         = (lpx - hx) * ms;
    dr.qy         = (lpy - hy) * ms;
    dr.qw         = 2 * hx * ms;
    dr.qh         = 2 * hy * ms;
    return d;
  }

  // Hyprland asks for its own cursor here when a screencopy / screenshare client asked for the cursor
  // (zwlr_screencopy overlay_cursor, OBS "show cursor", ...). The blob is kept out of every capture
  // (see CBlobElement::draw), so this is where it goes in: at the position Hyprland passes, the same
  // way its own cursor is placed. A plain frame to the display never gets here with `screencopy`.
  void hkRenderSoftwareCursorsFor(Pointer::CPointerManager* self, Render::CRenderContext& ctx, PHLMONITOR mon, const Time::steady_tp& now,
                                  CRegion& damage, std::optional<Vector2D> overridePos, bool screencopy, bool forceRender) {
    if (g.active) {
      if (screencopy && overridePos && mon && g.haveScene && !cursorHidden())
        Render::IHyprRenderer::addPassElement(
          ctx, makeUnique<CBlobElement>(blobData(g.lastScene, overridePos->x, overridePos->y, mon->m_scale, true)));
      return;
    }
    (*(renderSoftFn)g_hookRender->m_original)(self, ctx, mon, now, damage, overridePos, screencopy, forceRender);
  }

  // The end of a frame copies the finished picture to the capture mirror. When the blob element has
  // already done that (before it painted), the second copy would put the blob into the capture.
  using mirrorFn = bool (*)(void* self, Render::CRenderContext&, const CBox&);
  bool hkSaveBufferForMirror(void* self, Render::CRenderContext& ctx, const CBox& box) {
    if (blobgl::takeMirrorSaved(ctx.m_data.pMonitor.lock().get()))
      return true;
    return (*(mirrorFn)g_hookMirror->m_original)(self, ctx, box);
  }

  // Every pointer position change (motion, warp, ...) ends up here, after the position is updated.
  void hkOnCursorMoved(Pointer::CPointerManager* self) {
    (*(movedFn)g_hookMoved->m_original)(self);
    if (!g.active)
      return;
    const auto pos = Pointer::mgr()->position();
    damageAround({pos.x, pos.y}, cfg::params(), true);
  }

  void* findFn(const std::string& name, const std::string& needle) {
    for (const auto& m : HyprlandAPI::findFunctionsByName(PHANDLE, name))
      if (m.demangled.contains(needle))
        return m.address;
    return nullptr;
  }

  // ---- frame ------------------------------------------------------------------------------

  void onLastMoment(const Event::SRenderStageEvent& e) {
    g.framesAny++;
    if (!g.active || !e.context || !e.monitor)
      return;

    const auto   prm = cfg::params();
    const auto   mp  = cfg::morphParams();
    const auto   pv  = Pointer::mgr()->position();
    const SVec   pos{pv.x, pv.y};
    const double now = nowSec();

    const bool hidden = cursorHidden();
    if (hidden != g.wasHidden) { // leaving/entering hidden: make sure the area gets repainted
      g.wasHidden = hidden;
      damageAround(pos, prm);
    }
    if (hidden) {
      g.phys.reset(pos, now); // reappear at rest, no stale motion
      g.morph.reset(desiredShape(), now, mp);
      g.lastBoxValid = false;
      return;
    }

    g.framesActive++;
    syncShape(now); // config reloads (shapes on/off) land here

    // Several monitors render in a row for the same instant: simulate once.
    if (g.phys.idle() || now - g.lastStepSec > 0.0015) {
      const double refresh = e.monitor->m_refreshRate > 1.f ? e.monitor->m_refreshRate : 60.0;
      g.phys.step(pos, now, 1.0 / refresh, prm);
      g.morph.step(now, 1.0 / refresh, mp);
      g.lastStepSec = now;
    }

    const double  gain = std::clamp(g.morph.globals()[G_GAIN], 0.0, 1.0);
    const SMotion mo   = g.phys.motion(now, prm, gain);
    const SScene  sc   = makeScene(mo, g.morph, mp);

    // box around the pointer, logical px, global
    const double stroke = cfg::strokeWidth();
    const double m2     = stroke + 2.5;
    const SRect  box{pos.x - sc.hx * prm.radius - m2, pos.y - sc.hy * prm.radius - m2, pos.x + sc.hx * prm.radius + m2,
                     pos.y + sc.hy * prm.radius + m2};

    // Hand the quad to this monitor's pass if it overlaps the monitor.
    const auto&  mon = e.monitor;
    const double ms  = mon->m_scale;
    const double lx0 = box.x0 - mon->m_position.x, ly0 = box.y0 - mon->m_position.y;
    const double lx1 = box.x1 - mon->m_position.x, ly1 = box.y1 - mon->m_position.y;
    if (lx1 > 0 && ly1 > 0 && lx0 < mon->m_size.x && ly0 < mon->m_size.y) {
      const auto d = blobData(sc, pos.x - mon->m_position.x, pos.y - mon->m_position.y, ms, false);
      Render::IHyprRenderer::addPassElement(e.context->get(), makeUnique<CBlobElement>(d));
    }

    g.lastScene    = sc;
    g.haveScene    = true;
    g.lastX0       = box.x0;
    g.lastY0       = box.y0;
    g.lastX1       = box.x1;
    g.lastY1       = box.y1;
    g.lastBoxValid = true;

    if (g.phys.settled(pos, now, prm) && g.morph.settled()) {
      g.phys.sleep(); // at rest: no more frames are requested from here on
      g.morph.sleep();
    } else {
      damageAround(pos, prm); // next frame: erase this shape, paint the next one
    }
  }

  void pressSqueeze() {
    if (!g.active)
      return;
    const auto prm = cfg::params();
    if (prm.clickStrength <= 0 || prm.clickDuration <= 0)
      return;
    const auto pv = Pointer::mgr()->position();
    g.phys.click(nowSec());
    damageAround({pv.x, pv.y}, prm);
  }

  void onButton(const IPointer::SButtonEvent& e) {
    if (e.state == WL_POINTER_BUTTON_STATE_PRESSED)
      pressSqueeze();
  }

  // ---- lua / hyprctl ----------------------------------------------------------------------

  int luaToggle(lua_State* L) {
    setRuntime(std::nullopt);
    lua_pushboolean(L, g.active);
    return 1;
  }
  int luaEnable(lua_State* L) {
    setRuntime(true);
    lua_pushboolean(L, g.active);
    return 1;
  }
  int luaDisable(lua_State* L) {
    setRuntime(false);
    lua_pushboolean(L, g.active);
    return 1;
  }
  // Plays the click squeeze without a real button press.
  int luaClick(lua_State*) {
    pressSqueeze();
    return 0;
  }
  int luaEnabled(lua_State* L) {
    lua_pushboolean(L, g.active);
    return 1;
  }

  // Debug: show a shape by name regardless of what is requested; "auto" (or nothing) gives control back.
  std::string setForced(const std::string& name) {
    if (name.empty() || name == "auto")
      g.forced.reset();
    else if (knownShapeName(name))
      g.forced = name;
    else
      return "unknown shape: " + name;
    shapeRequested();
    return shapeLabel();
  }

  int luaShape(lua_State* L) {
    const char* a = lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
    const auto  r = setForced(a);
    lua_pushlstring(L, r.c_str(), r.size());
    return 1;
  }

  std::string statsString() {
    return std::format("active={} shape={} kind={} animated={} morph_settled={} frames_any={} frames_active={} draws={} "
                       "damage_calls={} damage_area={:.0f} last_damage={:.0f}x{:.0f} stretch={:.4f} speed={:.2f}",
                       g.active ? 1 : 0, shapeLabel(), kindName(g.morph.shape().kind), g.morph.animated() ? 1 : 0,
                       g.morph.settled() ? 1 : 0, g.framesAny, g.framesActive, blobgl::drawCount(), g.damageCalls, g.damageArea,
                       g.lastDamageW, g.lastDamageH, g.phys.stretch(), g.phys.speed());
  }

  int luaStats(lua_State* L) {
    const auto s = statsString();
    lua_pushlstring(L, s.c_str(), s.size());
    return 1;
  }

  IPC::Socket1::SResponse ctl(const IPC::Socket1::SRequest& r) {
    std::string arg = r.command;
    if (const auto sp = arg.find(' '); sp != std::string::npos)
      arg = arg.substr(sp + 1);
    else
      arg.clear();
    if (arg == "toggle")
      setRuntime(std::nullopt);
    else if (arg == "on" || arg == "enable")
      setRuntime(true);
    else if (arg == "off" || arg == "disable")
      setRuntime(false);
    else if (arg == "stats")
      return statsString();
    else if (arg == "shape" || arg.starts_with("shape "))
      return setForced(arg.size() > 6 ? arg.substr(6) : "");
    else if (!arg.empty() && arg != "status")
      return "usage: hyprblob [toggle|on|off|status|stats|shape <name>|shape auto]";
    return g.active ? "on" : "off";
  }

  void registerConfig() {
    using namespace Config::Values;
    HyprlandAPI::addConfigValueV2(PHANDLE, makeShared<CBoolValue>("plugin:hyprblob:enabled", "", true));
    HyprlandAPI::addConfigValueV2(PHANDLE, makeShared<CColorValue>("plugin:hyprblob:fill_color", "", cfg::DEF_FILL));
    HyprlandAPI::addConfigValueV2(PHANDLE, makeShared<CColorValue>("plugin:hyprblob:stroke_color", "", cfg::DEF_STROKE));
    const blob::SParams d;
    HyprlandAPI::addConfigValueV2(PHANDLE, makeShared<CBoolValue>("plugin:hyprblob:shapes", "", true));
    HyprlandAPI::addConfigValueV2(PHANDLE, makeShared<CBoolValue>("plugin:hyprblob:layer_crosshair", "", true));
    const blob::SMorphParams             md;
    const std::pair<const char*, double> floats[] = {
      {"plugin:hyprblob:morph_stiffness", md.stiffness},
      {"plugin:hyprblob:morph_damping", md.damping},
      {"plugin:hyprblob:wait_period", md.waitPeriodMs},
      {"plugin:hyprblob:progress_period", md.progressPeriodMs},
      {"plugin:hyprblob:stroke_width", 1.0},
      {"plugin:hyprblob:radius", d.radius},
      {"plugin:hyprblob:max_stretch", d.maxStretch},
      {"plugin:hyprblob:sensitivity", d.sensitivity},
      {"plugin:hyprblob:thinning", d.thinning},
      {"plugin:hyprblob:squash", d.squash},
      {"plugin:hyprblob:drop", d.drop},
      {"plugin:hyprblob:taper", d.taper},
      {"plugin:hyprblob:smoothing", d.smoothingMs},
      {"plugin:hyprblob:stiffness", d.stiffness},
      {"plugin:hyprblob:damping", d.damping},
      {"plugin:hyprblob:click_strength", d.clickStrength},
      {"plugin:hyprblob:click_duration", d.clickDuration},
    };
    for (const auto& [name, def] : floats)
      HyprlandAPI::addConfigValueV2(PHANDLE, makeShared<CFloatValue>(name, "", def));
  }
} // namespace

APICALL EXPORT std::string PLUGIN_API_VERSION() {
  return HYPRLAND_API_VERSION;
}

APICALL EXPORT const char* __hyprland_api_get_hash() {
  return __hyprland_api_get_client_hash();
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
  PHANDLE = handle;

  registerConfig();
  HyprlandAPI::addLuaFunction(PHANDLE, "hyprblob", "toggle", luaToggle);
  HyprlandAPI::addLuaFunction(PHANDLE, "hyprblob", "enable", luaEnable);
  HyprlandAPI::addLuaFunction(PHANDLE, "hyprblob", "disable", luaDisable);
  HyprlandAPI::addLuaFunction(PHANDLE, "hyprblob", "enabled", luaEnabled);
  HyprlandAPI::addLuaFunction(PHANDLE, "hyprblob", "click", luaClick);
  HyprlandAPI::addLuaFunction(PHANDLE, "hyprblob", "stats", luaStats);
  HyprlandAPI::addLuaFunction(PHANDLE, "hyprblob", "shape", luaShape);
  HyprlandAPI::addDispatcherV2(PHANDLE, "hyprblob:shape", [](std::string arg) -> SDispatchResult {
    const auto r = setForced(arg);
    return SDispatchResult{.success = !r.starts_with("unknown"), .error = r.starts_with("unknown") ? r : ""};
  });
  g_ctlCommand = HyprlandAPI::registerHyprCtlCommand(
    PHANDLE, IPC::Socket1::SCommand{.name = "hyprblob", .match = IPC::Socket1::COMMAND_MATCH_PREFIX, .handler = ctl});

  void* nameAddr    = findFn("setCursorFromName", "IHyprRenderer::setCursorFromName");
  void* surfaceAddr = findFn("setCursorSurface", "IHyprRenderer::setCursorSurface");
  void* renderAddr  = findFn("renderSoftwareCursorsFor", "CPointerManager::renderSoftwareCursorsFor");
  void* movedAddr   = findFn("onCursorMoved", "CPointerManager::onCursorMoved");
  if (!renderAddr || !movedAddr || !nameAddr || !surfaceAddr) {
    HyprlandAPI::addNotification(PHANDLE, "[hyprblob] cannot find the pointer manager functions to hook", CHyprColor{1.F, 0.2F, 0.2F, 1.F},
                                 6000);
    throw std::runtime_error("[hyprblob] hook targets not found");
  }
  g_hookRender  = HyprlandAPI::createFunctionHook(PHANDLE, renderAddr, (void*)&hkRenderSoftwareCursorsFor);
  g_hookMoved   = HyprlandAPI::createFunctionHook(PHANDLE, movedAddr, (void*)&hkOnCursorMoved);
  g_hookName    = HyprlandAPI::createFunctionHook(PHANDLE, nameAddr, (void*)&hkSetCursorFromName);
  g_hookSurface = HyprlandAPI::createFunctionHook(PHANDLE, surfaceAddr, (void*)&hkSetCursorSurface);
  if (!g_hookRender || !g_hookMoved || !g_hookName || !g_hookSurface || !g_hookRender->hook() || !g_hookMoved->hook() ||
      !g_hookName->hook() || !g_hookSurface->hook())
    throw std::runtime_error("[hyprblob] failed to install hooks");
  // optional: without it the blob is simply part of every capture, like the stock software cursor
  if (void* mirrorAddr = findFn("saveBufferForMirror", "saveBufferForMirror")) {
    g_hookMirror = HyprlandAPI::createFunctionHook(PHANDLE, mirrorAddr, (void*)&hkSaveBufferForMirror);
    if (g_hookMirror && !g_hookMirror->hook()) {
      HyprlandAPI::removeFunctionHook(PHANDLE, g_hookMirror);
      g_hookMirror = nullptr;
    }
  }
  if (!g_hookMirror)
    HyprlandAPI::addNotification(PHANDLE, "[hyprblob] cannot hook the capture mirror: screenshots will contain the cursor blob",
                                 CHyprColor{1.F, 0.7F, 0.2F, 1.F}, 6000);

  g_renderListener = Event::bus()->m_events.render.stage.listen([](Event::SRenderStageEvent e) {
    if (e.stage == RENDER_LAST_MOMENT)
      onLastMoment(e);
  });
  g_buttonListener = Event::bus()->m_events.input.mouse.button.listen([](IPointer::SButtonEvent e, Event::SCallbackInfo&) { onButton(e); });
  g_reloadListener = Event::bus()->m_events.config.reloaded.listen([] {
    syncEnabled();
    shapeRequested(); // shapes on/off
  });
  g_monitorAddedListener = Event::bus()->m_events.monitor.added.listen([](PHLMONITOR m) {
    if (g.active)
      lockMonitor(m);
  });
  // A disconnected monitor takes its software-lock state with it; forget it so a new monitor
  // that reuses the address gets locked again.
  g_monitorRemovedListener = Event::bus()->m_events.monitor.removed.listen([](PHLMONITOR m) { g.locked.erase(m.get()); });
  g_cursorChangedListener  = Pointer::mgr()->m_events.cursorChanged.listen([] {
    if (!g.active)
      return;
    const auto pv = Pointer::mgr()->position();
    damageAround({pv.x, pv.y}, cfg::params());
  });

  // The cursor may already have a named shape from before the plugin was loaded.
  if (g_pHyprRenderer) {
    const auto& last = g_pHyprRenderer->m_lastCursorData;
    if (last.surf.has_value())
      g.reqImage = true;
    else
      g.reqName = last.name;
  }

  HyprlandAPI::reloadConfig(); // pick up the user's plugin values
  g.lastCfgEnabled = cfg::enabled();
  syncEnabled();

  return {"hyprblob", "Elastic blob cursor", "Ivan Efremenko", "0.3.0"};
}

APICALL EXPORT void PLUGIN_EXIT() {
  g_renderListener.reset();
  g_buttonListener.reset();
  g_reloadListener.reset();
  g_monitorAddedListener.reset();
  g_monitorRemovedListener.reset();
  g_cursorChangedListener.reset();

  applyEnabled(false); // stock cursor comes back right away

  if (g_ctlCommand) {
    HyprlandAPI::unregisterHyprCtlCommand(PHANDLE, g_ctlCommand);
    g_ctlCommand.reset();
  }
  for (const char* fn : {"toggle", "enable", "disable", "enabled", "click", "stats", "shape"})
    HyprlandAPI::removeLuaFunction(PHANDLE, "hyprblob", fn);
  HyprlandAPI::removeDispatcher(PHANDLE, "hyprblob:shape");
  if (g_hookMirror)
    HyprlandAPI::removeFunctionHook(PHANDLE, g_hookMirror);
  if (g_hookRender)
    HyprlandAPI::removeFunctionHook(PHANDLE, g_hookRender);
  if (g_hookMoved)
    HyprlandAPI::removeFunctionHook(PHANDLE, g_hookMoved);
  if (g_hookName)
    HyprlandAPI::removeFunctionHook(PHANDLE, g_hookName);
  if (g_hookSurface)
    HyprlandAPI::removeFunctionHook(PHANDLE, g_hookSurface);
  g_hookRender = g_hookMoved = g_hookName = g_hookSurface = g_hookMirror = nullptr;

  if (g_pHyprRenderer) {
    if (const auto gl = g_pHyprRenderer->glBackend())
      gl->makeEGLCurrent();
    blobgl::releaseGL();
  }
}
