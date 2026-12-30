// neon_cpu - runs the PowerPC code of the Xbox 360 dashboard's light synth out of the user's own dash.xex, one instruction after the other. Nothing of
// that file is in the app, and nothing is translated into machine code: tvOS allows neither. Only the instructions that Neon uses are known here.
#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace neon {

// The part of the console's address space that is needed, in one piece: Neon's stack, the image where the file says, and a heap after it
constexpr uint32_t kLow = 0x91BF0000, kThread = kLow + 0x800, kStack = 0x91C00000, kImage = 0x92000000, kImageSize = 0x7F5000, kHeap = 0x92800000, kHigh = 0x9E800000;
constexpr uint32_t kCode = 0x920A3000, kCodeEnd = 0x92455C4C;

struct Fault : std::runtime_error { using std::runtime_error::runtime_error; };
struct Vec { union { uint32_t u[4]; int32_t s[4]; float f[4]; }; }; // element 0 is the first in memory
struct Cpu;
using Hook = void (*)(Cpu &); using Short = uint32_t (*)(Cpu &, uint32_t at);
constexpr uint32_t kNo = 0, kDone = 1;  // what a Short gives back: the file's own code has to do it; it is done, back to the caller; or where to go on
struct In { uint16_t op, own; uint8_t d, a, b, c; uint32_t imm, to; }; // op: what to do here, alone or for several at once. own: this one alone

struct Cpu {
  uint64_t r[32] = {}; union { double f[32]; uint64_t fu[32]; }; Vec v[128] = {};
  uint64_t lr = 0, ctr = 0, calls = 0; uint32_t fpscr = 0; uint8_t cr[8] = {}, ca = 0;
  uint64_t count = 0; // instructions, only with NEON_COUNT
  std::vector<uint64_t> hits;  // the same: how often each one ran
  void *owner = nullptr;

  Cpu(); ~Cpu(); Cpu(const Cpu &) = delete; Cpu &operator=(const Cpu &) = delete;
  void SetHook(uint32_t at, Hook h);                                  // the app does this instead
  void SetShort(uint32_t at, Short h) { short_[at] = h; }              // the app may do this quicker
  uint32_t Call(uint32_t at); // with r3.. set; gives back r3
  uint32_t Call(uint32_t at, std::initializer_list<uint32_t> args) { int i = 3; for (uint32_t a : args) r[i++] = a; return Call(at); }

  uint8_t *At(uint32_t a, uint32_t n = 1) const { if (a < kLow || a > kHigh - n) Bad("address", a); return mem + (a - kLow); }
  uint32_t Get32(uint32_t a) const { uint32_t x; std::memcpy(&x, At(a, 4), 4); return __builtin_bswap32(x); }
  uint16_t Get16(uint32_t a) const { uint16_t x; std::memcpy(&x, At(a, 2), 2); return __builtin_bswap16(x); }
  void Put32(uint32_t a, uint32_t x) const { x = __builtin_bswap32(x); std::memcpy(At(a, 4), &x, 4); }
  float GetF(uint32_t a) const { const uint32_t x = Get32(a); float y; std::memcpy(&y, &x, 4); return y; }
  void PutF(uint32_t a, float y) const { uint32_t x; std::memcpy(&x, &y, 4); Put32(a, x); }
  [[noreturn]] static void Bad(const char *what, uint32_t a);

  uint8_t *mem = nullptr;
#ifdef NEON_COUNT
  static inline std::vector<bool> *touched = nullptr; // tests: which bytes of the image were read as data
#endif
 private:
  In *code_ = nullptr; std::vector<Hook> hooks_; std::unordered_map<uint32_t, uint16_t> hooked_; std::unordered_map<uint32_t, Short> short_; std::vector<Short> shorts_;
  void Prepare(uint32_t n); void Decode(uint32_t at, In &i) const; template <int> void Do(const In &i, uint8_t *m);
  void Run(uint32_t at);
};

}  // namespace neon
