// neon_play - see neon_play.h. The addresses are those of the 2.0.1888 "Blades" dashboard, whose dash.xex this wants.
#include "neon_play.h"

#include <arm_neon.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <map>

namespace neon {

constexpr uint32_t kSetters = 0x920B3FA8, kShaders = 0x924730B0, kExtraShader = 0x9207DE58, kResource = 0x924E0680, kResourceEnd = 0x9253CD62, kMagic = 0x4E443344;
enum : uint32_t { kTexture = 1, kSurface, kPixel, kVertexShader, kDeclaration };

// MARK: memory. First fit, joined again when freed, always zeroed

uint32_t Player::Alloc(uint32_t size) {
  size = std::max(16u, (size + 15) & ~15u); uint32_t p = 0;
  for (auto i = free_.begin(); i != free_.end(); ++i) if (i->second >= size) { p = i->first; if (i->second == size) free_.erase(i); else { i->first += size; i->second -= size; } break; }
  if (!p) { if (size > kHigh - top_) return 0; p = top_; top_ += size; }
  used_[p] = size; std::memset(cpu.At(p, size), 0, size); return p;
}
void Player::Free(uint32_t p) {
  auto u = used_.find(p); if (u == used_.end()) return;
  std::pair<uint32_t, uint32_t> b{p, u->second}; used_.erase(u);
  auto i = std::lower_bound(free_.begin(), free_.end(), b);
  if (i != free_.end() && b.first + b.second == i->first) { b.second += i->second; i = free_.erase(i); }
  if (i != free_.begin() && std::prev(i)->first + std::prev(i)->second == b.first) { --i; i->second += b.second; b = *i; } else i = free_.insert(i, b);
  if (b.first + b.second == top_) { top_ = b.first; free_.erase(i); }
}

// MARK: what the console's own graphics library did

uint32_t Player::New(uint32_t kind, uint32_t w, uint32_t h, uint32_t extra) { // mark, number, kind, references, width, height, texels, extra
  const uint32_t o = Alloc(32); if (!o) throw Fault("Neon: its memory is full");
  const uint32_t x[8] = {kMagic, next_++, kind, 1, w, h, 0, extra}; for (int i = 0; i < 8; ++i) cpu.Put32(o + 4 * i, x[i]);
  return o;
}

// The place of a point in a picture stored the console's way, in tiles of 32 x 32 (as Xenia computes it)
static size_t Tiled(uint32_t x, uint32_t y, uint32_t width) {
  const uint32_t pitch = (width + 31) & ~31u; uint32_t macro = ((y >> 5) * (pitch >> 5)) << 9, micro = ((y & 6) << 2) << 2;
  const uint32_t row = macro + ((micro & ~0xFu) << 1) + (micro & 0xF) + ((y & 8) << 5) + ((y & 1) << 4);
  macro = (x >> 5) << 9; micro = (x & 7) << 2;
  const uint32_t o = row + macro + ((micro & ~0xFu) << 1) + (micro & 0xF);
  return ((o & ~0x1FFu) << 3) + ((o & 0x1C0) << 2) + (o & 0x3F) + ((y & 16) << 7) + ((((((y & 8) >> 2) + (x >> 3)) & 3)) << 6);
}

void Player::Unlock(uint32_t o) {
  const uint32_t w = cpu.Get32(o + 16), h = cpu.Get32(o + 20), bits = cpu.Get32(o + 24); if (!bits || !w || !h || w > 4096 || h > 4096) return;
  const bool tiles = cpu.Get32(o + 28) & 0x100; const uint32_t size = tiles ? ((w + 31) & ~31u) * ((h + 31) & ~31u) * 4 : w * h * 4;
  const uint8_t *from = cpu.At(bits, size); const size_t at = frame_.texels.size(); frame_.texels.resize(at + size_t(w) * h * 4); uint8_t *to = frame_.texels.data() + at;
  for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x, to += 4) { const uint8_t *t = from + (tiles ? Tiled(x, y, w) : (size_t(y) * w + x) * 4); to[0] = t[1], to[1] = t[2], to[2] = t[3], to[3] = t[0]; }
  Push(What::kUpload, cpu.Get32(o + 4), w, h, uint32_t(at));
}

void Player::Setter() { // one of the console's many "set this state" calls; which one is in ctr
  const uint32_t which = uint32_t(cpu.ctr) - kSetters, a = uint32_t(cpu.r[4]), b = uint32_t(cpu.r[5]);
  switch (which) {
    case 152: state_.cull = uint8_t(a); recorded_ = false; break;
    case 156: state_.blend = a != 0; recorded_ = false; break;
    case 168: state_.src = uint8_t(a); recorded_ = false; break;
    case 172: state_.dst = uint8_t(a); recorded_ = false; break;
    case 484: case 488: case 500: case 504: if (a < 3) { Sampler &s = state_.sampler[a]; (which == 484 ? s.u : which == 488 ? s.v : s.filter) = uint8_t(b); recorded_ = false; } break;
  }
  cpu.r[3] = 0;
}

void Player::Draw() { // (device, kind, how many, vertices, size of one): all become triangles
  const uint32_t kind = uint32_t(cpu.r[4]), n = uint32_t(cpu.r[5]), data = uint32_t(cpu.r[6]); const bool right = cpu.r[7] == 32 && data && n && n < 100000; cpu.r[3] = 0; if (!right) return;
  const uint8_t *from = cpu.At(data, n * 32); auto &out = frame_.vertices; const size_t first = out.size(); auto many = [&](size_t k) { out.resize(first + k); return out.data() + first; };
  auto put = [&](Vertex *&to, uint32_t i) { const uint8_t *p = from + size_t(i) * 32; auto *q = reinterpret_cast<uint8_t *>(to++); vst1q_u8(q, vrev32q_u8(vld1q_u8(p))), vst1q_u8(q + 16, vrev32q_u8(vld1q_u8(p + 16))); }; // eight numbers, each the other way round
  if (kind == 4) { Vertex *to = many(n / 3 * 3); for (uint32_t i = 0; i < n / 3 * 3; ++i) put(to, i); }
  else if (kind == 5 && n > 2) { Vertex *to = many((n - 2) * 3); for (uint32_t i = 1; i + 1 < n; ++i) put(to, 0), put(to, i), put(to, i + 1); }
  else if (kind == 6 && n > 2) { Vertex *to = many((n - 2) * 3); for (uint32_t i = 0; i + 2 < n; ++i) put(to, i), put(to, i + 1), put(to, i + 2); }
  else if (kind == 8) { Vertex *to = many(n / 3 * 6); for (uint32_t i = 0; i + 3 <= n; i += 3) { // three corners of a rectangle
    const Vertex &a = to[0], &b = to[1], &c = to[2]; put(to, i), put(to, i + 1), put(to, i + 2); put(to, i + 1); Vertex &d = *to++; d = b; d.x = b.x + c.x - a.x, d.y = b.y + c.y - a.y, d.z = b.z + c.z - a.z, d.s0 = b.s0 + c.s0 - a.s0, d.t0 = b.t0 + c.t0 - a.t0, d.s1 = b.s1 + c.s1 - a.s1, d.t1 = b.t1 + c.t1 - a.t1; put(to, i + 2);
  } } else if (kind == 13) { Vertex *to = many(n / 4 * 6); for (uint32_t i = 0; i + 4 <= n; i += 4) put(to, i), put(to, i + 1), put(to, i + 2), put(to, i), put(to, i + 2), put(to, i + 3); }
  if (out.size() == first) return;
  if (!recorded_) { frame_.states.push_back(state_); recorded_ = true; }
  Push(What::kDraw, uint32_t(first), uint32_t(out.size() - first), uint32_t(frame_.states.size() - 1));
}

struct Hooks { // the places in the console's code where the app takes over
  static Player &P(Cpu &c) { return *static_cast<Player *>(c.owner); }
  static uint32_t A(Cpu &c, int i) { return uint32_t(c.r[i]); }
  static void Zero(Cpu &c) { c.r[3] = 0; }
  static void One(Cpu &c) { c.r[3] = 1; }
  static void Constants(Cpu &c, float (*to)[4], uint32_t most) {
    const uint32_t start = A(c, 4), data = A(c, 5), n = std::min(A(c, 6), 256u); for (uint32_t i = 0; i < n; ++i) if (start + i < most) for (int k = 0; k < 4; ++k) to[start + i][k] = c.GetF(data + (i * 4 + k) * 4);
    P(c).recorded_ = false; c.r[3] = 0;
  }
};

void Player::Install() {
  using C = Cpu; auto h = [&](uint32_t at, Hook f) { cpu.SetHook(at, f); };
  h(0x920AC290, [](C &c) { c.r[3] = kHeap; }); // the C library: its heap, memory, and the block of the thread
  h(0x920AADF8, [](C &c) { c.r[3] = Hooks::P(c).Alloc(Hooks::A(c, 5)); });
  h(0x920AB670, [](C &c) { Hooks::P(c).Free(Hooks::A(c, 5)); c.r[3] = 1; });
  h(0x920AD750, [](C &c) { c.r[3] = Hooks::P(c).thread_; });
  h(0x920A7F90, [](C &c) { c.r[3] = 1167; }); h(0x920A7F98, [](C &c) { c.r[3] = 1167; }); // no controllers
  h(0x920B3DC8, Hooks::One); // device and objects
  for (uint32_t a : {0x920B3E88u, 0x920C7DC8u, 0x920C7E80u, 0x920C83F0u, 0x920C82A8u, 0x920C8750u}) h(a, Hooks::Zero);
  h(0x920B6128, [](C &c) { auto &p = Hooks::P(c); const uint32_t w = Hooks::A(c, 3), t = Hooks::A(c, 4), o = p.New(kTexture, w, t, Hooks::A(c, 8)); p.Push(What::kCreate, p.IdOf(o), w, t, 0); c.r[3] = o; });
  h(0x920B6248, [](C &c) { auto &p = Hooks::P(c); const uint32_t w = Hooks::A(c, 3), t = Hooks::A(c, 4), o = p.New(kSurface, w, t); p.Push(What::kCreate, p.IdOf(o), w, t, 1); c.r[3] = o; });
  h(0x920BC728, [](C &c) { auto &p = Hooks::P(c); const uint32_t o = Hooks::A(c, 3); if (!p.IdOf(o)) { c.r[3] = 1; return; } c.Put32(o + 12, c.Get32(o + 12) + 1); c.r[3] = c.Get32(o + 12); });
  h(0x920BCCA8, [](C &c) { auto &p = Hooks::P(c); const uint32_t o = Hooks::A(c, 3), id = p.IdOf(o); if (!id || o == p.screen_) { c.r[3] = 0; return; }
    const uint32_t n = c.Get32(o + 12); c.Put32(o + 12, n ? n - 1 : 0);
    if (n == 1) { p.Push(What::kDestroy, id); for (uint32_t &t : p.state_.texture) if (t == id) t = 0, p.recorded_ = false; c.Put32(o, 0); }
    c.r[3] = n ? n - 1 : 0; });
  h(0x920B6100, [](C &c) { auto &p = Hooks::P(c); const uint32_t o = Hooks::A(c, 3), to = Hooks::A(c, 5); c.r[3] = 0; if (!p.IdOf(o)) return; const uint32_t w = c.Get32(o + 16), t = c.Get32(o + 20);
    if (!c.Get32(o + 24)) c.Put32(o + 24, p.Alloc(c.Get32(o + 28) & 0x100 ? ((w + 31) & ~31u) * ((t + 31) & ~31u) * 4 : w * t * 4)); c.Put32(to, w * 4); c.Put32(to + 4, c.Get32(o + 24)); });
  h(0x920B4BA8, [](C &c) { auto &p = Hooks::P(c); const uint32_t o = Hooks::A(c, 3); c.r[3] = 0; if (p.IdOf(o)) p.Unlock(o); });
  h(0x920C8548, [](C &c) { auto &p = Hooks::P(c); const uint32_t code = Hooks::A(c, 3); uint32_t n = code == kExtraShader ? 27 : ~0u; for (uint32_t i = 0; i < 27 && n == ~0u; ++i) if (c.Get32(kShaders + 4 * i) == code) n = i; c.r[3] = p.New(kPixel, 0, 0, n); }); // known by their number
  h(0x920C8658, [](C &c) { c.r[3] = Hooks::P(c).New(kVertexShader); }); h(0x920C8330, [](C &c) { c.r[3] = Hooks::P(c).New(kDeclaration); });
  h(0x920C7F38, [](C &c) { auto &p = Hooks::P(c); const uint32_t o = Hooks::A(c, 4); const int32_t n = p.IdOf(o) ? int32_t(c.Get32(o + 28)) : -1; if (n != p.state_.shader) p.state_.shader = n, p.recorded_ = false; c.r[3] = 0; });
  h(0x920C7B18, [](C &c) { Hooks::Constants(c, Hooks::P(c).state_.vs, 8); }); h(0x920C7C60, [](C &c) { Hooks::Constants(c, Hooks::P(c).state_.ps, 5); });
  h(0x920B65F0, [](C &c) { auto &p = Hooks::P(c); const uint32_t s = Hooks::A(c, 4), id = p.IdOf(Hooks::A(c, 5)); if (id && s < 3 && p.state_.texture[s] != id) p.state_.texture[s] = id, p.recorded_ = false; c.r[3] = 0; }); // none given: the last one stays, as on the console
  h(0x920B9578, [](C &c) { auto &p = Hooks::P(c); if (!Hooks::A(c, 4)) p.Push(What::kTarget, p.IdOf(Hooks::A(c, 5))); c.r[3] = 0; });
  h(0x920BA450, [](C &c) { if (c.r[6] & 15) Hooks::P(c).Push(What::kClear, Hooks::A(c, 7)); c.r[3] = 0; });
  h(0x920C1878, [](C &c) { auto &p = Hooks::P(c); if (const uint32_t id = p.IdOf(Hooks::A(c, 6))) p.Push(What::kResolve, id); c.r[3] = 0; });
  h(0x924253B0, [](C &c) { Hooks::P(c).Draw(); });
  for (uint32_t k = 0; k < 256; ++k) h(kSetters + 4 * k, [](C &c) { Hooks::P(c).Setter(); });
}

// MARK: short cuts. Three quarters of Neon's time went into a few small helpers that it calls some hundred thousand times for each picture. The app does the
// usual case of these itself, with the same result to the last bit (tools/compare neon does the check), and leaves the rare cases to the file's own code

#pragma clang fp contract(off)
struct Shorts {
  static constexpr uint32_t kState = 0x924A840C; // where the list of corners is kept
  enum : uint32_t { kList = 45408, kCorner = 45956, kColour = 45960, kPlace = 45964, kOn = 45968, kFlag = 45972, kSize = 45988, kEnd = 45992, kWide = 46000, kTwo = 46004, kMode = 46008, kBand = 46012, kPoint = 46140 };
  struct List { uint8_t *s; uint32_t mode, n; int32_t end; bool on; };
  static uint32_t G(const uint8_t *p) { uint32_t x; std::memcpy(&x, p, 4); return __builtin_bswap32(x); }
  static void P(uint8_t *p, uint32_t x) { x = __builtin_bswap32(x); std::memcpy(p, &x, 4); }
  static void F(uint8_t *p, float f) { uint32_t x; std::memcpy(&x, &f, 4); P(p, x); }
  static float L(const uint8_t *p) { const uint32_t x = G(p); float f; std::memcpy(&f, &x, 4); return f; }
  static List Open(Cpu &c) { uint8_t *s = c.At(c.Get32(kState) + 0x60000, 47000); return {s, G(s + kMode), G(s + kCorner), int32_t(G(s + kEnd)), G(s + kOn) != 0}; }
  static bool Room(const List &l, uint32_t n = 1) { return int32_t(l.n + n) <= l.end; }
  static void Corner(Cpu &c, const List &l, double x, double y, double z) { if (!l.on) return; uint8_t *p = c.At(G(l.s + kList) + l.n * 32, 12); F(p, float(x)), F(p + 4, float(y)), F(p + 8, float(z)); P(l.s + kCorner, l.n + 1); }
  static void Look(Cpu &c, const List &l, uint32_t rgba, float s0, float t0, float s1, float t1) { // its colour and its two places in the pictures
    const uint32_t at = G(l.s + kList), k = G(l.s + kColour), n = G(l.s + kPlace); P(c.At(at + k * 32, 32) + 12, rgba << 24 | rgba >> 8); P(l.s + kColour, k + 1);
    uint8_t *p = c.At(at + n * 32, 32); F(p + 16, s0), F(p + 20, t0), F(p + 24, s1), F(p + 28, t1); P(l.s + kFlag, 0); P(l.s + kPlace, n + 1);
  }
  static bool Plain(const List &l) { return l.mode > 2 && Room(l); }

  static uint32_t Add(Cpu &c, uint32_t) { const List l = Open(c); if (l.on && !Room(l)) return kNo; Corner(c, l, c.f[1], c.f[2], c.f[3]); return kDone; }
  // A point: a corner of the list, or (mode 0) a small square around it, or (1 and 2) every second one is the end of a line, which is a narrow band
  static uint32_t AddAny(Cpu &c, uint32_t) {
    const List l = Open(c); if (l.mode > 2) { if (!Room(l)) return kNo; Corner(c, l, c.f[1], c.f[2], c.f[3]); return kDone; }
    if (!l.on || !Room(l, 4)) return kNo;
    if (!l.mode) {
      const double size = L(l.s + kSize); const float nought = c.GetF(0x9200304C), one = c.GetF(0x92000C74), l0 = float(c.f[1] - size), r = float(size + c.f[1]), o = float(size + c.f[2]), u = float(c.f[2] - size), z = float(c.f[3]);
      const float x[4] = {l0, r, r, l0}, y[4] = {o, o, u, u}, s[4] = {nought, one, one, nought}, t0[4] = {nought, nought, one, one}; const uint32_t rgba = G(l.s + kPoint + 12);
      uint8_t *p = c.At(G(l.s + kList) + l.n * 32, 128); for (int k = 0; k < 4; ++k, p += 32) F(p, x[k]), F(p + 4, y[k]), F(p + 8, z), P(p + 12, rgba), F(p + 16, s[k]), F(p + 20, t0[k]), F(p + 24, s[k]), F(p + 28, t0[k]);
      P(l.s + kCorner, l.n + 4); return kDone;
    }
    const uint32_t which = G(l.s + kTwo), k = which & 1; uint8_t *p = l.s + kPoint + 32 * k; F(p, float(c.f[1])), F(p + 4, float(c.f[2])), F(p + 8, float(c.f[3])); P(l.s + kTwo, which + 1); if (!k) return kDone;
    Side(c, l.s + kPoint, p, l.s + kBand, L(l.s + kWide)); std::memcpy(c.At(G(l.s + kList) + l.n * 32, 128), l.s + kBand, 128); P(l.s + kCorner, l.n + 4);
    if (l.mode == 2) std::memcpy(l.s + kPoint, p, 32), P(l.s + kTwo, 1);
    return kDone;
  }
  static void Side(Cpu &c, const uint8_t *a, const uint8_t *b, uint8_t *to, double wide) { // four corners around the line from a to b
    const double dx = float(double(L(b)) - double(L(a))), dy = float(double(L(b + 4)) - double(L(a + 4))), in[3] = {-dy, dx, c.GetF(0x9200304C)}; float n[3]; Norm(in, n);
    const double w = float(wide * c.GetF(0x92003144)), x = float(n[0] * w), y = float(n[1] * w); const float nought = c.GetF(0x9200304C), one = c.GetF(0x92000C74), z = L(a + 8);
    const uint8_t *from[4] = {a, b, b, a}; const double sign[4] = {1, 1, -1, -1}; const float s[4] = {nought, nought, one, one};
    for (int k = 0; k < 4; ++k) { uint8_t *p = to + 32 * k; const uint8_t *q = from[k], *t = from[k ^ 1]; F(p, float(L(q) + sign[k] * x)), F(p + 4, float(L(q + 4) + sign[k] * y)), F(p + 8, z), std::memcpy(p + 12, q + 12, 4), F(p + 16, s[k]), F(p + 24, s[k]); std::memcpy(p + 20, t + 20, 4), std::memcpy(p + 28, t + 28, 4); }
  }
  static uint32_t Band(Cpu &c, uint32_t) { Side(c, c.At(uint32_t(c.r[3]), 32), c.At(uint32_t(c.r[4]), 32), c.At(uint32_t(c.r[5]), 128), c.f[1]); return kDone; }

  // The colour and the places of a corner one by one
  static uint32_t Colour(Cpu &c, uint32_t) { const List l = Open(c); if (!l.on) return kDone; if (l.mode < 3) return kNo; const uint32_t k = G(l.s + kColour), rgba = uint32_t(c.r[3]); P(c.At(G(l.s + kList) + k * 32, 32) + 12, rgba << 24 | rgba >> 8); P(l.s + kColour, k + 1); return kDone; }
  static uint32_t Place(Cpu &c, const List &l, double s, double t) {
    if (!l.on) return kDone; if (l.mode == 1 || l.mode == 2) return kNo; const uint32_t n = G(l.s + kPlace), k = G(l.s + kFlag); uint8_t *p = c.At(G(l.s + kList) + (n * 4 + k) * 8, 32); F(p + 16, float(s)), F(p + 20, float(t));
    if (k == 1) P(l.s + kFlag, 0), P(l.s + kPlace, n + 1); else P(l.s + kFlag, k + 1); return kDone;
  }
  static uint32_t PlaceAny(Cpu &c, uint32_t) { return Place(c, Open(c), c.f[1], c.f[2]); }
  static double Part(Cpu &c, uint32_t x) { return float(double(x & 0x7FF) * c.GetF(0x9207AB00)); }
  static uint32_t PlaceWhole(Cpu &c, uint32_t) { return Place(c, Open(c), Part(c, uint32_t(c.r[3])), Part(c, uint32_t(c.r[4]))); }
  static uint32_t H(const uint8_t *p) { return uint32_t(p[0]) << 8 | p[1]; }
  static uint32_t All(Cpu &c, double x, double y) { // colour, both places from a list of offsets, and the corner
    const List l = Open(c); if (!l.on || !Plain(l) || G(l.s + kFlag)) return kNo; const uint32_t a = uint32_t(c.r[7]), b = uint32_t(c.r[8]); const uint8_t *o = l.s + 44016; // as in 0x924AABF0
    Look(c, l, uint32_t(c.r[6]), float(Part(c, H(o) + a)), float(Part(c, H(o + 2) + b)), float(Part(c, H(o + 4) + a)), float(Part(c, H(o + 6) + b))); Corner(c, l, x, y, c.f[3]); return kDone;
  }
  static uint32_t AllOver(Cpu &c, uint32_t) { return All(c, c.f[1], c.f[2]); }
  static uint32_t AllAcross(Cpu &c, uint32_t) { return All(c, c.f[2], c.f[1]); }
  static uint32_t AddAll(Cpu &c, uint32_t) { const List l = Open(c); if (!Plain(l)) return kNo; Look(c, l, uint32_t(c.r[3]), float(c.f[1]), float(c.f[2]), float(c.f[3]), float(c.f[4])); Corner(c, l, c.f[5], c.f[6], c.f[7]); return kDone; }
  static uint32_t AddWhole(Cpu &c, uint32_t) { // places as whole numbers
    const List l = Open(c); if (!Plain(l)) return kNo; const double k = c.GetF(0x9207AB00); float x[4]; for (int i = 0; i < 4; ++i) x[i] = float(double(uint32_t(c.r[4 + i]) & 0x7FF) * k);
    Look(c, l, uint32_t(c.r[3]), x[0], x[1], x[2], x[3]); Corner(c, l, c.f[1], c.f[2], c.f[3]); return kDone;
  }
  static void Through(const float *m, const float v[3], float o[3]) { for (int k = 0; k < 3; ++k) { const float a = m[8 + k] * v[2] + m[12 + k], b = v[1] * m[4 + k] + a; o[k] = v[0] * m[k] + b; } } // a point through a matrix
  static uint32_t Turn(Cpu &c, uint32_t) {
    const uint8_t *q = c.At(uint32_t(c.r[3]), 64), *p = c.At(uint32_t(c.r[4]), 12); float m[16], v[3], o[3]; for (int k = 0; k < 16; ++k) m[k] = L(q + 4 * k); for (int k = 0; k < 3; ++k) v[k] = L(p + 4 * k);
    Through(m, v, o); uint8_t *to = c.At(uint32_t(c.r[5]), 12); for (int k = 0; k < 3; ++k) F(to + 4 * k, o[k]); return kDone;
  }
  static void Norm(const double in[3], float out[3]) { // to the length of one
    double l = float(__builtin_fma(in[2], in[2], double(float(__builtin_fma(in[0], in[0], double(float(in[1] * in[1]))))))); if (l != 0) l = float(1.0 / double(float(__builtin_sqrt(l)))); for (int k = 0; k < 3; ++k) out[k] = float(in[k] * l);
  }
  static uint32_t Unit(Cpu &c, uint32_t) { const uint8_t *v = c.At(uint32_t(c.r[3]), 12); const double in[3] = {L(v), L(v + 4), L(v + 8)}; float o[3]; Norm(in, o); uint8_t *to = c.At(uint32_t(c.r[4]), 12); for (int k = 0; k < 3; ++k) F(to + 4 * k, o[k]); return kDone; }
  static uint32_t Sum(Cpu &c, uint32_t) { const uint8_t *a = c.At(uint32_t(c.r[3]), 12), *b = c.At(uint32_t(c.r[4]), 12); uint8_t *to = c.At(uint32_t(c.r[5]), 12); for (int k = 0; k < 12; k += 4) F(to + k, L(a + k) + L(b + k)); return kDone; }
  static uint32_t Less(Cpu &c, uint32_t) { const uint8_t *a = c.At(uint32_t(c.r[3]), 12), *b = c.At(uint32_t(c.r[4]), 12); uint8_t *to = c.At(uint32_t(c.r[5]), 12); for (int k = 0; k < 12; k += 4) F(to + k, L(a + k) - L(b + k)); return kDone; }
  static uint32_t Times(Cpu &c, uint32_t) { const uint8_t *a = c.At(uint32_t(c.r[3]), 12); uint8_t *to = c.At(uint32_t(c.r[4]), 12); for (int k = 0; k < 12; k += 4) F(to + k, float(L(a + k) * c.f[1])); return kDone; }
  static uint32_t Whole(double x) { return x != x ? 0x80000000u : uint32_t(x >= 2147483647.0 ? INT32_MAX : x <= -2147483648.0 ? INT32_MIN : int32_t(x)); }
  static uint32_t Blend(Cpu &c, uint32_t) { // between two colours
    const uint32_t a = uint32_t(c.r[3]), b = uint32_t(c.r[4]); uint32_t o = 0; for (int k = 24; k >= 0; k -= 8) { const double x = a >> k & 255, y = b >> k & 255; o = o << 8 | Whole(float(__builtin_fma(y - x, c.f[1], x))); }
    c.r[3] = o; return kDone;
  }
  static uint32_t Product(Cpu &c, uint32_t) { // of two matrices
    const uint32_t to = uint32_t(c.r[5]); if (to & 15) return kNo; const uint8_t *p = c.At(uint32_t(c.r[3]), 64), *q = c.At(uint32_t(c.r[4]), 64); float a[4][4], b[4][4];
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) a[i][j] = L(p + 16 * i + 4 * j), b[j][i] = L(q + 16 * i + 4 * j);
    uint8_t *o = c.At(to, 64); for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) F(o + 16 * i + 4 * j, Dot(a[i], b[j])); return kDone;
  }
  static float Dot(const float *a, const float *b) { return (a[0] * b[0] + a[1] * b[1]) + (a[2] * b[2] + a[3] * b[3]); }
  static uint32_t Wave(Cpu &c, uint32_t) { // sine and cosine, in the terms that the console's library uses
    float k[6][4]; for (int i = 0; i < 6; ++i) for (int j = 0; j < 4; ++j) k[i][j] = c.GetF(0x92000A70 + 16 * i + 4 * j); // 0 to 2: the sine's, 3 to 5: the cosine's
    const double turn = c.GetF(0x92003784), part = c.GetF(0x92003780), pi = std::copysign(double(3.14159274101257324f), float(c.f[1])), n = double(int32_t(Whole(float(float(pi + c.f[1]) * part))));
    const float x = float(-__builtin_fma(float(n), turn, -c.f[1])), x2 = float(double(x) * x), x3 = float(double(x2) * x), v[4] = {c.GetF(0x92000C74), x, x2, x3}; float even[4], odd[4], e2[4], o2[4], e3[4], o3[4];
    for (int i = 0; i < 4; ++i) even[i] = v[i] * v[i]; for (int i = 0; i < 4; ++i) odd[i] = even[i] * x;
    const float up = even[3] * x2; for (int i = 0; i < 4; ++i) e2[i] = even[i] * up, o2[i] = odd[i] * up; for (int i = 0; i < 4; ++i) e3[i] = e2[i] * up, o3[i] = o2[i] * up;
    const float cosine = float(double(float(double(Dot(e3, k[5])) + Dot(e2, k[4]))) + Dot(even, k[3])), sine = float(double(float(double(Dot(o3, k[2])) + Dot(o2, k[1]))) + Dot(odd, k[0]));
    c.PutF(uint32_t(c.r[4]), cosine); c.PutF(uint32_t(c.r[3]), sine); return kDone;
  }

  // Whole loops, from their beginning in the middle of a function: they go on where the loop ends. What the code there still reads is as the loop leaves it
  static bool Even(const List &l) { return l.on && l.mode > 2 && G(l.s + kColour) == l.n && G(l.s + kPlace) == l.n; }
  static uint8_t *Four(uint8_t *p, const float at[3], uint32_t rgba, float s0, float t0, float s1, float t1) { F(p, at[0]), F(p + 4, at[1]), F(p + 8, at[2]); P(p + 12, rgba << 24 | rgba >> 8); F(p + 16, s0), F(p + 20, t0), F(p + 24, s1), F(p + 28, t1); return p + 32; }
  static void More(const List &l, uint32_t n) { P(l.s + kColour, l.n + n), P(l.s + kPlace, l.n + n), P(l.s + kCorner, l.n + n), P(l.s + kFlag, 0); }
  static uint32_t Net(Cpu &c, uint32_t) { // the points of a surface and which way they look
    uint32_t n = uint32_t(c.r[28]), a = uint32_t(c.r[27]), b = uint32_t(c.r[29]), to = uint32_t(c.r[30]); if (!n || n > 100000) return kNo;
    uint8_t *s = c.At(uint32_t(c.r[1]) + 80, 160); float m[16], p[3], t[3], q[3]; for (int k = 0; k < 16; ++k) m[k] = L(s + 96 + 4 * k); const double mid[3] = {L(s + 16), L(s + 20), L(s + 24)}; const float f31 = float(c.f[31]);
    auto way = [&](float x, float y, float z, float o[3]) { const float v[3] = {x, y, z}; float w[3]; Through(m, v, w); const double d[3] = {w[0], w[1], w[2]}; Norm(d, o); }; way(f31, f31, float(c.f[30]), q);
    for (; n; --n, a += 12, b += 12, to += 2340) {
      const float v[3] = {float(double(float(c.GetF(a) - c.f[29])) - c.f[27]), float(double(float(c.GetF(uint32_t(c.r[19]) + b) - c.f[28])) - c.f[26]), f31}; Through(m, v, p); for (int k = 0; k < 3; ++k) p[k] = float(p[k] + mid[k]);
      way(c.GetF(b - 4), c.GetF(b), f31, t); uint8_t *o = c.At(to - 24, 36); for (int k = 0; k < 3; ++k) F(o + 4 * k, p[k]), F(o + 12 + 4 * k, t[k]), F(o + 24 + 4 * k, q[k]);
    }
    for (int k = 0; k < 3; ++k) F(s + 4 * k, p[k]), F(s + 48 + 4 * k, t[k]), F(s + 32 + 4 * k, q[k]);
    c.r[27] = a; c.r[28] = 0; c.r[29] = b; c.r[30] = to; return 0x92446518;
  }
  static uint32_t Strip(Cpu &c, uint32_t) { // a strip of that surface
    const List l = Open(c); uint32_t i = uint32_t(c.r[27]), n = 0, a = uint32_t(c.r[29]), b = uint32_t(c.r[30]); if (!Even(l) || i >= 1024 || i & 15 || int32_t(c.r[14]) >= 31 || !Room(l, (1024 - i) / 4)) return kNo;
    uint8_t *s = c.At(uint32_t(c.r[1]) + 96, 32), *p = c.At(G(l.s + kList) + l.n * 32, (1024 - i) * 8); const double by = c.f[23]; double at = c.f[31], last = c.f[28], before = c.f[26];
    const float t0 = float(c.f[30]), t1 = float(c.f[29]), u0 = float(c.f[30] + c.f[27]), u1 = float(c.f[29] + c.f[27]); const uint64_t one = c.r[20] | 0xFFFF0000, two = c.r[19] | 0xFFFF0000;
    float old[3] = {L(s + 16), L(s + 20), float(before)}, now[3];
    for (; i < 1024; i += 16, a += 2340, b += 2340) {
      for (int k = 0; k < 3; ++k) now[k] = c.GetF(a + 4 * k);
      if (i) {
        last = float(at - by); const uint8_t *q = c.At(b - 4, 2352); const float x[3] = {L(q), L(q + 4), L(q + 8)}, y[3] = {L(q + 2340), L(q + 2344), L(q + 2348)}; const float f = float(last), g = float(at);
        p = Four(p, x, uint32_t(one), f, t0, f, t1); p = Four(p, old, uint32_t(two), f, u0, f, u1); p = Four(p, now, uint32_t(two), g, u0, g, u1); p = Four(p, y, uint32_t(one), g, t0, g, t1); n += 4;
      }
      at = float(at + by); if (i + 16 < 1024) before = now[2]; for (int k = 0; k < 3; ++k) old[k] = now[k];
    }
    for (int k = 0; k < 3; ++k) { F(s + 4 * k, now[k]), F(s + 16 + 4 * k, now[k]); c.r[23 - k] = G(s + 4 * k); }
    if (n) { More(l, n); c.f[28] = last; c.f[25] = u1; c.f[24] = u0; c.r[26] = one; c.r[25] = two; } c.f[31] = at; c.f[26] = before; c.r[27] = i; c.r[29] = a; c.r[30] = b; c.cr[6] = 2; return 0x924468DC;
  }
  static uint32_t Mirror(Cpu &c, uint32_t) { // a shape in up to eight quarters of the picture
    const List l = Open(c); uint32_t i = uint32_t(c.r[29]), bit = uint32_t(c.r[18]), n = 0; if (!Even(l) || i > 28 || i & 3 || !Room(l, 32)) return kNo;
    const uint8_t *s = c.At(uint32_t(c.r[1]) + 80, 96); const uint32_t mask = G(s + 16), table = G(s + 20), rgba = uint32_t(c.r[21]); const uint8_t *t = c.At(table, 96); uint8_t *p = c.At(G(l.s + kList) + l.n * 32, 1024); float at[4][3], uv[4][4];
    if (mask) for (uint32_t k = 0; k < 4; ++k) {
      const uint32_t a = G(t + 64 + 4 * k) + G(s + 8), b = G(t + 80 + 4 * k) + G(s + 4); const uint8_t *q = c.At(c.Get32(a * 40 + uint32_t(c.r[28])) + b * 24, 12); for (int j = 0; j < 3; ++j) at[k][j] = L(q + 4 * j);
      for (int j = 0; j < 4; ++j) uv[k][j] = float(Part(c, H(s + 80 - 8 * j + 2 * k)));
    }
    for (; i < 32; i += 4, bit <<= 1) if (bit & mask) {
      const double w = L(t + i), h = L(t + 32 + i); const bool turned = i > 12, back = uint32_t(c.r[24]) & mask; for (int k = 0; k < 4; ++k) { const float x[3] = {float(at[k][turned] * w), float(at[k][!turned] * h), back ? -at[k][2] : at[k][2]}; p = Four(p, x, rgba, uv[k][0], uv[k][1], uv[k][2], uv[k][3]); }
      if (!n) c.r[25] = G(s + 32), c.r[7] = G(s + 36), c.r[23] = G(s + 40), c.r[22] = G(s + 12); n += 4;
    }
    if (n) More(l, n); c.r[29] = 32; c.r[18] = bit; c.cr[6] = 2; return 0x9243C4E4;
  }
  static uint32_t Facet(Cpu &c, uint32_t at) { // a face of a solid, with three corners or four
    const uint32_t n = at == 0x9244CEF8 ? 4 : 3; const List l = Open(c); if (!Even(l) || !Room(l, n) || c.f[21] != c.f[22]) return kNo;
    const uint8_t *q = c.At(uint32_t(c.r[27]), 16), *order = c.At(G(q + 4) + uint32_t(c.r[25]), 16), *uv = c.At(uint32_t(c.r[24]) + G(q + 12), 32); uint8_t *p = c.At(G(l.s + kList) + l.n * 32, 128); float mid[3], x[3];
    const float s[4] = {L(uv), L(uv + 8), c.GetF(uint32_t(c.r[23]) + G(q + 12)), L(uv + 24)}, t[4] = {L(uv + 4), L(uv + 12), L(uv + 20), L(uv + 28)};
    for (uint32_t k = 0; k < n; ++k) {
      const uint32_t from = G(order + 4 * k) * 28 + G(q); const uint8_t *v = c.At(from, 28); if (!k) { c.r[30] = from; for (int j = 0; j < 3; ++j) mid[j] = float(L(v + 4 * j) * c.f[19]); } for (int j = 0; j < 3; ++j) x[j] = mid[j] + L(v + 4 * j);
      auto part = [&](double y) { return Whole(float(y * c.f[31])); }; const uint32_t rgba = ((part(L(v + 12)) << 8 | part(L(v + 16))) << 8 | uint32_t(c.r[26])) << 8 | part(float(L(v + 24) * c.f[30])); p = Four(p, x, rgba, s[k], t[k], s[k], t[k]);
    }
    More(l, n); c.f[29] = s[2]; c.r[29] = 0; c.r[31] = uint32_t(c.r[1]) + 192 + 12 * n; if (n == 3) { c.f[28] = s[1], c.f[27] = t[1], c.f[26] = t[2]; return 0x9244CEE8; }
    c.f[28] = s[3], c.f[27] = s[1], c.f[26] = t[1], c.f[25] = t[2], c.f[24] = t[3]; return 0x9244D2D0;
  }
  static uint32_t Camera(Cpu &c, uint32_t) { // two matrices become one, before they go to the graphics chip
    const uint32_t from = c.Get32(kState); uint8_t *s = c.At(uint32_t(c.r[1]) + 80, 192); const uint8_t *one = c.At(from + 0x70000 - 17888, 64), *two = c.At((c.Get32(from + 0x60000 + 47712) << 6) + from + 0x70000 - 18528, 64); float a[4][4], e[4][4];
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) a[j][i] = L(one + 16 * i + 4 * j), e[i][j] = L(two + 16 * i + 4 * j);
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) { const float x = Dot(e[j], a[i]); F(s + 16 * i + 4 * j, x), F(s + 128 + 16 * i + 4 * j, x); }
    std::memcpy(s + 64, c.At(from + 0x70000 - 19264, 32), 32); std::memcpy(s + 96, c.At(from + 0x70000 - 19232, 32), 32); c.r[11] = from; return 0x924499E4;
  }
  static uint32_t Flecks(Cpu &c, uint32_t at) { // a cloud of sparks, one step on; a new cloud goes a thousand steps at once. A spark that begins is left to the file's own code
    const uint32_t from = c.Get32(uint32_t(c.r[31]) - 31732), was = uint32_t(c.r[21]); const float low = c.GetF(from + uint32_t(c.r[26])), high = c.GetF(from + uint32_t(c.r[27])), in = float(c.f[30]), out = float(c.f[31]), none = float(c.f[29]), wide = float(c.f[28]);
    const int32_t n = int32_t(c.Get32(from + uint32_t(c.r[28]))), fade = int32_t(c.Get32(uint32_t(c.r[30]) + 864)); const bool room = int32_t(c.Get32(uint32_t(c.r[25]))) < 0 && int32_t(c.r[23]) < int32_t(c.r[22]);
    int32_t i = int32_t(c.r[24]); uint32_t p = uint32_t(c.r[29]); if (i < 0 || n <= i || n > 100000) return kNo; bool begun = at == 0x92440F1C; // this one has just been looked at
    for (; i < n; ++i, p += 68, begun = false) {
      uint8_t *q = c.At(p - 12, 68); const int32_t life = int32_t(G(q + 48)); if (life < 0) { if (begun || !room) continue; c.r[24] = uint32_t(i), c.r[29] = p; return 0x92440F0C; }
      for (int k = 0; k < 24; k += 4) F(q + k, L(q + k) + L(q + 12 + k));
      const float z = L(q + 8), v = L(q + 20) * wide; if (z > high) P(q + 48, was); if (z < low) P(q + 48, was); F(q + 60, L(q + 64) + L(q + 60)); if (v == none) continue;
      const bool on = v > none; float w; if (z < (on ? low + v : low - v)) w = z - low; else if (z > (on ? high - v : high + v)) w = high - z; else { w = L(q + 56); goto same; }
      w = w / v; w = w * (on ? out : in); F(q + 56, w);
      same: P(q + 52, (G(q + 52) & 0xFFFFFF00) | (uint32_t(int32_t(Whole(w) * uint32_t(fade)) >> 8) & 0xFF));
    }
    c.r[24] = uint32_t(i), c.r[29] = p; return 0x92441050;
  }
  static void Copy(Cpu &c, uint32_t to, uint32_t from, uint32_t n) { std::memmove(c.At(to, n), c.At(from, n), n); }
  static uint32_t Copies(Cpu &c, uint32_t at) { // the corners of a solid once more, turned (and in the second loop also mirrored)
    const uint32_t s = uint32_t(c.r[1]), a = uint32_t(c.r[30]), b = uint32_t(c.r[31]), corners = c.Get32(b), order = c.Get32(b + 4), kinds = c.Get32(b + 8), places = c.Get32(b + 12), places0 = c.Get32(a + 12), kinds0 = c.Get32(a + 8); float m[16], v[3], o[3]; const uint8_t *q = c.At(s + 240, 64); for (int k = 0; k < 16; ++k) m[k] = L(q + 4 * k);
    auto turn = [&] { uint8_t *p = c.At(s + 88, 12); for (int k = 0; k < 3; ++k) v[k] = L(p + 4 * k); Through(m, v, o); for (int k = 0; k < 3; ++k) F(p + 4 * k, o[k]); };
    uint32_t r24 = uint32_t(c.r[24]), r25 = uint32_t(c.r[25]), r26 = uint32_t(c.r[26]), r27 = uint32_t(c.r[27]), r28 = uint32_t(c.r[28]), r29 = uint32_t(c.r[29]);
    if (at == 0x9244D5E8) {
      if (!r27 || r27 > 100000) return kNo; float f31 = float(c.f[31]); const float by = float(c.f[29]);
      for (; r27; --r27) { turn(); const uint32_t to = corners + r29; Copy(c, to, s + 88, 12); Copy(c, to + 12, s + 160, 16); c.PutF(to + 24, c.GetF(to + 24) * f31); f31 = f31 + by; c.Put32(order + r25, r26); r25 += uint32_t(c.r[20]); r26 += uint32_t(c.r[23]);
        Copy(c, places + r28, places0 + uint32_t(c.r[22]), 8); r28 += uint32_t(c.r[21]); r29 += uint32_t(c.r[19]); Copy(c, kinds + r24, kinds0 + uint32_t(c.r[17]), 4); r24 += 4; }
      c.f[31] = f31; c.r[24] = r24, c.r[25] = r25, c.r[26] = r26, c.r[27] = 0, c.r[28] = r28, c.r[29] = r29; return 0x9244D6C0;
    }
    const int32_t n = int32_t(c.Get32(s + 136 + c.Get32(kinds0 + uint32_t(c.r[23])) * 4)); const uint32_t all = c.Get32(a), list = c.Get32(a + 4), how = uint32_t(c.r[21]); uint32_t k = uint32_t(c.r[18]); if (int32_t(r24) >= n || n > 100000) return kNo;
    for (; int32_t(r24) < n; ++r24, ++k, r29 += 4, r28 += 28, r25 += 4, r27 += 8, r26 += 8) {
      const uint32_t one = all + c.Get32(list + r29) * 28; Copy(c, s + 88, one, 12); Copy(c, s + 160, one + 12, 16); turn(); float x = o[0], y = o[1];
      switch (how) { case 2: x = -o[0]; break; case 4: x = -o[0], y = -o[1]; break; case 8: y = -o[1]; break; case 16: x = o[1], y = o[0]; break; case 32: x = -o[1], y = -o[1]; break; case 64: x = -o[1], y = o[1]; break; case 128: x = o[1], y = -o[1]; break; }
      const uint32_t to = corners + r28; c.PutF(to, x), c.PutF(to + 4, y), c.PutF(to + 8, o[2]); Copy(c, to + 12, s + 160, 16); c.Put32(order + r25, k); Copy(c, places + r27, places0 + r26, 8);
    }
    c.r[18] = k, c.r[25] = r25, c.r[26] = r26, c.r[27] = r27, c.r[28] = r28, c.r[29] = r29; return 0x9244D99C;
  }
  static uint32_t Where(uint32_t x, uint32_t y, uint32_t wide, uint32_t size) { // of a pixel in a picture, in the order in which the console keeps them; in pixels
    const uint32_t log = 31 - uint32_t(__builtin_clz(size | 1)); const uint32_t block = ((wide + 31) >> 5) * (y >> 5) + (x >> 5), in = (((y << 2) & 24) + (x & 7)) << log, far = ((y << 1) & ~15u) + x;
    const uint32_t at = (block << (log + 7)) + ((((y << 3) & 8) + (in & ~15u)) << 1) + ((y & 8) << (log + 3)) + (in & 15); return (((((((y << 4) & 256) + (at & ~511u)) << 1) + (at & 448)) << 2) + ((far << 3) & 192) + (at & 63)) >> log;
  }
  static uint32_t Tile(Cpu &c, uint32_t) { if (!uint32_t(c.r[6])) return kNo; c.r[3] = Where(uint32_t(c.r[3]), uint32_t(c.r[4]), uint32_t(c.r[5]), uint32_t(c.r[6])); return kDone; }
  static uint32_t Darker(uint32_t rgba, uint32_t k) { if (!k) return 0; const uint32_t x = rgba >> 8; return ((((x & 0xFFFF00) * k) & 0xFFFF00FF) | ((x & 0xFF) * k)) & 0xFFFFFF00 | ((rgba & 0xFF) * k) >> 8 | k << 24; }
  static uint32_t Shade(Cpu &c, uint32_t) { c.r[3] = Darker(uint32_t(c.r[3]), uint32_t(c.r[4])); return kDone; }
  static uint32_t Stamp(Cpu &c, uint32_t at) { // a row of a small picture, in one colour, into a larger one: added to what is there, or the lighter of both
    const uint32_t s = uint32_t(c.r[31]), n = c.Get32(s + 4), left = c.Get32(s + 28), round = c.Get32(s + 44), strong = c.Get32(s + 56), from = uint32_t(c.r[24]), to = uint32_t(c.r[25]), rgba = uint32_t(c.r[23]), y = uint32_t(c.r[27]), row = uint32_t(c.r[26]); uint32_t x = uint32_t(c.r[30]); if (n > 4096 || x >= n) return kNo; const bool add = at == 0x92447B8C;
    for (; x < n; ++x) {
      const uint32_t p = Darker(rgba, ((c.Get32(from + Where(y, x, 64, 4) * 4) >> 24) * strong) >> 8), o = to + Where(row, (left + x) & round, 64, 4) * 4, q = c.Get32(o); const uint8x8_t a = vcreate_u8(p), b = vcreate_u8(q);
      c.Put32(o, uint32_t(vget_lane_u64(vreinterpret_u64_u8(add ? vqadd_u8(a, b) : vmax_u8(a, b)), 0)));
    }
    c.r[30] = x; return add ? 0x92447C48 : 0x92447B48;
  }
  static void P64(uint8_t *p, uint64_t x) { x = __builtin_bswap64(x); std::memcpy(p, &x, 8); }
  static uint64_t G64(const uint8_t *p) { uint64_t x; std::memcpy(&x, p, 8); return __builtin_bswap64(x); }
  // what every function of the console does first and last: keep the registers from n to 31, and take them back
  static constexpr uint32_t kKeep = 0x920AC420, kBack = 0x920AC470, kKeepF = 0x923F7470, kBackF = 0x923F74BC;
  static uint32_t Keep(Cpu &c, uint32_t at) { const uint32_t n = 14 + (at - kKeep) / 4; uint8_t *p = c.At(uint32_t(c.r[1]) - 152, 152); for (uint32_t k = n; k < 32; ++k) P64(p + (k - 14) * 8, c.r[k]); P(p + 144, uint32_t(c.r[12])); return kDone; }
  static uint32_t Back(Cpu &c, uint32_t at) { const uint32_t n = 14 + (at - kBack) / 4; const uint8_t *p = c.At(uint32_t(c.r[1]) - 152, 152); for (uint32_t k = n; k < 32; ++k) c.r[k] = G64(p + (k - 14) * 8); c.lr = c.r[12] = G(p + 144); return kDone; }
  static uint32_t KeepF(Cpu &c, uint32_t at) { const uint32_t n = 14 + (at - kKeepF) / 4; uint8_t *p = c.At(uint32_t(c.r[12]) - 144, 144); for (uint32_t k = n; k < 32; ++k) P64(p + (k - 14) * 8, c.fu[k]); return kDone; }
  static uint32_t BackF(Cpu &c, uint32_t at) { const uint32_t n = 14 + (at - kBackF) / 4; const uint8_t *p = c.At(uint32_t(c.r[12]) - 144, 144); for (uint32_t k = n; k < 32; ++k) c.fu[k] = G64(p + (k - 14) * 8); return kDone; }
};

void Player::Quicker() {
  cpu.SetShort(0x92449E38, Shorts::Add); cpu.SetShort(0x9244A088, Shorts::AddAny); cpu.SetShort(0x9244AB90, Shorts::AddAll); cpu.SetShort(0x9244A9B8, Shorts::AddWhole);
  cpu.SetShort(0x9244BAD0, Shorts::Turn); cpu.SetShort(0x9243FAA0, Shorts::Unit); cpu.SetShort(0x92449698, Shorts::Band);
  cpu.SetShort(0x9244A750, Shorts::Colour); cpu.SetShort(0x9244A830, Shorts::PlaceAny); cpu.SetShort(0x9244A940, Shorts::PlaceWhole); cpu.SetShort(0x9243CB60, Shorts::AllOver); cpu.SetShort(0x9243CC28, Shorts::AllAcross);
  cpu.SetShort(0x9243FB98, Shorts::Sum); cpu.SetShort(0x9243FB38, Shorts::Less); cpu.SetShort(0x9243FB70, Shorts::Times); cpu.SetShort(0x9243FC38, Shorts::Blend); cpu.SetShort(0x920FD690, Shorts::Wave); cpu.SetShort(0x9244B780, Shorts::Product);
  cpu.SetShort(0x924463F8, Shorts::Net); cpu.SetShort(0x924467EC, Shorts::Strip); cpu.SetShort(0x9243C3FC, Shorts::Mirror); cpu.SetShort(0x9244CBA4, Shorts::Facet); cpu.SetShort(0x9244CEF8, Shorts::Facet); cpu.SetShort(0x92449814, Shorts::Camera);
  cpu.SetShort(0x92440EEC, Shorts::Flecks); cpu.SetShort(0x92440F1C, Shorts::Flecks); cpu.SetShort(0x9244D5E8, Shorts::Copies); cpu.SetShort(0x9244D7C8, Shorts::Copies);
  cpu.SetShort(0x92447488, Shorts::Tile); cpu.SetShort(0x924479E8, Shorts::Shade); cpu.SetShort(0x92447A90, Shorts::Stamp); cpu.SetShort(0x92447B8C, Shorts::Stamp);
  for (uint32_t k = 0; k < 18; ++k) cpu.SetShort(Shorts::kKeep + 4 * k, Shorts::Keep), cpu.SetShort(Shorts::kBack + 4 * k, Shorts::Back), cpu.SetShort(Shorts::kKeepF + 4 * k, Shorts::KeepF), cpu.SetShort(Shorts::kBackF + 4 * k, Shorts::BackF);
}

// MARK: Neon

bool Player::Find(const char *name, uint32_t &data, uint32_t &size) { // in the archive of the dashboard's "neon" part
  if (std::memcmp(cpu.At(kResource, 4), "XUIZ", 4)) return false;
  const uint32_t n = cpu.Get16(kResource + 0x14); uint32_t p = kResource + 0x16, off = 0; bool any = false;
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t s = cpu.Get32(p), o = cpu.Get32(p + 4), len = *cpu.At(p + 8); bool same = std::strlen(name) == len;
    for (uint32_t c = 0; same && c < len; ++c) same = cpu.Get16(p + 9 + c * 2) == uint8_t(name[c]);
    if (same) size = s, off = o, any = true;
    p += 9 + len * 2;
  }
  data = p + off; return any && data + size <= kResourceEnd;
}

Player::Player(const std::vector<uint8_t> &kept, const Jpeg &jpeg, bool quick) {
  auto word = [&](size_t i) { uint32_t x = 0; if (i + 4 <= kept.size()) std::memcpy(&x, &kept[i], 4); return x; }; // pieces: address, length, bytes
  for (size_t i = 0; i + 8 <= kept.size();) { const uint32_t at = word(i), n = word(i + 4); if (at < kImage || n > kImageSize || at - kImage > kImageSize - n || i + 8 + n > kept.size()) throw Fault("Neon: the kept file is damaged"); std::memcpy(cpu.At(at, n), &kept[i + 8], n); i += 8 + n; }
  cpu.owner = this; top_ = kHeap; Install(); if (quick) Quicker();
  cpu.r[1] = kImage - 0x100; cpu.r[13] = kLow; cpu.Put32(kLow + 256, kThread); cpu.Put32(kThread + 332, 1);
  thread_ = Alloc(204); cpu.Put32(thread_, 1); cpu.Put32(thread_ + 4, ~0u); cpu.Put32(thread_ + 20, 1); cpu.Put32(thread_ + 92, 0x92456908);
  const uint32_t device = Alloc(1024); for (uint32_t k = 0; k < 256; ++k) cpu.Put32(device + 4 * k, kSetters + 4 * k);
  screen_ = New(kSurface, kWide, kHigh720); cpu.Put32(screen_ + 4, kScreen);
  uint32_t data = 0, size = 0; const uint32_t room = Alloc(256), textures = room + 16; audio_ = room + 128;
  if (Find("yak1.jpg", data, size)) {
    std::vector<uint8_t> px; int w = 0, h = 0;
    if (jpeg && jpeg(cpu.At(data, size), size, px, w, h)) {
      const uint32_t t = cpu.Call(0x920B6128, {uint32_t(w), uint32_t(h), 1, 1, 0, 0x18280086, 0, 3}), bits = Alloc(uint32_t(w * h * 4)); if (!bits) throw Fault("Neon: its memory is full");
      cpu.Put32(t + 24, bits); uint8_t *to = cpu.At(bits, uint32_t(w * h * 4)); for (int i = 0; i < w * h; ++i) to[i * 4] = px[i * 4 + 3], to[i * 4 + 1] = px[i * 4], to[i * 4 + 2] = px[i * 4 + 1], to[i * 4 + 3] = px[i * 4 + 2];
      Unlock(t); cpu.Put32(textures, t);
    }
  }
  if (!Find("modules.ox", data, size)) throw Fault("Neon: its presets are missing");
  if (int32_t(cpu.Call(0x9243ACD8, {room, data, size, 2, textures})) < 0) throw Fault("Neon: its presets could not be read");
  const uint32_t state = cpu.Get32(room); pads_ = Alloc(0x334);
  cpu.f[1] = double(float(kWide) / float(kHigh720));
  if (int32_t(cpu.Call(0x9243A5C8, {state, device, uint32_t(kWide), uint32_t(kHigh720), 0, screen_, 1})) < 0) throw Fault("Neon: it did not start");
  count_ = int(cpu.Call(0x92439608));
}

void Player::Next(const float bands[20], Frame &out) {
  cpu.calls = 0;
  if (number_ && wanted_ >= 0) { cpu.Call(0x924393F8, {uint32_t(wanted_)}); wanted_ = -1; } // it counts its presets with the first picture
  for (int i = 0; i < 24; ++i) cpu.PutF(audio_ + i * 4, i < 20 ? bands[i] : 0);
  cpu.Call(0x9243A9F8, {pads_}); cpu.Call(0x9243AA20, {audio_}); cpu.Call(0x9243AA68, {number_}); cpu.Call(0x9243A998, {0});
  if (!number_++) count_ = int(cpu.Call(0x92439608));
  std::swap(out, frame_); frame_.Clear(); recorded_ = false;
}

// MARK: what the app keeps of the user's file

// Neon's code and the few functions of the C library it calls, their constants (in whole pages: those that any of the hundred presets reads), the variables, and
// the part of the dashboard named "neon" with its presets and one picture. From 0x92000000: where, and how many bytes. Only places and lengths, nothing of the file
static const uint32_t kPieces[][2] = {
  {0x0, 0x1000}, {0x2000, 0x6000}, {0x17000, 0x1000}, {0x1B000, 0x1000}, {0x29000, 0x1000}, {0x36000, 0x1000}, {0x5E000, 0x2000}, {0x61000, 0x1000}, {0x68000, 0x2000}, {0x6F000, 0x1000},
  {0x79000, 0x3000}, {0x7D000, 0x4000}, {0x82000, 0xE000}, {0xAC2A0, 0x390}, {0xAC740, 0x4C8}, {0xAD460, 0x50}, {0xAD7F0, 0x40}, {0xADB20, 0x230}, {0xFD690, 0x170}, {0xFE2E0, 0x1A0},
  {0x2F3FE8, 0x8}, {0x3F1C70, 0x8}, {0x3F3B40, 0x40}, {0x3F55B0, 0x80}, {0x3F5DC0, 0x10}, {0x3F6BE0, 0x10}, {0x3F7470, 0x98}, {0x3F7ED0, 0x108}, {0x3FA430, 0x1B8}, {0x3FB018, 0x78},
  {0x3FC2C8, 0xE3C}, {0x3FE1E0, 0x50}, {0x403770, 0xB0}, {0x436E28, 0x1A0D8}, {0x452610, 0x398}, {0x456000, 0x5A000}, {0x4E0680, 0x5C6E4},
};

std::string Player::Keep(const std::vector<uint8_t> &x, std::vector<uint8_t> &kept) {
  auto b32 = [&](size_t o) { return o + 4 <= x.size() ? uint32_t(x[o]) << 24 | uint32_t(x[o + 1]) << 16 | uint32_t(x[o + 2]) << 8 | x[o + 3] : 0u; };
  if (x.size() < 0x1000 || std::memcmp(x.data(), "XEX2", 4)) return "it is not a program of the Xbox 360";
  uint32_t format = 0; for (uint32_t i = 0; i < std::min(b32(0x14), 64u); ++i) if (b32(0x18 + i * 8) == 0x3FF) format = b32(0x1C + i * 8);
  std::vector<uint8_t> image(kImageSize); size_t from = b32(8), to = 0;
  if (!format || b32(format + 4) != 1) return "it is packed or encrypted: only the plain dash.xex can be read"; // not encrypted, simple runs of bytes and zeros
  for (uint32_t r = 0; r < std::min((b32(format) - 8) / 8, 4096u); ++r) {
    const uint32_t n = b32(format + 8 + r * 8), z = b32(format + 12 + r * 8); if (from + n > x.size() || to + n > image.size()) break;
    std::memcpy(&image[to], &x[from], n); from += n; to += size_t(n) + z; if (to > image.size()) to = image.size();
  }
  // Another version of the dashboard has everything in other places: this one's pieces have to be the known ones
  uint64_t sum = 0xCBF29CE484222325ull; kept.clear();
  for (auto &p : kPieces) {
    const uint32_t head[2] = {kImage + p[0], p[1]}; const auto *h = reinterpret_cast<const uint8_t *>(head); kept.insert(kept.end(), h, h + 8); kept.insert(kept.end(), image.begin() + p[0], image.begin() + p[0] + p[1]);
    for (uint32_t i = 0; i < p[1]; ++i) sum = (sum ^ image[p[0] + i]) * 0x100000001B3ull;
  }
  if (sum != 0xF8BF87E7E23A95C8ull) { kept.clear(); return "it is not the dashboard 2.0.1888.0"; }
  return "";
}

// MARK: the levels of the sound. Twenty bands from 50 Hz to 16 kHz, each against its own loudest of late (Lightsynth's neon/src/audio)

Ears::Ears() { for (int i = 0; i < kSize; ++i) window_[i] = 0.5f - 0.5f * std::cos(2 * float(M_PI) * float(i) / float(kSize - 1)); for (float &p : peak_) p = -60; }
void Ears::Hear(const float *stereo, size_t n) { for (size_t i = 0; i < n; ++i) { ring_[at_] = (stereo[i * 2] + stereo[i * 2 + 1]) / 2; at_ = (at_ + 1) % kSize; } }
void Ears::Bands(float out[20]) { // each sixtieth of a second
  std::vector<std::complex<float>> a(kSize); double power = 0;
  for (int i = 0; i < kSize; ++i) { const float s = ring_[(at_ + i) % kSize]; power += double(s) * s; a[i] = s * window_[i]; }
  for (int i = 1, j = 0; i < kSize; ++i) { int bit = kSize >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
  for (int len = 2; len <= kSize; len <<= 1) {
    const std::complex<float> step = std::polar(1.f, -2 * float(M_PI) / float(len));
    for (int i = 0; i < kSize; i += len) { std::complex<float> w = 1; for (int k = 0; k < len / 2; ++k) { const auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= step; } }
  }
  const bool silent = std::sqrt(power / kSize) < 1e-4; float db[20], loudest = -200; const float fall = std::exp(-1 / 60.f / 0.12f);
  for (int b = 0; b < 20; ++b) {
    const int lo = std::max(1, int(50 * std::pow(320.0, b / 20.0) * kSize / 48000)), hi = std::max(lo + 1, int(50 * std::pow(320.0, (b + 1) / 20.0) * kSize / 48000));
    double p = 0; for (int k = lo; k < hi; ++k) p += std::norm(a[k]);
    db[b] = float(10 * std::log10(p / (hi - lo) + 1e-12)); peak_[b] = std::max(db[b], peak_[b] - 6 / 60.f); loudest = std::max(loudest, peak_[b]);
  }
  for (int b = 0; b < 20; ++b) { // up at once, down slowly; a faint band stays faint
    const float want = silent ? 0 : std::clamp((db[b] - (std::max(peak_[b], loudest - 24) - 30)) / 30, 0.f, 1.f); level_[b] = want >= level_[b] ? want : want + (level_[b] - want) * fall; out[b] = level_[b];
  }
}

}  // namespace neon
