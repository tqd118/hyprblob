#include "BlobElement.hpp"

#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/managers/screenshare/ScreenshareManager.hpp>

#include <GLES3/gl32.h>

namespace {
  blobgl::SProg      g_prog;
  unsigned long long g_drawCount      = 0;
  const void*        g_mirrorSavedFor = nullptr;
} // namespace

namespace blobgl {
  void releaseGL() {
    releaseProgram(g_prog);
  }
  unsigned long long drawCount() {
    return g_drawCount;
  }
  bool takeMirrorSaved(const void* monitor) {
    if (!monitor || g_mirrorSavedFor != monitor)
      return false;
    g_mirrorSavedFor = nullptr;
    return true;
  }
} // namespace blobgl

std::optional<CBox> CBlobElement::boundingBox(Render::CRenderContext&) {
  const double s = m_data.scale > 0 ? m_data.scale : 1.0;
  const auto&  d = m_data.draw;
  return CBox{d.qx / s, d.qy / s, d.qw / s, d.qh / s};
}

std::vector<UP<IPassElement>> CBlobElement::draw(Render::CRenderContext& ctx) {
  const auto gl = g_pHyprRenderer->glBackend();
  if (!gl || !blobgl::ensureProgram(g_prog))
    return {};

  const auto& d = m_data.draw;

  // The frame is on its way to the display AND somebody captures this output without asking for the
  // cursor: copy the picture into the capture mirror now, before the blob is on it. (The end of the
  // frame saves the mirror again, after everything is drawn; its call is skipped by the hook.)
  if (!m_data.capture && ctx.m_mode == Render::RENDER_MODE_NORMAL && !ctx.m_gl.fakeFrame && ctx.m_data.mouseZoomFactor == 1.f) {
    const auto mon = ctx.m_data.pMonitor.lock();
    if (mon && mon->m_mirrors.empty() && Screenshare::mgr() && Screenshare::mgr()->isOutputBeingSSd(mon) && mon->needsACopyFB()) {
      const CBox monbox{0, 0, mon->m_transformedSize.x, mon->m_transformedSize.y};
      if (gl->saveBufferForMirror(ctx, monbox))
        g_mirrorSavedFor = mon.get();
    }
  }

  GLint prevProg = 0, prevVao = 0;
  glGetIntegerv(GL_CURRENT_PROGRAM, &prevProg);
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);

  const bool wasBlend = gl->blendEnabled();
  gl->blend(true);
  gl->blendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

  blobgl::setUniforms(g_prog, d); // binds the program and our empty VAO
  const auto proj = g_pHyprRenderer->projectBoxToTarget(ctx, CBox{d.qx, d.qy, d.qw, d.qh}).getMatrix();
  glUniformMatrix3fv(g_prog.proj, 1, GL_TRUE, proj.data());

  // Only paint inside the frame damage; the pass already culled us if we are outside of it.
  const auto& rects = ctx.m_data.damage.getRects();
  if (rects.empty()) {
    gl->disableScissor();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  } else {
    for (const auto& r : rects) {
      gl->scissor(ctx, &r);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    gl->disableScissor();
  }

  glBindVertexArray(prevVao);
  glUseProgram(prevProg);
  gl->blend(wasBlend);

  g_drawCount++;
  return {};
}
