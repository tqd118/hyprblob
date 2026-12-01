#pragma once

#include <hyprland/src/render/pass/PassElement.hpp>
#include <hyprland/src/helpers/Color.hpp>
#include <hyprland/src/helpers/memory/Memory.hpp>
#include <hyprland/src/desktop/DesktopTypes.hpp>

#include "GlProgram.hpp"

// The whole cursor (all slot elements, smooth-unioned) drawn by one fragment shader inside the quad
// that bounds it. All coordinates are in the target monitor's scaled (physical, pre-transform) pixel
// space.
class CBlobElement : public IPassElement {
public:
  struct SData {
    blobgl::SDraw draw;            // pointer, unit, stroke, colours, scene; the quad is draw.qx.. too
    double        scale   = 1;     // monitor scale (to report the box in logical px)
    bool          capture = false; // drawn into a screencopy / screenshare buffer the client asked the cursor for
  };

  explicit CBlobElement(const SData& d) : m_data(d) {}
  ~CBlobElement() override = default;

  std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override;
  bool                          needsLiveBlur(Render::CRenderContext&) override { return false; }
  bool                          needsPrecomputeBlur(Render::CRenderContext&) override { return false; }
  const char*                   passName() override { return "CBlobElement"; }
  ePassElementType              type() override { return EK_CUSTOM; }
  std::optional<CBox>           boundingBox(Render::CRenderContext& ctx) override;
  CRegion                       opaqueRegion(Render::CRenderContext& ctx) override { return {}; }

  SData m_data;
};

namespace blobgl {
  // Frees the GL program. Needs the GL context to be current.
  void releaseGL();
  // Frames drawn by CBlobElement::draw, for verification.
  unsigned long long drawCount();
  // A frame that is being captured keeps the blob out of the capture (a screenshot is not a cursor
  // recording unless the client asks for the cursor): the element saves the monitor mirror before it
  // paints, and tells the hook on saveBufferForMirror that the end-of-frame save is already done.
  bool takeMirrorSaved(const void* monitor);
} // namespace blobgl
