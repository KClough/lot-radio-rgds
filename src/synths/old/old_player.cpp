// See old_player.h
#include "old_player.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace old {

using std::clamp;

const Instrument &Instrument::Psychedelia() { // keys: their numbers in the C64's keyboard
  static const Instrument i = [] {
    Instrument p;
    p.presets = {57, 56, 59, 8, 11, 16, 19, 24, 27, 32, 35, 40, 43, 48, 51, 0}; // the top row
    p.symmetry = {0x15, 5, 13}; p.shape = {0x0F, 16, 60}; p.look = {0x1D48, 16, 54}; p.style_key = 42; p.bursts = {4, 5, 6, 3};
    p.lives = {{0x0E3F, 1, 64}, {0x0E40, 1, 8}, {0x0E42, 1, 16}, {0x0E47, 1, 7}}; // growth's delay, the hand's delay, pulse, size
    p.push[0] = {{2, 16}}; p.push[1] = {{0, 48}}; p.push[2] = {{1, 1}, {0, 1}}; p.push[3] = {{3, 1}}; p.vigour = {{1, 1}};
    p.cursor_x = 0x0E39; p.cursor_y = 0x0E3A; p.columns = 40; p.rows = 24; p.speed = 0.25; return p;
  }();
  return i;
}
const Instrument &Instrument::Colourspace() { // keys: the Atari's own codes
  static const Instrument i = [] {
    Instrument c;
    c.presets = {28, 31, 30, 26, 24, 29, 27, 51, 53, 48, 50, 54, 55, 52, 14, 15}; c.bank_key = 60; c.banks = 5;
    c.symmetry = {0xED, 5, 62}; c.shape = {0xEA, 24, 33}; c.look = {0x4B08, 7, 37}; c.style_key = 42; c.strobe = true;
    c.lives = {{0xF3, 0, 15, -1, 0xF4}, {0xF7, 1, 64, 21}, {0xC2, 2, 17, -1, 0, 0x4B08}, {0xF5, 1, 64}, {0xE8, 1, 15}}; // pulse, trail, height, delay, boost
    c.push[0] = {{0, 15}}; c.push[1] = {{3, 48}}; c.push[2] = {{4, 15}, {3, 1}}; c.push[3] = {{1, 8}, {2, 2}};
    c.demo_key = 63; c.key_register = 0x2FC; c.none = 255; c.cursor_x = 0xDB; c.cursor_y = 0xDC; c.columns = 80; c.rows = 0; c.rows_at = 0xD1; c.speed = 0.25; return c;
  }();
  return i;
}

static double Wrap(double d) { return std::remainder(d, 1.0); } // the short way around a screen without edges

Player::Player(const Instrument &i, double aspect, unsigned seed) : i_(i), aspect_(aspect), rng_(seed), conductor_(seed * 2654435761u + 1), hand_(aspect, seed), speed_(i.speed), state_(i.lives.size()) {}

bool Player::Cursor(const uint8_t *ram, double *x, double *y) const {
  const int rows = i_.rows_at >= 0 ? ram[i_.rows_at] : i_.rows; if (rows <= 1 || ram[i_.cursor_x] >= i_.columns || ram[i_.cursor_y] >= rows) return false;
  *x = (ram[i_.cursor_x] + 0.5) / i_.columns; *y = (ram[i_.cursor_y] + 0.5) / rows; return true;
}

// MARK: Keys

void Player::Choose(int n) {
  const int many = int(i_.presets.size()), bank = n / many;
  taps_.clear(); std::fill(state_.begin(), state_.end(), State{});
  for (; bank_ != bank; bank_ = (bank_ + 1) % i_.banks) { Tap t{i_.bank_key}; t.preset = true; taps_.push_back(t); }
  Tap t{i_.presets[size_t(n % many)]}; t.preset = true; taps_.push_back(t);
}
bool Player::Choosing() const { return std::any_of(taps_.begin(), taps_.end(), [](const Tap &t) { return t.preset; }); }
/// The value before the wanted one goes into memory, then the program's own key leads to it: so the program does all that belongs to the change
void Player::Set(const Instrument::Stepper &s, int v) { Tap t{s.key}; t.write = t.check = s.at; t.value = uint8_t((v + s.count - 1) % s.count); t.want = uint8_t(v % s.count); taps_.push_back(t); }

/// The key that is down now. A key is held until the program has taken it, then checked: a lost one is put right
int Player::Taps(uint8_t *ram) {
  if (gap_ > 0) { --gap_; return i_.none; }
  if (taps_.empty()) return i_.none;
  Tap &t = taps_.front(); if (t.write >= 0) { ram[t.write] = t.value; t.write = -1; }
  if (t.frames < 0) t.frames = t.check >= 0 ? 25 : i_.key_register >= 0 ? 4 : 3;
  if (t.check >= 0 && t.held > 0 && ram[t.check] == t.want) t.frames = 0;
  if (t.frames > 0) { --t.frames; ++t.held; return t.key; }
  if (!(i_.key_register >= 0 ? ram[i_.key_register] == i_.none : t.waited >= 6) && ++t.waited < 50) return i_.none;
  if (t.check >= 0) ram[t.check] = t.want;
  gap_ = t.preset ? 8 : 3; taps_.pop_front(); return i_.none;
}

// MARK: Settings

bool Player::Write(const Instrument::Live &l, uint8_t *ram, int v) {
  if (l.key < 0) { ram[l.at] = uint8_t(v); if (l.counter && ram[l.counter] > v) ram[l.counter] = uint8_t(std::max(v, 1)); return true; }
  if (std::any_of(taps_.begin(), taps_.end(), [](const Tap &t) { return t.live; })) return false; // one at a time
  Tap t{l.key}; t.write = t.check = l.at; t.value = uint8_t(v > l.lo ? v - 1 : l.hi); t.want = uint8_t(v); t.live = true; taps_.push_back(t); return true;
}

/// Each setting: the preset's own value, drawn toward the ends that the pushes point to, and back when they let go
void Player::Pushes(const float *m, float vigour, uint8_t *ram) {
  const bool any = m[0] > 0 || m[1] > 0 || m[2] > 0 || m[3] > 0 || vigour > 0;
  for (size_t n = 0; n < i_.lives.size(); ++n) {
    const Instrument::Live &l = i_.lives[n]; State &s = state_[n]; if (l.when >= 0 && ram[l.when]) continue;
    const int now = clamp(int(ram[l.at]), l.lo, l.hi);
    if (!any) { if (!s.on) s.base = now; else if (Write(l, ram, s.base)) s = State{}; continue; }
    if (!s.on) { s.base = now; s.on = true; }
    float want = float(s.base);
    for (int d = 0; d < 5; ++d) for (const Instrument::Move &v : d < 4 ? i_.push[d] : i_.vigour) if (v.live == int(n)) {
      const float k = d < 4 ? m[d] : vigour; const bool up = v.toward * 2 > l.lo + l.hi; if (k > 0 && (up ? v.toward > s.base : v.toward < s.base)) want += k * float(v.toward - s.base);
    }
    const int v = clamp(int(std::lround(want)), l.lo, l.hi); if (v != s.written && Write(l, ram, v)) s.written = v;
  }
}

/// A section's settings, by its mood
void Player::Settings(const motion::Cue &c, const music::Frame &f, double dt, float *m) {
  enum { kNeutral, kRising, kFalling, kPumping, kSlow, kSmall, kSparse, kWaves, kKinds };
  if (c.section) {
    static const double w[motion::kMoods][kKinds] = {{2, 0, 0, 0, 3, 1, 1, 2}, {2, 1, 0, 2, 1, 0, 1, 2}, {0, 4, 0, 1, 0, 0, 1, 0}, {2, 0, 0, 3, 0, 0, 1, 1}, {0, 0, 4, 0, 2, 0, 1, 1}, {0, 0, 1, 0, 2, 4, 1, 0}};
    double k[kKinds]; for (int i = 0; i < kKinds; ++i) k[i] = w[c.mood][i] * shapes_.Weight(i);
    kind_ = std::max(0, motion::Pick(k, kKinds, Rand())); shapes_.Use(kind_); amount_ = float(0.4 + 0.6 * Rand());
  }
  const float a = amount_, at = float(c.section_pos); if (c.downbeat) pump_ = 1; pump_ *= float(std::exp(-dt / 0.35));
  switch (kind_) {
    case kNeutral: m[0] = 0.25f * std::max(0.f, f.treble - f.bass); break;
    case kRising: m[1] = a * 0.7f * at; m[0] = a * 0.5f * at * at; break;
    case kFalling: m[1] = a * at; m[0] = 0.3f * a * (1 - at); break;
    case kPumping: m[0] = a * 0.7f * pump_; m[3] = a * 0.25f * (1 - pump_); break;
    case kSlow: m[1] = a * 0.8f; break;
    case kSmall: m[3] = a * 0.8f; m[1] = a * 0.5f; break;
    case kSparse: m[0] = a * 0.4f; break;
    case kWaves: { const float w = float(std::sin((c.tempo > 0 ? (c.section_beats + c.phase) / 8.0 : c.section_pos * 2) * 3.14159265)); m[0] = a * std::max(0.f, w); m[1] = a * 0.8f * std::max(0.f, -w); break; }
  }
  if (c.mood == motion::kBreakdown) m[3] = std::max(m[3], 0.5f);
  if (c.rhythm != motion::kHeld && c.tempo > 0) m[0] *= 0.35f; // a rhythm already makes gaps
}

// MARK: The strobe

/// Colourspace can black out the whole screen up to 17 times a second. Its code for that is found by its bytes and taken out; the wish for it stays, and leads
/// to a pulse of light instead
bool Player::Tame(uint8_t *ram) {
  int check = -1, back = -1; auto word = [&](int a) { return ram[a] | ram[a + 1] << 8; };
  for (int a = 0x1000; a < 0xBFF0; ++a) {
    if (ram[a] == 0xAD && ram[a + 3] == 0xF0 && ram[a + 4] == 3 && ram[a + 5] == 0x4C) { const int u = word(a + 6); if (u < 0xFFF0 && ram[u] == 0xAD && word(u + 1) == word(a + 1) && ram[u + 3] == 0xD0 && ram[u + 4] == 1 && ram[u + 5] == 0x60) check = a; }
    if (ram[a] == 0xA2 && ram[a + 1] == 8 && ram[a + 2] == 0xBD && ram[a + 5] == 0x9D && ram[a + 6] == 0xBF && ram[a + 7] == 2 && ram[a + 8] == 0xCA) back = a;
  }
  if (check < 0 || back < 0) return false;
  flag_ = word(check + 1); ram[check + 5] = ram[check + 6] = ram[check + 7] = 0xEA; ram[back] = 0x60; return true;
}

/// At most 2.2 a second, on the beat: the picture dims to not quite half and comes back
float Player::Light(bool wanted, bool beat, double dt) {
  depth_ = clamp(depth_ + (wanted ? dt : -dt) / 0.3, 0.0, 1.0); since_ += dt; if (wanted && since_ >= 0.45 && (beat || since_ >= 0.5)) since_ = 0;
  return depth_ <= 0 ? 1.f : float(1 - depth_ * 0.55 * (1 - (since_ < 0.05 ? since_ / 0.05 : std::exp(-(since_ - 0.05) / 0.12))));
}

// MARK: Playing

Player::Out Player::Step(const music::Frame &f, double dt, uint8_t *ram) {
  Out o; ++frame_;
  if (flag_ >= 0) { burst_ = std::max(0.0, burst_ - dt); o.light = Light(ram[flag_] || burst_ > 0, f.beat, dt); }
  if (demo_ && i_.demo_key >= 0) { Tap t{i_.demo_key}; t.preset = true; taps_.push_front(t); } demo_ = false;
  if (taps_.empty() && frame_ > 60) for (const Instrument::Live &l : i_.lives) if (l.when < 0 && (ram[l.at] < l.lo || ram[l.at] > l.hi)) ram[l.at] = uint8_t(l.hi); // the program cannot work with such a value

  double cx, cy; const bool known = Cursor(ram, &cx, &cy);
  if (known) {
    if (last_x_ >= 0 && pushed_ && !striking_) { const double d = std::hypot(Wrap(cx - last_x_), Wrap(cy - last_y_) / aspect_); if (d < 0.3) { moved_ += d; moving_ += dt; } if (moving_ >= 0.5) { speed_ += (moved_ / moving_ - speed_) * 0.5; moved_ = moving_ = 0; } }
    x_ = last_x_ = cx; y_ = last_y_ = cy;
  }
  pushed_ = striking_ = false;
  const motion::Listen heard = ears_.Step(f, dt); const motion::Cue c = conductor_.Step(f, heard, dt); float m[4] = {}, rush = 0;
  if (f.silent) fire_ = 0;
  else {
    Settings(c, f, dt, m);
    if (c.section && !Choosing()) { // changes
      enum { kSymmetry, kShape, kLook, kStyle, kKinds };
      auto any = [&](const Instrument::Stepper &s) { Set(s, int(rng_() % unsigned(s.count))); };
      auto make = [&](int k) { kinds_.Use(k); if (k == kSymmetry) any(i_.symmetry); if (k == kShape) any(i_.shape); if (k == kLook) any(i_.look); if (k == kStyle) taps_.push_back(Tap{i_.style_key}); };
      if (c.drop) { if (i_.bursts.empty()) burst_ = 1.5; else taps_.push_back(Tap{i_.bursts[rng_() % i_.bursts.size()]}); }
      if (held_) {}
      else if (c.drop) make(kSymmetry);
      else if (!(c.mood == motion::kCalm && Rand() < 0.35)) {
        static const double w[motion::kMoods][kKinds] = {{1, 1, 0.5, 0.3}, {2, 2, 1, 1}, {2, 3, 0.5, 1}, {3, 2, 1.5, 1.5}, {1, 1, 1, 0.5}, {1, 1, 0, 0}};
        for (int n = c.intensity > 0.6f && Rand() < 0.5 ? 2 : 1; n > 0; --n) { double k[kKinds]; for (int i = 0; i < kKinds; ++i) k[i] = w[c.mood][i] * kinds_.Weight(i); if (const int p = motion::Pick(k, kKinds, Rand()); p >= 0) make(p); }
      }
    } else if (!held_ && !Choosing() && c.mood == motion::kPeak && c.downbeat && c.section_beats % 8 == 1 && c.section_beats > 1 && Rand() < 0.4) Set(i_.symmetry, int(rng_() % unsigned(i_.symmetry.count)));

    const motion::Pose p = hand_.Step(f, heard, c, dt, x_, y_, std::max(0.02, speed_)); int dx = 0, dy = 0; bool fire = false;
    rush = p.striking ? p.rush : p.rush * (c.mood == motion::kPeak || c.drop ? 1.f : c.mood == motion::kBuild ? 0.3f : 0.2f);
    if (p.striking) { // a straight line until it is long enough
      if (p.strike_started) { strike_x_ = x_; strike_y_ = y_; strike_t_ = 0; }
      strike_t_ += dt; dx = p.sdx; dy = p.sdy; fire = true;
      if (std::hypot(Wrap(x_ - strike_x_), Wrap(y_ - strike_y_) / aspect_) >= p.strike_len * 0.95 || strike_t_ > 1.2) hand_.EndStrike();
    } else {
      static const int kX[8] = {1, 1, 0, -1, -1, -1, 0, 1}, kY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
      const double tx = Wrap(p.x - x_), ty = Wrap(p.y - y_) / aspect_, far = std::hypot(tx, ty);
      if (far > 0.0125) { const int d = int(std::lround(std::atan2(ty, tx) / (3.14159265 / 4))) & 7; dx = kX[d]; dy = kY[d]; }
      if (p.hop) lift_ = 0.6;
      if (lift_ > 0) lift_ = far < 0.03 ? 0 : lift_ - dt;
      if (f.beat) fire_ = std::max(fire_, (0.2 + 0.2 * f.beat_strength) * (0.4 + 0.6 * p.paint));
      if (c.drop) fire_ = 0.8;
      if (lift_ > 0) {}
      else if (c.rhythm != motion::kHeld && c.tempo > 0) { fire = p.gate > 0.5f && (p.paint > 0.35f || fire_ > 0); if (fire_ > 0) fire_ -= dt; }
      else if (fire_ > 0) { fire = true; fire_ -= dt; }
      else if (0.5 * f.bass + 0.3 * f.mid + 0.2 * f.treble > 0.55 && p.paint > 0.5) { phase_ += dt * (4 + 8 * f.treble); fire = std::fmod(phase_, 1.0) < 0.5; }
    }
    o.stick = (dy < 0 ? 1 : 0) | (dy > 0 ? 2 : 0) | (dx < 0 ? 4 : 0) | (dx > 0 ? 8 : 0) | (fire ? 16 : 0);
    pushed_ = dx || dy; striking_ = p.striking;
  }
  if (Choosing()) { settle_ = 10; std::fill(state_.begin(), state_.end(), State{}); } // a preset brings its own values
  else if (settle_ > 0) --settle_;
  else Pushes(m, std::min(1.f, rush), ram);
  o.key = Taps(ram); return o;
}

}  // namespace old
