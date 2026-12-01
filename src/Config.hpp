#pragma once

#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/helpers/Color.hpp>

#include "Morph.hpp"
#include "Physics.hpp"

// The plugin handle, set in pluginInit.
inline HANDLE PHANDLE = nullptr;

// Live typed reads, so a config reload takes effect without rebuilding anything.
inline Config::INTEGER cfgInt(const char* name, Config::INTEGER def) {
  if (!Config::mgr())
    return def;
  const auto v = Config::mgr()->getConfigValue(name);
  if (!v.dataptr || !*v.dataptr || !v.type)
    return def;
  if (*v.type == typeid(Config::INTEGER))
    return **reinterpret_cast<const Config::INTEGER* const*>(v.dataptr);
  if (*v.type == typeid(bool))
    return **reinterpret_cast<const bool* const*>(v.dataptr);
  return def;
}

inline Config::FLOAT cfgFloat(const char* name, Config::FLOAT def) {
  if (!Config::mgr())
    return def;
  const auto v = Config::mgr()->getConfigValue(name);
  if (!v.dataptr || !*v.dataptr || !v.type)
    return def;
  if (*v.type == typeid(Config::FLOAT))
    return **reinterpret_cast<const Config::FLOAT* const*>(v.dataptr);
  if (*v.type == typeid(Config::INTEGER))
    return (Config::FLOAT) * *reinterpret_cast<const Config::INTEGER* const*>(v.dataptr);
  return def;
}

namespace cfg {
  // Defaults here MUST match the ones registered in registerConfig() (main.cpp).
  inline constexpr Config::INTEGER DEF_FILL   = 0xFFFFFFFF; // opaque white, like the stock cursor
  inline constexpr Config::INTEGER DEF_STROKE = 0xF01E1E1E; // near-black, slightly translucent

  inline bool enabled() {
    return cfgInt("plugin:hyprblob:enabled", 1) != 0;
  }
  inline CHyprColor fillColor() {
    return CHyprColor((uint64_t)cfgInt("plugin:hyprblob:fill_color", DEF_FILL));
  }
  inline CHyprColor strokeColor() {
    return CHyprColor((uint64_t)cfgInt("plugin:hyprblob:stroke_color", DEF_STROKE));
  }
  inline double strokeWidth() {
    return std::max(0.0, (double)cfgFloat("plugin:hyprblob:stroke_width", 1.0));
  }

  // an image cursor on the slurp selection layer is the crosshair
  inline bool layerCrosshair() {
    return cfgInt("plugin:hyprblob:layer_crosshair", 1) != 0;
  }

  inline bool shapes() {
    return cfgInt("plugin:hyprblob:shapes", 1) != 0;
  }

  inline blob::SMorphParams morphParams() {
    blob::SMorphParams m;
    m.stiffness        = std::clamp((double)cfgFloat("plugin:hyprblob:morph_stiffness", m.stiffness), 10.0, 20000.0);
    m.damping          = std::clamp((double)cfgFloat("plugin:hyprblob:morph_damping", m.damping), 0.0, 1000.0);
    m.waitPeriodMs     = std::clamp((double)cfgFloat("plugin:hyprblob:wait_period", m.waitPeriodMs), 200.0, 20000.0);
    m.progressPeriodMs = std::clamp((double)cfgFloat("plugin:hyprblob:progress_period", m.progressPeriodMs), 200.0, 20000.0);
    // hollow walls must be thick enough for fill + both outlines to stay readable
    const double r = std::clamp((double)cfgFloat("plugin:hyprblob:radius", 7.0), 1.0, 200.0);
    m.wall         = std::clamp((2.0 * strokeWidth() + 2.4) / r, 0.45, 0.9);
    return m;
  }

  inline blob::SParams params() {
    blob::SParams p;
    p.radius        = std::clamp((double)cfgFloat("plugin:hyprblob:radius", p.radius), 1.0, 200.0);
    p.maxStretch    = std::clamp((double)cfgFloat("plugin:hyprblob:max_stretch", p.maxStretch), 1.0, 8.0);
    p.sensitivity   = std::clamp((double)cfgFloat("plugin:hyprblob:sensitivity", p.sensitivity), 0.0, 20.0);
    p.drop          = std::clamp((double)cfgFloat("plugin:hyprblob:drop", p.drop), 0.0, 1.0);
    p.taper         = std::clamp((double)cfgFloat("plugin:hyprblob:taper", p.taper), 0.0, 3.0);
    p.squash        = std::clamp((double)cfgFloat("plugin:hyprblob:squash", p.squash), 0.0, 3.0);
    p.thinning      = std::clamp((double)cfgFloat("plugin:hyprblob:thinning", p.thinning), 0.0, 1.0);
    p.smoothingMs   = std::clamp((double)cfgFloat("plugin:hyprblob:smoothing", p.smoothingMs), 1.0, 1000.0);
    p.stiffness     = std::clamp((double)cfgFloat("plugin:hyprblob:stiffness", p.stiffness), 10.0, 20000.0);
    p.damping       = std::clamp((double)cfgFloat("plugin:hyprblob:damping", p.damping), 0.0, 1000.0);
    p.clickStrength = std::clamp((double)cfgFloat("plugin:hyprblob:click_strength", p.clickStrength), 0.0, 0.9);
    p.clickDuration = std::clamp((double)cfgFloat("plugin:hyprblob:click_duration", p.clickDuration), 0.0, 2000.0);
    return p;
  }
} // namespace cfg
