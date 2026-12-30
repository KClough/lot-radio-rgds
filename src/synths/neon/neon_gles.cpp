// neon_gles - see neon_gles.h
#include "neon_gles.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../gl_kit.h"

namespace neon {

// Neon's one vertex shader and its 27 pixel shaders, as Lightsynth worked out what each one computes; 'kind' is put in front when one is made.
// Everything is drawn upside down for OpenGL, so that the first row of each texture is the top one, as Neon expects when it reads it again
static const char *const kCorner = R"(#version 300 es
layout(location = 0) in vec3 at; layout(location = 1) in vec4 argb; layout(location = 2) in vec2 a; layout(location = 3) in vec2 b;
uniform vec4 c[8];
out highp vec2 ua; out highp vec2 ub; out highp vec4 tint;
void main() {
  vec4 p = vec4(at, 1.0), x = vec4(a, 0.0, 1.0), y = vec4(b, 0.0, 1.0);
  gl_Position = vec4(dot(p, c[0]), -dot(p, c[1]), dot(p, c[2]), dot(p, c[3]));
  gl_Position.z = 2.0 * gl_Position.z - gl_Position.w; // Metal's depth goes from 0 to 1
  ua = vec2(dot(x, c[4]), dot(x, c[5])); ub = vec2(dot(y, c[6]), dot(y, c[7])); tint = argb.zyxw;
}
)";
static const char *const kDot = R"(
precision highp float; precision highp int;
uniform sampler2D t0; uniform sampler2D t1; uniform sampler2D t2; uniform vec4 k[5];
in vec2 ua; in vec2 ub; in vec4 tint; out vec4 o;
vec4 cap(vec4 x, vec4 most) { return min(x, most); }
vec4 tail(vec4 x, vec4 col) { return cap(cap(x, k[4]) * col.w, k[3]); }
vec4 trade(vec4 b, vec4 s, vec4 a, vec4 col) { float m = dot(a, vec4(1.0)) * col.z; return cap(b + m * (s - b), k[3]) * col.w; }
void main() {
  vec2 u = ua, v = ub; vec4 col = tint;
#define T0(p) texture(t0, p)
#define T1(p) texture(t1, p)
#define T2(p) texture(t2, p)
  if (kind == 0) { o = col * (T0(u).y * col.w); return; }
  if (kind == 1 || kind == 20) { o = cap(T0(u) * col.w, k[3]); return; }
  if (kind == 2) { vec4 a = T1(v), b = T0(u); { o = tail(b + (a - b) * col.z, col); return; } }
  if (kind == 3) { vec4 b = T0(u), a = T1(v); { o = tail(b + (a.z + a.w) * col.z * (a - b), col); return; } }
  if (kind == 4) { vec4 b = T0(u), a = T1(v); { o = cap(b * ((a.z + a.w) * col.z) * col.w, k[3]); return; } }
  if (kind == 5) { vec2 d = T1(v).xy * col.z; { o = cap(T0(d * k[1].xy + u) * col.w, k[3]); return; } }
  if (kind == 6) { vec4 a = T1(v), t = T0(u + a.xy * col.z); { o = cap((t + a.y * k[1].z * (a - t)) * col.w, k[3]); return; } }
  if (kind == 7) { vec2 r = u + k[0].xy, q = T1(v).xy * r; float s = dot(q * q, vec2(1.0)); { o = cap(T0(r * ((s > 0.0 ? sqrt(s) : 0.0) * col.z) + u) * col.w, k[3]); return; } }
  if (kind == 8) { vec4 a = T1(v), t = T0(a.x * (u - v) + v); { o = cap(a + (t - a) * col.z, k[4]) * col.w; return; } }
  if (kind == 9) { vec2 d = T1(v).xy * col.z, p = u + k[0].xy; vec4 sum = vec4(0.0); for (int n = 0; n < 7; ++n) sum += T0(p + d * float(n)) * k[1].w; { o = tail(sum, col); return; } }
  if (kind == 10) { vec2 p = u + k[0].xy, d = (k[2].xy - p) * col.z; vec4 sum = T0(p) * k[1].w + k[0].w; float w = k[1].w * k[2].z; for (int n = 1; n < 7; ++n) { sum += T0(p + d * float(n)) * w; w *= k[2].z; } { o = tail(sum, col); return; } }
  if (kind == 11) { vec4 b = T0(u), a = T1(v); { o = tail(a + (a.z + a.w) * col.z * (b - a), col); return; } }
  if (kind >= 12 && kind <= 17) {
    vec4 a = T1(v), b = T0(u);
    { o = trade(b, kind == 12 ? b.yxzw : kind == 13 ? b.zyxw : kind == 14 ? b.xzyw : kind == 15 ? b.yzxw : kind == 16 ? b.zxyw : vec4(1.0 - b.xyz, b.w), a, col); return; }
  }
  if (kind == 18) { o = T0(u) * (T1(v).y * col.z) * col.w; return; }
  if (kind == 19) { vec4 r = T0(u) * col.w * (2.0 * col.z); { o = cap(mix(cap(r, k[4]), r - 1.0, greaterThanEqual(r - 1.0, vec4(0.0))), k[3]); return; } }
  if (kind == 21) { vec4 t = T0(u); float m = T2(u).z * col.z; { o = cap(t + m * (cap(T1(v), k[3]) - t), k[3]) * col.w; return; } }
  if (kind == 22) { vec4 a = T1(v), p = T0(u) * T2(u); { o = cap(a + (p - a) * col.z, k[3]) * col.w; return; } }
  if (kind == 23) { vec2 a = T1(v).xy; vec4 t = T0(u + a * col.z), w = T2(u); { o = cap(w + a.y * k[1].z * (t - w), k[3]) * col.w; return; } }
  if (kind == 24) { o = cap(T0(u + T1(v).xy * col.z + T2(u).xy * col.z), k[3]) * col.w; return; }
  if (kind == 25) { vec4 a = T1(v); vec2 b = T2(u).xy * col.z; vec4 t = cap(T0(u + a.xy * col.z + b), k[4]); { o = cap(t + a.y * k[1].z * (a - t), k[3]) * col.w; return; } }
  { o = T0(u) * col.w; return; }
}
)";

bool Screen::Start(std::string &why) {
  if (vao_) return true;
  corner_ = gl::compile(GL_VERTEX_SHADER, kCorner, why); if (!corner_) return false;
  black_ = gl::texture(1, 1, GL_RGBA8, GL_NEAREST); const uint32_t none = 0; glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &none);
  glGenVertexArrays(1, &vao_); glGenBuffers(4, vbo_); glBindVertexArray(vao_);
  static_assert(sizeof(Vertex) == 32);
  for (GLuint i = 0; i < 4; ++i) glEnableVertexAttribArray(i);
  Lines(int(kHigh720 * scale_ + 0.5));
  for (int k = 0; k < 27; ++k) if (!Kind(k)) { why = why_; return false; } // made now, they cannot hold up the first picture of a preset
  return objects_[kScreen].t != 0;
}

void Screen::Drop() {
  for (auto &[id, o] : objects_) Free(o);
  objects_.clear(); for (auto &[k, s] : samplers_) glDeleteSamplers(1, &s);
  samplers_.clear(); for (Pipe &p : pipes_) { if (p.p) glDeleteProgram(p.p); p = Pipe(); }
  if (corner_) glDeleteShader(corner_); if (black_) glDeleteTextures(1, &black_); if (vbo_[0]) glDeleteBuffers(4, vbo_); if (vao_) glDeleteVertexArrays(1, &vao_);
  corner_ = black_ = vao_ = 0; std::fill(vbo_, vbo_ + 4, 0u);
}

void Screen::Free(Object &o) { if (o.f) glDeleteFramebuffers(1, &o.f); if (o.t) glDeleteTextures(1, &o.t); o.f = o.t = 0; o.tw = o.th = 0; }
bool Screen::Make(Object &o, int w, int h) {
  w = std::max(1, w), h = std::max(1, h); if (o.t && o.tw == w && o.th == h) return true;
  Free(o); glActiveTexture(GL_TEXTURE0); o.t = gl::texture(w, h, GL_RGBA8, GL_LINEAR); o.tw = w, o.th = h; return o.t != 0;
}
GLuint Screen::Buffer(Object &o) {
  if (!o.f && o.t) { glGenFramebuffers(1, &o.f); glBindFramebuffer(GL_FRAMEBUFFER, o.f); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o.t, 0); glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT); }
  return o.f;
}

void Screen::Lines(int lines) { // what Neon draws into gets the new size; what it copies from there follows by itself
  scale_ = std::clamp(lines, 180, 2160) / double(kHigh720); if (!vao_) return; Object &s = objects_[kScreen]; s.target = true; s.w = kWide; s.h = kHigh720;
  for (auto &[id, o] : objects_) if (o.target) Make(o, int(o.w * scale_ + 0.5), int(o.h * scale_ + 0.5));
}

static GLenum Factor(uint8_t d3d) {
  switch (d3d) {
    case 0: return GL_ZERO; case 4: return GL_SRC_COLOR; case 5: return GL_ONE_MINUS_SRC_COLOR; case 6: return GL_SRC_ALPHA; case 7: return GL_ONE_MINUS_SRC_ALPHA;
    case 8: return GL_DST_COLOR; case 9: return GL_ONE_MINUS_DST_COLOR; case 10: return GL_DST_ALPHA; case 11: return GL_ONE_MINUS_DST_ALPHA; default: return GL_ONE;
  }
}

Screen::Pipe *Screen::Kind(int k) {
  if (k < 0 || k > 25) k = 26;
  Pipe &p = pipes_[k]; if (p.p) return &p;
  const GLuint f = gl::compile(GL_FRAGMENT_SHADER, "#version 300 es\n#define kind " + std::to_string(k) + "\n" + kDot, why_); if (!f) return nullptr;
  p.p = glCreateProgram(); glAttachShader(p.p, corner_); glAttachShader(p.p, f); glLinkProgram(p.p); glDeleteShader(f); GLint ok = 0; glGetProgramiv(p.p, GL_LINK_STATUS, &ok);
  if (!ok) { why_ = "Neon's shader does not link"; glDeleteProgram(p.p); p.p = 0; return nullptr; }
  glUseProgram(p.p); p.vs = glGetUniformLocation(p.p, "c");
  p.ps = glGetUniformLocation(p.p, "k"); for (int i = 0; i < 3; ++i) glUniform1i(glGetUniformLocation(p.p, i == 0 ? "t0" : i == 1 ? "t1" : "t2"), i);
  return &p;
}

GLuint Screen::Sample(const Sampler &s) {
  const uint32_t key = uint32_t(s.u) | uint32_t(s.v) << 8 | uint32_t(s.filter) << 16; if (auto i = samplers_.find(key); i != samplers_.end()) return i->second;
  auto way = [](uint8_t a) { return a == 1 ? GL_MIRRORED_REPEAT : a == 0 ? GL_REPEAT : GL_CLAMP_TO_EDGE; };
  GLuint o = 0; glGenSamplers(1, &o); const GLint f = s.filter ? GL_LINEAR : GL_NEAREST;
  glSamplerParameteri(o, GL_TEXTURE_MIN_FILTER, f); glSamplerParameteri(o, GL_TEXTURE_MAG_FILTER, f); glSamplerParameteri(o, GL_TEXTURE_WRAP_S, way(s.u)); glSamplerParameteri(o, GL_TEXTURE_WRAP_T, way(s.v));
  return samplers_[key] = o;
}

void Screen::Play(const Frame &f) {
  uint32_t target = kScreen; bool bound = false;
  glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glColorMask(1, 1, 1, 1); glBlendEquation(GL_FUNC_ADD); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  turn_ = (turn_ + 1) & 3; glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER, vbo_[turn_]); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(std::max<size_t>(f.vertices.size(), 1) * sizeof(Vertex)), f.vertices.empty() ? nullptr : f.vertices.data(), GL_STREAM_DRAW);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, (void *)0); glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 32, (void *)12); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 32, (void *)16); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, 32, (void *)24);
  // What is drawn into this target next begins with a clear, and nobody reads it before? Then a copy of it can be the target itself, and the two change places
  auto spare = [&](size_t from, uint32_t copy) {
    uint32_t now = target;
    for (size_t k = from; k < f.cmds.size(); ++k) {
      const Cmd &n = f.cmds[k];
      if (n.op == What::kTarget) now = n.a;
      else if ((n.op == What::kDestroy || n.op == What::kCreate || n.op == What::kUpload) && (n.a == target || n.a == copy)) return false;
      else if (now == target && n.op == What::kClear) return true;
      else if (now == target && (n.op == What::kDraw || n.op == What::kResolve)) return false;
      else if (n.op == What::kDraw) for (uint32_t t : f.states[n.c].texture) if (t == target) return false;
    }
    return false;
  };
  auto begin = [&] { Object &t = objects_[target]; if (!t.t) return false; glBindFramebuffer(GL_FRAMEBUFFER, Buffer(t)); glViewport(0, 0, t.tw, t.th); return bound = true; };
  for (size_t at = 0; at < f.cmds.size(); ++at) switch (const Cmd &c = f.cmds[at]; c.op) {
    case What::kCreate: { Object &o = objects_[c.a]; o.w = c.b, o.h = c.c, o.target = c.d != 0; const double k = o.target ? scale_ : 1; Make(o, int(c.b * k + 0.5), int(c.c * k + 0.5)); bound = false; break; }
    case What::kDestroy: if (auto i = objects_.find(c.a); i != objects_.end()) { Free(i->second); objects_.erase(i); } bound = false; break;
    case What::kUpload: { Object &o = objects_[c.a]; if (!Make(o, int(c.b), int(c.c))) break; glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, o.t); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, GLsizei(c.b), GLsizei(c.c), GL_RGBA, GL_UNSIGNED_BYTE, f.texels.data() + c.d); break; }
    case What::kTarget: target = c.a; bound = false; break;
    case What::kClear: if (begin()) { glClearColor((c.a >> 16 & 255) / 255.f, (c.a >> 8 & 255) / 255.f, (c.a & 255) / 255.f, (c.a >> 24) / 255.f); glClear(GL_COLOR_BUFFER_BIT); } break;
    case What::kResolve: {
      Object &t = objects_[target]; if (!t.t) break; const int w = t.tw, h = t.th; const GLuint from = Buffer(t); Object &o = objects_[c.a]; if (!Make(o, w, h)) break;
      if (c.a != target && spare(at + 1, c.a)) { Buffer(o); std::swap(t.t, o.t); std::swap(t.f, o.f); bound = false; break; }
      glBindFramebuffer(GL_FRAMEBUFFER, from); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, o.t); glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h); bound = false; break;
    }
    case What::kDraw: {
      if (!bound && !begin()) break;
      const DrawState &s = f.states[c.c]; uint32_t corners = c.b;
      while (at + 1 < f.cmds.size()) { // one after the other with nothing changed: one call
        const Cmd &n = f.cmds[at + 1]; if (n.op != What::kDraw || n.a != c.a + corners || (n.c != c.c && std::memcmp(&f.states[n.c], &s, sizeof s))) break;
        corners += n.b, ++at;
      }
      const Pipe *p = Kind(s.shader); if (!p) break; glUseProgram(p->p);
      if (s.blend) { glEnable(GL_BLEND); glBlendFunc(Factor(s.src), Factor(s.dst)); } else glDisable(GL_BLEND);
      for (int i = 0; i < 3; ++i) { auto o = s.texture[i] ? objects_.find(s.texture[i]) : objects_.end(); glActiveTexture(GL_TEXTURE0 + GLenum(i)); glBindTexture(GL_TEXTURE_2D, o != objects_.end() && o->second.t ? o->second.t : black_); glBindSampler(GLuint(i), Sample(s.sampler[i])); }
      float vs[8][4]; std::memcpy(vs, s.vs, sizeof vs);
      if (target == kScreen && vs[3][3] > 0) { // Neon leaves a border of 3 to 5 % for old televisions: both sides grow alike until there is none
        const float x = std::fabs(vs[0][0]) * 320 / vs[3][3], y = std::fabs(vs[1][1]) * 246 / vs[3][3];
        if (x > 0.8f && x < 1 && y > 0.8f && y < 1) { const float k = 1 / std::min(x, y); vs[0][0] *= k, vs[1][1] *= k; }
      }
      glUniform4fv(p->vs, 8, &vs[0][0]); glUniform4fv(p->ps, 5, &s.ps[0][0]); glDrawArrays(GL_TRIANGLES, GLint(c.a), GLsizei(corners)); break;
    }
  }
  for (GLuint i = 0; i < 3; ++i) glBindSampler(i, 0);
  glDisable(GL_BLEND); glActiveTexture(GL_TEXTURE0);
}

}  // namespace neon
