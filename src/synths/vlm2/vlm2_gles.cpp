// VLM-2's HD replay (see vlm2_gpu.h) on OpenGL ES 3.0: every command is a rectangle that the blending unit mixes in, about three times as fast on the
// handheld's small graphics chip as the Apple TV app's way, one compute thread for each pixel. Canvases of 8 bits a colour: the Nuon stores no more either.
// From MicDrop-RGDS-bench (2026-12-30), where all 152 effects stay under 33 ms a picture at 640 x 480.
#include "vlm2_gpu.h"

#include <GLES3/gl31.h>
#include <algorithm>
#include <cstring>
#include <string>

#include "../gl_kit.h"

namespace vlm2 {
namespace {
std::string g_error;

// Colours are 0..1 for what the Nuon stores as 0..255: Y / 64, C / 64 + 128
const char kVert[] = R"(#version 300 es
precision highp float; precision highp int;
layout(location = 0) in uvec4 h; layout(location = 1) in vec4 p0; layout(location = 2) in vec4 p1; layout(location = 3) in vec4 p2; layout(location = 4) in vec4 p3; layout(location = 5) in vec4 p4;
uniform vec4 geo, geo2; uniform vec2 size;
out vec3 at; flat out vec4 a0, a1, a2, a3, a4; flat out float xa;
vec4 norm(vec4 c) { return vec4(c.x / 16320.0, (c.yz / 64.0 + 128.0) / 255.0, c.w); }
void main() {
  vec2 k = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)), lo = vec2(float(h.y & 65535u), float(h.z & 65535u)), hi = vec2(float(h.y >> 16), float(h.z >> 16)), px = mix(lo, hi, k), v = geo.xy + px * geo.zw;
  a0 = p0; a1 = p1; a2 = p2; a3 = p3; a4 = p4; xa = lo.x;
#if K == 5
  float len = p2.z > 0.0 ? 1.0 / p2.z : 0.0; vec2 d = p2.z > 0.0 ? (p0.zw - p0.xy) * p2.z : vec2(1, 0), n = vec2(-d.y, d.x); float r = p1.x + 1.5 * max(geo.z, geo.w);
  v = p0.xy + d * mix(-r, len + r, k.x) + n * mix(-r, r, k.y); px = (v - geo.xy) * geo2.xy;
  float x = p0.z - v.x + p1.y, y = p0.w - v.y + p1.x; at = vec3(dot(v - p0.xy, d), dot(v - p0.xy, n), p1.z != 0.0 ? p1.z * x : p1.w * y); a0 = vec4(p1.x, len, p2.x, 0); a1 = norm(p3); a2 = vec4(p4.x / 16320.0, p4.yz / 16320.0, p4.w);
#elif K == 6
  at = vec3(v - p0.xy, 0); a1 = norm(p1);
#else
  at = vec3(v, 0);
#if K == 0
  a3 = norm(p3); a4 = norm(p4);
#elif K == 1
  a1 = norm(p1); a1.w = p1.w;
#elif K == 2
  a1 = norm(p1);
#elif K == 4
  a0 = norm(p0);
#endif
#endif
  gl_Position = vec4(px / size * 2.0 - 1.0, 0, 1);
}
)";
const char kFrag[] = R"(precision highp float; precision highp int;
in vec3 at; flat in vec4 a0, a1, a2, a3, a4; flat in float xa; uniform vec4 geo, geo2; uniform vec2 size; uniform float whole;
uniform mediump sampler2D src; uniform highp sampler2D tex; out mediump vec4 o;
const vec4 kBlack = vec4(16.0 / 255.0, 128.0 / 255.0, 128.0 / 255.0, 0);
void put(vec4 c) { o = vec4(whole > 0.0 ? floor(c.xyz * 255.0 + 0.002) / 255.0 : c.xyz, 1); }          // the Nuon rounds down
void mixin(vec3 c, float a) { a = clamp(a, 0.0, 1.0); o = vec4(max(c * a - (a > 0.0 ? whole * (0.498 / 255.0) : 0.0), 0.0), a); } // ... and the blending unit to the nearest
vec4 near(vec2 v) { return texture(src, (v - geo.xy) * geo2.xy / size); }
vec4 far(vec2 v) { vec2 p = (v - geo.xy) * geo2.xy, e = clamp(min(p + 0.5, size + 0.5 - p), 0.0, 1.0); return mix(kBlack, texture(src, p / size), e.x * e.y); }
float spread(float d, float own, float steps) { d *= steps; float f = fract(d), v = f * (1.0 - f) / steps - own; return v > 0.0 ? sqrt(v) : 0.0; }
#if K == 1
#define SAMPLE far
#else
#define SAMPLE near
#endif
vec4 soft(vec2 s, vec2 c, float steps) { float du = spread(s.x - c.x, geo2.z, steps), dv = spread(s.y - c.y, geo2.w, steps); if (du == 0.0 && dv == 0.0) return SAMPLE(s); return (SAMPLE(s + vec2(-du, -dv)) + SAMPLE(s + vec2(du, -dv)) + SAMPLE(s + vec2(-du, dv)) + SAMPLE(s + vec2(du, dv))) * 0.25; }
float bend(float i, float lo, float hi, float a, float da) { float c = clamp(i, lo, hi); return (a * c + da * c * (c - 1.0) * 0.5) + (a + da * (c - 0.5)) * (i - c); }
void main() {
#if K == 5
  float along = at.x < 0.0 ? -at.x : max(at.x - a0.y, 0.0), d = length(vec2(along, at.y)), s = abs(at.z), w = floor(a1.w + a2.w * s + 0.5); w -= 65536.0 * floor(w / 65536.0);
  mixin(clamp(a1.xyz + a2.xyz * s, 0.0, 1.0), d <= a0.x ? a0.z * w * (a0.x - d) : 0.0);
#elif K == 6
  mixin(a1.xyz, max(a0.w * (a0.z - dot(at.xy, at.xy)), 0.0));
#elif K == 0
  float i = floor(gl_FragCoord.x) - xa; vec2 u = vec2(a0.x + at.y * a0.y + i * a0.z, a0.w + at.y * a1.x + i * a1.y); bool inside = u.x >= a2.x && u.x < a2.y && u.y >= a2.z && u.y < a2.w;
  put(mix(a3, inside ? soft(u, at.xy, a1.w) : a4, a1.z));
#elif K == 1
  float p = a0.x + a0.y * at.x, q = a0.z + a0.w * at.y; put(mix(soft(at.xy + vec2(texture(tex, vec2((p + 0.5) / 64.0, 0.5)).x, texture(tex, vec2((p + q + 0.5) / 64.0, 0.5)).x) * a2.x, at.xy, a2.y), a1, a1.w));
#elif K == 2
  put(mix(a1, far(at.xy + a0.xy), a0.z));
#elif K == 3
  float r = at.y - a0.y, i = at.x - a0.x; vec2 u = vec2(a0.z + bend(r, a3.z, a3.w, a2.x, a2.z) + bend(i, a3.x, a3.y, a1.x, a1.z), a0.w + bend(r, a3.z, a3.w, a2.y, a2.w) + bend(i, a3.x, a3.y, a1.y, a1.w));
  vec4 t = texture(tex, (u + 0.5) / 16.0); mixin(t.xyz, t.w);
#else
  put(a0);
#endif
}
)";
// the Nuon's colours to red, green and blue
const char kRgb[] = R"(#version 300 es
precision highp float; in highp vec2 uv; uniform sampler2D src; out vec4 o;
void main() { vec3 v = texture(src, uv).xyz * 255.0; float l = clamp((v.x - 16.0) / 219.0, 0.0, 1.0), r = clamp((v.y - 16.0) / 224.0, 0.0, 1.0) - 0.5, b = clamp((v.z - 16.0) / 224.0, 0.0, 1.0) - 0.5; o = vec4(l + 1.402 * r, l - 0.34413 * b - 0.714136 * r, l + 1.772 * b, 1); }
)";
struct Pipe { GLuint p = 0; GLint geo = -1, geo2 = -1, size = -1, whole = -1; };
constexpr int kKinds = 7;

GLuint Pattern(int w, int h, GLenum format) {
  const GLuint t = gl::texture(w, h, format, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT); return t;
}
}  // namespace

struct HdGpu::Metal { // the name is the header's
  Pipe pipe[kKinds]; gl::Target canvas[4], shown; GLuint rgb = 0, vao = 0, plain = 0, vbo[4] = {}; std::vector<GLuint> waves, texels; int turn = 0, made = -1;
};

const char* HdGpuError() { return g_error.c_str(); }
const char* HdGpu::Error() { return g_error.c_str(); }

HdGpu* HdGpu::Create(SDL_GPUDevice*) {
  HdGpu* g = new HdGpu; g->m_ = new Metal; Metal& m = *g->m_;
  for (int k = 0; k < kKinds; ++k) { // made now, they cannot hold up the first picture of an effect
    const std::string head = "#define K " + std::to_string(k) + "\n"; std::string v = kVert; v.insert(v.find('\n') + 1, head); Pipe& p = m.pipe[k];
    p.p = gl::program(v, "#version 300 es\n" + head + kFrag, g_error); if (!p.p) { delete g; return nullptr; }
    p.geo = glGetUniformLocation(p.p, "geo"); p.geo2 = glGetUniformLocation(p.p, "geo2"); p.size = glGetUniformLocation(p.p, "size"); p.whole = glGetUniformLocation(p.p, "whole");
    glUseProgram(p.p); glUniform1i(glGetUniformLocation(p.p, "src"), 0); glUniform1i(glGetUniformLocation(p.p, "tex"), 1);
  }
  m.rgb = gl::program(gl::Corner, kRgb, g_error); if (!m.rgb) { delete g; return nullptr; }
  glUseProgram(m.rgb); glUniform1i(glGetUniformLocation(m.rgb, "src"), 0);
  glGenVertexArrays(1, &m.plain); glGenVertexArrays(1, &m.vao); glBindVertexArray(m.vao); glGenBuffers(4, m.vbo);
  for (GLuint i = 0; i < 6; ++i) { glEnableVertexAttribArray(i); glVertexAttribDivisor(i, 1); }
  glBindVertexArray(0); return g;
}

HdGpu::~HdGpu() {
  if (!m_) return;
  Metal& m = *m_; for (auto& c : m.canvas) c.drop(); m.shown.drop();
  for (Pipe& p : m.pipe) if (p.p) glDeleteProgram(p.p); if (m.rgb) glDeleteProgram(m.rgb);
  if (!m.waves.empty()) glDeleteTextures(GLsizei(m.waves.size()), m.waves.data()); if (!m.texels.empty()) glDeleteTextures(GLsizei(m.texels.size()), m.texels.data());
  if (m.vao) glDeleteVertexArrays(1, &m.vao); if (m.plain) glDeleteVertexArrays(1, &m.plain); glDeleteBuffers(4, m.vbo); delete m_;
}

bool HdGpu::Resize(int w, int h, const std::vector<HdPx>& pic) {
  Metal& m = *m_; m.made = -1; w_ = w, h_ = h; const size_t n = size_t(w) * h; std::vector<uint8_t> start(n * 4);
  auto whole = [](float v) { return uint8_t(std::clamp(v, 0.f, 255.f)); };
  for (size_t i = 0; i < n; ++i) { const bool is = i < pic.size(); start[i * 4] = is ? whole(pic[i].c[0] / 64) : 16; for (int k = 1; k < 3; ++k) start[i * 4 + k] = is ? whole(pic[i].c[k] / 64 + 128) : 128; start[i * 4 + 3] = 255; }
  while (glGetError()) {}
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glActiveTexture(GL_TEXTURE0); bool ok = m.shown.make(w, h, GL_RGBA8);
  for (auto& c : m.canvas) { ok = ok && c.make(w, h, GL_RGBA8); if (ok) { glBindTexture(GL_TEXTURE_2D, c.tex); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, start.data()); } }
  if (!ok || glGetError()) { g_error = "no memory for the canvas"; return false; }
  return true;
}

void HdGpu::Replay(const Job& job, int src, int dst) {
  if (!w_) return;
  Metal& m = *m_; m.turn = (m.turn + 1) & 3; if (m.made == dst) m.made = -1; const auto& cmds = job.cmds;
  glBindVertexArray(m.vao); glBindFramebuffer(GL_FRAMEBUFFER, m.canvas[dst].fbo); glViewport(0, 0, w_, h_); glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glColorMask(1, 1, 1, 1); glBlendEquation(GL_FUNC_ADD);
  glBindBuffer(GL_ARRAY_BUFFER, m.vbo[m.turn]); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(std::max<size_t>(cmds.size(), 1) * sizeof(HdGpuCmd)), cmds.empty() ? nullptr : cmds.data(), GL_STREAM_DRAW);
  auto covers = [&](const HdGpuCmd& c) { return c.h[0] != 3 && c.h[0] < 5 && !(c.h[1] & 65535) && int(c.h[1] >> 16) >= w_ && !(c.h[2] & 65535) && int(c.h[2] >> 16) >= h_; };
  size_t i = 0; bool all = false; for (size_t k = 0; k < cmds.size(); ++k) if (covers(cmds[k])) i = k, all = true; // whatever lies under it is never seen
  if (all) { const GLenum a = GL_COLOR_ATTACHMENT0; glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &a); }
  const size_t waves = job.tables.size() / 64, patterns = job.texels.size() / 256; glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glActiveTexture(GL_TEXTURE1);
  while (m.waves.size() < waves) m.waves.push_back(Pattern(64, 1, GL_R16F));
  while (m.texels.size() < patterns) m.texels.push_back(Pattern(16, 16, GL_RGBA16F));
  for (size_t k = 0; k < waves; ++k) { glBindTexture(GL_TEXTURE_2D, m.waves[k]); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 64, 1, GL_RED, GL_FLOAT, &job.tables[k * 64]); }
  for (size_t k = 0; k < patterns; ++k) {
    float t[1024]; for (size_t j = 0; j < 256; ++j) { const HdPx& p = job.texels[k * 256 + j]; t[j * 4] = p.c[0] / 16320; t[j * 4 + 1] = (p.c[1] / 64 + 128) / 255; t[j * 4 + 2] = (p.c[2] / 64 + 128) / 255; t[j * 4 + 3] = p.pad; }
    glBindTexture(GL_TEXTURE_2D, m.texels[k]); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 16, 16, GL_RGBA, GL_FLOAT, t);
  }
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m.canvas[src].tex); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  while (i < cmds.size()) {
    const uint32_t kind = cmds[i].h[0], which = cmds[i].h[3]; size_t e = i + 1; if (kind >= 4) while (e < cmds.size() && cmds[e].h[0] == kind) ++e; // like ones that follow each other: one call
    if (kind >= uint32_t(kKinds) || (kind == 1 && which >= waves) || (kind == 3 && which >= patterns)) { i = e; continue; }
    const Pipe& p = m.pipe[kind]; glUseProgram(p.p); glUniform4fv(p.geo, 1, &job.u.L); glUniform4fv(p.geo2, 1, &job.u.isx); glUniform2f(p.size, float(w_), float(h_)); glUniform1f(p.whole, job.u.round ? 1.f : 0.f);
    if (kind == 3 || kind > 4) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (kind == 1 || kind == 3) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, kind == 1 ? m.waves[which] : m.texels[which]); glActiveTexture(GL_TEXTURE0); }
    const size_t at = i * sizeof(HdGpuCmd); glVertexAttribIPointer(0, 4, GL_UNSIGNED_INT, sizeof(HdGpuCmd), (void*)at);
    for (GLuint k = 0; k < 5; ++k) glVertexAttribPointer(1 + k, 4, GL_FLOAT, GL_FALSE, sizeof(HdGpuCmd), (void*)(at + 16 + k * 16));
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(e - i)); i = e;
  }
  glDisable(GL_BLEND); glBindVertexArray(0);
}

void HdGpu::Copy(int from, int to) {
  if (!w_) return;
  if (m_->made == to) m_->made = -1;
  glDisable(GL_SCISSOR_TEST); glBindFramebuffer(GL_READ_FRAMEBUFFER, m_->canvas[from].fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_->canvas[to].fbo); glBlitFramebuffer(0, 0, w_, h_, 0, 0, w_, h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

void HdGpu::Download(int idx, std::vector<HdPx>& out) {
  out.assign(size_t(w_) * h_, HdPx{}); if (!w_) return;
  std::vector<uint8_t> p(out.size() * 4); glBindFramebuffer(GL_FRAMEBUFFER, m_->canvas[idx].fbo); glPixelStorei(GL_PACK_ALIGNMENT, 4); glReadPixels(0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
  for (size_t i = 0; i < out.size(); ++i) { out[i].c[0] = p[i * 4] * 64.f; out[i].c[1] = (p[i * 4 + 1] - 128) * 64.f; out[i].c[2] = (p[i * 4 + 2] - 128) * 64.f; }
}

SDL_GPUTexture* HdGpu::Picture(int idx) { // the texture's name, in a pointer
  if (!w_) return nullptr;
  Metal& m = *m_;
  if (m.made != idx) {
    m.made = idx; glBindVertexArray(m.plain); glBindFramebuffer(GL_FRAMEBUFFER, m.shown.fbo); glViewport(0, 0, w_, h_); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glUseProgram(m.rgb);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m.canvas[idx].tex); glDrawArrays(GL_TRIANGLES, 0, 3); glBindVertexArray(0);
  }
  return reinterpret_cast<SDL_GPUTexture*>(uintptr_t(m.shown.tex));
}

void HdGpu::Into(void*, bool) {} // the picture for the screen is made only when it is asked for
void HdGpu::Finish() { glFinish(); }

}  // namespace vlm2
