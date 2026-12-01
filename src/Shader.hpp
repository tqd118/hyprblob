#pragma once

// The cursor shader. GLSL ES 3.00.
//
// Per fragment (everything in rest radii R = 1 until the very end):
//   1. the pixel is taken into the motion frame (origin at the pointer, +x = direction of travel);
//   2. the motion deformation is undone: x is rescaled behind the head, y is scaled by a table
//      lookup f(x) (computed on the CPU so that the deformed unit circle is exactly the old
//      teardrop), and the point is rotated back to screen axes;
//   3. K slot elements ("bent capsules": a joint, two arms, thickness, corner roundness, wall) are
//      evaluated there and combined with a polynomial smooth minimum: one loop, no branch on the
//      shape;
//   4. the distance is normalised by its screen-space gradient (the deformation is not an
//      isometry) and turned into fill / outline / antialiasing.

namespace blobshader {

  inline constexpr const char* VERT = R"#(#version 300 es
uniform mat3 proj; // unit quad -> clip space for the quad's box
uniform vec4 quad; // x, y, w, h (px)
out vec2 v_pos;
void main() {
    vec2 c = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    v_pos = quad.xy + c * quad.zw;
    gl_Position = vec4(proj * vec3(c, 1.0), 1.0);
}
)#";

  inline constexpr const char* FRAG = R"#(#version 300 es
precision highp float;
in vec2 v_pos;
uniform vec2  pointer;   // hot spot, px
uniform float unit;      // px per rest radius (click squeeze included)
uniform vec2  dir;       // direction of travel
uniform vec3  warp;      // cx0, a, tail end
uniform float ftab[65];  // lateral warp factor over [tail end, 1]
uniform float smoothK;   // smooth union strength, rest radii
uniform float stroke;    // outline width inside the edge, px
uniform vec4  s0[6];     // cx, cy, rot, bend
uniform vec4  s1[6];     // len, rad, cornerRadius, wall
uniform vec4  fillCol;   // straight alpha
uniform vec4  strokeCol; // straight alpha
layout(location = 0) out vec4 fragColor;

const float PI = 3.14159265;

float smin(float a, float b, float k) {
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
}

// Bent capsule: joint at the origin of p, apex direction rot, two arms of length len opening by
// bend, half thickness rad (negative = hidden, only pushes the distance up), corner radius cr,
// wall thickness (hollow when smaller than the thickness).
float sdSlot(vec2 p, vec4 A, vec4 B) {
    vec2 q = p - A.xy;
    float c = cos(A.z), s = sin(A.z);
    q = vec2(c * q.x + s * q.y, -s * q.x + c * q.y);
    q.y = abs(q.y);                       // the two arms are mirror images
    float phi = PI - 0.5 * A.w;           // arm direction
    vec2 u = vec2(cos(phi), sin(phi));
    vec2 pa = vec2(dot(q, u), dot(q, vec2(-u.y, u.x)));
    pa.x -= 0.5 * B.x;
    float rr = max(B.y, 0.0);
    vec2 he = vec2(0.5 * B.x + rr, rr);
    float cr = min(B.z, rr);
    vec2 e = abs(pa) - (he - cr);
    float sd = length(max(e, 0.0)) + min(max(e.x, e.y), 0.0) - cr + (rr - B.y);
    return abs(sd + 0.5 * B.w) - 0.5 * B.w;
}

float scene(vec2 s) {
    float d = 1e3;
    for (int i = 0; i < 6; i++)
        d = smin(d, sdSlot(s, s0[i], s1[i]), smoothK);
    return d;
}

void main() {
    vec2 nrm = vec2(-dir.y, dir.x);
    vec2 d   = (v_pos - pointer) / unit;
    vec2 q   = vec2(dot(d, dir), dot(d, nrm));

    float xp, fy;
    if (q.x <= 1.0) {
        xp = (q.x - warp.x) / warp.y;
        float t = clamp((q.x - warp.z) / (1.0 - warp.z), 0.0, 1.0) * 64.0;
        int   i = min(int(t), 63);
        fy = mix(ftab[i], ftab[i + 1], t - float(i));
    } else {
        xp = q.x;
        fy = mix(ftab[64], 1.0, clamp(q.x - 1.0, 0.0, 1.0));
    }
    vec2 sp = vec2(xp, q.y * fy);
    vec2 s  = sp.x * dir + sp.y * nrm;

    float sdu = scene(s);
    float gl  = length(vec2(dFdx(sdu), dFdy(sdu)));
    float sd  = sdu / clamp(gl, 0.25 / unit, 4.0 / unit);

    float outer = clamp(0.5 - sd, 0.0, 1.0);
    float inner = (stroke > 0.0) ? clamp(0.5 - (sd + stroke), 0.0, 1.0) : 1.0;

    vec4 f = vec4(fillCol.rgb * fillCol.a, fillCol.a);
    vec4 o = vec4(strokeCol.rgb * strokeCol.a, strokeCol.a);
    fragColor = mix(o, f, inner) * outer; // premultiplied
}
)#";
} // namespace blobshader
