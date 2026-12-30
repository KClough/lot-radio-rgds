// Trip-A-Tron, 1988. Its own language, KML, runs up to eight programs beside each other: lasers, starfields, lines and the light's patterns. Ours
// (st_music_kml.h) go into memory that the machine keeps back; a visual is a fixed choice of layers, and the music plays them through KML's variables.
// Jeff Minter's own lasers and starfields come from DEMO2.KML, one of the files that the program brings with it
#include <algorithm>

#include "st_cpu.h"
#include "st_kml.h"
#include "st_music_kml.h"
#include "st_play.h"

namespace st {
namespace {

constexpr uint32_t kState = 0x108B0, kPointerX = 0x10692, kPointerY = 0x10694, kAddresses = 0x3F4BA; // 0 performs; the light; where KML's variables are
constexpr uint32_t kReserve = 0x3000;
constexpr uint8_t kBootKey = 0x10;                       // Q, borrowed for a moment to start ours
constexpr int kOurs = 100, kGuests = 71;                 // places in the table of KML's programs, from 0
constexpr uint8_t kSymmetries[8] = {0x48, 0x47, 0x4D, 0x61, 0x50, 0x62, 0x4B, 0x52}, kPalettes[10] = {0x6D, 0x6E, 0x6F, 0x6A, 0x6B, 0x6C, 0x67, 0x68, 0x69, 0x70}, kDelete = 0x53;

enum Line { kNoLine, kLaser, kRibbons, kFan };
enum Second { kNoSecond, kDots, kEcho };
const char *const kStars[7] = {"STARS_OFF", "STARS_WARP", "STARS_VORTEX", "STARS_RINGS", "STARS_HORIZON", "STARS_BURST", "STARS_DRIFT"};
const char *const kStarNames[7] = {"", "warp", "vortex", "rings", "horizon", "bursts", "drift"};
constexpr uint8_t kStage = 0x25;                      // the plot routine: mirrored, on a cube, mirrored again. Only so do the light's patterns fill the screen,
constexpr int kFull[4] = {0, 1, 3, 5};                   // with these as the second mirrors, and with these keys:
constexpr uint8_t kMandalas[16] = {0x16, 0x12, 0x27, 0x1B, 0x18, 0x35, 0x2D, 0x26, 0x33, 0x60, 0x2F, 0x2C, 0x2E, 0x30, 0x34, 0x31};
constexpr uint8_t kLaserSyms[8] = {0x01, 0x03, 0x05, 0x09, 0x0F, 0x55, 0xA5, 0xFF};
constexpr int kLissa[8][2] = {{12, 16}, {8, 12}, {16, 24}, {5, 16}, {27, 6}, {9, 12}, {6, 9}, {20, 15}}, kPoly[12] = {85, 64, 51, 43, 96, 80, 112, 37, 73, 57, 32, 121};

struct Recipe {
  std::string name; int line = kNoLine, second = kNoSecond, stars = 0; uint8_t paint = 0; int guest = 0; // paint: the key of the light's patterns. guest: the number of one of Jeff's programs
  bool guest_stars = false; int xw = 1, yw = 1, trail = 2; bool dots = false; int family = 0, qm = 3, qn = 2;
};

class Trip : public Player {
 public:
  bool Start(const std::vector<uint8_t> &installer, std::string *why) {
    std::string e; disk::Program p; const auto no = [&](const char *s) { if (why) *why = e.empty() ? s : e; return false; };
    std::map<std::string, disk::Bytes> files;
    if (!disk::LoadPrg(installer, &p, &e)) return no("not a program");
    { // it unpacks its files onto an empty disk, which here is a part of the memory
      auto m = std::make_unique<Machine>(); files["TRIP1.TOS"] = installer; bool done = false; size_t size = 0;
      { Machine::Turn turn(m.get()); if (!m->Load(p, files, &e)) return no("the installer does not start"); m->SetCpuSpeed(8); }
      for (int n = 0; n < 30000 && !done; ++n) {
        { Machine::Turn turn(m.get()); if (!m->RunFrame()) break; const auto f = m->Files().find("TRIP.PRG"); if (n % 25 == 0 && f != m->Files().end()) { done = size && size == f->second.size(); size = f->second.size(); } } // written, and no longer growing
        std::this_thread::sleep_for(std::chrono::microseconds(50));
      }
      files = m->Files();
    }
    if (!files.count("TRIP.PRG") || !disk::LoadPrg(files["TRIP.PRG"], &p, &e)) return no("the installer did not finish");
    if (files.count("DEMO2.KML")) bank_ = files["DEMO2.KML"];
    { Machine::Turn turn(&m_); m_.Reserve(kReserve); if (!m_.Load(p, std::move(files), &e)) return no("Trip-A-Tron does not start"); }
    Until(1500, [&] { return State() == 0 && alive_; });
    if (lost_ || failed_ || !alive_) return no("Trip-A-Tron does not start");
    List(); return true;
  }
  std::vector<int> Quiet() const override { std::vector<int> v; for (int i = 0; i < Count(); ++i) if (Name(i).rfind("Demo stars", 0) == 0) v.push_back(i); return v; } // nearly empty
  int Count() const override { return int(all_.size()); }
  std::string Name(int v) const override { return all_[size_t(v)].name; }
  void Select(int v) override { want_ = std::clamp(v, 0, Count() - 1); }

 protected:
  int Hurry() const override { return want_ >= 0 || !queue_.empty() ? 3 : 0; }
  void Play(const music::Frame &f, bool fast) override {
    ++now_; const int state = State(); uint8_t buttons = 0; m_.SetCalmBackground(state == 0, 16, 0); /* its palettes flash the background: it stays black */ m_.SetCpuSpeed(state == 0 ? 8 : 1);
    if (state != 0) { // through its title: a click, then the panel away
      if (state == 8 || state == 1) { if (++title_ % 60 >= 25 && title_ % 60 < 30) buttons = 2; } else title_ = 0;
      if (state == 2) { if (++panel_ == 25) m_.KeyEvent(1, true); if (panel_ == 28) m_.KeyEvent(1, false); } else panel_ = 0;
      m_.MouseInput(0, 0, buttons); return;
    }
    Keep();
    if (alive_ && want_ >= 0 && !all_.empty()) { const int v = want_; want_ = -1; Begin(all_[size_t(v)]); }
    x_ = Get16(kPointerX) / 320.0; y_ = Get16(kPointerY) / 200.0;
    if (fast) { m_.MouseInput(0, 0, 0); return; }
    const double dt = 1 / 50.0; const motion::Listen l = ears_.Step(f, dt); const motion::Cue c = conductor_.Step(f, l, dt); const motion::Pose p = hand_.Step(f, l, c, dt, -1, -1, 0);
    Put16(kPointerX, uint16_t((int(std::lround(p.x * 320)) % 320 + 320) % 320)); Put16(kPointerY, uint16_t((int(std::lround(p.y * 200)) % 200 + 200) % 200));
    if (f.beat) beats_ = (beats_ + 1) & 4095;
    kick_ = f.beat ? std::max(kick_ * 0.85f, f.beat_strength) : kick_ * 0.85f;
    Set("GB", int(f.bass * 100)); Set("GD", int(f.mid * 100)); Set("GE", int(f.treble * 100)); Set("GF", int(l.fullness * 100)); Set("GL", int(f.level * 100));
    Set("GK", int(kick_ * 100)); Set("GJ", beats_); Set("GI", p.striking ? 1 : 0);
    if (p.hop) lift_ = 6;
    if (lift_ > 0) --lift_;
    if (now_r_.paint && !lift_) buttons = 2;             // held: they are gone within a moment
    m_.MouseInput(0, 0, buttons);
    if (!running_) return;
    Animate(c, f); Change(c, f);
  }

 private:
  int State() const { return int16_t(Get16(kState)); }

  // KML's variables
  void Set(const char *name, int v) {
    for (size_t i = 0; i < names_.variables.size() && i < address_.size(); ++i) if (names_.variables[i] == name) { Put16(address_[i], uint16_t(int16_t(std::clamp(v, -8192, 8191)))); return; }
  }
  int Get(const char *name) const { for (size_t i = 0; i < names_.variables.size() && i < address_.size(); ++i) if (names_.variables[i] == name) return int16_t(Get16(address_[i])); return 0; }
  int Number(const char *name) const { for (size_t i = 0; i < ours_.size(); ++i) if (ours_[i].name == name) return kOurs + 1 + int(i); return 0; }
  void Run(int channel, const char *name) { if (const int n = Number(name)) queue_.push_back({channel, n}); }
  using Player::Run;

  /// Ours into the bank, and Jeff's lasers and starfields after them
  bool Inject() {
    if (names_.commands.empty()) {
      names_ = kml::ReadNames(m_.Ram()); std::string e;
      if (!names_.ok() || !kml::Compile(trip::kMusicKml, names_, kOurs + 1, &ours_, &e)) { LOG("kml: %s", e.c_str()); failed_ = true; return false; }
      for (size_t i = 0; i < names_.variables.size(); ++i) address_.push_back(Get32(kAddresses + 4 * uint32_t(i)));
      FindGuests();
    }
    size_t words = 0; for (const auto &p : ours_) words += p.words.size() + 1; for (const auto &w : guests_) words += w.size() + 1;
    if (kOurs + ours_.size() > 128 || words * 2 > kReserve || m_.ReservedSize() < kReserve) { LOG("kml: no room, %zu words", words); failed_ = true; return false; }
    uint32_t a = code_ = m_.ReservedBase();
    const auto put = [&](int slot, const std::vector<uint16_t> &w) { Put32(kml::kBank + kml::kPointers + 4 * uint32_t(slot), a); for (uint16_t x : w) Put16(a, x), a += 2; Put16(a, 0xFFFF); a += 2; };
    for (size_t i = 0; i < ours_.size(); ++i) put(kOurs + int(i), ours_[i].words);
    for (size_t i = 0; i < guests_.size(); ++i) put(kGuests + int(i), guests_[i]);
    return true;
  }
  /// Those that start a starfield or a laser and nothing that would disturb: no loading, no strobe, no other programs than his starfields' beginning
  void FindGuests() {
    if (bank_.size() < kml::kPointers + 4 * 129) return;
    const auto word = [&](size_t a) { return a + 1 < bank_.size() ? uint16_t(bank_[a] << 8 | bank_[a + 1]) : uint16_t(0xFFFF); };
    const auto program = [&](int i) { std::vector<uint16_t> w; const size_t p = kml::kPointers + 4 * size_t(i); size_t a = size_t(word(p)) << 16 | word(p + 2); while (a + 1 < bank_.size() && word(a) != 0xFFFF && w.size() < 4000) w.push_back(word(a)), a += 2; return w; };
    const int routine = Command("ROUTINE"), field = Command("STARFIELD"), scope = Command("SCOPE"), wave = Command("XWAVE"), laser = Command("LASER"); std::vector<int> bad;
    for (const char *n : {"MACRO_LOAD", "PARALLEL", "STROBE", "KILLALL", "JUMP_TO", "LOGICAL_SCREEN", "PICTURE", "SNAPSHOT", "RUN_SEQUENCER", "STOP_SEQUENCER", "DISPLAY_FRAME", "UNPACK", "SMART_BOMB_VSEQ", "LLAMA", "WAKE_UP", "SYNTH", "PALETTE"}) bad.push_back(Command(n));
    const auto scan = [&](const std::vector<uint16_t> &w, bool *stars, bool *lasers, std::vector<std::pair<size_t, int>> *calls) {
      bool on = false; *stars = *lasers = false;
      for (size_t i = 0; i < w.size();) {
        const int c = w[i]; if (c >= int(names_.argc.size())) return false;
        const size_t n = size_t(names_.argc[size_t(c)]); if (i + 1 + n > w.size() || std::find(bad.begin(), bad.end(), c) != bad.end()) return false;
        if (c == routine) { if (n < 1 || w[i + 1] >= 0x4000) return false; calls->push_back({i + 1, int(w[i + 1])}); }
        if (c == field && n >= 1 && w[i + 1] == 1) *stars = true;
        if (c == scope) on = true;
        if ((c == wave || c == laser) && on) *lasers = true;
        i += 1 + n;
      }
      return true;
    };
    bool s, l; std::vector<std::pair<size_t, int>> calls; const auto reset = program(5); if (reset.empty() || !scan(reset, &s, &l, &calls) || !calls.empty()) return;
    guests_.push_back(reset);
    for (int i = 0; i < 128 && int(guests_.size()) < kOurs - kGuests; ++i) {
      auto w = program(i); calls.clear(); if (i == 5 || w.size() < 12 || !scan(w, &s, &l, &calls) || !(s || l)) continue;
      bool ok = true; for (auto &[at, n] : calls) if (n == 6) w[at] = uint16_t(kGuests + 1); else ok = false;
      if (!ok) continue;
      guests_.push_back(w); guest_list_.push_back({kGuests + int(guests_.size()), s});
    }
  }
  int Command(const char *n) const { for (size_t i = 0; i < names_.commands.size(); ++i) if (names_.commands[i] == n) return int(i); return -1; }

  /// Once in each picture: ours are there and their conductor runs; it is given the next program
  void Keep() {
    if (failed_) return;
    if (!code_ || Get32(kml::kBank + kml::kPointers + 4 * kOurs) != code_) { alive_ = false; if (!Inject()) return; tries_ = 0; wait_ = 1000; } // also when the program loaded another bank
    const uint32_t entry = kml::kBank + kml::kKeys + 2 * kBootKey;
    if (restore_ > 0 && --restore_ == 0) Put16(entry, borrowed_);
    const int x = Get("GX"); still_ = x != last_ ? 0 : still_ + 1; last_ = x;
    const bool was = alive_; alive_ = still_ < 10;
    if (alive_ && !was && running_) { running_ = false; Begin(now_r_); } // the layers stopped with it
    if (!alive_ && ++wait_ > 60 && !restore_) {
      if (++tries_ > 20) { lost_ = true; return; }
      LOG("kml: boots at %d, %d starts, pc %X sr %X sp %X", now_, starts_, cpu::Get(cpu::PC), cpu::Get(cpu::SR), cpu::Get(cpu::A7)); Set("GZ", 0); borrowed_ = Get16(entry); Put16(entry, uint16_t(Number("BOOT") - 1)); Tap(kBootKey); restore_ = 8; wait_ = 0;
    }
    if (alive_ && !queue_.empty() && Get("GZ") == 0) { Set("GY", queue_.front().first); Set("GZ", queue_.front().second); queue_.erase(queue_.begin()); ++starts_; }
    quiet_ = queue_.empty() ? quiet_ + 1 : 0;
    if (palette_ >= 0 && quiet_ > 10) { Tap(kPalettes[palette_]); palette_ = -1; } // once ours have started
  }

  /// The visuals
  void List() {
    const auto add = [&](std::string n, auto set) { Recipe r; r.name = std::move(n); set(r); all_.push_back(r); };
    for (int i = 0; i < 16; ++i) add("Mandala " + std::to_string(i + 1), [&](Recipe &r) { r.paint = kMandalas[i]; });
    const char *const names[4] = {"", "Laser", "Ribbons", "Fan"};
    for (int l : {kLaser, kRibbons, kFan}) {
      add(names[l], [&](Recipe &r) { r.line = l; });
      if (l == kLaser) { add("Laser with echo", [](Recipe &r) { r.line = kLaser; r.second = kEcho; }); add("Laser with dots", [](Recipe &r) { r.line = kLaser; r.second = kDots; }); add("Laser and mandala", [](Recipe &r) { r.line = kLaser; r.paint = kMandalas[10]; }); }
      for (int s = 1; s < 7; ++s) add(std::string(names[l]) + " and " + kStarNames[s], [&](Recipe &r) { r.line = l; r.stars = s; });
    }
    int n[2] = {0, 0}; for (const auto &[number, stars] : guest_list_) add(std::string(stars ? "Demo stars " : "Demo laser ") + std::to_string(++n[stars]), [&](Recipe &r) { r.guest = number; r.guest_stars = stars; });
  }
  void Character(Recipe &r) {
    r.xw = 1 + Any(8); r.yw = 1 + Any(8); r.dots = Rnd() < 0.3; r.trail = 1 + Any(4); r.family = Any(3); r.qm = 1 + Any(6); r.qn = 1 + Any(6); if (r.qm == r.qn) r.qn = r.qn % 6 + 1;
  }
  void Figure() { // where the laser's figure goes next
    if (now_r_.family == 0) { int s; do s = kPoly[Any(12)]; while (s == int(tm_)); tm_ = tn_ = s; to_ = 64; }
    else if (now_r_.family == 1) { const int *l = kLissa[Any(8)]; tm_ = l[0]; tn_ = l[1]; to_ = 32 * Any(4); }
    else { tm_ = 4 + Any(36); tn_ = 4 + Any(36); to_ = Any(256); }
  }
  void Begin(Recipe r) {
    Character(r); now_r_ = r; queue_.clear(); running_ = true; const float i = conductor_.Last().intensity;
    Set("GU", int(30 + 55 * i)); Set("GC", int(6 + 30 * i)); LineValues(); Set("GW", kLaserSyms[Any(8)]); Run(6, "LASER_SYM");
    Run(3, "STARS_OFF"); Run(5, "LASER2_OFF"); Run(2, "SCOPE_OFF"); if (!r.paint) Tap(0x39); // Space: its patterns stop
    Run(7, "CLEAR"); LineOn(); Layers();
    if (r.paint) { Set("GV", kStage); Run(7, "PLOT_FX"); TapLater(r.paint, 10); Mirrors(); }
    if (!flow_) Run(4, "COLOUR_FLOW"), flow_ = true;
    Palette(false);
  }
  void LineValues() {
    const Recipe &r = now_r_;
    if (r.line == kLaser) { Set("GP", r.xw); Set("GQ", r.yw); Set("GR", r.dots ? 0 : 1); Set("GT", r.trail); Figure(); gm_ = tm_; gn_ = tn_; go_ = to_; Set("GM", int(gm_)); Set("GN", int(gn_)); Set("GO", int(go_)); }
    else if (r.line == kRibbons) { Set("GM", r.qm); Set("GN", r.qn); }
  }
  void LineOn() { if (now_r_.line) Run(2, now_r_.line == kLaser ? "LASER_ANY" : now_r_.line == kRibbons ? "QIX" : "FAN"); }
  void Layers() {
    const Recipe &r = now_r_;
    if (r.second) Run(5, r.second == kDots ? "LASER_BLOOM" : "LASER_ECHO");
    if (r.stars) Run(3, kStars[r.stars]);
    if (r.guest) queue_.push_back({r.guest_stars ? 3 : 2, r.guest});
  }
  void Animate(const motion::Cue &c, const music::Frame &f) {
    const int every = c.mood == motion::kPeak ? 1 : c.mood == motion::kCalm || c.mood == motion::kBreakdown ? 4 : 2;
    if (c.downbeat && ++bars_ % every == 0 && now_r_.line == kLaser) Figure();
    const double k = std::min(1.0, 0.02 / (c.tempo > 0 ? c.tempo * 2 : 1)); gm_ += (tm_ - gm_) * k; gn_ += (tn_ - gn_) * k; go_ = std::fmod(go_ + std::remainder(to_ - go_, 256.0) * k + 256, 256.0);
    if (c.downbeat && f.beat_strength > 0.8f && !Any(3)) spin_ = -spin_;
    if (now_r_.line == kLaser) { Set("GM", int(std::lround(gm_))); Set("GN", int(std::lround(gn_))); Set("GO", int(std::lround(go_))); }
    if (now_r_.line != kRibbons && now_r_.line != kFan) Set("GU", int(30 + 55 * c.intensity));
    Set("GC", int(6 + 30 * c.intensity)); Set("GH", int(std::lround(spin_ * (1 + 4 * c.intensity + 3 * f.mid))));
  }
  /// At the start of a section, inside the visual
  void Change(const motion::Cue &c, const music::Frame &f) {
    if (held_ || f.silent) return;
    const bool peak = c.mood == motion::kPeak || c.drop, laser = now_r_.line == kLaser || now_r_.second;
    if (laser && c.downbeat && f.beat_strength > 0.7f && now_ - mirrored_ > (peak ? 200 : 500)) { Set("GW", kLaserSyms[Any(8)]); Run(6, "LASER_SYM"); mirrored_ = now_; }
    if (now_r_.paint && !c.section && c.mood == motion::kPeak && c.downbeat && c.section_beats > 0 && c.section_beats % 8 == 0 && Any(2)) Mirrors();
    if (!c.section) return;
    const bool calm = c.mood == motion::kCalm || c.mood == motion::kBreakdown;
    for (int n = c.drop ? 3 : calm ? (Any(3) ? 1 : 0) : 1 + Any(2); n > 0; --n) {
      double w[3] = {palette_ < 0 ? 2.0 : 0, now_r_.paint ? 2.0 : 0, now_r_.line == kLaser || now_r_.line == kRibbons ? 2.0 : 0}; for (int i = 0; i < 3; ++i) w[i] *= kinds_.Weight(i);
      const int k = motion::Pick(w, 3, Rnd()); if (k < 0) break; kinds_.Use(k);
      if (k == 0) Palette(peak); else if (k == 1) Mirrors();
      else { Character(now_r_); if (now_r_.line == kRibbons) Run(7, "CLEAR"); LineValues(); LineOn(); }
    }
  }
  void Palette(bool loud) { int p = 6; for (int t = 0; t < 16; ++t) { const int q = Any(10); if (q != 5 && (loud || (q != 3 && q != 4)) && palettes_.Weight(q) >= 1) { p = q; break; } } palettes_.Use(p); palette_ = p; } // never 5, a strobe; 3 and 4 flash
  void Mirrors() { TapLater(kDelete, 16); TapLater(kSymmetries[Any(8)], 21); TapLater(kSymmetries[kFull[Any(4)]], 27); }

  int starts_ = 0, now_ = 0, title_ = 0, panel_ = 0, want_ = 0;
  // ours in the bank
  std::vector<uint8_t> bank_; kml::Names names_; std::vector<kml::Program> ours_; std::vector<uint32_t> address_; std::vector<std::vector<uint16_t>> guests_; std::vector<std::pair<int, bool>> guest_list_;
  uint32_t code_ = 0; uint16_t borrowed_ = 0xFFFF; int restore_ = 0, last_ = -1, still_ = 1000, wait_ = 1000, tries_ = 0, quiet_ = 0, palette_ = -1;
  bool alive_ = false, failed_ = false, running_ = false, flow_ = false; std::vector<std::pair<int, int>> queue_;
  // the visual
  std::vector<Recipe> all_; Recipe now_r_; double gm_ = 64, gn_ = 64, go_ = 64, tm_ = 64, tn_ = 64, to_ = 64, spin_ = 1; int bars_ = 0, beats_ = 0, mirrored_ = -1000; float kick_ = 0;
  motion::Recent kinds_{2}, palettes_{4};
};

}  // namespace

std::unique_ptr<old::Show> TripATron(const std::vector<uint8_t> &d, std::string *why) { auto s = std::make_unique<Trip>(); if (!s->Start(d, why)) return nullptr; return s; }

}  // namespace st
