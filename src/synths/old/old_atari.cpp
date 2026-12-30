// See old_atari.h
#include "old_atari.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace old {

namespace {
constexpr int kFirst = 8, kLast = 248;   // ANTIC draws from line 8 to 247
constexpr int kPicture = 8 + 16 + 8 + 1; // the first line of Picture(): the list begins with 16 empty lines and the line of text
}

bool Atari::Start(const std::vector<uint8_t> &d, std::string *why) {
  auto no = [&](const char *s) { if (why) *why = s; return false; };
  if (d.size() < 16 + 128 * 3 || d[0] != 0x96 || d[1] != 0x02 || (d[4] | d[5] << 8) != 128) return no("this is not an Atari disk");
  const uint8_t *b = &d[16]; const size_t n = size_t(b[1]) * 128, to = size_t(b[2] | b[3] << 8); // the first sector says how many follow, and where they go
  if (!n || 16 + n > d.size() || to < 0x700 || to + n > 0xC000) return no("the disk does not start by itself");
  ram_.fill(0); picture_.fill(0); gtia_.fill(0); memcpy(&ram_[to], b, n);
  ram_[0x0C] = b[4]; ram_[0x0D] = b[5]; ram_[0x222] = 0x01; ram_[0x223] = 0xE0; ram_[0x224] = 0x62; ram_[0x225] = 0xE4; ram_[0x2FC] = 0xFF; ram_[0x2C4] = 0x28; ram_[0x2C5] = 0xCA; ram_[0x2C6] = 0x94; ram_[0x2C7] = 0x46;
  cpu_ = mos::Cpu(); cpu_.p = mos::kOne; cpu_.s = 0xFD; cpu_.pc = uint16_t(to + 6);
  clock_ = end_ = 0; prior_ = dma_ = mode_ = 0; nmien_ = 0x40; left_ = 0; held_ = 255; repeat_ = 0; ended_ = true; lost_ = false; return true;
}

/// The system's work in the vertical blank, up to the program's own part
void Atari::Blank() {
  dma_ = ram_[0x22F]; list_ = uint16_t(ram_[0x230] | ram_[0x231] << 8); prior_ = ram_[0x26F];
  for (size_t i = 0; i < 9; ++i) gtia_[i] = ram_[0x2C0 + i] & 0xFE;
  if (!++ram_[0x14] && !++ram_[0x13]) ++ram_[0x12];
  ram_[0x278] = ram_[0x27A] = uint8_t(15 & ~stick_); ram_[0x279] = ram_[0x27B] = 15; ram_[0x284] = ram_[0x286] = stick_ & 16 ? 0 : 1; ram_[0x285] = ram_[0x287] = 1;
  if (key_ != held_) { held_ = key_; repeat_ = 40; if (key_ != 255) ram_[0x2FC] = uint8_t(key_); } // a key: at once, and again and again while it is held
  else if (key_ != 255 && !--repeat_) { repeat_ = 5; ram_[0x2FC] = uint8_t(key_); }
}

bool Atari::Rom() {
  switch (cpu_.pc) {
    case 0xE001: Blank(); clock_ += 930; cpu_.pc = uint16_t(ram_[0x225] << 8 | ram_[0x224]); return true;
    case 0xE45C: // SETVBV: the program's own part of the vertical blank
      if (cpu_.a == 6 || cpu_.a == 7) { const size_t v = cpu_.a == 6 ? 0x222 : 0x224; ram_[v] = cpu_.y; ram_[v + 1] = cpu_.x; }
      cpu_.Rts(*this); clock_ += 60; return true;
    case 0xE462: cpu_.y = cpu_.Pull(*this); cpu_.x = cpu_.Pull(*this); cpu_.a = cpu_.Pull(*this); cpu_.Rti(*this); clock_ += 20; return true;
    case 0xE456: cpu_.y = 130; cpu_.p = uint8_t((cpu_.p & ~mos::kZ) | mos::kN); cpu_.Rts(*this); clock_ += 100; return true; // no such device: there is nothing to load from or to save to
    default: return false;
  }
}

int Atari::Line(int line) {
  int taken = 9; bool fresh = false; // memory's own upkeep
  if (line == kFirst) { left_ = 0; ended_ = false; mode_ = 0; }
  if (line < kFirst || line >= kLast || !(dma_ & 0x20)) return taken;
  if (!left_ && !ended_) {
    const uint8_t i = ram_[list_++]; ++taken; fresh = true; mode_ = i;
    if ((i & 15) == 0) left_ = ((i >> 4) & 7) + 1;
    else if ((i & 15) == 1) { list_ = uint16_t(ram_[uint16_t(list_ + 1)] << 8 | ram_[list_]); taken += 2; left_ = 1; if (i & 0x40) ended_ = true; }
    else {
      if (i & 0x40) { scan_ = uint16_t(ram_[uint16_t(list_ + 1)] << 8 | ram_[list_]); list_ += 2; taken += 2; }
      static const uint8_t kLines[16] = {1, 1, 8, 10, 8, 16, 8, 16, 8, 4, 4, 2, 1, 2, 1, 1}; left_ = kLines[i & 15];
    }
  }
  if (left_) --left_;
  const int m = mode_ & 15, y = line - kPicture; uint8_t *to = y >= 0 && y < int(kLines) ? &picture_[size_t(y * kColumns)] : nullptr;
  if (m == 15 && !ended_ && (dma_ & 3) == 2) {
    taken += 40;
    if (to) {
      const uint8_t *g = gtia_.data(); const int gt = prior_ >> 6;
      for (int x = 0; x < 40; ++x) {
        const uint8_t v = ram_[uint16_t(scan_ + x)];
        for (int half = 0; half < 2; ++half) {
          const int c = half ? v & 15 : v >> 4; uint8_t o;
          if (gt == 2) o = c < 8 ? g[c] : c < 12 ? g[8] : g[c - 8];                    // nine colours
          else if (gt == 1) o = uint8_t((g[8] & 0xF0) | c);                             // one hue, 16 steps
          else if (gt == 3) o = uint8_t(c ? (g[8] & 0x0E) | c << 4 : g[8] & 0xF0);      // 16 hues
          else o = g[6];
          to[x * 2 + half] = o;
        }
      }
    }
    if (!left_) scan_ = uint16_t(scan_ + 40);
  } else {
    if (m > 1 && !ended_) taken += fresh ? 40 : 20;
    if (to) memset(to, prior_ >> 6 == 2 ? gtia_[0] : prior_ >> 6 ? gtia_[8] & 0xF0 : gtia_[8], kColumns); // outside of a picture the nine colours begin at the first
  }
  return taken;
}

void Atari::Frame(int stick, int key) {
  stick_ = stick; key_ = key;
  for (int line = 0; line < 312 && !lost_; ++line) {
    const int taken = Line(line); end_ += 114 - taken;
    const bool blank = line == kLast && nmien_ & 0x40, list = line >= kFirst && line < kLast && mode_ & 0x80 && !left_ && !ended_ && nmien_ & 0x80;
    if (blank) { cpu_.Interrupt(*this, 0xE001); cpu_.Push(*this, cpu_.a); cpu_.Push(*this, cpu_.x); cpu_.Push(*this, cpu_.y); clock_ += 40; }
    if (list) { cpu_.Interrupt(*this, uint16_t(ram_[0x201] << 8 | ram_[0x200])); clock_ += 18; }
    while (clock_ < end_ && !lost_) {
      if (cpu_.pc >= 0xC000) { if (!Rom()) lost_ = true; continue; }
      clock_ += cpu_.Step(*this);
    }
  }
}

uint32_t Atari::Colour(uint8_t c) {
  // PAL. A hue is an angle of the colour signal, and the fifteen are not evenly spread; all have the same strength. The brightness has eight steps
  static const std::array<uint32_t, 256> kTable = [] {
    static const double kAngle[16] = {0, 133, 112, 99, 71, 47, 23, -25, -46, -68, -98, -136, -158, 176, 155, 133}, kBright[8] = {2, 24, 49, 78, 104, 136, 174, 210};
    std::array<uint32_t, 256> t{};
    for (int i = 0; i < 256; ++i) {
      const int hue = i >> 4; const double y = kBright[(i & 15) / 2], a = kAngle[hue] * 3.14159265 / 180, u = hue ? 48 * std::cos(a) : 0, v = hue ? 48 * std::sin(a) : 0;
      auto b = [](double q) { return uint32_t(std::clamp(q, 0.0, 255.0) + 0.5); };
      t[size_t(i)] = 0xFF000000 | b(y + v / 0.877) << 16 | b(y - 0.395 * u - 0.581 * v) << 8 | b(y + u / 0.492);
    }
    t[0] = 0xFF000000; return t;
  }();
  return kTable[c];
}

}  // namespace old
