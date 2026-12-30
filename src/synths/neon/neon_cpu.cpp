// neon_cpu - see neon_cpu.h
#include "neon_cpu.h"

#include <arm_neon.h>
#include <sys/mman.h>
#include <cfenv>
#include <climits>
#include <cmath>
#include <cstdio>
#include <initializer_list>

#pragma clang fp contract(off) // each result is rounded for itself, as the console does

#ifndef __clang__ // Lot Radio on the handheld is built with GCC
static inline uint32_t __builtin_rotateleft32(uint32_t x, uint32_t n) { n &= 31; return x << n | x >> (-n & 31); }
#endif

namespace neon {

#define JUMPS(X) X(kDecode) X(kHook) X(kShort) X(kBad) X(kB) X(kBl) X(kBt) X(kBf) X(kBdnz) X(kBdz) X(kBc) X(kBclr) X(kBlr) X(kBctr) X(kBctrl)
#define PLAIN(X) X(kNop) \
  X(kAddi) X(kLi) X(kOri) X(kXori) X(kAndi) X(kMulli) X(kSubfic) X(kAddic) X(kAddicR) X(kCmpwi) X(kCmplwi) X(kCmpdi) X(kCmpldi) X(kRlwinm) \
  X(kRlwinmR) X(kRlwinmW) X(kRlwnm) X(kRlwimi) X(kRldicl) X(kRldimi) X(kLwz) X(kLwzu) X(kLbz) X(kLbzu) X(kLhz) X(kLha) X(kLwa) X(kLd) \
  X(kLdu) X(kLfs) X(kLfd) X(kStw) X(kStwu) X(kStb) X(kStbu) X(kSth) X(kStd) X(kStdu) X(kStfs) X(kStfd) X(kLwzx) X(kLbzx) \
  X(kLhzx) X(kLhax) X(kLwax) X(kLdx) X(kLfsx) X(kLfdx) X(kStwx) X(kStbx) X(kSthx) X(kStdx) X(kStfsx) X(kStfdx) X(kStfiwx) X(kLvx) \
  X(kStvx) X(kLvlx) X(kLvrx) X(kAdd) X(kAddR) X(kSubf) X(kSubfR) X(kNeg) X(kMullw) X(kMullwR) X(kDivw) X(kDivwu) X(kAnd) X(kAndR) \
  X(kAndc) X(kOr) X(kOrR) X(kXor) X(kNor) X(kSlw) X(kSrw) X(kSraw) X(kSrawi) X(kCntlzw) X(kExtsb) X(kExtsh) X(kExtsw) X(kCmpw) \
  X(kCmplw) X(kCmpd) X(kCmpld) X(kSubfe) X(kAdde) X(kAddze) X(kTw) X(kTwi) X(kMflr) X(kMfctr) X(kMtlr) X(kMtctr) X(kFadds) X(kFsubs) \
  X(kFmuls) X(kFdivs) X(kFmadds) X(kFmsubs) X(kFnmsubs) X(kFnmadds) X(kFsqrts) X(kFadd) X(kFsub) X(kFmul) X(kFdiv) X(kFmadd) X(kFmsub) X(kFnmsub) \
  X(kFnmadd) X(kFsqrt) X(kFsel) X(kFrsp) X(kFmr) X(kFneg) X(kFabs) X(kFnabs) X(kFcfid) X(kFctiwz) X(kFctidz) X(kFctid) X(kFcmpu) X(kMffs) \
  X(kMtfsf) X(kVadd) X(kVsub) X(kVmul) X(kVmadd) X(kVnmsub) X(kVdot3) X(kVdot4) X(kVrsqrte) X(kVrefp) X(kVmax) X(kVmin) X(kVcmpeqfp) X(kVand) \
  X(kVandc) X(kVor) X(kVxor) X(kVnor) X(kVsel) X(kVslw) X(kVcfsx) X(kVspltisw) X(kVspltw) X(kVmrghw) X(kVmrglw) X(kVpermwi) X(kVrlimi) X(kVupkd3d)
#define OPS(X) JUMPS(X) PLAIN(X)
enum Op : uint16_t {
#define X(n) n,
  OPS(X)
#undef X
  kFused
};
// Up to four plain operations in a row can share one jump: the kinds that ran most often in the hundred presets, longest first
#define FUSED(X) \
  X(kLd, kAddi, kStd, kAddi) X(kStd, kStd, kStd, kStw) X(kLd, kLd, kLd, kLwz) X(kRlwinm, kAdd, kStfs, kLwz) X(kLi, kOri, kLi, kOri) X(kAdd, kStfs, kLwz, kRlwinm) \
  X(kStfs, kLwz, kAddi, kStw) X(kLi, kFmr, kLi, kFmr) X(kStfs, kLwz, kRlwinm, kAdd) X(kLwzx, kLwz, kRlwinm, kAdd) X(kStwu, kLi, kLi, kOri) X(kRlwinm, kStfsx, kLwz, kAdd) \
  X(kLi, kOri, kLwzx, kLwzx) X(kLwz, kLwzx, kLwzx, kCmpw) X(kStfd, kStfd, kStfd, kStfd) X(kLfd, kLfd, kLfd, kLfd) X(kStwu, kLi, kFmr, kLi) X(kOri, kLwz, kLi, kOri) \
  X(kFmr, kLi, kFmr, kOri) X(kAddi, kLwz, kMtlr, kLd) X(kMflr, kStw, kStd, kStwu) X(kLfs, kStfs, kLfs, kStfs) X(kRlwinm, kAdd, kStw, kLwz) X(kAdd, kLwz, kAddi, kStw) \
  X(kLwz, kAdd, kLwz, kAddi) X(kLwz, kAdd, kLwzx, kLwz) X(kLwz, kRlwinm, kRlwinm, kOr) X(kLi, kOri, kLi, kOr) X(kOri, kLwz, kFmr, kStwx) X(kOri, kLwzx, kOr, kLwzx) \
  X(kLi, kFmr, kOri, kOri) X(kLi, kLwzx, kLwzx, kOri) X(kLi, kLi, kOri, kLwz) X(kFcfid, kLfd, kFcfid, kLfd) X(kStwx, kLwz, kAdd, kLwz) X(kRlwinm, kRlwinm, kRlwinm, kRlwinm) \
  X(kFcfid, kFcfid, kFrsp, kFrsp) X(kLi, kStd, kRlwinm, kStd) X(kOr, kLwzx, kLwzx, kRlwinm) X(kLi, kCmpwi, kLfd, kLfd) X(kFrsp, kLfs, kFrsp, kLi) X(kLi, kStd, kLi, kStd) \
  X(kOri, kOri, kRlwinm, kLwz) X(kOri, kFmuls, kFmuls, kFmuls) X(kLfs, kLi, kStfs, kLfs) X(kLwz, kAddi, kStw, kLwz) X(kAdd, kStw, kLwz, kAdd) X(kLwzx, kOr, kLwzx, kRlwinm) \
  X(kAdd, kLwzx, kLwz, kRlwinm) X(kLfs, kOr, kStfs, kAddi) X(kAddi, kLvx, kAddi, kVmadd) X(kVmadd, kStvx, kLfs, kStfs) X(kAddi, kLvx, kAddi, kVspltw) X(kLvx, kAddi, kVmadd, kLvx) \
  X(kVspltw, kVspltw, kLvx, kAddi) X(kOr, kLfs, kLfs, kFmr) X(kLfs, kLfs, kFadds, kStfs) X(kFmuls, kStfs, kLfs, kFmuls) X(kLfs, kFmuls, kStfs, kLfs) X(kMflr, kStw, kStd, kStd) \
  X(kLfs, kFmuls, kLfs, kLfs) X(kStfs, kAddi, kLwz, kMtlr) X(kStwu, kOr, kLi, kOr) X(kFmadds, kFmadds, kLfs, kFcmpu) X(kFrsp, kLi, kLfs, kFdivs) X(kLfs, kFmr, kFmr, kFmr) \
  X(kAddi, kAddi, kAddi, kAddi) X(kLwz, kAdd, kMulli, kLwzx) X(kLwz, kCmpwi, kAddi, kAddi) X(kLfsx, kCmpwi, kLfsx, kFmuls) X(kLwzx, kLwzx, kLwz, kAdd) X(kOr, kLhzx, kLhzx, kLhzx) \
  X(kMulli, kAdd, kLfs, kLfs) X(kLwz, kAddi, kStw, kAddi) X(kStw, kStw, kStw, kAddi) X(kLfs, kLfs, kAddi, kFadds) X(kAddi, kFadds, kStfs, kLfs) X(kStfs, kLfs, kLwz, kLfs) \
  X(kStfs, kStfs, kStfs, kStfs) X(kLwz, kLwz, kStw, kStw) X(kLfs, kAddi, kFsubs, kAddi) X(kAddi, kFsubs, kStfs, kLfsx) X(kAddi, kStw, kStw, kLwz) X(kStw, kLwz, kLwz, kLwz) \
  X(kFsubs, kStfs, kFsubs, kStfs) X(kLwz, kLfs, kAddicR, kFadds) X(kAddi, kFadds, kStw, kAddi) X(kLwz, kCmpwi, kLwz, kLwz) X(kStw, kAddi, kStw, kCmpwi) X(kOr, kLfs, kFmr, kFmr) \
  X(kFsubs, kOri, kLfs, kFmr) X(kFadds, kOri, kFadds, kLfs) X(kLi, kLi, kOri, kOri) X(kLwz, kLwz, kLwz, kLwz) X(kLwz, kAnd, kLi, kAddi) X(kMflr, kStw, kStwu, kLi) \
  X(kOri, kLi, kLwz, kLwzx) X(kStd, kLfd, kLfd, kFcfid) X(kFcfid, kFrsp, kLfs, kFrsp) X(kAdd, kRlwinm, kAdd, kStfs) X(kLi, kAdd, kOri, kAddi) X(kRlwinm, kRlwinm, kStd, kLi) \
  X(kFmr, kFmr, kFmr) X(kLwz, kLwzx, kCmpwi) X(kRlwinm, kAdd, kStfs) X(kAddi, kAddi, kAddi) X(kAddi, kAddi, kCmpwi) X(kStw, kStw, kStw) \
  X(kAddi, kLwz, kMtlr) X(kAddi, kRlwinm, kCmpwi) X(kLwzx, kCmpwi) X(kAddi, kAddi) X(kCmpwi, kRlwinm) X(kAddi, kStw) \
  X(kAdd, kStfs) X(kStfs, kMtctr) X(kOr, kFmr) X(kLd, kLd) X(kOr, kOr) X(kLwz, kCmpwi)
struct Row { uint8_t n; uint16_t op[4]; };
template <class... T> constexpr Row Of(T... o) { return Row{sizeof...(T), {uint16_t(o)...}}; }
static constexpr Row kRows[] = {
#define X(...) Of(__VA_ARGS__),
  FUSED(X)
#undef X
  Row{0, {}}
};

void Cpu::Bad(const char *what, uint32_t a) { char t[80]; std::snprintf(t, sizeof t, "Neon stopped: %s %08X", what, a); throw Fault(t); }

static void *Pages(size_t n) { void *p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); if (p == MAP_FAILED) throw Fault("Neon: no memory"); return p; } // used only where it is touched
constexpr size_t kCells = (kCodeEnd - kCode) / 4 + 1;
Cpu::Cpu() { std::memset(f, 0, sizeof f); mem = static_cast<uint8_t *>(Pages(kHigh - kLow)); code_ = static_cast<In *>(Pages(kCells * sizeof(In))); }
Cpu::~Cpu() { munmap(mem, kHigh - kLow); munmap(code_, kCells * sizeof(In)); }
void Cpu::SetHook(uint32_t at, Hook h) { hooked_[at] = uint16_t(hooks_.size()); hooks_.push_back(h); } // before its first use

static const int kRound[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
struct Rounding { const int before = std::fegetround(); ~Rounding() { std::fesetround(before); } }; // the app's own way comes back in every case
uint32_t Cpu::Call(uint32_t at) { const Rounding keep; std::fesetround(kRound[fpscr & 3]); const uint64_t back = lr; lr = 0; Run(at); lr = back; return uint32_t(r[3]); }

// One instruction, and what it is fused with: the next ones are read here too, but each keeps its own beginning for jumps into the middle
void Cpu::Prepare(uint32_t n) {
  for (uint32_t k = n; k < n + 4 && k < kCells - 1; ++k) if (!code_[k].own) { In i; Decode(kCode + k * 4, i); i.own = i.op; i.op = kDecode; code_[k] = i; }
  In &i = code_[n]; i.op = i.own;
  if (auto h = short_.find(kCode + n * 4); h != short_.end()) { i.op = kShort; i.to = uint32_t(shorts_.size()); shorts_.push_back(h->second); return; }
  for (uint32_t w = 0; kRows[w].n; ++w) { const Row &x = kRows[w]; bool same = true; for (uint32_t k = 0; same && k < x.n; ++k) same = code_[n + k].own == x.op[k] && !(k && short_.count(kCode + (n + k) * 4)); if (same) { i.op = uint16_t(kFused + w); return; } }
}

void Cpu::Decode(uint32_t at, In &i) const {
  i = In{};
  if (auto h = hooked_.find(at); h != hooked_.end()) { i.op = kHook; i.imm = h->second; return; }
  const uint32_t w = Get32(at);
  const uint32_t d = w >> 21 & 31, a = w >> 16 & 31, b = w >> 11 & 31, c = w >> 6 & 31, xo = w >> 1 & 1023, rc = w & 1; const int32_t s = int16_t(w);
  i.d = uint8_t(d); i.a = uint8_t(a); i.b = uint8_t(b); i.c = uint8_t(c); i.imm = uint32_t(s); i.op = kBad; i.to = w;
  auto is = [&](Op o) { i.op = o; };
  // the vector registers above 31
  const uint8_t vd = uint8_t(d | (w >> 2 & 3) << 5), va = uint8_t(a | (w >> 5 & 1) << 5 | (w >> 10 & 1) << 6), vb = uint8_t(b | (w & 3) << 5);
  auto wide = [&](Op o) { i.op = o; i.d = vd; i.a = va; i.b = vb; };
  auto mask = [](uint32_t mb, uint32_t me) { const uint32_t x = 0xFFFFFFFFu >> mb, y = 0xFFFFFFFFu << (31 - me); return mb <= me ? x & y : x | y; };
  auto mask64 = [](uint32_t mb, uint32_t me) { const uint64_t x = ~0ull >> mb, y = ~0ull << (63 - me); return mb <= me ? x & y : x | y; };
  auto branch = [&](uint32_t bo, uint32_t bi, Op always, Op yes, Op no, Op rest) { // the usual kinds have their own operation
    i.a = uint8_t(bi >> 2); i.b = uint8_t(8 >> (bi & 3)); i.d = uint8_t(bo);
    i.op = (bo & 20) == 20 ? always : (bo & 28) == 12 ? yes : (bo & 28) == 4 ? no : rest;
  };
  auto to = [&](uint32_t by) { const uint32_t t = at + by; if (w & 2 || t - kCode >= kCodeEnd - kCode) is(kBad); else i.to = (t - kCode) / 4; }; // a jump: the number of its cell
  switch (w >> 26) {
    case 3: is(kTwi); break;
    case 4:
      if ((w & 0x7F3) == 0x0C3) { is(kLvx); i.d = vd; break; }
      if ((w & 0x7F3) == 0x1C3) { is(kStvx); i.d = vd; break; }
      switch (w & 63) { case 46: is(kVmadd); std::swap(i.b, i.c); return; case 47: is(kVnmsub); std::swap(i.b, i.c); return; case 42: is(kVsel); return; } // d = a * b + c here
      switch (w & 2047) {
        case 10: is(kVadd); break; case 74: is(kVsub); break; case 1034: is(kVmax); break; case 1098: is(kVmin); break; case 266: is(kVrefp); break; case 330: is(kVrsqrte); break;
        case 1028: is(kVand); break; case 1092: is(kVandc); break; case 1156: is(kVor); break; case 1220: is(kVxor); break; case 1284: is(kVnor); break; case 388: is(kVslw); break;
        case 842: is(kVcfsx); break; case 908: is(kVspltisw); i.imm = uint32_t(int32_t(a << 27) >> 27); break; case 652: is(kVspltw); i.a &= 3; break; case 140: is(kVmrghw); break; case 396: is(kVmrglw); break;
      } break;
    case 5:
      switch (w & 0x3D0) {
        case 0x010: wide(kVadd); break; case 0x050: wide(kVsub); break; case 0x090: wide(kVmul); break;
        case 0x0D0: wide(kVmadd); i.c = i.b; i.b = i.d; std::swap(i.b, i.c); i.c = vd; break;    // d = a * b + d
        case 0x110: wide(kVmadd); i.c = vb; i.b = vd; break;                                      // d = a * d + b
        case 0x150: wide(kVnmsub); i.c = vd; break;                                               // d = -(a * b - d)
        case 0x190: wide(kVdot3); break; case 0x1D0: wide(kVdot4); break;
        case 0x210: wide(kVand); break; case 0x250: wide(kVandc); break; case 0x290: wide(kVnor); break; case 0x2D0: wide(kVor); break; case 0x310: wide(kVxor); break;
        case 0x350: wide(kVsel); i.c = vd; break;
      } break;
    case 6:
      if ((w & 0x630) == 0x210) { wide(kVpermwi); i.imm = a | (w >> 6 & 7) << 5; break; }
      if ((w & 0x730) == 0x710) { wide(kVrlimi); i.imm = a; i.c = uint8_t(w >> 6 & 3); break; }
      if ((w & 0x3F0) == 0x000) { wide(kVcmpeqfp); break; } // without the summary in cr6
      switch (w & 0x7F0) {
        case 0x630: wide(kVrefp); break; case 0x670: wide(kVrsqrte); break; case 0x730: wide(kVspltw); i.a = uint8_t(a & 3); break; case 0x770: wide(kVspltisw); i.imm = uint32_t(int32_t(a << 27) >> 27); break;
        case 0x7F0: wide(kVupkd3d); i.imm = a; if (a >> 2 != 1) is(kBad); break; // two short numbers: the only kind Neon has
      } break;
    case 7: is(kMulli); break; case 8: is(kSubfic); break; case 12: is(kAddic); break; case 13: is(kAddicR); break;
    case 10: is(d & 1 ? kCmpldi : kCmplwi); i.d = uint8_t(d >> 2); i.imm = w & 0xFFFF; break;
    case 11: is(d & 1 ? kCmpdi : kCmpwi); i.d = uint8_t(d >> 2); break;
    case 14: is(a ? kAddi : kLi); break;
    case 15: i.imm = w << 16; is(a ? kAddi : kLi); break;
    case 16: branch(d, a, kB, kBt, kBf, kBc); i.imm = at + 4;
      if (i.op == kBc && (d & 30) == 16) i.op = kBdnz; else if (i.op == kBc && (d & 30) == 18) i.op = kBdz; else if (i.op == kBc && d == 25) i.op = kBdnz; else if (i.op == kBc && d == 27) i.op = kBdz; to(uint32_t(int32_t(int16_t(w & 0xFFFC)))); if (w & 1) is(kBad); break;
    case 18: is(w & 1 ? kBl : kB); i.imm = at + 4; to(uint32_t(int32_t(w << 6) >> 6 & ~3)); break;
    case 19:
      if (xo == 16) { if (w & 1) break; branch(d, a, kBlr, kBclr, kBclr, kBclr); i.imm = at + 4; }
      else if (xo == 528) { i.imm = at + 4; if ((d & 20) == 20) is(w & 1 ? kBctrl : kBctr); }
      else if (xo == 150) is(kNop);
      break;
    case 20: is(kRlwimi); i.imm = mask(c, w >> 1 & 31); i.c = c > (w >> 1 & 31); if (rc) is(kBad); break;
    case 21: { const uint32_t me = w >> 1 & 31; i.imm = mask(c, me); is(c > me ? (rc ? kBad : kRlwinmW) : rc ? kRlwinmR : kRlwinm); break; }
    case 23: is(rc ? kBad : kRlwnm); i.imm = mask(c, w >> 1 & 31); if (c > (w >> 1 & 31)) is(kBad); break;
    case 24: is(kOri); i.imm = w & 0xFFFF; if (!(w & 0x3FFFFFF)) is(kNop); break;
    case 25: is(kOri); i.imm = w << 16; break; case 26: is(kXori); i.imm = w & 0xFFFF; break; case 27: is(kXori); i.imm = w << 16; break;
    case 28: is(kAndi); i.imm = w & 0xFFFF; break; case 29: is(kAndi); i.imm = w << 16; break;
    case 30: { // 64-bit rotations: the mask in imm and to
      const uint32_t sh = b | (w >> 1 & 1) << 5, m = c | (w >> 5 & 1) << 5, k = w >> 2 & 7; uint64_t x = 0; if (rc) break;
      if (k == 0) x = mask64(m, 63), is(kRldicl); else if (k == 1) x = mask64(0, m), is(kRldicl); else if (k == 2) x = mask64(m, 63 - sh), is(kRldicl); else if (k == 3) x = mask64(m, 63 - sh), is(kRldimi); else break;
      i.b = uint8_t(sh); i.imm = uint32_t(x); i.to = uint32_t(x >> 32); break;
    }
    case 31: {
      auto r0 = [&](Op o) { is(o); if (rc) is(kBad); }; auto rr = [&](Op o, Op dot) { is(rc ? dot : o); };
      switch (xo) {
        case 0: is(d & 1 ? kCmpd : kCmpw); i.d = uint8_t(d >> 2); break; case 32: is(d & 1 ? kCmpld : kCmplw); i.d = uint8_t(d >> 2); break; case 4: is(kTw); break;
        case 266: rr(kAdd, kAddR); break; case 40: rr(kSubf, kSubfR); break; case 104: r0(kNeg); break; case 235: rr(kMullw, kMullwR); break; case 491: r0(kDivw); break; case 459: r0(kDivwu); break;
        case 28: rr(kAnd, kAndR); break; case 60: r0(kAndc); break; case 444: rr(kOr, kOrR); break; case 316: r0(kXor); break; case 124: r0(kNor); break;
        case 24: r0(kSlw); break; case 536: r0(kSrw); break; case 792: r0(kSraw); break; case 824: r0(kSrawi); break; case 26: r0(kCntlzw); break; case 954: r0(kExtsb); break; case 922: r0(kExtsh); break; case 986: r0(kExtsw); break;
        case 136: r0(kSubfe); break; case 202: r0(kAddze); break; case 138: r0(kAdde); break;
        case 23: is(kLwzx); break; case 87: is(kLbzx); break; case 279: is(kLhzx); break; case 343: is(kLhax); break; case 341: is(kLwax); break; case 21: is(kLdx); break;
        case 151: is(kStwx); break; case 215: is(kStbx); break; case 407: is(kSthx); break; case 149: is(kStdx); break; case 535: is(kLfsx); break; case 599: is(kLfdx); break; case 663: is(kStfsx); break; case 727: is(kStfdx); break; case 983: is(kStfiwx); break;
        case 103: is(kLvx); break; case 231: is(kStvx); break; case 519: is(kLvlx); break; case 551: is(kLvrx); break;
        case 278: case 246: case 86: case 54: case 598: case 854: is(kNop); break; // hints for the cache, and waiting for it
        case 339: { const uint32_t n = a | b << 5; is(n == 8 ? kMflr : n == 9 ? kMfctr : kBad); break; }
        case 467: { const uint32_t n = a | b << 5; is(n == 8 ? kMtlr : n == 9 ? kMtctr : kBad); break; }
      } break;
    }
    case 32: is(kLwz); break; case 33: is(kLwzu); break; case 34: is(kLbz); break; case 35: is(kLbzu); break; case 36: is(kStw); break; case 37: is(kStwu); break; case 38: is(kStb); break; case 39: is(kStbu); break;
    case 40: is(kLhz); break; case 42: is(kLha); break; case 44: is(kSth); break; case 48: is(kLfs); break; case 50: is(kLfd); break; case 52: is(kStfs); break; case 54: is(kStfd); break;
    case 58: i.imm = uint32_t(s & ~3); is((w & 3) == 0 ? kLd : (w & 3) == 1 ? kLdu : (w & 3) == 2 ? kLwa : kBad); break;
    case 62: i.imm = uint32_t(s & ~3); is((w & 3) == 0 ? kStd : (w & 3) == 1 ? kStdu : kBad); break;
    case 59: case 63: {
      const bool one = w >> 26 == 59; if (rc) break;
      switch (w >> 1 & 31) { // d = a * c + b
        case 18: is(one ? kFdivs : kFdiv); return; case 20: is(one ? kFsubs : kFsub); return; case 21: is(one ? kFadds : kFadd); return; case 22: is(one ? kFsqrts : kFsqrt); return; case 25: is(one ? kFmuls : kFmul); return;
        case 28: is(one ? kFmsubs : kFmsub); return; case 29: is(one ? kFmadds : kFmadd); return; case 30: is(one ? kFnmsubs : kFnmsub); return; case 31: is(one ? kFnmadds : kFnmadd); return; case 23: if (!one) is(kFsel); return;
      }
      if (one) break;
      switch (xo) { case 0: is(kFcmpu); i.d = uint8_t(d >> 2); break; case 12: is(kFrsp); break; case 72: is(kFmr); break; case 40: is(kFneg); break; case 264: is(kFabs); break; case 136: is(kFnabs); break;
        case 846: is(kFcfid); break; case 15: is(kFctiwz); break; case 815: is(kFctidz); break; case 814: is(kFctid); break; case 583: is(kMffs); break; case 711: is(kMtfsf); break; }
      break;
    }
  }
}

template <class T> static inline uint8_t Order(T a, T b) { return a < b ? 8 : a > b ? 4 : a == b ? 2 : 1; }
static inline uint64_t Rot(uint64_t x, unsigned n) { return n ? x << n | x >> (64 - n) : x; }
static inline double S(double x) { return double(float(x)); }

// MARK: what each one does

#define EA(a, n) uint32_t(a); if (__builtin_expect(ea - kLow > kHigh - kLow - (n), 0)) Bad("address", ea)
#define R(n) r[n]
#define W(n) uint32_t(r[n])
#define RA (i.a ? r[i.a] : 0)
#define L32(p) __builtin_bswap32(*reinterpret_cast<const uint32_t *>(m + ((p) - kLow)))
#define L64(p) __builtin_bswap64(*reinterpret_cast<const uint64_t *>(m + ((p) - kLow)))
#define L16(p) __builtin_bswap16(*reinterpret_cast<const uint16_t *>(m + ((p) - kLow)))
#define L8(p) m[(p) - kLow]
#define S32(p, x) *reinterpret_cast<uint32_t *>(m + ((p) - kLow)) = __builtin_bswap32(x)
#define S64(p, x) *reinterpret_cast<uint64_t *>(m + ((p) - kLow)) = __builtin_bswap64(x)
#define S16(p, x) *reinterpret_cast<uint16_t *>(m + ((p) - kLow)) = __builtin_bswap16(x)
#define DOT(x) cr[0] = Order<int32_t>(int32_t(x), 0)
#define EACH for (int k = 0; k < 4; ++k)
#ifdef NEON_COUNT
#define SEEN(a, n) do { if (touched && (a) - kImage < kImageSize) for (uint32_t k_ = 0; k_ < (n); ++k_) (*touched)[(a) - kImage + k_] = true; } while (0)
#else
#define SEEN(a, n) (void)0
#endif
union Bits { uint32_t u; float f; int32_t s; };
#define DO(n) template <> [[gnu::always_inline]] inline void Cpu::Do<n>(const In &i, uint8_t *const m)
DO(kNop) {}
DO(kAddi) { R(i.d) = R(i.a) + uint64_t(int64_t(int32_t(i.imm))); }
DO(kLi) { R(i.d) = uint64_t(int64_t(int32_t(i.imm))); }
DO(kOri) { R(i.a) = R(i.d) | i.imm; }
DO(kXori) { R(i.a) = R(i.d) ^ i.imm; }
DO(kAndi) { R(i.a) = R(i.d) & i.imm; DOT(R(i.a)); }
DO(kMulli) { R(i.d) = R(i.a) * uint64_t(int64_t(int32_t(i.imm))); }
DO(kSubfic) { ca = W(i.a) <= i.imm; R(i.d) = uint64_t(int64_t(int32_t(i.imm))) - R(i.a); }
DO(kAddic) { ca = W(i.a) > ~i.imm; R(i.d) = R(i.a) + uint64_t(int64_t(int32_t(i.imm))); }
DO(kAddicR) { ca = W(i.a) > ~i.imm; R(i.d) = R(i.a) + uint64_t(int64_t(int32_t(i.imm))); DOT(R(i.d)); }
DO(kCmpwi) { cr[i.d] = Order(int32_t(R(i.a)), int32_t(i.imm)); }
DO(kCmplwi) { cr[i.d] = Order(W(i.a), i.imm); }
DO(kCmpdi) { cr[i.d] = Order(int64_t(R(i.a)), int64_t(int32_t(i.imm))); }
DO(kCmpldi) { cr[i.d] = Order(R(i.a), uint64_t(i.imm)); }
DO(kRlwinm) { const uint32_t x = W(i.d); R(i.a) = __builtin_rotateleft32(x, i.b) & i.imm; }
DO(kRlwinmR) { const uint32_t x = W(i.d); R(i.a) = __builtin_rotateleft32(x, i.b) & i.imm; DOT(R(i.a)); }
DO(kRlwinmW) { const uint64_t x = __builtin_rotateleft32(W(i.d), i.b); R(i.a) = (x | x << 32) & (0xFFFFFFFF00000000ull | i.imm); }
DO(kRlwnm) { R(i.a) = __builtin_rotateleft32(W(i.d), W(i.b) & 31) & i.imm; }
DO(kRlwimi) { const uint64_t k = i.imm | (i.c ? 0xFFFFFFFF00000000ull : 0), x = __builtin_rotateleft32(W(i.d), i.b); R(i.a) = ((x | x << 32) & k) | (R(i.a) & ~k); }
DO(kRldicl) { R(i.a) = Rot(R(i.d), i.b) & (uint64_t(i.to) << 32 | i.imm); }
DO(kRldimi) { const uint64_t k = uint64_t(i.to) << 32 | i.imm; R(i.a) = (Rot(R(i.d), i.b) & k) | (R(i.a) & ~k); }
DO(kLwz) { const uint32_t ea = EA(RA + i.imm, 4); SEEN(ea, 4); R(i.d) = L32(ea); }
DO(kLwzu) { const uint32_t ea = EA(R(i.a) + i.imm, 4); SEEN(ea, 4); R(i.d) = L32(ea); R(i.a) = ea; }
DO(kLbz) { const uint32_t ea = EA(RA + i.imm, 1); SEEN(ea, 1); R(i.d) = L8(ea); }
DO(kLbzu) { const uint32_t ea = EA(R(i.a) + i.imm, 1); SEEN(ea, 1); R(i.d) = L8(ea); R(i.a) = ea; }
DO(kLhz) { const uint32_t ea = EA(RA + i.imm, 2); SEEN(ea, 2); R(i.d) = L16(ea); }
DO(kLha) { const uint32_t ea = EA(RA + i.imm, 2); SEEN(ea, 2); R(i.d) = uint64_t(int64_t(int16_t(L16(ea)))); }
DO(kLwa) { const uint32_t ea = EA(RA + i.imm, 4); SEEN(ea, 4); R(i.d) = uint64_t(int64_t(int32_t(L32(ea)))); }
DO(kLd) { const uint32_t ea = EA(RA + i.imm, 8); SEEN(ea, 8); R(i.d) = L64(ea); }
DO(kLdu) { const uint32_t ea = EA(R(i.a) + i.imm, 8); SEEN(ea, 8); R(i.d) = L64(ea); R(i.a) = ea; }
DO(kLfs) { Bits t; const uint32_t ea = EA(RA + i.imm, 4); SEEN(ea, 4); t.u = L32(ea); f[i.d] = t.f; }
DO(kLfd) { const uint32_t ea = EA(RA + i.imm, 8); SEEN(ea, 8); fu[i.d] = L64(ea); }
DO(kStw) { const uint32_t ea = EA(RA + i.imm, 4); S32(ea, W(i.d)); }
DO(kStwu) { const uint32_t ea = EA(R(i.a) + i.imm, 4); S32(ea, W(i.d)); R(i.a) = ea; }
DO(kStb) { const uint32_t ea = EA(RA + i.imm, 1); L8(ea) = uint8_t(R(i.d)); }
DO(kStbu) { const uint32_t ea = EA(R(i.a) + i.imm, 1); L8(ea) = uint8_t(R(i.d)); R(i.a) = ea; }
DO(kSth) { const uint32_t ea = EA(RA + i.imm, 2); S16(ea, uint16_t(R(i.d))); }
DO(kStd) { const uint32_t ea = EA(RA + i.imm, 8); S64(ea, R(i.d)); }
DO(kStdu) { const uint32_t ea = EA(R(i.a) + i.imm, 8); S64(ea, R(i.d)); R(i.a) = ea; }
DO(kStfs) { Bits t; const uint32_t ea = EA(RA + i.imm, 4); t.f = float(f[i.d]); S32(ea, t.u); }
DO(kStfd) { const uint32_t ea = EA(RA + i.imm, 8); S64(ea, fu[i.d]); }
DO(kLwzx) { const uint32_t ea = EA(RA + R(i.b), 4); SEEN(ea, 4); R(i.d) = L32(ea); }
DO(kLbzx) { const uint32_t ea = EA(RA + R(i.b), 1); SEEN(ea, 1); R(i.d) = L8(ea); }
DO(kLhzx) { const uint32_t ea = EA(RA + R(i.b), 2); SEEN(ea, 2); R(i.d) = L16(ea); }
DO(kLhax) { const uint32_t ea = EA(RA + R(i.b), 2); SEEN(ea, 2); R(i.d) = uint64_t(int64_t(int16_t(L16(ea)))); }
DO(kLwax) { const uint32_t ea = EA(RA + R(i.b), 4); SEEN(ea, 4); R(i.d) = uint64_t(int64_t(int32_t(L32(ea)))); }
DO(kLdx) { const uint32_t ea = EA(RA + R(i.b), 8); SEEN(ea, 8); R(i.d) = L64(ea); }
DO(kLfsx) { Bits t; const uint32_t ea = EA(RA + R(i.b), 4); SEEN(ea, 4); t.u = L32(ea); f[i.d] = t.f; }
DO(kLfdx) { const uint32_t ea = EA(RA + R(i.b), 8); SEEN(ea, 8); fu[i.d] = L64(ea); }
DO(kStwx) { const uint32_t ea = EA(RA + R(i.b), 4); S32(ea, W(i.d)); }
DO(kStbx) { const uint32_t ea = EA(RA + R(i.b), 1); L8(ea) = uint8_t(R(i.d)); }
DO(kSthx) { const uint32_t ea = EA(RA + R(i.b), 2); S16(ea, uint16_t(R(i.d))); }
DO(kStdx) { const uint32_t ea = EA(RA + R(i.b), 8); S64(ea, R(i.d)); }
DO(kStfsx) { Bits t; const uint32_t ea = EA(RA + R(i.b), 4); t.f = float(f[i.d]); S32(ea, t.u); }
DO(kStfdx) { const uint32_t ea = EA(RA + R(i.b), 8); S64(ea, fu[i.d]); }
DO(kStfiwx) { const uint32_t ea = EA(RA + R(i.b), 4); S32(ea, uint32_t(fu[i.d])); }
DO(kLvx) { const uint32_t ea = EA(uint32_t(RA + R(i.b)) & ~15u, 16); SEEN(ea, 16); vst1q_u8(reinterpret_cast<uint8_t *>(v[i.d].u), vrev32q_u8(vld1q_u8(m + (ea - kLow)))); }
DO(kStvx) { const uint32_t ea = EA(uint32_t(RA + R(i.b)) & ~15u, 16); vst1q_u8(m + (ea - kLow), vrev32q_u8(vld1q_u8(reinterpret_cast<const uint8_t *>(v[i.d].u)))); }
DO(kLvlx) { const uint32_t ea = EA(RA + R(i.b), 16); const uint32_t n = 16 - (ea & 15); SEEN(ea, n); uint8_t x[16] = {}; std::memcpy(x, m + (ea - kLow), n); for (int k = 0; k < 4; ++k) { uint32_t y; std::memcpy(&y, x + 4 * k, 4); v[i.d].u[k] = __builtin_bswap32(y); } }
DO(kLvrx) { const uint32_t ea = EA(RA + R(i.b), 16); const uint32_t n = ea & 15; SEEN(ea - n, n); uint8_t x[16] = {}; std::memcpy(x + 16 - n, m + (ea - n - kLow), n); for (int k = 0; k < 4; ++k) { uint32_t y; std::memcpy(&y, x + 4 * k, 4); v[i.d].u[k] = __builtin_bswap32(y); } }
DO(kAdd) { R(i.d) = R(i.a) + R(i.b); }
DO(kAddR) { R(i.d) = R(i.a) + R(i.b); DOT(R(i.d)); }
DO(kSubf) { R(i.d) = R(i.b) - R(i.a); }
DO(kSubfR) { R(i.d) = R(i.b) - R(i.a); DOT(R(i.d)); }
DO(kNeg) { R(i.d) = 0 - R(i.a); }
DO(kMullw) { R(i.d) = uint64_t(int64_t(int32_t(R(i.a))) * int64_t(int32_t(R(i.b)))); }
DO(kMullwR) { R(i.d) = uint64_t(int64_t(int32_t(R(i.a))) * int64_t(int32_t(R(i.b)))); DOT(R(i.d)); }
DO(kDivw) { const int32_t x = int32_t(R(i.a)), y = int32_t(R(i.b)); R(i.d) = uint32_t(y && !(x == INT_MIN && y == -1) ? x / y : 0); }
DO(kDivwu) { const uint32_t y = W(i.b); R(i.d) = y ? W(i.a) / y : 0; }
DO(kAnd) { R(i.a) = R(i.d) & R(i.b); }
DO(kAndR) { R(i.a) = R(i.d) & R(i.b); DOT(R(i.a)); }
DO(kAndc) { R(i.a) = R(i.d) & ~R(i.b); }
DO(kOr) { R(i.a) = R(i.d) | R(i.b); }
DO(kOrR) { R(i.a) = R(i.d) | R(i.b); DOT(R(i.a)); }
DO(kXor) { R(i.a) = R(i.d) ^ R(i.b); }
DO(kNor) { R(i.a) = ~(R(i.d) | R(i.b)); }
DO(kSlw) { const uint32_t n = W(i.b) & 63; R(i.a) = n > 31 ? 0 : W(i.d) << n; }
DO(kSrw) { const uint32_t n = W(i.b) & 63; R(i.a) = n > 31 ? 0 : W(i.d) >> n; }
DO(kSraw) { uint32_t n = W(i.b) & 63; if (n > 31) n = 31; const int32_t x = int32_t(R(i.d)); ca = x < 0 && int32_t(uint32_t(x >> n) << n) != x; R(i.a) = uint64_t(int64_t(x >> n)); }
DO(kSrawi) { const int32_t x = int32_t(R(i.d)); ca = x < 0 && (uint32_t(x) & ((1u << i.b) - 1)); R(i.a) = uint64_t(int64_t(x >> i.b)); }
DO(kCntlzw) { R(i.a) = W(i.d) ? uint64_t(__builtin_clz(W(i.d))) : 32; }
DO(kExtsb) { R(i.a) = uint64_t(int64_t(int8_t(R(i.d)))); }
DO(kExtsh) { R(i.a) = uint64_t(int64_t(int16_t(R(i.d)))); }
DO(kExtsw) { R(i.a) = uint64_t(int64_t(int32_t(R(i.d)))); }
DO(kCmpw) { cr[i.d] = Order(int32_t(R(i.a)), int32_t(R(i.b))); }
DO(kCmplw) { cr[i.d] = Order(W(i.a), W(i.b)); }
DO(kCmpd) { cr[i.d] = Order(int64_t(R(i.a)), int64_t(R(i.b))); }
DO(kCmpld) { cr[i.d] = Order(R(i.a), R(i.b)); }
DO(kSubfe) { const uint32_t x = ~W(i.a), y = W(i.b); const uint8_t c = ca; const uint64_t z = ~R(i.a) + R(i.b) + c; ca = uint64_t(x) + y + c > 0xFFFFFFFFull; R(i.d) = z; }
DO(kAdde) { const uint8_t c = ca; const uint64_t z = R(i.a) + R(i.b) + c; ca = uint64_t(W(i.a)) + W(i.b) + c > 0xFFFFFFFFull; R(i.d) = z; }
DO(kAddze) { const uint8_t c = ca; const uint32_t x = W(i.a); R(i.d) = R(i.a) + c; ca = c && x == 0xFFFFFFFFu; }
DO(kTw) { const int32_t x = int32_t(R(i.a)), y = int32_t(R(i.b)); if ((i.d & 16 && x < y) || (i.d & 8 && x > y) || (i.d & 4 && x == y) || (i.d & 2 && uint32_t(x) < uint32_t(y)) || (i.d & 1 && uint32_t(x) > uint32_t(y))) Bad("its own check failed at", kCode + uint32_t(&i - code_) * 4); }
DO(kTwi) { const int32_t x = int32_t(R(i.a)), y = int32_t(i.imm); if ((i.d & 16 && x < y) || (i.d & 8 && x > y) || (i.d & 4 && x == y) || (i.d & 2 && uint32_t(x) < uint32_t(y)) || (i.d & 1 && uint32_t(x) > uint32_t(y))) Bad("its own check failed at", kCode + uint32_t(&i - code_) * 4); }
DO(kMflr) { R(i.d) = lr; }
DO(kMfctr) { R(i.d) = ctr; }
DO(kMtlr) { lr = R(i.d); }
DO(kMtctr) { ctr = R(i.d); }
DO(kFadds) { f[i.d] = S(f[i.a] + f[i.b]); }
DO(kFsubs) { f[i.d] = S(f[i.a] - f[i.b]); }
DO(kFmuls) { f[i.d] = S(f[i.a] * f[i.c]); }
DO(kFdivs) { f[i.d] = S(f[i.a] / f[i.b]); }
DO(kFmadds) { f[i.d] = S(__builtin_fma(f[i.a], f[i.c], f[i.b])); }
DO(kFmsubs) { f[i.d] = S(__builtin_fma(f[i.a], f[i.c], -f[i.b])); }
DO(kFnmsubs) { f[i.d] = S(-__builtin_fma(f[i.a], f[i.c], -f[i.b])); }
DO(kFnmadds) { f[i.d] = S(-__builtin_fma(f[i.a], f[i.c], f[i.b])); }
DO(kFsqrts) { f[i.d] = S(__builtin_sqrt(f[i.b])); }
DO(kFadd) { f[i.d] = f[i.a] + f[i.b]; }
DO(kFsub) { f[i.d] = f[i.a] - f[i.b]; }
DO(kFmul) { f[i.d] = f[i.a] * f[i.c]; }
DO(kFdiv) { f[i.d] = f[i.a] / f[i.b]; }
DO(kFmadd) { f[i.d] = __builtin_fma(f[i.a], f[i.c], f[i.b]); }
DO(kFmsub) { f[i.d] = __builtin_fma(f[i.a], f[i.c], -f[i.b]); }
DO(kFnmsub) { f[i.d] = -__builtin_fma(f[i.a], f[i.c], -f[i.b]); }
DO(kFnmadd) { f[i.d] = -__builtin_fma(f[i.a], f[i.c], f[i.b]); }
DO(kFsqrt) { f[i.d] = __builtin_sqrt(f[i.b]); }
DO(kFsel) { f[i.d] = f[i.a] >= 0 ? f[i.c] : f[i.b]; }
DO(kFrsp) { f[i.d] = S(f[i.b]); }
DO(kFmr) { fu[i.d] = fu[i.b]; }
DO(kFneg) { fu[i.d] = fu[i.b] ^ 1ull << 63; }
DO(kFabs) { fu[i.d] = fu[i.b] & ~(1ull << 63); }
DO(kFnabs) { fu[i.d] = fu[i.b] | 1ull << 63; }
DO(kFcfid) { f[i.d] = double(int64_t(fu[i.b])); }
DO(kFctiwz) { const double x = f[i.b]; fu[i.d] = x != x ? 0x80000000ull : uint64_t(int64_t(x >= 2147483647.0 ? INT_MAX : x <= -2147483648.0 ? INT_MIN : int32_t(x))); }
DO(kFctidz) { const double x = f[i.b]; fu[i.d] = x != x ? 1ull << 63 : x >= 9.2233720368547758e18 ? uint64_t(LLONG_MAX) : x <= -9.2233720368547758e18 ? 1ull << 63 : uint64_t(int64_t(x)); }
DO(kFctid) { const double x = f[i.b]; fu[i.d] = x != x ? 1ull << 63 : x >= 9.2233720368547758e18 ? uint64_t(LLONG_MAX) : x <= -9.2233720368547758e18 ? 1ull << 63 : uint64_t(std::llrint(x)); }
DO(kFcmpu) { cr[i.d] = Order(f[i.a], f[i.b]); }
DO(kMffs) { fu[i.d] = fpscr; }
DO(kMtfsf) { fpscr = uint32_t(fu[i.b]) & 0xFF; std::fesetround(kRound[fpscr & 3]); }
DO(kVadd) { Vec x; EACH x.f[k] = v[i.a].f[k] + v[i.b].f[k]; v[i.d] = x; }
DO(kVsub) { Vec x; EACH x.f[k] = v[i.a].f[k] - v[i.b].f[k]; v[i.d] = x; }
DO(kVmul) { Vec x; EACH x.f[k] = v[i.a].f[k] * v[i.b].f[k]; v[i.d] = x; }
DO(kVmadd) { Vec x; EACH x.f[k] = v[i.a].f[k] * v[i.b].f[k] + v[i.c].f[k]; v[i.d] = x; } // rounded twice, as the console does
DO(kVnmsub) { Vec x; EACH x.f[k] = -(v[i.a].f[k] * v[i.b].f[k] - v[i.c].f[k]); v[i.d] = x; }
DO(kVdot3) { const Vec x = v[i.a], y = v[i.b]; const float s = (x.f[0] * y.f[0] + x.f[1] * y.f[1]) + x.f[2] * y.f[2]; EACH v[i.d].f[k] = s; }
DO(kVdot4) { const Vec x = v[i.a], y = v[i.b]; const float s = (x.f[0] * y.f[0] + x.f[1] * y.f[1]) + (x.f[2] * y.f[2] + x.f[3] * y.f[3]); EACH v[i.d].f[k] = s; }
DO(kVrsqrte) { Vec x; EACH x.f[k] = 1.0f / __builtin_sqrtf(v[i.b].f[k]); v[i.d] = x; }
DO(kVrefp) { Vec x; EACH x.f[k] = 1.0f / v[i.b].f[k]; v[i.d] = x; }
DO(kVmax) { Vec x; EACH x.f[k] = v[i.a].f[k] > v[i.b].f[k] ? v[i.a].f[k] : v[i.b].f[k]; v[i.d] = x; }
DO(kVmin) { Vec x; EACH x.f[k] = v[i.a].f[k] < v[i.b].f[k] ? v[i.a].f[k] : v[i.b].f[k]; v[i.d] = x; }
DO(kVcmpeqfp) { Vec x; EACH x.u[k] = v[i.a].f[k] == v[i.b].f[k] ? ~0u : 0; v[i.d] = x; }
DO(kVand) { EACH v[i.d].u[k] = v[i.a].u[k] & v[i.b].u[k]; }
DO(kVandc) { EACH v[i.d].u[k] = v[i.a].u[k] & ~v[i.b].u[k]; }
DO(kVor) { EACH v[i.d].u[k] = v[i.a].u[k] | v[i.b].u[k]; }
DO(kVxor) { EACH v[i.d].u[k] = v[i.a].u[k] ^ v[i.b].u[k]; }
DO(kVnor) { EACH v[i.d].u[k] = ~(v[i.a].u[k] | v[i.b].u[k]); }
DO(kVsel) { EACH v[i.d].u[k] = (v[i.a].u[k] & ~v[i.c].u[k]) | (v[i.b].u[k] & v[i.c].u[k]); }
DO(kVslw) { EACH v[i.d].u[k] = v[i.a].u[k] << (v[i.b].u[k] & 31); }
DO(kVcfsx) { const float q = 1.0f / float(1u << i.a); EACH v[i.d].f[k] = float(v[i.b].s[k]) * q; }
DO(kVspltisw) { EACH v[i.d].u[k] = i.imm; }
DO(kVspltw) { const uint32_t x = v[i.b].u[i.a]; EACH v[i.d].u[k] = x; }
DO(kVmrghw) { const Vec x = v[i.a], y = v[i.b]; v[i.d] = Vec{{{x.u[0], y.u[0], x.u[1], y.u[1]}}}; }
DO(kVmrglw) { const Vec x = v[i.a], y = v[i.b]; v[i.d] = Vec{{{x.u[2], y.u[2], x.u[3], y.u[3]}}}; }
DO(kVpermwi) { const Vec x = v[i.b]; EACH v[i.d].u[k] = x.u[i.imm >> (6 - 2 * k) & 3]; }
DO(kVrlimi) { const Vec x = v[i.b]; EACH if (i.imm & (8 >> k)) v[i.d].u[k] = x.u[(k + i.c) & 3]; }
DO(kVupkd3d) { Bits t; const uint32_t x = v[i.b].u[3]; t.f = 3; t.s += int16_t(x >> 16); v[i.d].f[0] = t.f; t.f = 3; t.s += int16_t(x); v[i.d].f[1] = t.f; v[i.d].f[2] = 0; v[i.d].f[3] = 1; }

void Cpu::Run(uint32_t at) {
  static const void *const labels[] = {
#define X(n) &&L_##n,
    OPS(X)
#undef X
    &&F_0, &&F_1, &&F_2, &&F_3, &&F_4, &&F_5, &&F_6, &&F_7, &&F_8, &&F_9, &&F_10, &&F_11, &&F_12, &&F_13, &&F_14, &&F_15, &&F_16, &&F_17, &&F_18, &&F_19, &&F_20, &&F_21, &&F_22, &&F_23, &&F_24, &&F_25, &&F_26, &&F_27, &&F_28, &&F_29, &&F_30, &&F_31, &&F_32, &&F_33, &&F_34, &&F_35, &&F_36, &&F_37, &&F_38, &&F_39, &&F_40, &&F_41, &&F_42, &&F_43, &&F_44, &&F_45, &&F_46, &&F_47, &&F_48, &&F_49, &&F_50, &&F_51, &&F_52, &&F_53, &&F_54, &&F_55, &&F_56, &&F_57, &&F_58, &&F_59, &&F_60, &&F_61, &&F_62, &&F_63, &&F_64, &&F_65, &&F_66, &&F_67, &&F_68, &&F_69, &&F_70, &&F_71, &&F_72, &&F_73, &&F_74, &&F_75, &&F_76, &&F_77, &&F_78, &&F_79, &&F_80, &&F_81, &&F_82, &&F_83, &&F_84, &&F_85, &&F_86, &&F_87, &&F_88, &&F_89, &&F_90, &&F_91, &&F_92, &&F_93, &&F_94, &&F_95, &&F_96, &&F_97, &&F_98, &&F_99, &&F_100, &&F_101, &&F_102, &&F_103, &&F_104, &&F_105, &&F_106, &&F_107, &&F_108, &&F_109, &&F_110, &&F_111, &&F_112, &&F_113, &&F_114, &&F_115, &&F_116, &&F_117, &&F_118, &&F_119,
  };
  if (++calls > 40'000'000) { calls = 0; Bad("it does not end", at); }
  uint8_t *const m = mem; In *const cells = code_, *ip;
  auto cell = [&](uint32_t a) -> In * { if (a - kCode >= kCodeEnd - kCode || a & 3) Bad("jump to", a); return cells + (a - kCode) / 4; };
#ifdef NEON_COUNT
#define SAW(n) do { count += (n); if (!hits.empty()) for (int k_ = 0; k_ < (n); ++k_) ++hits[size_t(ip - cells) + k_]; } while (0)
#else
#define SAW(n) (void)0
#endif
#define NEXT goto *labels[ip->op]
#define AT(n) L_##n: SAW(1);
  ip = cell(at); NEXT;

  L_kDecode: Prepare(uint32_t(ip - cells)); NEXT;
  AT(kHook) hooks_[ip->imm](*this); if (!lr) return; ip = cell(uint32_t(lr)); NEXT;
  L_kShort: if (const uint32_t then = shorts_[ip->to](*this, kCode + uint32_t(ip - cells) * 4)) { if (then != kDone) { ip = cell(then); NEXT; } if (!lr) return; ip = cell(uint32_t(lr)); NEXT; } goto *labels[ip->own];
  AT(kBad) { char t[120]; std::snprintf(t, sizeof t, "Neon stopped: an unknown instruction %08X at %08X, called from %08X", ip->to, kCode + uint32_t(ip - cells) * 4, uint32_t(lr)); throw Fault(t); }
  AT(kB) ip = cells + ip->to; NEXT;
  AT(kBl) lr = ip->imm; if (__builtin_expect(++calls > 40'000'000, 0)) { calls = 0; Bad("it does not end at", ip->imm); } ip = cells + ip->to; NEXT;
  AT(kBt) ip = cr[ip->a] & ip->b ? cells + ip->to : ip + 1; NEXT;
  AT(kBf) ip = cr[ip->a] & ip->b ? ip + 1 : cells + ip->to; NEXT;
  AT(kBdnz) ip = uint32_t(--ctr) ? cells + ip->to : ip + 1; NEXT;
  AT(kBdz) ip = uint32_t(--ctr) ? ip + 1 : cells + ip->to; NEXT;
  AT(kBc) { const uint32_t o = ip->d; if (!(o & 4)) --ctr; const bool n = o & 4 || (uint32_t(ctr) != 0) != bool(o & 2), c = o & 16 || bool(cr[ip->a] & ip->b) == bool(o & 8); ip = n && c ? cells + ip->to : ip + 1; } NEXT;
  AT(kBclr) { const uint32_t o = ip->d; if (!(o & 4)) --ctr; const bool n = o & 4 || (uint32_t(ctr) != 0) != bool(o & 2), c = o & 16 || bool(cr[ip->a] & ip->b) == bool(o & 8); if (n && c) { if (!lr) return; ip = cell(uint32_t(lr)); } else ++ip; } NEXT;
  AT(kBlr) if (!lr) return; ip = cell(uint32_t(lr)); NEXT;
  AT(kBctr) ip = cell(uint32_t(ctr)); NEXT;
  AT(kBctrl) lr = ip->imm; ip = cell(uint32_t(ctr)); NEXT;
#define X(n) AT(n) Do<n>(*ip, m); ++ip; NEXT;
  PLAIN(X)
#undef X
  F_0: SAW(4); Do<kLd>(ip[0], m); Do<kAddi>(ip[1], m); Do<kStd>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_1: SAW(4); Do<kStd>(ip[0], m); Do<kStd>(ip[1], m); Do<kStd>(ip[2], m); Do<kStw>(ip[3], m); ip += 4; NEXT;
  F_2: SAW(4); Do<kLd>(ip[0], m); Do<kLd>(ip[1], m); Do<kLd>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_3: SAW(4); Do<kRlwinm>(ip[0], m); Do<kAdd>(ip[1], m); Do<kStfs>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_4: SAW(4); Do<kLi>(ip[0], m); Do<kOri>(ip[1], m); Do<kLi>(ip[2], m); Do<kOri>(ip[3], m); ip += 4; NEXT;
  F_5: SAW(4); Do<kAdd>(ip[0], m); Do<kStfs>(ip[1], m); Do<kLwz>(ip[2], m); Do<kRlwinm>(ip[3], m); ip += 4; NEXT;
  F_6: SAW(4); Do<kStfs>(ip[0], m); Do<kLwz>(ip[1], m); Do<kAddi>(ip[2], m); Do<kStw>(ip[3], m); ip += 4; NEXT;
  F_7: SAW(4); Do<kLi>(ip[0], m); Do<kFmr>(ip[1], m); Do<kLi>(ip[2], m); Do<kFmr>(ip[3], m); ip += 4; NEXT;
  F_8: SAW(4); Do<kStfs>(ip[0], m); Do<kLwz>(ip[1], m); Do<kRlwinm>(ip[2], m); Do<kAdd>(ip[3], m); ip += 4; NEXT;
  F_9: SAW(4); Do<kLwzx>(ip[0], m); Do<kLwz>(ip[1], m); Do<kRlwinm>(ip[2], m); Do<kAdd>(ip[3], m); ip += 4; NEXT;
  F_10: SAW(4); Do<kStwu>(ip[0], m); Do<kLi>(ip[1], m); Do<kLi>(ip[2], m); Do<kOri>(ip[3], m); ip += 4; NEXT;
  F_11: SAW(4); Do<kRlwinm>(ip[0], m); Do<kStfsx>(ip[1], m); Do<kLwz>(ip[2], m); Do<kAdd>(ip[3], m); ip += 4; NEXT;
  F_12: SAW(4); Do<kLi>(ip[0], m); Do<kOri>(ip[1], m); Do<kLwzx>(ip[2], m); Do<kLwzx>(ip[3], m); ip += 4; NEXT;
  F_13: SAW(4); Do<kLwz>(ip[0], m); Do<kLwzx>(ip[1], m); Do<kLwzx>(ip[2], m); Do<kCmpw>(ip[3], m); ip += 4; NEXT;
  F_14: SAW(4); Do<kStfd>(ip[0], m); Do<kStfd>(ip[1], m); Do<kStfd>(ip[2], m); Do<kStfd>(ip[3], m); ip += 4; NEXT;
  F_15: SAW(4); Do<kLfd>(ip[0], m); Do<kLfd>(ip[1], m); Do<kLfd>(ip[2], m); Do<kLfd>(ip[3], m); ip += 4; NEXT;
  F_16: SAW(4); Do<kStwu>(ip[0], m); Do<kLi>(ip[1], m); Do<kFmr>(ip[2], m); Do<kLi>(ip[3], m); ip += 4; NEXT;
  F_17: SAW(4); Do<kOri>(ip[0], m); Do<kLwz>(ip[1], m); Do<kLi>(ip[2], m); Do<kOri>(ip[3], m); ip += 4; NEXT;
  F_18: SAW(4); Do<kFmr>(ip[0], m); Do<kLi>(ip[1], m); Do<kFmr>(ip[2], m); Do<kOri>(ip[3], m); ip += 4; NEXT;
  F_19: SAW(4); Do<kAddi>(ip[0], m); Do<kLwz>(ip[1], m); Do<kMtlr>(ip[2], m); Do<kLd>(ip[3], m); ip += 4; NEXT;
  F_20: SAW(4); Do<kMflr>(ip[0], m); Do<kStw>(ip[1], m); Do<kStd>(ip[2], m); Do<kStwu>(ip[3], m); ip += 4; NEXT;
  F_21: SAW(4); Do<kLfs>(ip[0], m); Do<kStfs>(ip[1], m); Do<kLfs>(ip[2], m); Do<kStfs>(ip[3], m); ip += 4; NEXT;
  F_22: SAW(4); Do<kRlwinm>(ip[0], m); Do<kAdd>(ip[1], m); Do<kStw>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_23: SAW(4); Do<kAdd>(ip[0], m); Do<kLwz>(ip[1], m); Do<kAddi>(ip[2], m); Do<kStw>(ip[3], m); ip += 4; NEXT;
  F_24: SAW(4); Do<kLwz>(ip[0], m); Do<kAdd>(ip[1], m); Do<kLwz>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_25: SAW(4); Do<kLwz>(ip[0], m); Do<kAdd>(ip[1], m); Do<kLwzx>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_26: SAW(4); Do<kLwz>(ip[0], m); Do<kRlwinm>(ip[1], m); Do<kRlwinm>(ip[2], m); Do<kOr>(ip[3], m); ip += 4; NEXT;
  F_27: SAW(4); Do<kLi>(ip[0], m); Do<kOri>(ip[1], m); Do<kLi>(ip[2], m); Do<kOr>(ip[3], m); ip += 4; NEXT;
  F_28: SAW(4); Do<kOri>(ip[0], m); Do<kLwz>(ip[1], m); Do<kFmr>(ip[2], m); Do<kStwx>(ip[3], m); ip += 4; NEXT;
  F_29: SAW(4); Do<kOri>(ip[0], m); Do<kLwzx>(ip[1], m); Do<kOr>(ip[2], m); Do<kLwzx>(ip[3], m); ip += 4; NEXT;
  F_30: SAW(4); Do<kLi>(ip[0], m); Do<kFmr>(ip[1], m); Do<kOri>(ip[2], m); Do<kOri>(ip[3], m); ip += 4; NEXT;
  F_31: SAW(4); Do<kLi>(ip[0], m); Do<kLwzx>(ip[1], m); Do<kLwzx>(ip[2], m); Do<kOri>(ip[3], m); ip += 4; NEXT;
  F_32: SAW(4); Do<kLi>(ip[0], m); Do<kLi>(ip[1], m); Do<kOri>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_33: SAW(4); Do<kFcfid>(ip[0], m); Do<kLfd>(ip[1], m); Do<kFcfid>(ip[2], m); Do<kLfd>(ip[3], m); ip += 4; NEXT;
  F_34: SAW(4); Do<kStwx>(ip[0], m); Do<kLwz>(ip[1], m); Do<kAdd>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_35: SAW(4); Do<kRlwinm>(ip[0], m); Do<kRlwinm>(ip[1], m); Do<kRlwinm>(ip[2], m); Do<kRlwinm>(ip[3], m); ip += 4; NEXT;
  F_36: SAW(4); Do<kFcfid>(ip[0], m); Do<kFcfid>(ip[1], m); Do<kFrsp>(ip[2], m); Do<kFrsp>(ip[3], m); ip += 4; NEXT;
  F_37: SAW(4); Do<kLi>(ip[0], m); Do<kStd>(ip[1], m); Do<kRlwinm>(ip[2], m); Do<kStd>(ip[3], m); ip += 4; NEXT;
  F_38: SAW(4); Do<kOr>(ip[0], m); Do<kLwzx>(ip[1], m); Do<kLwzx>(ip[2], m); Do<kRlwinm>(ip[3], m); ip += 4; NEXT;
  F_39: SAW(4); Do<kLi>(ip[0], m); Do<kCmpwi>(ip[1], m); Do<kLfd>(ip[2], m); Do<kLfd>(ip[3], m); ip += 4; NEXT;
  F_40: SAW(4); Do<kFrsp>(ip[0], m); Do<kLfs>(ip[1], m); Do<kFrsp>(ip[2], m); Do<kLi>(ip[3], m); ip += 4; NEXT;
  F_41: SAW(4); Do<kLi>(ip[0], m); Do<kStd>(ip[1], m); Do<kLi>(ip[2], m); Do<kStd>(ip[3], m); ip += 4; NEXT;
  F_42: SAW(4); Do<kOri>(ip[0], m); Do<kOri>(ip[1], m); Do<kRlwinm>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_43: SAW(4); Do<kOri>(ip[0], m); Do<kFmuls>(ip[1], m); Do<kFmuls>(ip[2], m); Do<kFmuls>(ip[3], m); ip += 4; NEXT;
  F_44: SAW(4); Do<kLfs>(ip[0], m); Do<kLi>(ip[1], m); Do<kStfs>(ip[2], m); Do<kLfs>(ip[3], m); ip += 4; NEXT;
  F_45: SAW(4); Do<kLwz>(ip[0], m); Do<kAddi>(ip[1], m); Do<kStw>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_46: SAW(4); Do<kAdd>(ip[0], m); Do<kStw>(ip[1], m); Do<kLwz>(ip[2], m); Do<kAdd>(ip[3], m); ip += 4; NEXT;
  F_47: SAW(4); Do<kLwzx>(ip[0], m); Do<kOr>(ip[1], m); Do<kLwzx>(ip[2], m); Do<kRlwinm>(ip[3], m); ip += 4; NEXT;
  F_48: SAW(4); Do<kAdd>(ip[0], m); Do<kLwzx>(ip[1], m); Do<kLwz>(ip[2], m); Do<kRlwinm>(ip[3], m); ip += 4; NEXT;
  F_49: SAW(4); Do<kLfs>(ip[0], m); Do<kOr>(ip[1], m); Do<kStfs>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_50: SAW(4); Do<kAddi>(ip[0], m); Do<kLvx>(ip[1], m); Do<kAddi>(ip[2], m); Do<kVmadd>(ip[3], m); ip += 4; NEXT;
  F_51: SAW(4); Do<kVmadd>(ip[0], m); Do<kStvx>(ip[1], m); Do<kLfs>(ip[2], m); Do<kStfs>(ip[3], m); ip += 4; NEXT;
  F_52: SAW(4); Do<kAddi>(ip[0], m); Do<kLvx>(ip[1], m); Do<kAddi>(ip[2], m); Do<kVspltw>(ip[3], m); ip += 4; NEXT;
  F_53: SAW(4); Do<kLvx>(ip[0], m); Do<kAddi>(ip[1], m); Do<kVmadd>(ip[2], m); Do<kLvx>(ip[3], m); ip += 4; NEXT;
  F_54: SAW(4); Do<kVspltw>(ip[0], m); Do<kVspltw>(ip[1], m); Do<kLvx>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_55: SAW(4); Do<kOr>(ip[0], m); Do<kLfs>(ip[1], m); Do<kLfs>(ip[2], m); Do<kFmr>(ip[3], m); ip += 4; NEXT;
  F_56: SAW(4); Do<kLfs>(ip[0], m); Do<kLfs>(ip[1], m); Do<kFadds>(ip[2], m); Do<kStfs>(ip[3], m); ip += 4; NEXT;
  F_57: SAW(4); Do<kFmuls>(ip[0], m); Do<kStfs>(ip[1], m); Do<kLfs>(ip[2], m); Do<kFmuls>(ip[3], m); ip += 4; NEXT;
  F_58: SAW(4); Do<kLfs>(ip[0], m); Do<kFmuls>(ip[1], m); Do<kStfs>(ip[2], m); Do<kLfs>(ip[3], m); ip += 4; NEXT;
  F_59: SAW(4); Do<kMflr>(ip[0], m); Do<kStw>(ip[1], m); Do<kStd>(ip[2], m); Do<kStd>(ip[3], m); ip += 4; NEXT;
  F_60: SAW(4); Do<kLfs>(ip[0], m); Do<kFmuls>(ip[1], m); Do<kLfs>(ip[2], m); Do<kLfs>(ip[3], m); ip += 4; NEXT;
  F_61: SAW(4); Do<kStfs>(ip[0], m); Do<kAddi>(ip[1], m); Do<kLwz>(ip[2], m); Do<kMtlr>(ip[3], m); ip += 4; NEXT;
  F_62: SAW(4); Do<kStwu>(ip[0], m); Do<kOr>(ip[1], m); Do<kLi>(ip[2], m); Do<kOr>(ip[3], m); ip += 4; NEXT;
  F_63: SAW(4); Do<kFmadds>(ip[0], m); Do<kFmadds>(ip[1], m); Do<kLfs>(ip[2], m); Do<kFcmpu>(ip[3], m); ip += 4; NEXT;
  F_64: SAW(4); Do<kFrsp>(ip[0], m); Do<kLi>(ip[1], m); Do<kLfs>(ip[2], m); Do<kFdivs>(ip[3], m); ip += 4; NEXT;
  F_65: SAW(4); Do<kLfs>(ip[0], m); Do<kFmr>(ip[1], m); Do<kFmr>(ip[2], m); Do<kFmr>(ip[3], m); ip += 4; NEXT;
  F_66: SAW(4); Do<kAddi>(ip[0], m); Do<kAddi>(ip[1], m); Do<kAddi>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_67: SAW(4); Do<kLwz>(ip[0], m); Do<kAdd>(ip[1], m); Do<kMulli>(ip[2], m); Do<kLwzx>(ip[3], m); ip += 4; NEXT;
  F_68: SAW(4); Do<kLwz>(ip[0], m); Do<kCmpwi>(ip[1], m); Do<kAddi>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_69: SAW(4); Do<kLfsx>(ip[0], m); Do<kCmpwi>(ip[1], m); Do<kLfsx>(ip[2], m); Do<kFmuls>(ip[3], m); ip += 4; NEXT;
  F_70: SAW(4); Do<kLwzx>(ip[0], m); Do<kLwzx>(ip[1], m); Do<kLwz>(ip[2], m); Do<kAdd>(ip[3], m); ip += 4; NEXT;
  F_71: SAW(4); Do<kOr>(ip[0], m); Do<kLhzx>(ip[1], m); Do<kLhzx>(ip[2], m); Do<kLhzx>(ip[3], m); ip += 4; NEXT;
  F_72: SAW(4); Do<kMulli>(ip[0], m); Do<kAdd>(ip[1], m); Do<kLfs>(ip[2], m); Do<kLfs>(ip[3], m); ip += 4; NEXT;
  F_73: SAW(4); Do<kLwz>(ip[0], m); Do<kAddi>(ip[1], m); Do<kStw>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_74: SAW(4); Do<kStw>(ip[0], m); Do<kStw>(ip[1], m); Do<kStw>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_75: SAW(4); Do<kLfs>(ip[0], m); Do<kLfs>(ip[1], m); Do<kAddi>(ip[2], m); Do<kFadds>(ip[3], m); ip += 4; NEXT;
  F_76: SAW(4); Do<kAddi>(ip[0], m); Do<kFadds>(ip[1], m); Do<kStfs>(ip[2], m); Do<kLfs>(ip[3], m); ip += 4; NEXT;
  F_77: SAW(4); Do<kStfs>(ip[0], m); Do<kLfs>(ip[1], m); Do<kLwz>(ip[2], m); Do<kLfs>(ip[3], m); ip += 4; NEXT;
  F_78: SAW(4); Do<kStfs>(ip[0], m); Do<kStfs>(ip[1], m); Do<kStfs>(ip[2], m); Do<kStfs>(ip[3], m); ip += 4; NEXT;
  F_79: SAW(4); Do<kLwz>(ip[0], m); Do<kLwz>(ip[1], m); Do<kStw>(ip[2], m); Do<kStw>(ip[3], m); ip += 4; NEXT;
  F_80: SAW(4); Do<kLfs>(ip[0], m); Do<kAddi>(ip[1], m); Do<kFsubs>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_81: SAW(4); Do<kAddi>(ip[0], m); Do<kFsubs>(ip[1], m); Do<kStfs>(ip[2], m); Do<kLfsx>(ip[3], m); ip += 4; NEXT;
  F_82: SAW(4); Do<kAddi>(ip[0], m); Do<kStw>(ip[1], m); Do<kStw>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_83: SAW(4); Do<kStw>(ip[0], m); Do<kLwz>(ip[1], m); Do<kLwz>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_84: SAW(4); Do<kFsubs>(ip[0], m); Do<kStfs>(ip[1], m); Do<kFsubs>(ip[2], m); Do<kStfs>(ip[3], m); ip += 4; NEXT;
  F_85: SAW(4); Do<kLwz>(ip[0], m); Do<kLfs>(ip[1], m); Do<kAddicR>(ip[2], m); Do<kFadds>(ip[3], m); ip += 4; NEXT;
  F_86: SAW(4); Do<kAddi>(ip[0], m); Do<kFadds>(ip[1], m); Do<kStw>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_87: SAW(4); Do<kLwz>(ip[0], m); Do<kCmpwi>(ip[1], m); Do<kLwz>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_88: SAW(4); Do<kStw>(ip[0], m); Do<kAddi>(ip[1], m); Do<kStw>(ip[2], m); Do<kCmpwi>(ip[3], m); ip += 4; NEXT;
  F_89: SAW(4); Do<kOr>(ip[0], m); Do<kLfs>(ip[1], m); Do<kFmr>(ip[2], m); Do<kFmr>(ip[3], m); ip += 4; NEXT;
  F_90: SAW(4); Do<kFsubs>(ip[0], m); Do<kOri>(ip[1], m); Do<kLfs>(ip[2], m); Do<kFmr>(ip[3], m); ip += 4; NEXT;
  F_91: SAW(4); Do<kFadds>(ip[0], m); Do<kOri>(ip[1], m); Do<kFadds>(ip[2], m); Do<kLfs>(ip[3], m); ip += 4; NEXT;
  F_92: SAW(4); Do<kLi>(ip[0], m); Do<kLi>(ip[1], m); Do<kOri>(ip[2], m); Do<kOri>(ip[3], m); ip += 4; NEXT;
  F_93: SAW(4); Do<kLwz>(ip[0], m); Do<kLwz>(ip[1], m); Do<kLwz>(ip[2], m); Do<kLwz>(ip[3], m); ip += 4; NEXT;
  F_94: SAW(4); Do<kLwz>(ip[0], m); Do<kAnd>(ip[1], m); Do<kLi>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_95: SAW(4); Do<kMflr>(ip[0], m); Do<kStw>(ip[1], m); Do<kStwu>(ip[2], m); Do<kLi>(ip[3], m); ip += 4; NEXT;
  F_96: SAW(4); Do<kOri>(ip[0], m); Do<kLi>(ip[1], m); Do<kLwz>(ip[2], m); Do<kLwzx>(ip[3], m); ip += 4; NEXT;
  F_97: SAW(4); Do<kStd>(ip[0], m); Do<kLfd>(ip[1], m); Do<kLfd>(ip[2], m); Do<kFcfid>(ip[3], m); ip += 4; NEXT;
  F_98: SAW(4); Do<kFcfid>(ip[0], m); Do<kFrsp>(ip[1], m); Do<kLfs>(ip[2], m); Do<kFrsp>(ip[3], m); ip += 4; NEXT;
  F_99: SAW(4); Do<kAdd>(ip[0], m); Do<kRlwinm>(ip[1], m); Do<kAdd>(ip[2], m); Do<kStfs>(ip[3], m); ip += 4; NEXT;
  F_100: SAW(4); Do<kLi>(ip[0], m); Do<kAdd>(ip[1], m); Do<kOri>(ip[2], m); Do<kAddi>(ip[3], m); ip += 4; NEXT;
  F_101: SAW(4); Do<kRlwinm>(ip[0], m); Do<kRlwinm>(ip[1], m); Do<kStd>(ip[2], m); Do<kLi>(ip[3], m); ip += 4; NEXT;
  F_102: SAW(3); Do<kFmr>(ip[0], m); Do<kFmr>(ip[1], m); Do<kFmr>(ip[2], m); ip += 3; NEXT;
  F_103: SAW(3); Do<kLwz>(ip[0], m); Do<kLwzx>(ip[1], m); Do<kCmpwi>(ip[2], m); ip += 3; NEXT;
  F_104: SAW(3); Do<kRlwinm>(ip[0], m); Do<kAdd>(ip[1], m); Do<kStfs>(ip[2], m); ip += 3; NEXT;
  F_105: SAW(3); Do<kAddi>(ip[0], m); Do<kAddi>(ip[1], m); Do<kAddi>(ip[2], m); ip += 3; NEXT;
  F_106: SAW(3); Do<kAddi>(ip[0], m); Do<kAddi>(ip[1], m); Do<kCmpwi>(ip[2], m); ip += 3; NEXT;
  F_107: SAW(3); Do<kStw>(ip[0], m); Do<kStw>(ip[1], m); Do<kStw>(ip[2], m); ip += 3; NEXT;
  F_108: SAW(3); Do<kAddi>(ip[0], m); Do<kLwz>(ip[1], m); Do<kMtlr>(ip[2], m); ip += 3; NEXT;
  F_109: SAW(3); Do<kAddi>(ip[0], m); Do<kRlwinm>(ip[1], m); Do<kCmpwi>(ip[2], m); ip += 3; NEXT;
  F_110: SAW(2); Do<kLwzx>(ip[0], m); Do<kCmpwi>(ip[1], m); ip += 2; NEXT;
  F_111: SAW(2); Do<kAddi>(ip[0], m); Do<kAddi>(ip[1], m); ip += 2; NEXT;
  F_112: SAW(2); Do<kCmpwi>(ip[0], m); Do<kRlwinm>(ip[1], m); ip += 2; NEXT;
  F_113: SAW(2); Do<kAddi>(ip[0], m); Do<kStw>(ip[1], m); ip += 2; NEXT;
  F_114: SAW(2); Do<kAdd>(ip[0], m); Do<kStfs>(ip[1], m); ip += 2; NEXT;
  F_115: SAW(2); Do<kStfs>(ip[0], m); Do<kMtctr>(ip[1], m); ip += 2; NEXT;
  F_116: SAW(2); Do<kOr>(ip[0], m); Do<kFmr>(ip[1], m); ip += 2; NEXT;
  F_117: SAW(2); Do<kLd>(ip[0], m); Do<kLd>(ip[1], m); ip += 2; NEXT;
  F_118: SAW(2); Do<kOr>(ip[0], m); Do<kOr>(ip[1], m); ip += 2; NEXT;
  F_119: SAW(2); Do<kLwz>(ip[0], m); Do<kCmpwi>(ip[1], m); ip += 2; NEXT;
}

}  // namespace neon
