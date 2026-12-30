// neon_play - Neon, the light synth of the Xbox 360's dashboard: its own code out of the user's file runs in neon_cpu, and what it draws becomes a list of
// commands for the graphics chip (neon_metal). After Lightsynth's neon/src/nd3d and native_driver (MIT-0).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "neon_cpu.h"

namespace neon {

struct Vertex { float x, y, z; uint32_t argb; float s0, t0, s1, t1; };
struct Sampler { uint8_t u = 0, v = 0, filter = 1, pad = 0; };
struct DrawState {
  float vs[8][4] = {}, ps[5][4] = {}; int32_t shader = -1; uint32_t texture[3] = {}; Sampler sampler[3]; bool blend = true; uint8_t src = 1, dst = 1, cull = 0;
};
enum class What : uint32_t { kCreate, kDestroy, kUpload, kTarget, kClear, kResolve, kDraw };
struct Cmd { What op; uint32_t a = 0, b = 0, c = 0, d = 0; };
template <class T> struct Unset : std::allocator<T> { template <class U> struct rebind { using other = Unset<U>; }; template <class U> void construct(U *) {} template <class U, class... A> void construct(U *p, A &&...a) { ::new (p) U(std::forward<A>(a)...); } }; // resize() leaves what is new as it is: it is filled right after
struct Frame {
  std::vector<Cmd> cmds; std::vector<Vertex, Unset<Vertex>> vertices; std::vector<DrawState> states; std::vector<uint8_t> texels;
  void Clear() { cmds.clear(), vertices.clear(), states.clear(), texels.clear(); }
};
constexpr uint32_t kScreen = 1; constexpr int kWide = 1280, kHigh720 = 720;

// Pictures in the file are JPEG: the app reads them with the system's own reader
using Jpeg = std::function<bool(const uint8_t *data, size_t size, std::vector<uint8_t> &rgba, int &w, int &h)>;

class Player {
 public:
  Player(const std::vector<uint8_t> &kept, const Jpeg &jpeg, bool quick = true);  // quick: with the short cuts. Throws Fault
  int Count() const { return count_; }
  void Select(int n) { wanted_ = n; }
  // The next picture, a sixtieth of a second after the last one; 20 levels from 0 to 1, low sounds first. Throws Fault when something is wrong with it
  void Next(const float bands[20], Frame &out);
  Cpu cpu;
  // What the app keeps of dash.xex: the code and data that Neon needs. "" when it is the right file, else what is wrong with it
  static std::string Keep(const std::vector<uint8_t> &file, std::vector<uint8_t> &kept);
 private:
  void Install(); void Quicker(); uint32_t New(uint32_t kind, uint32_t w = 0, uint32_t h = 0, uint32_t extra = 0); uint32_t Alloc(uint32_t size); void Free(uint32_t p);
  uint32_t IdOf(uint32_t o) { return o && cpu.Get32(o) == 0x4E443344 ? cpu.Get32(o + 4) : 0; }
  void Push(What op, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0) { frame_.cmds.push_back({op, a, b, c, d}); }
  bool Find(const char *name, uint32_t &data, uint32_t &size); void Draw(); void Unlock(uint32_t o); void Setter();
  Frame frame_; DrawState state_; bool recorded_ = false;
  uint32_t next_ = 2, screen_ = 0, top_ = 0, thread_ = 0, audio_ = 0, pads_ = 0, number_ = 0; int count_ = 0, wanted_ = -1;
  std::unordered_map<uint32_t, uint32_t> used_; std::vector<std::pair<uint32_t, uint32_t>> free_;
  friend struct Hooks;
};

class Ears { // the twenty levels that Neon hears
 public:
  Ears(); void Hear(const float *stereo, size_t frames); void Bands(float out[20]);  // 48 kHz
 private:
  static constexpr int kSize = 2048; float ring_[kSize] = {}, window_[kSize], peak_[20], level_[20] = {}; int at_ = 0;
};

}  // namespace neon
