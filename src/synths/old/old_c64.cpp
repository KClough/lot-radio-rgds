// See old_c64.h
#include "old_c64.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace old {

std::vector<uint8_t> FromD64(const std::vector<uint8_t> &d, std::string *why) {
  auto sectors = [](int t) { return t < 18 ? 21 : t < 25 ? 19 : t < 31 ? 18 : 17; };
  auto at = [&](int t, int s) -> const uint8_t * {
    if (t < 1 || t > 35 || s >= sectors(t)) return nullptr;
    size_t n = size_t(s); for (int i = 1; i < t; ++i) n += size_t(sectors(i)); return (n + 1) * 256 <= d.size() ? &d[n * 256] : nullptr;
  };
  const uint8_t *b = at(18, 1); std::vector<uint8_t> o;
  if (b) for (int e = 0; e < 8; ++e) if ((b[e * 32 + 2] & 7) == 2) { // the first program on the disk
    int t = b[e * 32 + 3], s = b[e * 32 + 4];
    for (int n = 0; t && n < 700; ++n) { const uint8_t *p = at(t, s); if (!p) break; if (!p[0]) { o.insert(o.end(), p + 2, p + p[1] + 1); return o; } o.insert(o.end(), p + 2, p + 256); t = p[0]; s = p[1]; }
    break;
  }
  if (why) *why = "there is no whole program on the disk"; return {};
}

bool C64::Start(const std::vector<uint8_t> &prg, std::string *why) {
  if (prg.size() < 16 || prg.size() > 50000) { if (why) *why = "this is not a program"; return false; }
  const uint16_t to = uint16_t(prg[0] | prg[1] << 8); ram_.fill(0); colour_.fill(0); if (size_t(to) + prg.size() - 2 > 0xD000) { if (why) *why = "the program is too long"; return false; }
  memcpy(&ram_[to], &prg[2], prg.size() - 2);
  int from = 0; for (size_t i = 6; i < 14; ++i) if (prg[i] == 0x9E) { for (++i; i < 14 && prg[i] >= '0' && prg[i] <= '9'; ++i) from = from * 10 + prg[i] - '0'; break; } // SYS and its number
  if (from < to || from >= to + int(prg.size())) { if (why) *why = "the program has no beginning"; return false; }
  ram_[0xC5] = 64; ram_[1] = 0x37; ram_[0x314] = 0x31; ram_[0x315] = 0xEA; ram_[0x318] = 0x47; ram_[0x319] = 0xFE; ram_[0x28A] = 0;
  uint32_t r = 0x2545F491; for (uint8_t &v : chance_) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; v = uint8_t(r >> 8); } // the program takes its chance out of the ROM
  cpu_ = mos::Cpu(); cpu_.p = mos::kOne; cpu_.s = 0xF6; cpu_.pc = uint16_t(from); clock_ = end_ = 0; irq_ = 16421; lost_ = false; return true;
}

uint8_t C64::Far(uint16_t a) {
  if (a >= 0xE000) return chance_[a & 255]; // only read as numbers: the processor itself never comes here
  if (a == 0xDC00) return uint8_t(0x7F & ~stick_);
  if (a == 0xDC01) return 0xFF;
  if (a >= 0xD800 && a < 0xDC00) return uint8_t(colour_[size_t(a - 0xD800)] | 0xF0);
  if (a == 0xD012) return uint8_t((clock_ % 19656) / 63);
  return 0xFF;
}

bool C64::Rom() {
  switch (cpu_.pc) {
    case 0xEA31: // the end of the interrupt: which key is down
      ram_[0xC5] = ram_[0xCB] = uint8_t(key_); ram_[0x28D] = shift_; clock_ += key_ == 64 ? 300 : 1300;
      cpu_.y = cpu_.Pull(*this); cpu_.x = cpu_.Pull(*this); cpu_.a = cpu_.Pull(*this); cpu_.Rti(*this); return true;
    case 0xFF84: irq_ = clock_ + 16421; [[fallthrough]]; // the timer begins
    case 0xFFB7: case 0xFFBA: case 0xFFBD: case 0xFFD2: case 0xFFD5: case 0xFFD8: case 0xFFE7: cpu_.Rts(*this); clock_ += 40; return true;
    default: return false;
  }
}

void C64::Frame(int stick, int key, bool shift) {
  stick_ = stick; key_ = key; shift_ = shift; end_ += 19656; int row = 0; const int64_t top = end_ - 19656;
  while (clock_ < end_ && !lost_) {
    if (row < 25 && clock_ - top >= (51 + row * 8) * 63) { clock_ += 43; ++row; } // once in each row of signs the picture stops the processor
    if (clock_ >= irq_ && !(cpu_.p & mos::kI)) {
      irq_ += 16421; if (irq_ < clock_) irq_ = clock_ + 16421;
      cpu_.Interrupt(*this, uint16_t(ram_[0x315] << 8 | ram_[0x314])); cpu_.Push(*this, cpu_.a); cpu_.Push(*this, cpu_.x); cpu_.Push(*this, cpu_.y); clock_ += 36;
    }
    if (cpu_.pc >= 0xD000) { if (!Rom()) lost_ = true; continue; }
    clock_ += cpu_.Step(*this);
  }
}

uint32_t C64::Rgb(int i) {
  // PAL: each colour is a brightness and an angle of the colour signal; five have no colour. Measured from the colours of an emulator
  static const std::array<uint32_t, 16> kTable = [] {
    static const double y[16] = {0, 255, 86, 174, 107, 141, 70, 207, 107, 70, 141, 86, 135, 207, 135, 174}, a[16] = {0, 0, 109, -67, 56, -118, -4, 173, 129, 146, 109, 0, 0, -118, -4, 0};
    std::array<uint32_t, 16> t{};
    for (size_t i = 0; i < 16; ++i) {
      const double r = a[i] * 3.14159265 / 180, u = a[i] ? 44 * std::cos(r) : 0, v = a[i] ? 44 * std::sin(r) : 0; auto b = [](double q) { return uint32_t(std::clamp(q, 0.0, 255.0) + 0.5); };
      t[i] = 0xFF000000 | b(y[i] + v / 0.877) << 16 | b(y[i] - 0.395 * u - 0.581 * v) << 8 | b(y[i] + u / 0.492);
    }
    return t;
  }();
  return kTable[size_t(i & 15)];
}

const std::array<uint8_t, 8> &SignOf(uint8_t code) {
  static const std::array<uint8_t, 8> kSigns[] = {
      {0x00, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F}, // a block with a gap
      {0x3C, 0x7E, 0xFF, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C}, // a ball
      {0x36, 0x7F, 0x7F, 0x7F, 0x3E, 0x1C, 0x08, 0x00}, // a heart
      {0x08, 0x1C, 0x3E, 0x7F, 0x3E, 0x1C, 0x08, 0x00}, // a diamond
      {0x18, 0x18, 0x18, 0xFF, 0xFF, 0x18, 0x18, 0x18}, // a cross
      {0xFF, 0x7F, 0x3F, 0x1F, 0x0F, 0x07, 0x03, 0x01}, // a triangle
      {0x3C, 0x66, 0xC3, 0x81, 0x81, 0xC3, 0x66, 0x3C}, // a ring
      {0xF0, 0xF0, 0xF0, 0xF0, 0x0F, 0x0F, 0x0F, 0x0F}, // two quarters
      {0xC3, 0xE7, 0x7E, 0x3C, 0x3C, 0x7E, 0xE7, 0xC3}, // a cross that lies
      {0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0}, // the left half
      {0xFF, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80}, // a corner
      {0xCC, 0xCC, 0x33, 0x33, 0xCC, 0xCC, 0x33, 0x33}, // a chess board
      {0x00, 0x00, 0x00, 0x00, 0x0F, 0x0F, 0x0F, 0x0F}, // one quarter
      {0xFF, 0xFF, 0xFF, 0xFF, 0xF0, 0xF0, 0xF0, 0xF0}, // three quarters
      {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, // a block
      {0x00, 0x66, 0x3C, 0xFF, 0x3C, 0x66, 0x00, 0x00}, // a star
  };
  static const uint8_t kCodes[16] = {0xCF, 0x51, 0x53, 0x5A, 0x5B, 0x5F, 0x57, 0x7F, 0x56, 0x61, 0x4F, 0x66, 0x6C, 0xEC, 0xA0, 0x2A};
  for (int i = 0; i < 16; ++i) if (kCodes[i] == code) return kSigns[i];
  return kSigns[14];
}

}  // namespace old
