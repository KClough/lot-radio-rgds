// Colourspace ST, 1986: 19 presets. It knows only the mouse and the keyboard (SPACE.TXT on its disk) and paints where the mouse moves
#include <algorithm>

#include "st_play.h"

namespace st {
namespace {

constexpr uint8_t kPresets[19] = {0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 2, 3, 4, 5, 6, 7, 8, 9, 10}; // F1 to F10, 1 to 9. The 20th is the title
constexpr uint8_t kSymmetries[6] = {0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31}, kShapes[8] = {0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25};
constexpr uint8_t kPalettes[9] = {0x6D, 0x6E, 0x6F, 0x6A, 0x6B, 0x6C, 0x67, 0x68, 0x69}, kModes[3] = {0x26, 0x12, 0x13};
constexpr uint8_t kExtra = 0x11, kPicture = 0x1A, kStars = 0x27, kPixel = 0x0E;
constexpr uint32_t kX = 0x1068, kY = 0x106A;             // from its text: the light, 0..319 and 0..199
constexpr int kMost = 16;                                // pixels that the mouse moves the light in a picture

class Cst : public Player {
 public:
  bool Start(const std::vector<uint8_t> &d, std::string *why) {
    std::string e; const auto s = disk::Sectors(d, &e); auto files = disk::ReadFiles(s); disk::Program p; const auto f = files.find("YAK.PRG");
    if (f == files.end() || !disk::LoadPrg(f->second, &p, &e)) { if (why) *why = e.empty() ? "YAK.PRG is not on the disk" : e; return false; }
    { Machine::Turn turn(&m_); if (!m_.Load(p, std::move(files), &e)) { if (why) *why = e; return false; } }
    int n = 0; Until(60, [&] { if (++n == 40) Tap(kPicture); return false; }); // the title away
    if (lost_ && why) *why = "Colourspace ST does not start";
    return !lost_;
  }
  int Count() const override { return 19; }
  std::string Name(int v) const override { return "Preset " + std::to_string(v + 1); }
  std::vector<int> Quiet() const override { return {1, 10, 16}; } // a still picture stands in front of these
  void Select(int v) override { want_ = std::clamp(v, 0, 18); }

 protected:
  int Hurry() const override { return choosing_ > 0 ? 3 : 0; }
  void Play(const music::Frame &f, bool fast) override {
    m_.SetCalmBackground(true, 16, picture_ ? 0.4f : 0); m_.SetMouseThreshold(1, 1); // its strobes turn the background white; and it asks for a mouse that goes down only in jumps
    if (choosing_ > 0) --choosing_;
    if (want_ >= 0 && later_.empty()) {
      if (stars_) Tap(kStars), stars_ = false;
      if (extra_) Tap(kExtra), extra_ = false;
      Tap(kPresets[want_]); picture_ = want_ == 1 || want_ == 10 || want_ == 16; symmetry_ = Any(5); shape_ = Any(8); TapLater(kSymmetries[symmetry_], 25); TapLater(kShapes[shape_], 30); TapLater(kModes[0], 32); want_ = -1; choosing_ = 34; // it sets its own first
    }
    const uint32_t b = m_.TextBase(); const double cx = Get16(b + kX) / 320.0, cy = Get16(b + kY) / 200.0; x_ = cx; y_ = cy;
    if (fast) { m_.MouseInput(0, 0, 0); return; }
    const double dt = 1 / 50.0; const motion::Listen l = ears_.Step(f, dt); const motion::Cue c = conductor_.Step(f, l, dt); const motion::Pose p = hand_.Step(f, l, c, dt, cx, cy, kMost * 50 / 320.0);
    const auto toward = [](double to, double at, int size) { int d = int(std::lround((to - at) * size)); d = ((d % size) + size + size / 2) % size - size / 2; return std::clamp(d, -kMost, kMost); };
    if (p.hop) lift_ = 12;
    const int dx = toward(p.x, cx, 320), dy = toward(p.y, cy, 200); uint8_t buttons = 0; // the shorter way round
    if (!dx && !dy) { if (p.striking) hand_.EndStrike(); lift_ = 0; }
    if (p.striking || (p.paint > 0.5f && p.gate > 0.5f && !f.silent && !lift_)) buttons = 2;
    if (lift_ > 0) --lift_;
    if (f.beat) pulse_ = int((12 + 10 * f.beat_strength) * (0.4f + 0.6f * p.paint));
    if (pulse_ > 0) --pulse_, buttons = 2;
    m_.MouseInput(dx, dy, buttons);
    if (!held_ && !choosing_) Change(c);
  }

 private:
  void Other(int *at, const uint8_t *keys, int n) { *at = (*at + 1 + Any(n - 1)) % n; Tap(keys[*at]); }
  /// At the start of a section one or two things change, never what changed last; the preset stays
  void Change(const motion::Cue &c) {
    if (!c.section) { if (c.mood == motion::kPeak && c.downbeat && c.section_beats % 8 == 1 && c.section_beats > 1 && Any(5) < 2) Other(&symmetry_, kSymmetries, 6); return; }
    const bool stars = c.mood == motion::kBreakdown; if (stars != stars_) Tap(kStars), stars_ = stars; // its stars, for as long as the music holds its breath
    if (c.mood == motion::kCalm && !Any(3)) return;
    static const double kW[motion::kMoods][6] = { // palette, shape, symmetry, more symmetry, mode, pixel size
        {3, 1, 1, .5, .5, .5}, {3, 2, 2, 1, 1, 1}, {2, 3, 2, 1, 2, 1}, {2, 2, 3, 1.5, 1.5, 1}, {3, 1, 1, 1, .5, .5}, {2, 1, 1, 0, 0, 1}};
    for (int n = c.drop ? 3 : c.intensity > 0.6f && Any(2) ? 2 : 1; n > 0; --n) {
      double w[6]; for (int i = 0; i < 6; ++i) w[i] = kW[c.mood][i] * kinds_.Weight(i);
      const int k = motion::Pick(w, 6, Rnd()); kinds_.Use(k);
      if (k == 0) Other(&palette_, kPalettes, 9); else if (k == 1) Other(&shape_, kShapes, 8); else if (k == 2) Other(&symmetry_, kSymmetries, 6);
      else if (k == 3) Tap(kExtra), extra_ = !extra_; else if (k == 4) Tap(kModes[Any(3)]); else if (k == 5) Tap(kPixel);
    }
  }
  int want_ = 0, choosing_ = 0, symmetry_ = 0, shape_ = 0, palette_ = 0; bool picture_ = false, stars_ = false, extra_ = false;
  motion::Recent kinds_{2};
};

}  // namespace

std::unique_ptr<old::Show> ColourspaceSt(const std::vector<uint8_t> &d, std::string *why) { auto s = std::make_unique<Cst>(); if (!s->Start(d, why)) return nullptr; return s; }

}  // namespace st
