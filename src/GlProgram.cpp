#include "GlProgram.hpp"
#include "Shader.hpp"

#include <cstdio>

namespace blobgl {

  namespace {
    GLuint compile(GLenum type, const char* src) {
      const GLuint s = glCreateShader(type);
      glShaderSource(s, 1, &src, nullptr);
      glCompileShader(s);
      GLint ok = 0;
      glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
      if (!ok) {
        char log[2048] = {};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[hyprblob] shader compile failed: %s\n", log);
        glDeleteShader(s);
        return 0;
      }
      return s;
    }
  } // namespace

  bool ensureProgram(SProg& g) {
    if (g.prog)
      return true;
    if (g.failed)
      return false;
    const GLuint vs = compile(GL_VERTEX_SHADER, blobshader::VERT);
    const GLuint fs = compile(GL_FRAGMENT_SHADER, blobshader::FRAG);
    if (!vs || !fs) {
      g.failed = true;
      return false;
    }
    const GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
      char log[2048] = {};
      glGetProgramInfoLog(p, sizeof(log), nullptr, log);
      std::fprintf(stderr, "[hyprblob] shader link failed: %s\n", log);
      glDeleteProgram(p);
      g.failed = true;
      return false;
    }
    g.prog      = p;
    g.proj      = glGetUniformLocation(p, "proj");
    g.quad      = glGetUniformLocation(p, "quad");
    g.pointer   = glGetUniformLocation(p, "pointer");
    g.unit      = glGetUniformLocation(p, "unit");
    g.dir       = glGetUniformLocation(p, "dir");
    g.warp      = glGetUniformLocation(p, "warp");
    g.ftab      = glGetUniformLocation(p, "ftab");
    g.smoothK   = glGetUniformLocation(p, "smoothK");
    g.stroke    = glGetUniformLocation(p, "stroke");
    g.s0        = glGetUniformLocation(p, "s0");
    g.s1        = glGetUniformLocation(p, "s1");
    g.fillCol   = glGetUniformLocation(p, "fillCol");
    g.strokeCol = glGetUniformLocation(p, "strokeCol");
    // An empty VAO: attribute-less draws must not pick up whatever the host left bound.
    glGenVertexArrays(1, &g.vao);
    return true;
  }

  void releaseProgram(SProg& g) {
    if (g.prog)
      glDeleteProgram(g.prog);
    if (g.vao)
      glDeleteVertexArrays(1, &g.vao);
    g = {};
  }

  void setUniforms(const SProg& p, const SDraw& d) {
    const auto& s = d.scene;
    glUseProgram(p.prog);
    glBindVertexArray(p.vao);
    glUniform4f(p.quad, (float)d.qx, (float)d.qy, (float)d.qw, (float)d.qh);
    glUniform2f(p.pointer, (float)d.px, (float)d.py);
    glUniform1f(p.unit, (float)(d.unit * s.squeeze));
    glUniform2f(p.dir, (float)s.dirx, (float)s.diry);
    glUniform3f(p.warp, (float)s.cx0, (float)s.a, (float)s.tx);
    glUniform1fv(p.ftab, blob::NTAB + 1, s.f);
    glUniform1f(p.smoothK, (float)s.k);
    glUniform1f(p.stroke, (float)d.stroke);
    glUniform4fv(p.s0, blob::K, &s.s0[0][0]);
    glUniform4fv(p.s1, blob::K, &s.s1[0][0]);
    glUniform4f(p.fillCol, d.fill[0], d.fill[1], d.fill[2], d.fill[3]);
    glUniform4f(p.strokeCol, d.outline[0], d.outline[1], d.outline[2], d.outline[3]);
  }
} // namespace blobgl
