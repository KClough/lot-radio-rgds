// The music plays Psychedelia and Colourspace: programs made for a joystick and a keyboard. After performer.cpp and synth8_play.cpp of the Lightsynth
// Collection (jedeyesniv-art, MIT-0), as one class without anything shared, and without a person's pad. The stick follows gestures (old_motion.h), beats
// strike lines, each section of the music has its own settings, and at its start it changes the symmetry, the shape or the look with the program's own keys.
// Which preset is on is for the app to choose.
#pragma once
#include <cstdint>
#include <deque>
#include <random>
#include <vector>

#include "old_motion.h"
#include "old_music.h"

namespace old {

/// What a program lets one play, and where it keeps it
struct Instrument {
  struct Stepper { uint16_t at; int count, key; };                         // a choice that a key steps through
  struct Live { uint16_t at; int lo, hi, key = -1; uint16_t counter = 0; int when = -1; }; // a setting. key: only set through that key. when: only while this byte is 0
  struct Move { int live, toward; };
  std::vector<int> presets; int bank_key = -1, banks = 1;
  Stepper symmetry, shape, look; int style_key;
  std::vector<int> bursts;                                                 // keys of short fireworks; none: the pulse of light instead
  bool strobe = false;                                                     // the program blanks the whole screen: that is taken out
  std::vector<Live> lives; std::vector<Move> push[4], vigour;              // pulse, slow, rush, small; and the speed of the hand
  int demo_key = -1;                                                       // ends the show that the program starts with
  int key_register = -1, none = 64;                                        // where the program takes a key from; the number of no key
  uint16_t cursor_x, cursor_y; int columns, rows, rows_at = -1;
  double speed;                                                            // of the hand, screen widths a second, until it has been measured
  static const Instrument &Psychedelia(), &Colourspace();
};

class Player {
 public:
  Player(const Instrument &i, double aspect, unsigned seed);
  struct Out { int stick = 0, key = 0; float light = 1; };                 // light: the picture's brightness, for the pulse that stands in for the strobe
  /// Once in each picture of the machine, before it
  Out Step(const music::Frame &f, double dt, uint8_t *ram);
  void Anew() { bank_ = 0; gap_ = 0; last_x_ = -1; }                       // the machine is as it was after its start
  void Choose(int preset);
  int Key(uint8_t *ram) { return Taps(ram); }                              // instead of Step while it is Choosing: only the keys
  bool Choosing() const;                                                   // the preset is not there yet
  void Hold(bool on) { held_ = on; }                                       // the visual stays as it is: no choices
  bool Cursor(const uint8_t *ram, double *x, double *y) const;             // 0..1
  bool Tame(uint8_t *ram);                                                 // takes the strobe out of the program. False: not found

 private:
  struct Tap { int key; int frames = -1, write = -1; uint8_t value = 0; int check = -1; uint8_t want = 0; bool live = false, preset = false; int waited = 0, held = 0; };
  struct State { bool on = false; int base = 0, written = -1; };
  double Rand() { return std::uniform_real_distribution<double>(0, 1)(rng_); }
  void Set(const Instrument::Stepper &s, int v);
  bool Write(const Instrument::Live &l, uint8_t *ram, int v);
  void Pushes(const float *m, float vigour, uint8_t *ram);
  int Taps(uint8_t *ram);
  void Settings(const motion::Cue &c, const music::Frame &f, double dt, float *m);
  float Light(bool wanted, bool beat, double dt);

  const Instrument &i_;
  const double aspect_;
  std::mt19937 rng_;
  motion::Ears ears_; motion::Conductor conductor_; motion::Hand hand_; motion::Recent kinds_{2}, shapes_{3};
  // the hand
  double x_ = 0.5, y_ = 0.5, last_x_ = -1, last_y_ = -1, speed_, moved_ = 0, moving_ = 0, fire_ = 0, lift_ = 0, phase_ = 0, strike_x_ = 0, strike_y_ = 0, strike_t_ = 0;
  bool pushed_ = false, striking_ = false;
  // the section's settings
  int kind_ = 0; float amount_ = 0.5f, pump_ = 0;
  // keys on their way
  std::deque<Tap> taps_; int gap_ = 0, settle_ = 0, bank_ = 0; std::vector<State> state_;
  bool held_ = false, demo_ = true; int frame_ = 0;
  // the pulse of light
  int flag_ = -1; double burst_ = 0, depth_ = 0, since_ = 1e9;
};

}  // namespace old
