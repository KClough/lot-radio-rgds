// See old_show.h
#include "old_show.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "old_atari.h"
#include "old_c64.h"
#include "old_player.h"

namespace old {

void Show::Next() {
  const double dt = 1 / Rate(); const float light = Draw(ear_.Next(dt), dt); t_ += dt;
  if (light < 0.999f) { const uint32_t k = uint32_t(std::clamp(light, 0.f, 1.f) * 256); for (uint32_t &p : px_) p = 0xFF000000 | ((p >> 16 & 255) * k >> 8) << 16 | ((p >> 8 & 255) * k >> 8) << 8 | (p & 255) * k >> 8; }
  shown_ = guard_.Apply(px_.data(), unsigned(w_), unsigned(h_), t_);
}

namespace {

/// What the two 8-bit ones have in common
template <class Machine> class Eight : public Show {
 public:
  Eight(const Instrument &i, double aspect) : i_(i), player_(i, aspect, std::random_device{}()) {}
  int Count() const override { return int(i_.presets.size()) * i_.banks; }
  /// From the beginning each time: a preset does not bring all settings, so what the music changed in one would stay for all that follow, until they are black
  void Select(int v) override { m_ = fresh_; player_.Anew(); player_.Choose(v); }
  void Hold(bool on) override { player_.Hold(on); }
  bool Lost() const override { return m_.Lost(); }

 protected:
  /// The program's own beginning, and the end of the show it starts with
  bool Begin(int pictures, bool strobe) {
    for (int n = 0; n < pictures; ++n) m_.Frame(0, i_.none);
    if (strobe && !player_.Tame(m_.Ram())) return false;
    player_.Step({}, 1 / 50.0, m_.Ram()); while (player_.Choosing() && !m_.Lost()) m_.Frame(0, player_.Key(m_.Ram()));
    fresh_ = m_; return !m_.Lost();
  }
  float Play(const music::Frame &f, double dt) {
    for (int n = 0; n < 6 && player_.Choosing(); ++n) m_.Frame(0, player_.Key(m_.Ram())); // on its way to a preset the machine hurries
    const Player::Out o = player_.Step(f, dt, m_.Ram()); m_.Frame(o.stick, o.key); player_.Cursor(m_.Ram(), &x_, &y_); return o.light;
  }
  const Instrument &i_; Player player_; Machine m_, fresh_; // fresh: as it is after its start
};

class Psy : public Eight<C64> {
 public:
  Psy() : Eight(Instrument::Psychedelia(), 5 / 3.0) { w_ = 320; h_ = 192; px_.assign(size_t(w_ * h_), 0xFF000000); }
  bool Start(const std::vector<uint8_t> &d, std::string *why) { const auto p = FromD64(d, why); if (p.empty() || !m_.Start(p, why)) return false; if (Begin(40, false)) return true; if (why) *why = "Psychedelia does not start"; return false; }
  std::string Name(int v) const override { return "Preset " + std::to_string(v + 1); }
  double Rate() const override { return C64::kRate; }

 protected:
  float Draw(const music::Frame &f, double dt) override {
    const float light = Play(f, dt);
    for (int y = 0; y < C64::kRows; ++y) for (int x = 0; x < C64::kColumns; ++x) {
      const uint32_t c = C64::Rgb(m_.Colour(x, y)); const auto &s = SignOf(m_.Sign(x, y)); uint32_t *to = &px_[size_t((y * 320 + x) * 8)];
      for (int r = 0; r < 8; ++r, to += 320) for (int b = 0; b < 8; ++b) to[b] = s[size_t(r)] >> (7 - b) & 1 ? c : 0xFF000000;
    }
    return light;
  }
};

class Csp : public Eight<Atari> {
 public:
  Csp() : Eight(Instrument::Colourspace(), 16 / 9.0) { w_ = Atari::kColumns; h_ = Atari::kLines; px_.assign(size_t(w_ * h_), 0xFF000000); }
  bool Start(const std::vector<uint8_t> &d, std::string *why) { if (!m_.Start(d, why)) return false; if (Begin(12, true)) return true; if (why) *why = "Colourspace does not start"; return false; }
  /// Dark for two thirds of the time or more, with three recordings of the station's sound, 25 seconds each (tools/synthtool, 2026-12-29)
  std::vector<int> Quiet() const override { return {11, 12, 15, 20, 27, 33, 38, 42, 45, 46, 66, 67, 72}; }
  std::vector<int> Hard() const override { return {78}; } // 5-15: nearly white, four flashes a second on the screen
  std::string Name(int v) const override { return "Preset " + std::to_string(v / 16 + 1) + "-" + std::to_string(v % 16 + 1); }
  double Rate() const override { return Atari::kRate; }

 protected:
  float Draw(const music::Frame &f, double dt) override {
    const float light = Play(f, dt); const uint8_t *p = m_.Picture(); for (uint32_t &o : px_) o = Atari::Colour(*p++); return light;
  }
};

}  // namespace

std::unique_ptr<Show> Psychedelia(const std::vector<uint8_t> &d, std::string *why) { auto s = std::make_unique<Psy>(); if (!s->Start(d, why)) return nullptr; return s; }
std::unique_ptr<Show> Colourspace(const std::vector<uint8_t> &d, std::string *why) { auto s = std::make_unique<Csp>(); if (!s->Start(d, why)) return nullptr; return s; }

}  // namespace old
