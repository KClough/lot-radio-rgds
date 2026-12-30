// What the two ST programs' players share: keys, words in the memory, a 50th of a second of the machine
#pragma once
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>
#include <thread>

#include "old_motion.h"
#include "st_log.h"
#include "st_machine.h"
#include "st_show.h"

namespace st {

class Player : public old::Show {
 public:
  double Rate() const override { return 50; }
  bool Lost() const override { return lost_; }
  void Hold(bool on) override { held_ = on; }

 protected:
  Player() : rng_(std::random_device{}()), conductor_(rng_()), hand_(1.5, rng_()) { w_ = kScreenW; h_ = kScreenH; px_.assign(size_t(w_ * h_), 0xFF000000); }
  /// The mouse and the keys for the next picture. fast: on the way to a visual, the music is left out
  virtual void Play(const music::Frame &f, bool fast) = 0;
  virtual int Hurry() const { return 0; }              // pictures of the machine to leave out
  float Draw(const music::Frame &f, double) override {
    Machine::Turn turn(&m_);
    for (int n = Hurry(); n > 0 && !lost_; --n) m_.Blind(true), Run({}, true);
    m_.Blind(false); Run(f, false); Shown(); return 1;
  }
  void Run(const music::Frame &f, bool fast) { Keys(); Play(f, fast); if (!m_.RunFrame()) lost_ = true; }
  /// The first pictures, before there is anything to see. Another machine that is on the screen gets its turns in between
  template <class Done> bool Until(int most, Done done) {
    for (int n = 0; n < most && !lost_; ++n) { { Machine::Turn turn(&m_); if (done()) return true; Run({}, true); } if (n % 8 == 7) std::this_thread::sleep_for(std::chrono::microseconds(50)); }
    return false;
  }
  void Shown() { if (m_.FrameWidth() == w_) std::memcpy(px_.data(), m_.Frame(), px_.size() * 4); for (uint32_t &p : px_) p |= 0xFF000000; }

  void Tap(uint8_t code) { m_.KeyEvent(code, true); down_.push_back({code, 3}); }
  void TapLater(uint8_t code, int frames) { later_.push_back({code, frames}); }
  void Keys() {
    for (size_t i = 0; i < down_.size();) if (--down_[i].frames > 0) ++i; else { m_.KeyEvent(down_[i].code, false); down_.erase(down_.begin() + long(i)); }
    for (size_t i = 0; i < later_.size();) if (--later_[i].frames > 0) ++i; else { const uint8_t c = later_[i].code; later_.erase(later_.begin() + long(i)); Tap(c); }
  }
  uint16_t Get16(uint32_t a) const { return uint16_t(m_.Ram()[a] << 8 | m_.Ram()[a + 1]); }
  void Put16(uint32_t a, uint16_t v) { m_.Ram()[a] = uint8_t(v >> 8); m_.Ram()[a + 1] = uint8_t(v); }
  uint32_t Get32(uint32_t a) const { return uint32_t(Get16(a)) << 16 | Get16(a + 2); }
  void Put32(uint32_t a, uint32_t v) { Put16(a, uint16_t(v >> 16)); Put16(a + 2, uint16_t(v)); }
  double Rnd() { return std::uniform_real_distribution<double>(0, 1)(rng_); }
  int Any(int n) { return int(rng_() % unsigned(n)); }

  struct Key { uint8_t code; int frames; };
  std::vector<Key> down_, later_;
  Machine m_;
  std::mt19937 rng_;
  motion::Ears ears_; motion::Conductor conductor_; motion::Hand hand_;
  bool held_ = false, lost_ = false;
  int pulse_ = 0, lift_ = 0;                           // pictures that a beat still holds the button; that a jump of the light keeps it up
};

}  // namespace st
